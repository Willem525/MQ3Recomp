package main

import (
	"encoding/json"
	"os"
	"path/filepath"
	"testing"
)

func TestMickeySectionProfileKeepsOtherEdits(t *testing.T) {
	catalog := syntheticMickeyCatalog()
	var profile mickeyProfile
	profile.Masks[1] = 1 << 7
	profile.Colors[1][7] = 0x1234
	profile.Masks[3] = 1 << 2
	profile.Colors[3][2] = 0x1111
	section := mickeySection{Form: 3, Name: "Outfit", PaletteMask: 1 << 2,
		Rules: map[uint64]uint64{42: 1 << 0}}
	if err := profile.applySection(section, 0x03E0); err != nil {
		t.Fatal(err)
	}
	data, err := encodeMickeyFullProfile(catalog, profile)
	if err != nil {
		t.Fatal(err)
	}
	if string(data[:8]) != "MQ3MCL02" {
		t.Fatal("sector profile was not encoded")
	}
	loaded, err := readMickeyFullProfile(data)
	if err != nil {
		t.Fatal(err)
	}
	if loaded.Masks[1] != 1<<7 || loaded.Colors[1][7] != 0x1234 {
		t.Fatal("existing palette edit was lost")
	}
	if loaded.Masks[3]&(1<<2) == 0 || loaded.Colors[3][2] != 0x1111 {
		t.Fatal("unmapped pixels sharing the section index lost their palette edit")
	}
	if color, ok := loaded.sectionColor(section); !ok || color != 0x03E0 {
		t.Fatal("section color was not restored")
	}
	if err := loaded.applySection(section, 0x001F); err != nil {
		t.Fatal(err)
	}
	if color, ok := loaded.sectionColor(section); !ok || color != 0x001F {
		t.Fatal("section was not recolored")
	}
	if loaded.Sectors[3][42][1] != mickeyUnchangedColor {
		t.Fatal("adjacent pixel changed")
	}
}

func TestPaintMickeyUnmappedPixelAlongsideMappedSection(t *testing.T) {
	section := mickeySection{Form: 1, Name: "Shield", PaletteMask: 1 << 2,
		PreviewSize: [2]int{2, 1}, PreviewPixels: map[int]bool{0: true},
		Rules: map[uint64]uint64{42: 1 << 0}}
	var profile mickeyProfile
	if err := profile.paintPreviewPixel([]mickeySection{section}, 1, 2, 0, 0x001f); err != nil {
		t.Fatal(err)
	}
	if err := profile.paintPreviewPixel([]mickeySection{section}, 1, 2, 1, 0x03e0); err != nil {
		t.Fatal(err)
	}
	if got, ok := profile.sectionColor(section); !ok || got != 0x001f {
		t.Fatal("mapped shield lost its separate color")
	}
	if profile.Masks[1]&(1<<2) == 0 || profile.Colors[1][2] != 0x03e0 {
		t.Fatal("unmapped pixel did not receive fallback color")
	}
	if err := profile.paintPreviewPixel([]mickeySection{section}, 1, 2, 0, 0x7c00); err != nil {
		t.Fatal(err)
	}
	if profile.Masks[1]&(1<<2) == 0 {
		t.Fatal("painting a mapped section removed fallback for another pixel")
	}
	data, err := encodeMickeyFullProfile(syntheticMickeyCatalog(), profile)
	if err != nil {
		t.Fatal(err)
	}
	loaded, err := readMickeyFullProfile(data)
	if err != nil {
		t.Fatal(err)
	}
	if got, ok := loaded.sectionColor(section); !ok || got != 0x7c00 ||
		loaded.Colors[1][2] != 0x03e0 || loaded.Masks[1]&(1<<2) == 0 {
		t.Fatal("mapped and fallback colors did not survive saving")
	}
}

func TestAllMickeyFormsAcceptPaletteEdits(t *testing.T) {
	var profile mickeyProfile
	for form := range mickeyFormLabels {
		if !mickeyFormEditable(form) {
			t.Fatalf("Mickey form %d remained locked", form)
		}
		if err := profile.paintPreviewPixel(nil, form, 2, 0, uint16(0x0100+form)); err != nil {
			t.Fatal(err)
		}
	}
	if mickeyFormEditable(-1) || mickeyFormEditable(len(mickeyFormLabels)) {
		t.Fatal("invalid Mickey form was enabled")
	}
	data, err := encodeMickeyFullProfile(syntheticMickeyCatalog(), profile)
	if err != nil {
		t.Fatal(err)
	}
	loaded, err := readMickeyFullProfile(data)
	if err != nil {
		t.Fatal(err)
	}
	for form := range mickeyFormLabels {
		if loaded.Masks[form]&(1<<2) == 0 || loaded.Colors[form][2] != uint16(0x0100+form) {
			t.Fatalf("palette edit of Mickey form %d was lost", form)
		}
	}
}

func TestMickeySectionCatalogRejectsOverlap(t *testing.T) {
	root := t.TempDir()
	path := filepath.Join(root, "mickey-uniform-section.json")
	entry := map[string]any{
		"form": "magician", "name": "Outfit",
		"preview_palette_indices": []int{1, 2},
		"rules": []map[string]string{{"tile_hash": "000000000000002a",
			"pixel_mask": "0000000000000001"}},
	}
	catalog := map[string]any{"format": 1, "rom_sha256": mickeyROMHash,
		"sections": []any{entry}}
	data, err := json.Marshal(catalog)
	if err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(path, data, 0600); err != nil {
		t.Fatal(err)
	}
	sections, err := readMickeySections(root)
	if err != nil || len(sections) != 1 || !formHasSections(sections, 3) {
		t.Fatalf("section was not read: %v", err)
	}
	if sectionAtPaletteIndex(sections, 3, 2) == nil || sectionAtPaletteIndex(sections, 3, 11) != nil {
		t.Fatal("palette selection included another part")
	}
	other := map[string]any{
		"form": "magician", "name": "Cape",
		"preview_palette_indices": []int{11},
		"rules": []map[string]string{{"tile_hash": "000000000000002a",
			"pixel_mask": "0000000000000001"}},
	}
	catalog["sections"] = []any{entry, other}
	data, _ = json.Marshal(catalog)
	if err := os.WriteFile(path, data, 0600); err != nil {
		t.Fatal(err)
	}
	if _, err := readMickeySections(root); err == nil {
		t.Fatal("overlapping sections were accepted")
	}
}

func TestMickeySectionsWithSharedPaletteChoosePreviewPixel(t *testing.T) {
	root := t.TempDir()
	entries := []map[string]any{
		{"form": "knight", "name": "Shield", "preview_palette_indices": []int{2},
			"preview_size": []int{2, 1}, "preview_pixels": []int{0},
			"rules": []map[string]string{{"tile_hash": "000000000000002a", "pixel_mask": "0000000000000001"}}},
		{"form": "knight", "name": "Plume", "preview_palette_indices": []int{2},
			"preview_size": []int{2, 1}, "preview_pixels": []int{1},
			"rules": []map[string]string{{"tile_hash": "000000000000002a", "pixel_mask": "0000000000000002"}}},
	}
	write := func() {
		data, err := json.Marshal(map[string]any{"format": 1, "rom_sha256": mickeyROMHash, "sections": entries})
		if err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(filepath.Join(root, "mickey-uniform-section.json"), data, 0600); err != nil {
			t.Fatal(err)
		}
	}
	write()
	sections, err := readMickeySections(root)
	if err != nil || len(sections) != 2 {
		t.Fatalf("sections: %v", err)
	}
	first := sectionAtPreviewPixel(sections, 1, 2, 0)
	second := sectionAtPreviewPixel(sections, 1, 2, 1)
	if first == nil || first.Name != "Shield" || second == nil || second.Name != "Plume" {
		t.Fatal("shared palette color did not keep sections separate")
	}
	var profile mickeyProfile
	if err := profile.applySection(*first, 0x001f); err != nil {
		t.Fatal(err)
	}
	if _, ok := profile.sectionColor(*second); ok {
		t.Fatal("plume changed with shield")
	}
	if err := profile.applySection(*second, 0x03e0); err != nil {
		t.Fatal(err)
	}
	if got, ok := profile.sectionColor(*first); !ok || got != 0x001f {
		t.Fatal("shield changed with plume")
	}
	entries[1]["preview_pixels"] = []int{0}
	write()
	if _, err := readMickeySections(root); err == nil {
		t.Fatal("overlapping preview pixels accepted")
	}
}
