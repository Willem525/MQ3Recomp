package main

import (
	"encoding/binary"
	"encoding/json"
	"image"
	"image/color"
	"image/png"
	"os"
	"path/filepath"
	"testing"
)

func syntheticMickeyCatalog() mickeyCatalog {
	catalog := mickeyCatalog{Format: 1, Character: "Mickey", ROMHash: mickeyROMHash,
		TileCount: 64, Forms: make(map[string]struct {
			Fingerprints []string `json:"unique_tile_hashes"`
		})}
	for _, form := range mickeyForms {
		catalog.Forms[form] = struct {
			Fingerprints []string `json:"unique_tile_hashes"`
		}{
			Fingerprints: []string{"0000000000000001", "0000000000000002"},
		}
	}
	return catalog
}

func TestMickeyProfileRoundTrip(t *testing.T) {
	var colors mickeyEdits
	var masks mickeyMasks
	colors[2][3] = quantizeMickeyColor(0, 200, 255)
	masks[2] = 1 << 3
	data, err := encodeMickeyProfile(syntheticMickeyCatalog(), colors, masks)
	if err != nil {
		t.Fatal(err)
	}
	decoded, decodedMasks, err := decodeMickeyEdits(data)
	if err != nil {
		t.Fatal(err)
	}
	if decoded != colors || decodedMasks != masks {
		t.Fatal("profile colors changed")
	}
	if colors[2][3] != 0x7F00 {
		t.Fatalf("GBA quantization = %#x", colors[2][3])
	}
	data[8] ^= 1
	if _, _, err := decodeMickeyEdits(data); err == nil {
		t.Fatal("wrong ROM hash accepted")
	}
}

func TestMickeyPaletteMap(t *testing.T) {
	root := t.TempDir()
	path := filepath.Join(root, "sprite.png")
	mapPath := filepath.Join(root, "sprite.palmap")
	img := image.NewRGBA(image.Rect(0, 0, 2, 1))
	img.SetRGBA(0, 0, color.RGBA{R: 255, A: 255})
	file, err := os.Create(path)
	if err != nil {
		t.Fatal(err)
	}
	if err := png.Encode(file, img); err != nil {
		t.Fatal(err)
	}
	if err := file.Close(); err != nil {
		t.Fatal(err)
	}
	data := append([]byte("MQ3PAL01"), make([]byte, 8)...)
	binary.LittleEndian.PutUint16(data[8:10], 2)
	binary.LittleEndian.PutUint16(data[10:12], 1)
	binary.LittleEndian.PutUint16(data[12:14], 4)
	if err := os.WriteFile(mapPath, data, 0600); err != nil {
		t.Fatal(err)
	}
	_, indices, err := readMickeyFrame(path, mapPath)
	if err != nil {
		t.Fatal(err)
	}
	if len(indices) != 2 || indices[0] != 4 || indices[1] != 0 {
		t.Fatalf("indices = %v", indices)
	}
}

func TestMickeyProfileNeedsRebuild(t *testing.T) {
	root := t.TempDir()
	cache, built := filepath.Join(root, "edit.dat"), filepath.Join(root, "compiled.dat")
	if !mickeyProfileReady(cache, "") {
		t.Fatal("empty profile should be ready")
	}
	if err := os.WriteFile(cache, []byte("new"), 0600); err != nil {
		t.Fatal(err)
	}
	if mickeyProfileReady(cache, "") {
		t.Fatal("new colors did not require rebuild")
	}
	if err := os.WriteFile(built, []byte("new"), 0600); err != nil {
		t.Fatal(err)
	}
	if !mickeyProfileReady(cache, built) {
		t.Fatal("matching profile should be ready")
	}
}

func TestMickeyProfileStoredWithPrivateCatalog(t *testing.T) {
	root := t.TempDir()
	private := filepath.Join(root, "private")
	settings := filepath.Join(root, "cache", "active.json")
	if err := os.MkdirAll(private, 0700); err != nil {
		t.Fatal(err)
	}
	if err := os.MkdirAll(filepath.Dir(settings), 0700); err != nil {
		t.Fatal(err)
	}
	data, err := json.Marshal(syntheticMickeyCatalog())
	if err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(private, "mickey-form-fingerprints.json"), data, 0600); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(mickeyCatalogPath(settings), []byte(private), 0600); err != nil {
		t.Fatal(err)
	}
	if got := mickeyProfilePath(settings); got != filepath.Join(private, "mickey-colors.dat") {
		t.Fatalf("profile path = %s", got)
	}
}
