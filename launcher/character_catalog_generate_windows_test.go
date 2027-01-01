package main

import (
	"archive/zip"
	"bytes"
	"encoding/binary"
	"encoding/json"
	"image/color"
	"image/png"
	"io"
	"os"
	"path/filepath"
	"reflect"
	"testing"
)

func syntheticCharacterROM() []byte {
	rom := make([]byte, 0x3d8000)
	pointer := func(at, to int) { binary.LittleEndian.PutUint32(rom[at:], uint32(characterROMBase+to)) }
	for form, kind := range mickeyROMTypes {
		bank := 0x1000 + form*0x100
		pointer(characterBankMaster+kind*4, bank)
		binary.LittleEndian.PutUint32(rom[bank:], 64)
		for pixel := 0; pixel < 32; pixel++ {
			rom[bank+4+pixel] = byte((form+1)*17 + pixel%3)
			rom[bank+4+32+pixel] = byte((form+5)*17 + pixel%5)
		}
		table := 0x2000 + form*0x100
		script := 0x3000 + form*0x100
		pointer(characterAnimationMaster+kind*4, table)
		pointer(table, script)
		descriptor := characterDescriptorBase + 0x1000 + form*0x100
		graphics := characterDescriptorBase + 0x2000 + form*0x100
		rom[script] = 1
		binary.LittleEndian.PutUint32(rom[script+1:], uint32(descriptor-characterDescriptorBase))
		binary.LittleEndian.PutUint32(rom[script+5:], uint32(graphics-characterDescriptorBase))
		rom[descriptor], rom[descriptor+1] = 1, 1
		binary.LittleEndian.PutUint16(rom[graphics+2:], 32)
		binary.LittleEndian.PutUint16(rom[graphics+4:], 64)
	}
	return rom
}

func TestGeneratedCatalogUsesROMGraphicsAndLocalPalette(t *testing.T) {
	data, err := buildMickeyCatalogData(syntheticCharacterROM())
	if err != nil {
		t.Fatal(err)
	}
	archive, err := zip.NewReader(bytes.NewReader(data), int64(len(data)))
	if err != nil {
		t.Fatal(err)
	}
	contents := make(map[string][]byte)
	for _, file := range archive.File {
		reader, err := file.Open()
		if err != nil {
			t.Fatal(err)
		}
		contents[file.Name], err = io.ReadAll(reader)
		reader.Close()
		if err != nil {
			t.Fatal(err)
		}
	}
	if len(contents) != 14 {
		t.Fatalf("unexpected catalog entry count: %d", len(contents))
	}
	var catalog mickeyCatalog
	if err := json.Unmarshal(contents["mickey-form-fingerprints.json"], &catalog); err != nil {
		t.Fatal(err)
	}
	for form, name := range mickeyForms {
		if len(catalog.Forms[name].Fingerprints) < 2 {
			t.Fatalf("form %s has no unique ROM fingerprints", name)
		}
		folder := mickeyCatalogFolders[form] + "/"
		frame, indices, err := decodeMickeyFrame(contents[folder+"idle.png"], contents[folder+"idle.palmap"])
		if err != nil || frame.Bounds().Dx() != 8 || frame.Bounds().Dy() != 8 || len(indices) != 64 {
			t.Fatalf("form %s preview: %v", name, err)
		}
		if indices[0] == 0 {
			t.Fatalf("form %s preview is transparent", name)
		}
	}
}

func TestGeneratedCatalogRejectsMissingROMTables(t *testing.T) {
	if _, err := buildMickeyCatalogData(make([]byte, 0x100)); err == nil {
		t.Fatal("missing ROM tables were accepted")
	}
}

func TestGeneratedCatalogFromUserROM(t *testing.T) {
	romPath := os.Getenv("MQ3_TEST_ROM")
	if romPath == "" {
		t.Skip("optional private ROM differential test")
	}
	target := filepath.Join(t.TempDir(), mickeyCatalogArchive)
	if err := generateMickeyCatalogFromROM(romPath, target); err != nil {
		t.Fatal(err)
	}
	if _, err := readMickeyCatalog(target); err != nil {
		t.Fatal(err)
	}
	for form := range mickeyForms {
		frame, indices, err := readMickeyCatalogFrame(target, form, 0)
		if err != nil || frame.Bounds().Dx() < 8 || len(indices) == 0 {
			t.Fatalf("generated form %d: %v", form, err)
		}
		if folder := os.Getenv("MQ3_TEST_PREVIEW_DIR"); folder != "" {
			file, err := os.Open(filepath.Join(folder, mickeyForms[form]+".png"))
			if err != nil {
				t.Fatal(err)
			}
			reference, err := png.Decode(file)
			file.Close()
			if err != nil || frame.Bounds().Dx() != reference.Bounds().Dx() ||
				frame.Bounds().Dy() != reference.Bounds().Dy() {
				t.Fatalf("preview dimensions differ for %s: %v", mickeyForms[form], err)
			}
			for y := 0; y < frame.Bounds().Dy(); y++ {
				for x := 0; x < frame.Bounds().Dx(); x++ {
					actual := color.NRGBAModel.Convert(frame.At(x, y))
					want := color.NRGBAModel.Convert(reference.At(x, y))
					if actual != want {
						t.Fatalf("preview pixel differs for %s at %d,%d", mickeyForms[form], x, y)
					}
				}
			}
		}
	}
	if reference := os.Getenv("MQ3_TEST_REFERENCE_CATALOG"); reference != "" {
		want, err := readMickeyBankCatalog(reference)
		if err != nil {
			t.Fatal(err)
		}
		actual, err := readMickeyBankCatalog(target)
		if err != nil {
			t.Fatal(err)
		}
		if !reflect.DeepEqual(actual, want) {
			t.Fatal("generated ROM fingerprints differ from the private reference")
		}
	}
}
