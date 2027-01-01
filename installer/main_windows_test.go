package main

import (
	"crypto/sha256"
	"encoding/hex"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

func TestInstallAndDesktopShortcut(t *testing.T) {
	data := []byte("synthetic launcher")
	hash := sha256.Sum256(data)
	digest := hex.EncodeToString(hash[:])
	root := t.TempDir()
	directory := filepath.Join(root, "Programs", "MQ3 Recomp")
	shortcut := filepath.Join(root, shortcutName)
	if err := install(data, digest, directory, shortcut); err != nil {
		t.Fatal(err)
	}
	target := filepath.Join(directory, launcherName)
	installed, err := os.ReadFile(target)
	if err != nil || string(installed) != string(data) {
		t.Fatalf("installed launcher: %q, %v", installed, err)
	}
	if _, err := os.Stat(shortcut); err != nil {
		t.Fatalf("desktop shortcut: %v", err)
	}
	readShortcut := "(New-Object -ComObject WScript.Shell).CreateShortcut(" + quotePowerShell(shortcut) + ").TargetPath"
	output, err := exec.Command("powershell.exe", "-NoProfile", "-NonInteractive", "-Command", readShortcut).Output()
	if err != nil || !strings.EqualFold(strings.TrimSpace(string(output)), target) {
		t.Fatalf("shortcut target = %q, %v; want %q", output, err, target)
	}
	readIcon := "(New-Object -ComObject WScript.Shell).CreateShortcut(" + quotePowerShell(shortcut) + ").IconLocation"
	location, err := exec.Command("powershell.exe", "-NoProfile", "-NonInteractive", "-Command", readIcon).Output()
	iconPath := strings.TrimSuffix(strings.TrimSpace(string(location)), ",0")
	if err != nil || !strings.HasSuffix(strings.ToLower(iconPath), ".ico") {
		t.Fatalf("shortcut icon = %q, %v", location, err)
	}
	iconData, err := os.ReadFile(iconPath)
	if err != nil || string(iconData) != string(desktopIcon) {
		t.Fatalf("shortcut icon file = %d bytes, %v", len(iconData), err)
	}
	if err := install(data, digest, directory, shortcut); err != nil {
		t.Fatalf("repeat installation: %v", err)
	}
	if err := install([]byte("changed"), digest, directory, shortcut); err == nil {
		t.Fatal("changed launcher passed the pinned digest")
	}
	installed, err = os.ReadFile(target)
	if err != nil || string(installed) != string(data) {
		t.Fatalf("failed installation modified target: %q, %v", installed, err)
	}
}

func TestPowerShellPathQuoting(t *testing.T) {
	if quotePowerShell(`C:\John's Files\app.exe`) != `'C:\John''s Files\app.exe'` {
		t.Fatal("apostrophe in path was not quoted")
	}
}

func TestLegacyLauncherUpdateArguments(t *testing.T) {
	self, err := os.Executable()
	if err != nil {
		t.Fatal(err)
	}
	content, err := os.ReadFile(self)
	if err != nil {
		t.Fatal(err)
	}
	digest := sha256.Sum256(content)
	target := filepath.Join(t.TempDir(), launcherName)
	args := []string{target, self, "sha256:" + hex.EncodeToString(digest[:]), "123"}
	got, pid, err := parseInstallerUpdateArgs(args)
	if err != nil || got != target || pid != 123 {
		t.Fatalf("legacy update arguments: %q, %d, %v", got, pid, err)
	}
	args[2] = "sha256:" + strings.Repeat("0", 64)
	if _, _, err := parseInstallerUpdateArgs(args); err == nil {
		t.Fatal("legacy update accepted wrong digest")
	}
	if _, _, err := parseInstallerUpdateArgs([]string{target, "123"}); err != nil {
		t.Fatalf("new update arguments: %v", err)
	}
}
