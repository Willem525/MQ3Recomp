package main

import (
	"archive/zip"
	"errors"
	"io"
	"os"
	"path/filepath"
	"strings"
)

const mickeyCatalogArchive = "mq3_character_catalog.zip"
const mickeyColorSidecar = "mq3_mickey_colors.dat"

// Catalogs are generated locally from the user's ROM and never shipped in the launcher.
func readMickeyCatalogFile(root, name string) ([]byte, error) {
	if !filepath.IsLocal(name) || strings.Contains(name, "\\") {
		return nil, errors.New("caminho inválido no catálogo")
	}
	if !strings.EqualFold(filepath.Ext(root), ".zip") {
		return os.ReadFile(filepath.Join(root, filepath.FromSlash(name)))
	}
	archive, err := zip.OpenReader(root)
	if err != nil {
		return nil, err
	}
	defer archive.Close()
	for _, entry := range archive.File {
		if entry.Name != name || entry.FileInfo().IsDir() {
			continue
		}
		if entry.UncompressedSize64 > 8<<20 {
			return nil, errors.New("arquivo do catálogo excede o limite")
		}
		file, err := entry.Open()
		if err != nil {
			return nil, err
		}
		data, readErr := io.ReadAll(io.LimitReader(file, 8<<20+1))
		closeErr := file.Close()
		if readErr != nil {
			return nil, readErr
		}
		if closeErr != nil {
			return nil, closeErr
		}
		if len(data) > 8<<20 {
			return nil, errors.New("arquivo do catálogo excede o limite")
		}
		return data, nil
	}
	return nil, os.ErrNotExist
}

func mickeySidecarPath(output string) string {
	if output == "" {
		return ""
	}
	return filepath.Join(output, mickeyColorSidecar)
}

func saveMickeySidecar(path string, data []byte) error {
	if path == "" {
		return errors.New("destino da customização vazio")
	}
	if info, err := os.Lstat(path); err == nil {
		if !info.Mode().IsRegular() {
			return errors.New("destino da customização não é um arquivo regular")
		}
	} else if !errors.Is(err, os.ErrNotExist) {
		return err
	}
	if err := os.MkdirAll(filepath.Dir(path), 0700); err != nil {
		return err
	}
	temporary, err := os.CreateTemp(filepath.Dir(path), "mickey-colors-*.dat")
	if err != nil {
		return err
	}
	defer os.Remove(temporary.Name())
	if _, err := temporary.Write(data); err != nil {
		temporary.Close()
		return err
	}
	if err := temporary.Sync(); err != nil {
		temporary.Close()
		return err
	}
	if err := temporary.Close(); err != nil {
		return err
	}
	return os.Rename(temporary.Name(), path)
}
