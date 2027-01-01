package main

import (
	"os"
	"path/filepath"
	"testing"
)

func TestClearMickeyCustomizationRemovesOnlyActiveSidecar(t *testing.T) {
	root := t.TempDir()
	settings := filepath.Join(root, "cache", "active.json")
	game := filepath.Join(root, "game")
	if err := os.MkdirAll(game, 0700); err != nil {
		t.Fatal(err)
	}
	oldName := "mq3_mickey_1234567890abcdef.dat"
	oldPath := filepath.Join(game, oldName)
	if err := os.WriteFile(oldPath, []byte("old profile"), 0600); err != nil {
		t.Fatal(err)
	}
	if err := saveInstallation(settings, installation{Output: game, ProfileFile: oldName}); err != nil {
		t.Fatal(err)
	}
	sidecar := mickeySidecarPath(game)
	if err := os.WriteFile(sidecar, []byte("new profile"), 0600); err != nil {
		t.Fatal(err)
	}
	removed, err := clearMickeyCustomization(settings, game)
	if err != nil || !removed {
		t.Fatalf("clear failed: %v", err)
	}
	if _, err := os.Stat(sidecar); !os.IsNotExist(err) {
		t.Fatalf("active sidecar still exists: %v", err)
	}
	if _, err := os.Stat(oldPath); err != nil {
		t.Fatalf("unrelated legacy file was removed: %v", err)
	}
	active := loadInstallation(settings)
	if active.ProfileFile != mickeyColorSidecar {
		t.Fatal("old colors can become active again")
	}
	selected, err := mickeyProfileForPlay(game, active)
	if err != nil || selected != "" {
		t.Fatalf("cleared profile was selected: %q, %v", selected, err)
	}
	removed, err = clearMickeyCustomization(settings, game)
	if err != nil || removed {
		t.Fatalf("second clear should do nothing: %v", err)
	}
}

func TestClearMickeyCustomizationRejectsDirectory(t *testing.T) {
	root := t.TempDir()
	settings := filepath.Join(root, "cache", "active.json")
	if err := os.Mkdir(mickeySidecarPath(root), 0700); err != nil {
		t.Fatal(err)
	}
	if _, err := clearMickeyCustomization(settings, root); err == nil {
		t.Fatal("non-regular customization target accepted")
	}
	if _, err := os.Stat(mickeySidecarPath(root)); err != nil {
		t.Fatal("directory was removed")
	}
}

func TestFreshGameDoesNotRequireCharacterCatalogOrProfile(t *testing.T) {
	root := t.TempDir()
	settings := filepath.Join(root, "cache", "active.json")
	game := filepath.Join(root, "game")
	active := installation{Output: game}
	if !mickeyReadyForPlay(settings, game, active) {
		t.Fatal("game without customization was blocked")
	}
	selected, err := mickeyProfileForPlay(game, active)
	if err != nil || selected != "" {
		t.Fatalf("unexpected profile for unedited game: %q, %v", selected, err)
	}
}

func TestSaveMickeySidecarReplacesExistingFile(t *testing.T) {
	root := t.TempDir()
	path := mickeySidecarPath(root)
	for _, data := range [][]byte{[]byte("first"), []byte("second")} {
		if err := saveMickeySidecar(path, data); err != nil {
			t.Fatal(err)
		}
	}
	data, err := os.ReadFile(path)
	if err != nil || string(data) != "second" {
		t.Fatalf("sidecar replacement: %q, %v", data, err)
	}
	if err := os.Remove(path); err != nil {
		t.Fatal(err)
	}
	if err := os.Mkdir(path, 0700); err != nil {
		t.Fatal(err)
	}
	if err := saveMickeySidecar(path, []byte("cannot replace folder")); err == nil {
		t.Fatal("directory was replaced by sidecar")
	}
}
