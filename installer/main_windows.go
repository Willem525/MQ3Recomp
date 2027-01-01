package main

import (
	"bytes"
	"crypto/sha256"
	_ "embed"
	"encoding/base64"
	"encoding/hex"
	"errors"
	"fmt"
	"image/jpeg"
	"os"
	"os/exec"
	"path/filepath"
	"strconv"
	"strings"
	"syscall"
	"time"
	"unicode/utf16"

	"github.com/lxn/walk"
	. "github.com/lxn/walk/declarative"
	"golang.org/x/sys/windows"
)

//go:embed launcher.exe
var launcher []byte

//go:embed launcher.ico
var desktopIcon []byte

//go:embed cover.jpg
var cover []byte

var installerVersion = "0.1.1"
var launcherSHA256 string // Set by package.py from the matching launcher asset.

const launcherName = "MQ3 Recomp.exe"
const shortcutName = "MQ3 Recomp.lnk"

func defaultPaths() (string, string, error) {
	local, err := windows.KnownFolderPath(windows.FOLDERID_LocalAppData, windows.KF_FLAG_DEFAULT)
	if err != nil {
		return "", "", err
	}
	desktop, err := windows.KnownFolderPath(windows.FOLDERID_Desktop, windows.KF_FLAG_DEFAULT)
	if err != nil {
		return "", "", err
	}
	return filepath.Join(local, "Programs", "MQ3 Recomp"), filepath.Join(desktop, shortcutName), nil
}

func verifyLauncher(data []byte, digest string) error {
	if len(data) == 0 || len(digest) != 64 {
		return errors.New("pacote do launcher incompleto")
	}
	if _, err := hex.DecodeString(digest); err != nil {
		return errors.New("SHA-256 do pacote inválido")
	}
	actual := sha256.Sum256(data)
	if !strings.EqualFold(hex.EncodeToString(actual[:]), digest) {
		return errors.New("SHA-256 do launcher não confere")
	}
	return nil
}

func quotePowerShell(value string) string { return "'" + strings.ReplaceAll(value, "'", "''") + "'" }

func installerError(err error, english bool) string {
	if !english {
		return err.Error()
	}
	message := err.Error()
	for from, to := range map[string]string{
		"pacote do launcher incompleto":        "launcher package is incomplete",
		"pacote do ícone incompleto":           "icon package is incomplete",
		"SHA-256 do pacote inválido":           "package SHA-256 is invalid",
		"SHA-256 do launcher não confere":      "launcher SHA-256 does not match",
		"caminho de instalação inválido":       "invalid installation path",
		"feche o launcher antes de reinstalar": "close the launcher before reinstalling",
		"atalho da área de trabalho":           "desktop shortcut",
	} {
		message = strings.ReplaceAll(message, from, to)
	}
	return message
}

func createShortcut(path, target, icon string) error {
	work := filepath.Dir(target)
	script := "$ErrorActionPreference='Stop';$link=(New-Object -ComObject WScript.Shell).CreateShortcut(" + quotePowerShell(path) + ");" +
		"$link.TargetPath=" + quotePowerShell(target) + ";" +
		"$link.WorkingDirectory=" + quotePowerShell(work) + ";" +
		"$link.IconLocation=" + quotePowerShell(icon+",0") + ";" +
		"$link.Description='MQ3 Recomp';$link.Save()"
	encoded := utf16.Encode([]rune(script))
	bytes := make([]byte, len(encoded)*2)
	for i, unit := range encoded {
		bytes[2*i], bytes[2*i+1] = byte(unit), byte(unit>>8)
	}
	command := exec.Command("powershell.exe", "-NoProfile", "-NonInteractive", "-EncodedCommand", base64.StdEncoding.EncodeToString(bytes))
	command.SysProcAttr = &syscall.SysProcAttr{CreationFlags: 0x08000000}
	if output, err := command.CombinedOutput(); err != nil {
		return fmt.Errorf("atalho da área de trabalho: %w: %s", err, strings.TrimSpace(string(output)))
	}
	if _, err := os.Stat(path); err != nil {
		return fmt.Errorf("atalho da área de trabalho: %w", err)
	}
	return nil
}

func install(data []byte, digest, directory, shortcut string) error {
	if err := verifyLauncher(data, digest); err != nil {
		return err
	}
	if !filepath.IsAbs(directory) || !filepath.IsAbs(shortcut) {
		return errors.New("caminho de instalação inválido")
	}
	if err := os.MkdirAll(directory, 0700); err != nil {
		return err
	}
	if len(desktopIcon) == 0 {
		return errors.New("pacote do ícone incompleto")
	}
	iconDigest := sha256.Sum256(desktopIcon)
	iconPath := filepath.Join(directory, fmt.Sprintf("MQ3 Recomp-%x.ico", iconDigest[:6]))
	if current, err := os.ReadFile(iconPath); err == nil && bytes.Equal(current, desktopIcon) {
		// Keep the existing icon file; its name is tied to its content.
	} else {
		if err := os.WriteFile(iconPath, desktopIcon, 0600); err != nil {
			return err
		}
	}
	target := filepath.Join(directory, launcherName)
	if current, err := os.ReadFile(target); err == nil && verifyLauncher(current, digest) == nil {
		return createShortcut(shortcut, target, iconPath)
	}
	temp, err := os.CreateTemp(directory, ".mq3r-install-*.exe")
	if err != nil {
		return err
	}
	staged := temp.Name()
	defer os.Remove(staged)
	if _, err = temp.Write(data); err != nil {
		temp.Close()
		return err
	}
	if err = temp.Close(); err != nil {
		return err
	}
	backup := ""
	if _, err := os.Stat(target); err == nil {
		backup = target + ".previous-install-" + fmt.Sprint(time.Now().UnixNano())
		if err := os.Rename(target, backup); err != nil {
			return fmt.Errorf("feche o launcher antes de reinstalar: %w", err)
		}
	} else if !os.IsNotExist(err) {
		return err
	}
	if err := os.Rename(staged, target); err != nil {
		if backup != "" {
			_ = os.Rename(backup, target)
		}
		return err
	}
	if err := createShortcut(shortcut, target, iconPath); err != nil {
		_ = os.Remove(target)
		if backup != "" {
			_ = os.Rename(backup, target)
		}
		return err
	}
	return nil
}

func main() {
	if len(os.Args) >= 2 && os.Args[1] == "--mq3-apply-update" {
		if err := applyInstallerUpdate(os.Args[2:]); err != nil {
			walk.MsgBox(nil, "MQ3 - Recomp", err.Error(), walk.MsgBoxIconError)
		}
		return
	}
	if err := run(); err != nil {
		walk.MsgBox(nil, "MQ3 - Recomp", err.Error(), walk.MsgBoxIconError)
	}
}

func applyInstallerUpdate(args []string) error {
	targetArg, pid, err := parseInstallerUpdateArgs(args)
	if err != nil {
		return err
	}
	directory, shortcut, err := defaultPaths()
	if err != nil {
		return err
	}
	target := filepath.Join(directory, launcherName)
	if !strings.EqualFold(filepath.Clean(targetArg), filepath.Clean(target)) {
		return errors.New("atualização exige o launcher instalado")
	}
	handle, err := windows.OpenProcess(windows.SYNCHRONIZE, false, pid)
	if errors.Is(err, windows.ERROR_INVALID_PARAMETER) {
		err = nil // O launcher já terminou.
	} else if err != nil {
		return err
	} else {
		defer windows.CloseHandle(handle)
		result, waitErr := windows.WaitForSingleObject(handle, 60000)
		if waitErr != nil {
			return waitErr
		}
		if result != windows.WAIT_OBJECT_0 {
			return errors.New("launcher anterior ainda está aberto")
		}
	}
	if err := install(launcher, launcherSHA256, directory, shortcut); err != nil {
		return err
	}
	cmd := exec.Command(target)
	cmd.SysProcAttr = &syscall.SysProcAttr{CreationFlags: 0x08000000}
	if err := cmd.Start(); err != nil {
		return err
	}
	return cmd.Process.Release()
}

func parseInstallerUpdateArgs(args []string) (string, uint32, error) {
	if len(args) != 2 && len(args) != 4 {
		return "", 0, errors.New("parâmetros de atualização inválidos")
	}
	pidIndex := len(args) - 1
	pid, err := strconv.ParseUint(args[pidIndex], 10, 32)
	if err != nil || pid == 0 {
		return "", 0, errors.New("processo do launcher inválido")
	}
	if len(args) == 4 { // Chamada do botão Atualizar da versão 0.1.1.
		self, err := os.Executable()
		if err != nil {
			return "", 0, err
		}
		selfInfo, err := os.Stat(self)
		if err != nil {
			return "", 0, err
		}
		stagedInfo, err := os.Stat(args[1])
		if err != nil || !os.SameFile(selfInfo, stagedInfo) {
			return "", 0, errors.New("instalador temporário inválido")
		}
		content, err := os.ReadFile(self)
		if err != nil {
			return "", 0, err
		}
		digest := sha256.Sum256(content)
		if !strings.EqualFold("sha256:"+hex.EncodeToString(digest[:]), args[2]) {
			return "", 0, errors.New("SHA-256 do instalador não confere")
		}
	}
	return args[0], uint32(pid), nil
}

func run() error {
	directory, shortcut, err := defaultPaths()
	if err != nil {
		return err
	}
	art, err := jpeg.Decode(bytes.NewReader(cover))
	if err != nil {
		return fmt.Errorf("capa do instalador: %w", err)
	}
	bitmap, err := walk.NewBitmapFromImage(art)
	if err != nil {
		return err
	}
	defer bitmap.Dispose()
	background, err := walk.NewSolidColorBrush(walk.RGB(37, 25, 55))
	if err != nil {
		return err
	}
	defer background.Dispose()
	var window *walk.MainWindow
	var backdrop *walk.CustomWidget
	var subtitle, destinationLabel, shortcutLabel *walk.Label
	var languageButton, installButton *walk.PushButton
	english := false
	toggleLanguage := func() {
		english = !english
		if english {
			window.SetTitle("Install MQ3 - Recomp v" + installerVersion)
			languageButton.SetText("Português")
			subtitle.SetText("Install the launcher for this user")
			destinationLabel.SetText("Destination")
			shortcutLabel.SetText("MQ3 Recomp desktop shortcut")
			installButton.SetText("Install")
		} else {
			window.SetTitle("Instalar MQ3 - Recomp v" + installerVersion)
			languageButton.SetText("English")
			subtitle.SetText("Instalação do launcher para este usuário")
			destinationLabel.SetText("Destino")
			shortcutLabel.SetText("Atalho MQ3 Recomp na área de trabalho")
			installButton.SetText("Instalar")
		}
	}
	layout := MainWindow{
		AssignTo: &window,
		Title:    "Instalar MQ3 - Recomp v" + installerVersion,
		Size:     Size{Width: 680, Height: 300},
		Layout:   HBox{MarginsZero: true, Spacing: 0},
		Children: []Widget{
			CustomWidget{AssignTo: &backdrop, MinSize: Size{Width: 260}, MaxSize: Size{Width: 260},
				ClearsBackground: true, InvalidatesOnResize: true,
				Paint: func(canvas *walk.Canvas, _ walk.Rectangle) error {
					bounds := backdrop.ClientBounds()
					if err := canvas.FillRectangle(background, bounds); err != nil {
						return err
					}
					return canvas.DrawBitmapWithOpacity(bitmap, bounds, 105)
				}},
			Composite{Layout: VBox{Margins: Margins{Left: 22, Top: 22, Right: 22, Bottom: 20}, Spacing: 10},
				Children: []Widget{
					Composite{Layout: HBox{MarginsZero: true}, Children: []Widget{
						Label{Text: "MQ3 - Recomp v" + installerVersion},
						PushButton{AssignTo: &languageButton, Text: "English", MinSize: Size{Width: 90}, OnClicked: toggleLanguage},
					}},
					Label{AssignTo: &subtitle, Text: "Instalação do launcher para este usuário"},
					Label{AssignTo: &destinationLabel, Text: "Destino"},
					LineEdit{Text: directory, ReadOnly: true},
					Label{AssignTo: &shortcutLabel, Text: "Atalho MQ3 Recomp na área de trabalho"},
					PushButton{AssignTo: &installButton, Text: "Instalar", OnClicked: func() {
						if err := install(launcher, launcherSHA256, directory, shortcut); err != nil {
							walk.MsgBox(window, "MQ3 - Recomp", installerError(err, english), walk.MsgBoxIconError)
							return
						}
						message := "Instalação concluída. Abra MQ3 Recomp pela área de trabalho."
						if english {
							message = "Installation complete. Open MQ3 Recomp from your desktop."
						}
						walk.MsgBox(window, "MQ3 - Recomp", message, walk.MsgBoxIconInformation)
						window.Close()
					}},
				}},
		},
	}
	if err := layout.Create(); err != nil {
		return err
	}
	window.Show()
	window.Run()
	return nil
}
