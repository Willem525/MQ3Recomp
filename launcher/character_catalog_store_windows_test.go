package main

import (
	"archive/zip"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"testing"
)

func writeSyntheticMickeyCatalog(t *testing.T, path string) {
	t.Helper()
	if err := os.MkdirAll(filepath.Dir(path), 0700); err != nil {
		t.Fatal(err)
	}
	file, err := os.Create(path)
	if err != nil {
		t.Fatal(err)
	}
	archive := zip.NewWriter(file)
	entry, err := archive.Create("mickey-form-fingerprints.json")
	if err != nil {
		t.Fatal(err)
	}
	form := `{"unique_tile_hashes":["0000000000000001","0000000000000002"]}`
	content := fmt.Sprintf(`{"format":1,"character":"Mickey","rom_sha256":"%s","tile_count":64,"forms":{"base":%s,"knight":%s,"climber":%s,"magician":%s}}`,
		mickeyROMHash, form, form, form, form)
	if _, err := entry.Write([]byte(content)); err != nil {
		t.Fatal(err)
	}
	if err := archive.Close(); err != nil {
		t.Fatal(err)
	}
	if err := file.Close(); err != nil {
		t.Fatal(err)
	}
}

func TestCatalogBesideLauncherPrecedesGameFolder(t *testing.T) {
	root := t.TempDir()
	launcher := filepath.Join(root, "Programs", "MQ3 Recomp", "mq3r.exe")
	local := filepath.Join(filepath.Dir(launcher), mickeyCatalogArchive)
	game := filepath.Join(root, "game", mickeyCatalogArchive)
	writeSyntheticMickeyCatalog(t, local)
	writeSyntheticMickeyCatalog(t, game)
	settings := filepath.Join(root, "cache", "active.json")
	if got := mickeyCatalogRootForOutput(settings, filepath.Dir(game), launcher); got != local {
		t.Fatalf("catalog should be beside launcher, got %q", got)
	}
	if err := os.Remove(local); err != nil {
		t.Fatal(err)
	}
	if got := mickeyCatalogRootForOutput(settings, filepath.Dir(game), launcher); got != game {
		t.Fatalf("legacy game catalog should remain usable, got %q", got)
	}
}

func TestPrivateCatalogArchiveRead(t *testing.T) {
	root := t.TempDir()
	path := filepath.Join(root, mickeyCatalogArchive)
	file, err := os.Create(path)
	if err != nil {
		t.Fatal(err)
	}
	archive := zip.NewWriter(file)
	entry, err := archive.Create("mickey-base-intro/manifest.json")
	if err != nil {
		t.Fatal(err)
	}
	if _, err := entry.Write([]byte("local preview")); err != nil {
		t.Fatal(err)
	}
	if err := archive.Close(); err != nil {
		t.Fatal(err)
	}
	if err := file.Close(); err != nil {
		t.Fatal(err)
	}
	data, err := readMickeyCatalogFile(path, "mickey-base-intro/manifest.json")
	if err != nil || string(data) != "local preview" {
		t.Fatalf("archive entry = %q, %v", data, err)
	}
	if _, err := readMickeyCatalogFile(path, "../other"); err == nil {
		t.Fatal("path outside catalog was accepted")
	}
	if _, err := readMickeyCatalogFile(path, "missing.json"); !errors.Is(err, os.ErrNotExist) {
		t.Fatalf("missing archive entry = %v", err)
	}
}
