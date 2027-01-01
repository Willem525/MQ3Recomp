package main

import (
	"bytes"
	"encoding/binary"
	"encoding/hex"
	"encoding/json"
	"errors"
	"os"
	"sort"
	"strconv"
)

const mickeyUnchangedColor = 0x8000

type mickeyProfile struct {
	Colors  mickeyEdits
	Masks   mickeyMasks
	Sectors [4]map[uint64][64]uint16
}

type mickeySection struct {
	Form          int
	Name          string
	PaletteMask   uint16
	Rules         map[uint64]uint64
	PreviewSize   [2]int
	PreviewPixels map[int]bool
}

func readMickeyBankCatalog(root string) (mickeyCatalog, error) {
	var catalog mickeyCatalog
	data, err := readMickeyCatalogFile(root, "mickey-form-fingerprints-rom.json")
	if err != nil {
		return catalog, err
	}
	var source struct {
		FingerprintSource string `json:"fingerprint_source"`
	}
	if err := json.Unmarshal(data, &source); err != nil {
		return catalog, err
	}
	if source.FingerprintSource != "rom_banks" {
		return catalog, errors.New("catálogo de bancos de Mickey inválido")
	}
	if err := json.Unmarshal(data, &catalog); err != nil {
		return catalog, err
	}
	if catalog.Format != 1 || catalog.Character != "Mickey" || catalog.ROMHash != mickeyROMHash || catalog.TileCount != 64 {
		return catalog, errors.New("catálogo de bancos de Mickey incompatível")
	}
	for _, form := range mickeyForms {
		fingerprints := catalog.Forms[form].Fingerprints
		if len(fingerprints) < 2 || len(fingerprints) > 2048 {
			return catalog, errors.New("assinaturas de banco inválidas")
		}
		var previous uint64
		for i, fingerprint := range fingerprints {
			value, err := strconv.ParseUint(fingerprint, 16, 64)
			if err != nil || len(fingerprint) != 16 || (i > 0 && value <= previous) {
				return catalog, errors.New("assinaturas de banco inválidas")
			}
			previous = value
		}
	}
	return catalog, nil
}

func readMickeySections(root string) ([]mickeySection, error) {
	data, err := readMickeyCatalogFile(root, "mickey-uniform-section.json")
	if errors.Is(err, os.ErrNotExist) {
		return nil, nil
	}
	if err != nil {
		return nil, err
	}
	var input struct {
		Format   int    `json:"format"`
		ROMHash  string `json:"rom_sha256"`
		Sections []struct {
			Form           string `json:"form"`
			Name           string `json:"name"`
			PaletteIndices []int  `json:"preview_palette_indices"`
			PreviewSize    [2]int `json:"preview_size"`
			PreviewPixels  []int  `json:"preview_pixels"`
			Rules          []struct {
				TileHash  string `json:"tile_hash"`
				PixelMask string `json:"pixel_mask"`
			} `json:"rules"`
		} `json:"sections"`
	}
	if err := json.Unmarshal(data, &input); err != nil {
		return nil, err
	}
	if input.Format != 1 || input.ROMHash != mickeyROMHash || len(input.Sections) == 0 || len(input.Sections) > 64 {
		return nil, errors.New("catálogo de seções de Mickey incompatível")
	}
	seen := make(map[[2]string]bool)
	occupied := [4]map[uint64]uint64{}
	var previewIndices [4]uint16
	var previewPixels [4]map[int]bool
	result := make([]mickeySection, 0, len(input.Sections))
	for _, entry := range input.Sections {
		form := -1
		for index, name := range mickeyForms {
			if entry.Form == name {
				form = index
				break
			}
		}
		if form < 0 || entry.Name == "" || len(entry.Name) > 80 ||
			len(entry.PaletteIndices) == 0 || len(entry.Rules) == 0 || len(entry.Rules) > 16384 ||
			seen[[2]string{entry.Form, entry.Name}] {
			return nil, errors.New("seção de Mickey inválida ou duplicada")
		}
		seen[[2]string{entry.Form, entry.Name}] = true
		section := mickeySection{Form: form, Name: entry.Name, Rules: make(map[uint64]uint64, len(entry.Rules)),
			PreviewSize: entry.PreviewSize}
		if len(entry.PreviewPixels) != 0 {
			if entry.PreviewSize[0] <= 0 || entry.PreviewSize[1] <= 0 ||
				entry.PreviewSize[0] > 240 || entry.PreviewSize[1] > 160 ||
				len(entry.PreviewPixels) > entry.PreviewSize[0]*entry.PreviewSize[1] {
				return nil, errors.New("dimensões da prévia de seção inválidas")
			}
			section.PreviewPixels = make(map[int]bool, len(entry.PreviewPixels))
			if previewPixels[form] == nil {
				previewPixels[form] = make(map[int]bool)
			}
			for _, pixel := range entry.PreviewPixels {
				if pixel < 0 || pixel >= entry.PreviewSize[0]*entry.PreviewSize[1] ||
					section.PreviewPixels[pixel] || previewPixels[form][pixel] {
					return nil, errors.New("pixels da prévia de seção sobrepostos ou inválidos")
				}
				section.PreviewPixels[pixel] = true
				previewPixels[form][pixel] = true
			}
		} else if entry.PreviewSize != [2]int{} {
			return nil, errors.New("prévia de seção sem pixels")
		}
		for _, index := range entry.PaletteIndices {
			if index < 1 || index > 15 || section.PaletteMask&(1<<index) != 0 ||
				(len(section.PreviewPixels) == 0 && previewIndices[form]&(1<<index) != 0) {
				return nil, errors.New("índice de paleta da seção inválido")
			}
			section.PaletteMask |= 1 << index
		}
		if len(section.PreviewPixels) == 0 {
			previewIndices[form] |= section.PaletteMask
		}
		var previous uint64
		for number, rule := range entry.Rules {
			hash, hashErr := strconv.ParseUint(rule.TileHash, 16, 64)
			mask, maskErr := strconv.ParseUint(rule.PixelMask, 16, 64)
			if hashErr != nil || maskErr != nil || len(rule.TileHash) != 16 || len(rule.PixelMask) != 16 ||
				mask == 0 || (number > 0 && hash <= previous) {
				return nil, errors.New("regra de seção inválida")
			}
			if occupied[form] == nil {
				occupied[form] = make(map[uint64]uint64)
			}
			if occupied[form][hash]&mask != 0 {
				return nil, errors.New("seções de Mickey sobrepostas")
			}
			occupied[form][hash] |= mask
			section.Rules[hash] = mask
			previous = hash
		}
		result = append(result, section)
	}
	return result, nil
}

func readMickeyFullProfile(data []byte) (mickeyProfile, error) {
	var profile mickeyProfile
	if len(data) < 40 || (string(data[:8]) != "MQ3MCL01" && string(data[:8]) != "MQ3MCL02") ||
		hex.EncodeToString(data[8:40]) != mickeyROMHash {
		return profile, errors.New("perfil de Mickey incompatível")
	}
	sectors := string(data[:8]) == "MQ3MCL02"
	reader := bytes.NewReader(data[40:])
	for form := range mickeyForms {
		var count uint16
		if err := binary.Read(reader, binary.LittleEndian, &count); err != nil || count > 2048 {
			return profile, errors.New("assinaturas do perfil inválidas")
		}
		var previous uint64
		for index := 0; index < int(count); index++ {
			var hash uint64
			if err := binary.Read(reader, binary.LittleEndian, &hash); err != nil || (index > 0 && hash <= previous) {
				return profile, errors.New("assinaturas do perfil inválidas")
			}
			previous = hash
		}
		if err := binary.Read(reader, binary.LittleEndian, &profile.Masks[form]); err != nil || profile.Masks[form]&1 != 0 {
			return profile, errors.New("máscara de cores inválida")
		}
		for index := range profile.Colors[form] {
			if err := binary.Read(reader, binary.LittleEndian, &profile.Colors[form][index]); err != nil || profile.Colors[form][index] > 0x7FFF {
				return profile, errors.New("cor do perfil inválida")
			}
		}
		if !sectors {
			continue
		}
		var rules uint16
		if err := binary.Read(reader, binary.LittleEndian, &rules); err != nil || rules > 16384 {
			return profile, errors.New("quantidade de regras inválida")
		}
		profile.Sectors[form] = make(map[uint64][64]uint16)
		previous = 0
		for index := 0; index < int(rules); index++ {
			var hash, mask uint64
			var color uint16
			if binary.Read(reader, binary.LittleEndian, &hash) != nil ||
				binary.Read(reader, binary.LittleEndian, &mask) != nil ||
				binary.Read(reader, binary.LittleEndian, &color) != nil ||
				mask == 0 || color > 0x7FFF || (index > 0 && hash < previous) {
				return profile, errors.New("regra do perfil inválida")
			}
			pixels, found := profile.Sectors[form][hash]
			if !found {
				for pixel := range pixels {
					pixels[pixel] = mickeyUnchangedColor
				}
			}
			for pixel := range pixels {
				if mask&(uint64(1)<<pixel) != 0 {
					if pixels[pixel] != mickeyUnchangedColor {
						return profile, errors.New("regras do perfil sobrepostas")
					}
					pixels[pixel] = color
				}
			}
			profile.Sectors[form][hash] = pixels
			previous = hash
		}
	}
	if reader.Len() != 0 {
		return profile, errors.New("dados adicionais no perfil")
	}
	return profile, nil
}

func (profile *mickeyProfile) applySection(section mickeySection, color uint16) error {
	if section.Form < 0 || section.Form >= len(mickeyForms) || color > 0x7FFF {
		return errors.New("cor ou forma inválida")
	}
	if profile.Sectors[section.Form] == nil {
		profile.Sectors[section.Form] = make(map[uint64][64]uint16)
	}
	for hash, mask := range section.Rules {
		pixels, found := profile.Sectors[section.Form][hash]
		if !found {
			for pixel := range pixels {
				pixels[pixel] = mickeyUnchangedColor
			}
		}
		for pixel := range pixels {
			if mask&(uint64(1)<<pixel) != 0 {
				pixels[pixel] = color
			}
		}
		profile.Sectors[section.Form][hash] = pixels
	}
	return nil
}

func (profile *mickeyProfile) paintPreviewPixel(sections []mickeySection, form, index, position int, color uint16) error {
	if form < 0 || form >= len(mickeyForms) || index < 1 || index > 15 || color > 0x7FFF {
		return errors.New("pixel ou cor de Mickey inválido")
	}
	if section := sectionAtPreviewPixel(sections, form, index, position); section != nil {
		return profile.applySection(*section, color)
	}
	// A palette rule is an approximate fallback for visible pixels without a
	// reviewed tile section. Tile rules take priority when both select a pixel.
	profile.Colors[form][index] = color
	profile.Masks[form] |= 1 << index
	return nil
}

func (profile mickeyProfile) sectionColor(section mickeySection) (uint16, bool) {
	var selected uint16
	found := false
	for hash, mask := range section.Rules {
		pixels, ok := profile.Sectors[section.Form][hash]
		if !ok {
			return 0, false
		}
		for pixel := range pixels {
			if mask&(uint64(1)<<pixel) == 0 {
				continue
			}
			if pixels[pixel] == mickeyUnchangedColor || (found && selected != pixels[pixel]) {
				return 0, false
			}
			selected, found = pixels[pixel], true
		}
	}
	return selected, found
}

func sectionAtPaletteIndex(sections []mickeySection, form, index int) *mickeySection {
	for i := range sections {
		if sections[i].Form == form && index >= 1 && index <= 15 && sections[i].PaletteMask&(1<<index) != 0 {
			return &sections[i]
		}
	}
	return nil
}

func sectionAtPreviewPixel(sections []mickeySection, form, index, position int) *mickeySection {
	for i := range sections {
		section := &sections[i]
		if section.Form != form || index < 1 || index > 15 || section.PaletteMask&(1<<index) == 0 ||
			len(section.PreviewPixels) == 0 {
			continue
		}
		if section.PreviewPixels[position] {
			return section
		}
	}
	for i := range sections {
		section := &sections[i]
		if section.Form == form && index >= 1 && index <= 15 &&
			len(section.PreviewPixels) == 0 && section.PaletteMask&(1<<index) != 0 {
			return section
		}
	}
	return nil
}

func formHasSections(sections []mickeySection, form int) bool {
	for _, section := range sections {
		if section.Form == form {
			return true
		}
	}
	return false
}

func encodeMickeyFullProfile(catalog mickeyCatalog, profile mickeyProfile) ([]byte, error) {
	sectors := false
	for _, form := range profile.Sectors {
		if len(form) != 0 {
			sectors = true
		}
	}
	if !sectors {
		return encodeMickeyProfile(catalog, profile.Colors, profile.Masks)
	}
	if catalog.ROMHash != mickeyROMHash || catalog.TileCount != 64 {
		return nil, errors.New("catálogo incompatível")
	}
	digest, _ := hex.DecodeString(catalog.ROMHash)
	var buffer bytes.Buffer
	buffer.WriteString("MQ3MCL02")
	buffer.Write(digest)
	for form, name := range mickeyForms {
		fingerprints := catalog.Forms[name].Fingerprints
		if len(fingerprints) > 2048 {
			return nil, errors.New("muitas assinaturas")
		}
		_ = binary.Write(&buffer, binary.LittleEndian, uint16(len(fingerprints)))
		for _, fingerprint := range fingerprints {
			value, err := strconv.ParseUint(fingerprint, 16, 64)
			if err != nil || len(fingerprint) != 16 {
				return nil, errors.New("assinatura inválida")
			}
			_ = binary.Write(&buffer, binary.LittleEndian, value)
		}
		if profile.Masks[form]&1 != 0 {
			return nil, errors.New("transparência não pode ser recolorida")
		}
		_ = binary.Write(&buffer, binary.LittleEndian, profile.Masks[form])
		for _, color := range profile.Colors[form] {
			if color > 0x7FFF {
				return nil, errors.New("cor inválida")
			}
			_ = binary.Write(&buffer, binary.LittleEndian, color)
		}
		type rule struct {
			hash, mask uint64
			color      uint16
		}
		var rules []rule
		for hash, pixels := range profile.Sectors[form] {
			grouped := make(map[uint16]uint64)
			for pixel, color := range pixels {
				if color == mickeyUnchangedColor {
					continue
				}
				if color > 0x7FFF {
					return nil, errors.New("cor de seção inválida")
				}
				grouped[color] |= uint64(1) << pixel
			}
			for color, mask := range grouped {
				rules = append(rules, rule{hash, mask, color})
			}
		}
		sort.Slice(rules, func(i, j int) bool {
			if rules[i].hash != rules[j].hash {
				return rules[i].hash < rules[j].hash
			}
			return rules[i].color < rules[j].color
		})
		if len(rules) > 16384 {
			return nil, errors.New("muitas regras de seção")
		}
		_ = binary.Write(&buffer, binary.LittleEndian, uint16(len(rules)))
		for _, rule := range rules {
			_ = binary.Write(&buffer, binary.LittleEndian, rule.hash)
			_ = binary.Write(&buffer, binary.LittleEndian, rule.mask)
			_ = binary.Write(&buffer, binary.LittleEndian, rule.color)
		}
	}
	return buffer.Bytes(), nil
}
