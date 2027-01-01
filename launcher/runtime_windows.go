package main

import (
	"archive/zip"
	"bytes"
	"context"
	"crypto/sha256"
	"debug/pe"
	_ "embed"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"sort"
	"strconv"
	"strings"
	"syscall"
)

const runtimeVersion = "0.78.43"
const romHash = "28ce9d2e800b54c0f6a580e2193c23f80b6e2567890bb9048901a3ff8f163d6c"

var versionPattern = regexp.MustCompile(`^v?([0-9]+)\.([0-9]+)(?:\.([0-9]+))?$`)

func versionParts(tag string) (parts [3]uint64, ok bool) {
	matches := versionPattern.FindStringSubmatch(tag)
	if matches == nil {
		return parts, false
	}
	for i, part := range matches[1:] {
		if part == "" {
			continue
		}
		n, err := strconv.ParseUint(part, 10, 64)
		if err != nil {
			return parts, false
		}
		parts[i] = n
	}
	return parts, true
}

var runtimeName = regexp.MustCompile(`^mq3recomp_v([0-9]+\.[0-9]+\.[0-9]+)\.(?:dll|exe)$`)
var legacyRuntimeName = regexp.MustCompile(`^mq3_boot_window(?:-v([0-9]+\.[0-9]+\.[0-9]+)-([0-9a-f]{16}))?\.exe$`)

func parseRuntimeName(name string) (version, hashPrefix string, ok bool) {
	if match := runtimeName.FindStringSubmatch(name); match != nil {
		return match[1], "", true
	}
	if match := legacyRuntimeName.FindStringSubmatch(name); match != nil {
		return match[1], match[2], true
	}
	return "", "", false
}

type installation struct {
	Rom, Output, Executable, Runtime, RuntimeHash string
	ProfileFile                                   string
}

func fileHash(path string) (string, error) {
	f, err := os.Open(path)
	if err != nil {
		return "", err
	}
	defer f.Close()
	h := sha256.New()
	_, err = io.Copy(h, f)
	return fmt.Sprintf("%x", h.Sum(nil)), err
}

func verifyROM(path string) error {
	hash, err := fileHash(path)
	if err != nil {
		return fmt.Errorf(tr("selecione uma ROM válida: %w"), err)
	}
	if hash != romHash {
		return errors.New(tr("a ROM não corresponde à revisão suportada"))
	}
	return nil
}

func loadInstallation(path string) (active installation) {
	data, err := os.ReadFile(path)
	if err == nil {
		_ = json.Unmarshal(bytes.TrimPrefix(data, []byte{0xef, 0xbb, 0xbf}), &active)
	}
	return
}

func saveInstallation(path string, active installation) error {
	if err := os.MkdirAll(filepath.Dir(path), 0700); err != nil {
		return err
	}
	f, err := os.CreateTemp(filepath.Dir(path), "active-*.json")
	if err != nil {
		return err
	}
	defer os.Remove(f.Name())
	err = json.NewEncoder(f).Encode(active)
	closeErr := f.Close()
	if err != nil {
		return err
	}
	if closeErr != nil {
		return closeErr
	}
	return os.Rename(f.Name(), path)
}

func findBuild(root string, active installation) installation {
	if root == "" {
		return installation{}
	}
	preferred := ""
	if strings.EqualFold(root, active.Output) {
		preferred = active.Executable
		if preferred == "" {
			preferred = "mq3_boot_window.exe"
		}
	}
	files, _ := os.ReadDir(root)
	var candidates []os.FileInfo
	for _, file := range files {
		if _, _, ok := parseRuntimeName(file.Name()); ok {
			if info, err := file.Info(); err == nil && info.Mode().IsRegular() {
				candidates = append(candidates, info)
			}
		}
	}
	sort.SliceStable(candidates, func(i, j int) bool {
		if candidates[i].Name() == preferred {
			return true
		}
		if candidates[j].Name() == preferred {
			return false
		}
		return candidates[i].ModTime().After(candidates[j].ModTime())
	})
	for _, file := range candidates {
		name := file.Name()
		version, hashPrefix, _ := parseRuntimeName(name)
		path := filepath.Join(root, name)
		binary, err := pe.Open(path)
		if err != nil {
			continue
		}
		_, is64 := binary.OptionalHeader.(*pe.OptionalHeader64)
		machine := binary.Machine
		module := binary.Characteristics&pe.IMAGE_FILE_DLL != 0
		binary.Close()
		if !is64 || machine != pe.IMAGE_FILE_MACHINE_AMD64 || module != strings.EqualFold(filepath.Ext(name), ".dll") {
			continue
		}
		hash, err := fileHash(path)
		if err != nil || !strings.HasPrefix(hash, hashPrefix) {
			continue
		}
		if name == preferred {
			if active.RuntimeHash != "" && !strings.EqualFold(hash, active.RuntimeHash) {
				continue
			}
			if version == "" {
				version = active.Runtime
			}
		}
		found := installation{Output: root, Executable: name, Runtime: version, RuntimeHash: hash}
		if name == preferred {
			found.ProfileFile = active.ProfileFile
		}
		return found
	}
	return installation{}
}

const (
	compileLogName = "log_comp_mq3.txt"
	gameLogName    = "log_data_mq3.txt"
)

var oldCompilationLog = regexp.MustCompile(`^compilacao-(?:[0-9]{1,10}|[0-9a-f]{32})\.log$`)

func openRunLog(root, name string) (*os.File, error) {
	directory := filepath.Join(root, "logs")
	if err := os.MkdirAll(directory, 0700); err != nil {
		return nil, err
	}
	return os.Create(filepath.Join(directory, name))
}

func removeOldCompilationLogs(root string) {
	directory := filepath.Join(root, "logs")
	files, _ := os.ReadDir(directory)
	for _, file := range files {
		if file.Type().IsRegular() && oldCompilationLog.MatchString(file.Name()) {
			_ = os.Remove(filepath.Join(directory, file.Name()))
		}
	}
}

func command(path string, args ...string) *exec.Cmd {
	cmd := exec.Command(path, args...)
	cmd.SysProcAttr = &syscall.SysProcAttr{CreationFlags: 0x08000000}
	return cmd
}

//go:embed CMake.zip
var cmakeArchive []byte

func extractArchive(root string, data []byte) error {
	archive, err := zip.NewReader(bytes.NewReader(data), int64(len(data)))
	if err != nil {
		return err
	}
	for _, member := range archive.File {
		relative := filepath.FromSlash(member.Name)
		if !filepath.IsLocal(relative) || !member.Mode().IsRegular() {
			return fmt.Errorf(tr("entrada inválida: %s"), member.Name)
		}
		target := filepath.Join(root, relative)
		if err := os.MkdirAll(filepath.Dir(target), 0700); err != nil {
			return err
		}
		in, err := member.Open()
		if err != nil {
			return err
		}
		out, err := os.Create(target)
		if err != nil {
			in.Close()
			return err
		}
		_, err = io.Copy(out, in)
		in.Close()
		closeErr := out.Close()
		if err != nil {
			return err
		}
		if closeErr != nil {
			return closeErr
		}
	}
	return nil
}

func buildGame(rom, root, settings string, log *os.File, progress func(int)) error {
	if err := verifyROM(rom); err != nil {
		return err
	}
	work, err := os.MkdirTemp("", "mq3r-build-")
	if err != nil {
		return err
	}
	defer os.RemoveAll(work)
	stage, err := os.MkdirTemp(root, ".mq3r-")
	if err != nil {
		return err
	}
	defer os.RemoveAll(stage)
	progress(15)
	toolRoot := filepath.Join(work, "cmake")
	if err := extractArchive(toolRoot, cmakeArchive); err != nil {
		return fmt.Errorf(tr("extração do CMake incluído: %w"), err)
	}
	cmake := filepath.Join(toolRoot, "bin", "cmake.exe")
	fmt.Fprintln(log, tr("CMake incluído: 4.2.3 (Windows x64)"))
	vs := detectVisualStudio()
	if vs.InstallationPath == "" || !hasWindowsSDK() {
		return errors.New(tr("verifique o Visual Studio Build Tools e o Windows SDK na seção Requisitos"))
	}
	generator := buildGenerator(vs)

	sourceRoot := filepath.Join(work, "src")
	if err := extractArchive(sourceRoot, source); err != nil {
		return err
	}
	run := func(args ...string) error {
		cmd := command(cmake, args...)
		cmd.Stdout, cmd.Stderr = log, log
		return cmd.Run()
	}
	build := filepath.Join(work, "build")
	progress(30)
	args := append([]string{"-S", sourceRoot, "-B", build}, generator...)
	args = append(args, "-DCMAKE_BUILD_TYPE=Release", "-DBUILD_TESTING=OFF", "-DMQ3_BUILD_SDL_WINDOW=ON", "-DMQ3_USE_BUNDLED_SDL3=ON")
	if err := run(args...); err != nil {
		return fmt.Errorf(tr("configuração: %w"), err)
	}
	progress(45)
	if err := run("--build", build, "--config", "Release", "--target", "mq3_boot_window"); err != nil {
		return fmt.Errorf(tr("compilação: %w"), err)
	}
	progress(92)
	if err := run("--install", build, "--config", "Release", "--prefix", stage, "--component", "mq3_window"); err != nil {
		return fmt.Errorf(tr("instalação: %w"), err)
	}
	candidate := filepath.Join(stage, "mq3_boot_window.dll")
	versionProbe, err := runtimeCommand(context.Background(), candidate, "--version")
	if err != nil {
		return err
	}
	versionProbe.Stderr = log
	version, err := versionProbe.Output()
	if err != nil {
		return fmt.Errorf(tr("verificação do módulo compilado: %w"), err)
	}
	if strings.TrimSpace(string(version)) != runtimeVersion {
		return fmt.Errorf(tr("o módulo compilado não confirmou a versão %s (saída: %q)"), runtimeVersion, strings.TrimSpace(string(version)))
	}
	hash, err := fileHash(candidate)
	if err != nil {
		return err
	}
	profileName := ""
	sidecarData, sidecarErr := os.ReadFile(mickeySidecarPath(root))
	if sidecarErr == nil {
		if _, err := readMickeyFullProfile(sidecarData); err != nil {
			return err
		}
		profileName = mickeyColorSidecar
	} else if !os.IsNotExist(sidecarErr) {
		return sidecarErr
	} else if old := loadInstallation(settings); old.ProfileFile == mickeyColorSidecar &&
		strings.EqualFold(filepath.Clean(old.Output), filepath.Clean(root)) {
		profileName = mickeyColorSidecar
	} else if profileData, profileErr := os.ReadFile(mickeyLegacyProfilePath(settings)); profileErr == nil {
		if _, err := readMickeyFullProfile(profileData); err != nil {
			return err
		}
		profileHash := sha256.Sum256(profileData)
		profileName = fmt.Sprintf("mq3_mickey_%x.dat", profileHash[:8])
		profileTarget := filepath.Join(root, profileName)
		if current, err := os.ReadFile(profileTarget); err == nil {
			if !bytes.Equal(current, profileData) {
				return errors.New("arquivo de cores existente não corresponde ao perfil")
			}
		} else if os.IsNotExist(err) {
			if err := os.WriteFile(filepath.Join(stage, profileName), profileData, 0600); err != nil {
				return err
			}
			if err := os.Rename(filepath.Join(stage, profileName), profileTarget); err != nil {
				return err
			}
		} else {
			return err
		}
	} else if !os.IsNotExist(profileErr) {
		return profileErr
	}
	name := fmt.Sprintf("mq3recomp_v%s.dll", runtimeVersion)
	license := "SDL3-LICENSE.txt"
	if err := os.Rename(filepath.Join(stage, license), filepath.Join(root, license)); err != nil {
		return err
	}
	target := filepath.Join(root, name)
	backup := target + ".bak"
	previous := false
	if info, err := os.Lstat(target); err == nil {
		if !info.Mode().IsRegular() {
			return fmt.Errorf(tr("o destino da compilação não é um arquivo regular: %s"), target)
		}
		if _, err := os.Lstat(backup); !os.IsNotExist(err) {
			return fmt.Errorf(tr("cópia de recuperação já existe: %s"), backup)
		}
		if err := os.Rename(target, backup); err != nil {
			return err
		}
		previous = true
	} else if !os.IsNotExist(err) {
		return err
	}
	rollback := func(cause error, installed bool) error {
		if previous {
			if err := os.Rename(backup, target); err != nil {
				return fmt.Errorf(tr("%w; a compilação anterior está em %s: %v"), cause, backup, err)
			}
		} else if installed {
			if err := os.Remove(target); err != nil {
				return fmt.Errorf(tr("%w; não foi possível remover %s: %v"), cause, target, err)
			}
		}
		return cause
	}
	if err := os.Rename(candidate, target); err != nil {
		return rollback(err, false)
	}
	if err := saveInstallation(settings, installation{Rom: rom, Output: root, Executable: name, Runtime: runtimeVersion, RuntimeHash: hash, ProfileFile: profileName}); err != nil {
		return rollback(err, true)
	}
	if previous {
		if err := os.Remove(backup); err != nil {
			fmt.Fprintln(log, err)
		}
	}
	files, _ := os.ReadDir(root)
	for _, file := range files {
		if _, _, ok := parseRuntimeName(file.Name()); file.Name() == name || !ok {
			continue
		}
		if info, e := file.Info(); e == nil && info.Mode().IsRegular() {
			if e := os.Remove(filepath.Join(root, file.Name())); e != nil {
				fmt.Fprintln(log, e)
			}
		}
	}
	fmt.Fprintln(log, tr("Executável ativo:"), target)
	return nil
}
