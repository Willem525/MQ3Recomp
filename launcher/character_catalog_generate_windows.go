package main

import (
	"archive/zip"
	"bytes"
	"crypto/sha256"
	_ "embed"
	"encoding/binary"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"image"
	"image/color"
	"image/draw"
	"image/png"
	"os"
	"path/filepath"
	"sort"
)

//go:embed mickey_palettes.json
var embeddedMickeyPalettes []byte

const (
	characterROMBase          = 0x08000000
	characterBankMaster       = 0x23fda4
	characterAnimationMaster  = 0x235a10
	characterDescriptorBase   = 0x3c5394
	characterPreviewWidth     = 240
	characterPreviewHeight    = 160
	characterOBJBytes         = 0x800
	characterMaximumBankBytes = 0x10000
)

var mickeyROMTypes = [...]int{2, 3, 5, 4} // Base, Knight, Climber, Magician.
var mickeyManifestForms = [...]string{"base", "armor1", "armor2", "armor3"}

func embeddedMickeyColors() (map[string][]uint16, error) {
	var source struct {
		Format   int                 `json:"format"`
		ROMHash  string              `json:"rom_sha256"`
		Palettes map[string][]uint16 `json:"palettes"`
	}
	if err := json.Unmarshal(embeddedMickeyPalettes, &source); err != nil {
		return nil, err
	}
	if source.Format != 1 || source.ROMHash != mickeyROMHash || len(source.Palettes) != len(mickeyForms) {
		return nil, errors.New("paletas de Mickey incompatíveis")
	}
	for _, form := range mickeyForms {
		palette := source.Palettes[form]
		if len(palette) != 16 {
			return nil, errors.New("paleta de Mickey incompleta")
		}
		for _, value := range palette {
			if value > 0x7fff {
				return nil, errors.New("cor de Mickey inválida")
			}
		}
	}
	return source.Palettes, nil
}

func characterRead16(rom []byte, offset int) (int, error) {
	if offset < 0 || offset+2 > len(rom) {
		return 0, errors.New("referência gráfica fora da ROM")
	}
	return int(binary.LittleEndian.Uint16(rom[offset:])), nil
}

func characterRead32(rom []byte, offset int) (int, error) {
	if offset < 0 || offset+4 > len(rom) {
		return 0, errors.New("referência gráfica fora da ROM")
	}
	return int(binary.LittleEndian.Uint32(rom[offset:])), nil
}

func characterPointer(rom []byte, offset int) (int, error) {
	value, err := characterRead32(rom, offset)
	if err != nil {
		return 0, err
	}
	value -= characterROMBase
	if value < 0 || value >= len(rom) {
		return 0, errors.New("ponteiro gráfico inválido na ROM")
	}
	return value, nil
}

func characterBank(rom []byte, formType int) ([]byte, error) {
	offset, err := characterPointer(rom, characterBankMaster+formType*4)
	if err != nil {
		return nil, err
	}
	size, err := characterRead32(rom, offset)
	if err != nil || size <= 0 || size > characterMaximumBankBytes || size%32 != 0 || offset+4+size > len(rom) {
		return nil, errors.New("banco gráfico de Mickey inválido")
	}
	return rom[offset+4 : offset+4+size], nil
}

func characterHashTile(tile []byte) uint64 {
	value := uint64(0xCBF29CE484222325)
	for _, element := range tile {
		value = (value ^ uint64(element)) * 0x100000001B3
	}
	return value
}

func characterFingerprints(rom []byte) (map[string][]string, error) {
	var banks [4]map[uint64]bool
	for form, kind := range mickeyROMTypes {
		data, err := characterBank(rom, kind)
		if err != nil {
			return nil, err
		}
		banks[form] = make(map[uint64]bool)
		for offset := 0; offset < len(data); offset += 32 {
			tile := data[offset : offset+32]
			if bytes.Count(tile, []byte{0}) == len(tile) {
				continue
			}
			banks[form][characterHashTile(tile)] = true
		}
	}
	result := make(map[string][]string, len(mickeyForms))
	for form, name := range mickeyForms {
		var unique []uint64
		for hash := range banks[form] {
			shared := false
			for other := range banks {
				if other != form && banks[other][hash] {
					shared = true
					break
				}
			}
			if !shared {
				unique = append(unique, hash)
			}
		}
		sort.Slice(unique, func(i, j int) bool { return unique[i] < unique[j] })
		if len(unique) < 2 || len(unique) > 2048 {
			return nil, errors.New("assinaturas de forma insuficientes")
		}
		for _, hash := range unique {
			result[name] = append(result[name], fmt.Sprintf("%016x", hash))
		}
	}
	return result, nil
}

func characterFirstPose(rom []byte, formType int, bank []byte) ([]byte, int, error) {
	table, err := characterPointer(rom, characterAnimationMaster+formType*4)
	if err != nil {
		return nil, 0, err
	}
	script, err := characterPointer(rom, table)
	if err != nil {
		return nil, 0, err
	}
	if script+9 > len(rom) || (rom[script] >= 0xfb && rom[script] <= 0xfe) {
		return nil, 0, errors.New("primeira pose de Mickey inválida")
	}
	descriptorRelative, err := characterRead32(rom, script+1)
	if err != nil {
		return nil, 0, err
	}
	graphicsRelative, err := characterRead32(rom, script+5)
	if err != nil {
		return nil, 0, err
	}
	descriptor := characterDescriptorBase + descriptorRelative
	graphics := characterDescriptorBase + graphicsRelative
	first, err := characterRead16(rom, graphics)
	if err != nil {
		return nil, 0, err
	}
	middle, err := characterRead16(rom, graphics+2)
	if err != nil {
		return nil, 0, err
	}
	end, err := characterRead16(rom, graphics+4)
	if err != nil {
		return nil, 0, err
	}
	if first != 0 || middle < first || end < middle || end > len(bank) ||
		first%32 != 0 || middle%32 != 0 || end%32 != 0 ||
		middle-first > 0x400 || end-middle > 0x400 {
		return nil, 0, errors.New("blocos da primeira pose inválidos")
	}
	obj := make([]byte, characterOBJBytes)
	copy(obj, bank[first:middle])
	copy(obj[0x400:], bank[middle:end])
	return obj, descriptor, nil
}

func characterSignedByte(value byte) int { return int(int8(value)) }

func characterPixelColor(value uint16) color.NRGBA {
	expand := func(channel uint16) uint8 { return uint8((channel << 3) | (channel >> 2)) }
	return color.NRGBA{R: expand(value & 31), G: expand((value >> 5) & 31),
		B: expand((value >> 10) & 31), A: 255}
}

func characterPreview(rom []byte, formType int, palette []uint16) ([]byte, []byte, error) {
	bank, err := characterBank(rom, formType)
	if err != nil {
		return nil, nil, err
	}
	obj, descriptor, err := characterFirstPose(rom, formType, bank)
	if err != nil {
		return nil, nil, err
	}
	if descriptor < 0 || descriptor >= len(rom) || rom[descriptor] == 0 || rom[descriptor] > 32 {
		return nil, nil, errors.New("descritor da pose inválido")
	}
	frame := image.NewNRGBA(image.Rect(0, 0, characterPreviewWidth, characterPreviewHeight))
	indices := make([]uint16, characterPreviewWidth*characterPreviewHeight)
	cursor := descriptor + 1
	objects := 0
	for group := 0; group < int(rom[descriptor]); group++ {
		if cursor >= len(rom) {
			return nil, nil, errors.New("grupo OBJ truncado")
		}
		header := rom[cursor]
		cursor++
		count := int(header & 0x7f)
		if count == 0 || objects+count > 128 || cursor+4*count > len(rom) {
			return nil, nil, errors.New("grupo OBJ inválido")
		}
		size := 8
		if header&0x80 != 0 {
			size = 16
		}
		for object := 0; object < count; object++ {
			x := 120 + characterSignedByte(rom[cursor])
			y := 80 + characterSignedByte(rom[cursor+1])
			flags := binary.LittleEndian.Uint16(rom[cursor+2:])
			cursor += 4
			objects++
			if flags&0xe00 != 0 {
				return nil, nil, errors.New("prévia requer outro banco de paleta")
			}
			startTile := int(flags&15) | int((flags&0x1f0)<<1)
			for py := 0; py < size; py++ {
				for px := 0; px < size; px++ {
					screenX, screenY := x+px, y+py
					if screenX < 0 || screenX >= characterPreviewWidth || screenY < 0 || screenY >= characterPreviewHeight {
						continue
					}
					position := screenY*characterPreviewWidth + screenX
					if indices[position] != 0 { // Earlier OAM object wins on equal priority.
						continue
					}
					sx, sy := px, py
					if flags&0x4000 != 0 {
						sx = size - 1 - px
					}
					if flags&0x8000 != 0 {
						sy = size - 1 - py
					}
					tile := startTile + (sy/8)*32 + sx/8
					address := tile*32 + (sy%8)*4 + (sx%8)/2
					if address < 0 || address >= len(obj) {
						return nil, nil, errors.New("tile da prévia fora da VRAM OBJ")
					}
					index := obj[address]
					if sx&1 == 0 {
						index &= 15
					} else {
						index >>= 4
					}
					if index == 0 {
						continue
					}
					indices[position] = uint16(index) + 1
					frame.SetNRGBA(screenX, screenY, characterPixelColor(palette[index]))
				}
			}
		}
	}
	minX, minY, maxX, maxY := characterPreviewWidth, characterPreviewHeight, 0, 0
	for position, index := range indices {
		if index == 0 {
			continue
		}
		x, y := position%characterPreviewWidth, position/characterPreviewWidth
		if x < minX {
			minX = x
		}
		if y < minY {
			minY = y
		}
		if x+1 > maxX {
			maxX = x + 1
		}
		if y+1 > maxY {
			maxY = y + 1
		}
	}
	if minX >= maxX || minY >= maxY {
		return nil, nil, errors.New("pose de Mickey vazia")
	}
	width, height := maxX-minX, maxY-minY
	cropped := image.NewNRGBA(image.Rect(0, 0, width, height))
	draw.Draw(cropped, cropped.Bounds(), frame, image.Point{X: minX, Y: minY}, draw.Src)
	var pngData bytes.Buffer
	if err := png.Encode(&pngData, cropped); err != nil {
		return nil, nil, err
	}
	mapData := make([]byte, 12+width*height*2)
	copy(mapData, "MQ3PAL01")
	binary.LittleEndian.PutUint16(mapData[8:], uint16(width))
	binary.LittleEndian.PutUint16(mapData[10:], uint16(height))
	for y := 0; y < height; y++ {
		for x := 0; x < width; x++ {
			value := indices[(minY+y)*characterPreviewWidth+minX+x]
			binary.LittleEndian.PutUint16(mapData[12+(y*width+x)*2:], value)
		}
	}
	return pngData.Bytes(), mapData, nil
}

func buildMickeyCatalogData(rom []byte) ([]byte, error) {
	palettes, err := embeddedMickeyColors()
	if err != nil {
		return nil, err
	}
	fingerprints, err := characterFingerprints(rom)
	if err != nil {
		return nil, err
	}
	forms := make(map[string]any, len(mickeyForms))
	for _, form := range mickeyForms {
		forms[form] = map[string]any{"unique_tile_hashes": fingerprints[form]}
	}
	meta, err := json.Marshal(map[string]any{"format": 1, "character": "Mickey",
		"rom_sha256": mickeyROMHash, "fingerprint_source": "rom_banks",
		"first_obj_tile": 0, "tile_count": 64, "forms": forms})
	if err != nil {
		return nil, err
	}
	var data bytes.Buffer
	archive := zip.NewWriter(&data)
	write := func(name string, content []byte) error {
		entry, err := archive.Create(name)
		if err != nil {
			return err
		}
		_, err = entry.Write(content)
		return err
	}
	for _, name := range []string{"mickey-form-fingerprints.json", "mickey-form-fingerprints-rom.json"} {
		if err := write(name, meta); err != nil {
			return nil, err
		}
	}
	for form, kind := range mickeyROMTypes {
		picture, indices, err := characterPreview(rom, kind, palettes[mickeyForms[form]])
		if err != nil {
			return nil, err
		}
		folder := mickeyCatalogFolders[form] + "/"
		manifest := mickeyManifest{Character: "Mickey", Form: mickeyManifestForms[form],
			DefaultPose: 0, Poses: []mickeyPose{{Image: "idle.png"}},
			Frames: []mickeyFrame{{Image: "idle.png", PaletteMap: "idle.palmap"}}}
		manifestData, err := json.Marshal(manifest)
		if err != nil {
			return nil, err
		}
		for _, item := range []struct {
			name    string
			content []byte
		}{
			{"manifest.json", manifestData}, {"idle.png", picture}, {"idle.palmap", indices},
		} {
			if err := write(folder+item.name, item.content); err != nil {
				return nil, err
			}
		}
	}
	if err := archive.Close(); err != nil {
		return nil, err
	}
	return data.Bytes(), nil
}

func generateMickeyCatalogFromROM(romPath, target string) error {
	if target == "" || filepath.Base(target) != mickeyCatalogArchive {
		return errors.New("destino do catálogo inválido")
	}
	if _, err := os.Lstat(target); err == nil {
		return errors.New("catálogo local já existe, mas é incompatível")
	} else if !errors.Is(err, os.ErrNotExist) {
		return err
	}
	rom, err := os.ReadFile(romPath)
	if err != nil {
		return err
	}
	digest := sha256.Sum256(rom)
	if hex.EncodeToString(digest[:]) != mickeyROMHash {
		return errors.New("a ROM não corresponde à revisão suportada")
	}
	data, err := buildMickeyCatalogData(rom)
	if err != nil {
		return err
	}
	temporary, err := os.CreateTemp(filepath.Dir(target), ".mq3-character-*.zip")
	if err != nil {
		return err
	}
	defer os.Remove(temporary.Name())
	if _, err := temporary.Write(data); err != nil {
		temporary.Close()
		return err
	}
	if err := temporary.Close(); err != nil {
		return err
	}
	if _, err := readMickeyCatalog(temporary.Name()); err != nil {
		return err
	}
	for form := range mickeyForms {
		if _, _, err := readMickeyCatalogFrame(temporary.Name(), form, 0); err != nil {
			return err
		}
	}
	return os.Rename(temporary.Name(), target)
}
