package main

import (
	"context"
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"net/http"
	"net/url"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"strconv"
	"strings"
	"syscall"
	"time"

	"golang.org/x/sys/windows"
)

const (
	updateRepository = "Willem525/MQ3Recomp"
	updateWorkerFlag = "--mq3-apply-update"
	maxReleaseBytes  = 2 << 20
	maxUpdateBytes   = 256 << 20
)

var distributionVersion = regexp.MustCompile(`^v?(\d+)\.(\d+)\.(\d+)(?:-rc(?:\.(\d+))?)?$`)

type updateAsset struct {
	Name   string `json:"name"`
	Digest string `json:"digest"`
	Size   int64  `json:"size"`
}

type updateRelease struct {
	TagName string        `json:"tag_name"`
	Draft   bool          `json:"draft"`
	Assets  []updateAsset `json:"assets"`
}

func versionKey(version string) ([5]uint64, bool) {
	var key [5]uint64
	m := distributionVersion.FindStringSubmatch(version)
	if m == nil {
		return key, false
	}
	for i := 1; i <= 3; i++ {
		value, err := strconv.ParseUint(m[i], 10, 64)
		if err != nil {
			return key, false
		}
		key[i-1] = value
	}
	if !strings.Contains(version, "-rc") {
		key[3] = 1 // A stable release follows its release candidates.
	} else if m[4] != "" {
		value, err := strconv.ParseUint(m[4], 10, 64)
		if err != nil {
			return key, false
		}
		key[4] = value
	}
	return key, true
}

func newerDistribution(candidate, current string) bool {
	a, okA := versionKey(candidate)
	b, okB := versionKey(current)
	if !okA || !okB {
		return false
	}
	for i := range a {
		if a[i] != b[i] {
			return a[i] > b[i]
		}
	}
	return false
}

func selectUpdate(data []byte, current string) (*updateRelease, *updateAsset, error) {
	var releases []updateRelease
	if err := json.Unmarshal(data, &releases); err != nil {
		return nil, nil, err
	}
	var selected *updateRelease
	var asset *updateAsset
	for i := range releases {
		release := &releases[i]
		if release.Draft || !newerDistribution(release.TagName, current) ||
			(selected != nil && !newerDistribution(release.TagName, selected.TagName)) {
			continue
		}
		name := "mq3r-" + release.TagName + ".exe"
		for j := range release.Assets {
			candidate := &release.Assets[j]
			if candidate.Name == name && validDigest(candidate.Digest) && candidate.Size > 0 {
				selected, asset = release, candidate
				break
			}
		}
	}
	return selected, asset, nil
}

func validDigest(digest string) bool {
	if !strings.HasPrefix(digest, "sha256:") || len(digest) != len("sha256:")+64 {
		return false
	}
	_, err := hex.DecodeString(strings.TrimPrefix(digest, "sha256:"))
	return err == nil
}

func releaseList(ctx context.Context, client *http.Client, endpoint string) ([]byte, error) {
	request, err := http.NewRequestWithContext(ctx, http.MethodGet, endpoint, nil)
	if err != nil {
		return nil, err
	}
	request.Header.Set("Accept", "application/vnd.github+json")
	request.Header.Set("X-GitHub-Api-Version", "2022-11-28")
	request.Header.Set("User-Agent", "mq3r-updater")
	response, err := client.Do(request)
	if err != nil {
		return nil, err
	}
	defer response.Body.Close()
	if response.StatusCode != http.StatusOK {
		return nil, fmt.Errorf("GitHub Releases: HTTP %d", response.StatusCode)
	}
	data, err := io.ReadAll(io.LimitReader(response.Body, maxReleaseBytes+1))
	if err != nil {
		return nil, err
	}
	if len(data) > maxReleaseBytes {
		return nil, errors.New("lista de releases excede o limite")
	}
	return data, nil
}

func findUpdate(ctx context.Context, current string) (*updateRelease, *updateAsset, error) {
	data, err := releaseList(ctx, http.DefaultClient,
		"https://api.github.com/repos/"+updateRepository+"/releases?per_page=30")
	if err != nil {
		return nil, nil, err
	}
	return selectUpdate(data, current)
}

func releaseDownloadURL(release updateRelease, asset updateAsset) (string, error) {
	if _, ok := versionKey(release.TagName); !ok || asset.Name != "mq3r-"+release.TagName+".exe" ||
		!validDigest(asset.Digest) || asset.Size <= 0 || asset.Size > maxUpdateBytes {
		return "", errors.New("asset de atualização inválido")
	}
	return "https://github.com/" + updateRepository + "/releases/download/" +
		url.PathEscape(release.TagName) + "/" + url.PathEscape(asset.Name), nil
}

func downloadRelease(ctx context.Context, client *http.Client, endpoint, path string, asset updateAsset) error {
	request, err := http.NewRequestWithContext(ctx, http.MethodGet, endpoint, nil)
	if err != nil {
		return err
	}
	request.Header.Set("User-Agent", "mq3r-updater")
	response, err := client.Do(request)
	if err != nil {
		return err
	}
	defer response.Body.Close()
	if response.StatusCode != http.StatusOK {
		return fmt.Errorf("GitHub Releases: HTTP %d", response.StatusCode)
	}
	file, err := os.OpenFile(path, os.O_CREATE|os.O_EXCL|os.O_WRONLY, 0600)
	if err != nil {
		return err
	}
	complete := false
	defer func() {
		if !complete {
			_ = os.Remove(path)
		}
	}()
	size, copyErr := io.Copy(file, io.LimitReader(response.Body, asset.Size+1))
	closeErr := file.Close()
	if copyErr != nil {
		return copyErr
	}
	if closeErr != nil {
		return closeErr
	}
	if size != asset.Size {
		return errors.New(tr("O arquivo baixado não corresponde ao SHA-256 da release."))
	}
	if err := verifyFile(path, asset); err != nil {
		return err
	}
	complete = true
	return nil
}

func verifyFile(path string, asset updateAsset) error {
	file, err := os.Open(path)
	if err != nil {
		return err
	}
	defer file.Close()
	hash := sha256.New()
	size, err := io.Copy(hash, file)
	if err != nil {
		return err
	}
	if size != asset.Size || !strings.EqualFold(hex.EncodeToString(hash.Sum(nil)), strings.TrimPrefix(asset.Digest, "sha256:")) {
		return errors.New(tr("O arquivo baixado não corresponde ao SHA-256 da release."))
	}
	return nil
}

func stageUpdate(ctx context.Context, release updateRelease, asset updateAsset) (string, error) {
	endpoint, err := releaseDownloadURL(release, asset)
	if err != nil {
		return "", err
	}
	cache, err := os.UserCacheDir()
	if err != nil {
		return "", err
	}
	dir, err := os.MkdirTemp(filepath.Join(cache, "mq3r"), "update-")
	if os.IsNotExist(err) {
		if err = os.MkdirAll(filepath.Join(cache, "mq3r"), 0700); err == nil {
			dir, err = os.MkdirTemp(filepath.Join(cache, "mq3r"), "update-")
		}
	}
	if err != nil {
		return "", err
	}
	path := filepath.Join(dir, asset.Name)
	if err := downloadRelease(ctx, http.DefaultClient, endpoint, path, asset); err != nil {
		_ = os.Remove(dir)
		return "", err
	}
	return path, nil
}

func startUpdateWorker(staged, digest string) error {
	current, err := os.Executable()
	if err != nil {
		return err
	}
	asset := updateAsset{Size: 0, Digest: digest}
	if !validDigest(asset.Digest) {
		return errors.New("SHA-256 do instalador inválido")
	}
	cmd := exec.Command(staged, updateWorkerFlag, current, strconv.Itoa(os.Getpid()))
	cmd.SysProcAttr = &syscall.SysProcAttr{CreationFlags: 0x08000000}
	if err := cmd.Start(); err != nil {
		return err
	}
	return cmd.Process.Release()
}

func waitForExit(pid uint32) error {
	handle, err := windows.OpenProcess(windows.SYNCHRONIZE, false, pid)
	if errors.Is(err, windows.ERROR_INVALID_PARAMETER) {
		return nil // The parent exited before we opened it.
	}
	if err != nil {
		return err
	}
	defer windows.CloseHandle(handle)
	result, err := windows.WaitForSingleObject(handle, 60000)
	if err != nil {
		return err
	}
	if result != windows.WAIT_OBJECT_0 {
		return errors.New("launcher anterior ainda está aberto")
	}
	return nil
}

func copyVerified(source, destination, digest string) error {
	input, err := os.Open(source)
	if err != nil {
		return err
	}
	defer input.Close()
	output, err := os.OpenFile(destination, os.O_WRONLY|os.O_CREATE|os.O_EXCL, 0600)
	if err != nil {
		return err
	}
	hash := sha256.New()
	_, copyErr := io.Copy(io.MultiWriter(output, hash), input)
	closeErr := output.Close()
	if copyErr != nil || closeErr != nil || !strings.EqualFold(hex.EncodeToString(hash.Sum(nil)), strings.TrimPrefix(digest, "sha256:")) {
		os.Remove(destination)
		if copyErr != nil {
			return copyErr
		}
		if closeErr != nil {
			return closeErr
		}
		return errors.New("SHA-256 do arquivo temporário não confere")
	}
	return nil
}

func replaceExecutable(target, staged, digest string) (string, error) {
	dir := filepath.Dir(target)
	temp, err := os.CreateTemp(dir, ".mq3r-update-*.exe")
	if err != nil {
		return "", err
	}
	newPath := temp.Name()
	temp.Close()
	os.Remove(newPath)
	if err := copyVerified(staged, newPath, digest); err != nil {
		return "", err
	}
	backup := target + ".previous-" + strconv.FormatInt(time.Now().UnixNano(), 10) + ".exe"
	if err := os.Rename(target, backup); err != nil {
		os.Remove(newPath)
		return "", err
	}
	if err := os.Rename(newPath, target); err != nil {
		if restoreErr := os.Rename(backup, target); restoreErr != nil {
			return backup, fmt.Errorf("instalação: %w; restaure %s manualmente: %v", err, backup, restoreErr)
		}
		return "", err
	}
	return backup, nil
}

func applyUpdate(target, staged, digest string, parentPID uint32) error {
	if !filepath.IsAbs(target) || !filepath.IsAbs(staged) || !strings.EqualFold(filepath.Ext(target), ".exe") ||
		!strings.EqualFold(filepath.Ext(staged), ".exe") || !validDigest(digest) || parentPID == 0 {
		return errors.New("parâmetros de atualização inválidos")
	}
	if err := waitForExit(parentPID); err != nil {
		return err
	}
	backup, err := replaceExecutable(target, staged, digest)
	if err != nil {
		return err
	}
	cmd := exec.Command(target)
	cmd.SysProcAttr = &syscall.SysProcAttr{CreationFlags: 0x08000000}
	if err := cmd.Start(); err != nil {
		failed := target + ".failed-" + strconv.FormatInt(time.Now().UnixNano(), 10) + ".exe"
		if moveErr := os.Rename(target, failed); moveErr != nil {
			return fmt.Errorf("reinício: %w; versão anterior em %s: %v", err, backup, moveErr)
		}
		if restoreErr := os.Rename(backup, target); restoreErr != nil {
			return fmt.Errorf("reinício: %w; restaure %s manualmente: %v", err, backup, restoreErr)
		}
		return err
	}
	return cmd.Process.Release()
}

func runUpdateWorker(args []string) error {
	if len(args) != 4 {
		return errors.New("parâmetros de atualização inválidos")
	}
	pid, err := strconv.ParseUint(args[3], 10, 32)
	if err != nil {
		return err
	}
	return applyUpdate(args[0], args[1], args[2], uint32(pid))
}
