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
