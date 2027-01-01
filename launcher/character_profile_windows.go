package main

import (
	"bytes"
	"encoding/binary"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"image"
	"image/png"
	"io"
	"os"
	"path/filepath"
	"sort"
	"strconv"
	"strings"
)

const mickeyROMHash = "28ce9d2e800b54c0f6a580e2193c23f80b6e2567890bb9048901a3ff8f163d6c"

var mickeyForms = [...]string{"base", "knight", "climber", "magician"}
var mickeyCatalogFolders = [...]string{"mickey-base-intro", "mickey-cavaleiro", "mickey-alpinista", "mickey-magico"}

type mickeyCatalog struct {
	Format    int    `json:"format"`
	Character string `json:"character"`
	ROMHash   string `json:"rom_sha256"`
	TileCount int    `json:"tile_count"`
	Forms     map[string]struct {
		Fingerprints []string `json:"unique_tile_hashes"`
	} `json:"forms"`
}

type mickeyPose struct {
	Image string `json:"last_observed"`
}

type mickeyFrame struct {
	Image      string `json:"file"`
	PaletteMap string `json:"palette_map"`
}

type mickeyManifest struct {
	Character   string        `json:"character"`
	Form        string        `json:"form"`
	DefaultPose int           `json:"default_pose"`
	Poses       []mickeyPose  `json:"poses"`
	Frames      []mickeyFrame `json:"frames"`
}

func readMickeyCatalog(root string) (mickeyCatalog, error) {
	var catalog mickeyCatalog
	data, err := readMickeyCatalogFile(root, "mickey-form-fingerprints.json")
	if err != nil {
		return catalog, err
	}
	if err := json.Unmarshal(data, &catalog); err != nil {
		return catalog, err
	}
	if catalog.Format != 1 || catalog.Character != "Mickey" || catalog.ROMHash != mickeyROMHash || catalog.TileCount != 64 {
		return catalog, errors.New("catálogo de Mickey incompatível com a ROM suportada")
	}
	for _, form := range mickeyForms {
		fingerprints := catalog.Forms[form].Fingerprints
		if len(fingerprints) < 2 || len(fingerprints) > 2048 {
			return catalog, fmt.Errorf("assinaturas inválidas: %s", form)
		}
		previous := uint64(0)
		for i, fingerprint := range fingerprints {
			value, err := strconv.ParseUint(fingerprint, 16, 64)
			if err != nil || len(fingerprint) != 16 || (i > 0 && value <= previous) {
				return catalog, fmt.Errorf("assinaturas inválidas: %s", form)
			}
			previous = value
		}
	}
	return catalog, nil
}

func readMickeyManifest(root string, form int) (mickeyManifest, error) {
	var manifest mickeyManifest
	if form < 0 || form >= len(mickeyForms) {
		return manifest, errors.New("forma inválida")
	}
	data, err := readMickeyCatalogFile(root, filepath.ToSlash(filepath.Join(mickeyCatalogFolders[form], "manifest.json")))
	if err != nil {
		return manifest, err
	}
	if err := json.Unmarshal(data, &manifest); err != nil {
		return manifest, err
	}
	if manifest.Character != "Mickey" || manifest.Form != [...]string{"base", "armor1", "armor2", "armor3"}[form] || len(manifest.Poses) == 0 {
		return manifest, errors.New("manifesto de poses incompatível")
	}
	if manifest.DefaultPose < 0 || manifest.DefaultPose >= len(manifest.Poses) {
		return manifest, errors.New("pose padrão inválida")
	}
	return manifest, nil
}

func mickeyFramePaths(root string, form int, pose int) (string, string, error) {
	manifest, err := readMickeyManifest(root, form)
	if err != nil {
		return "", "", err
	}
	if pose < 0 || pose >= len(manifest.Poses) {
		return "", "", errors.New("pose inválida")
	}
	name := manifest.Poses[pose].Image
	for _, frame := range manifest.Frames {
		if frame.Image != name {
			continue
		}
		if !filepath.IsLocal(frame.Image) || !filepath.IsLocal(frame.PaletteMap) {
			return "", "", errors.New("caminho inválido no catálogo")
		}
		directory := filepath.Join(root, mickeyCatalogFolders[form])
		return filepath.Join(directory, frame.Image), filepath.Join(directory, frame.PaletteMap), nil
	}
	return "", "", errors.New("pose sem imagem no catálogo")
}

func readMickeyFrame(imagePath, mapPath string) (image.Image, []uint16, error) {
	imageData, err := os.ReadFile(imagePath)
	if err != nil {
		return nil, nil, err
	}
	mapData, err := os.ReadFile(mapPath)
	if err != nil {
		return nil, nil, err
	}
	return decodeMickeyFrame(imageData, mapData)
}

func readMickeyCatalogFrame(root string, form, pose int) (image.Image, []uint16, error) {
	manifest, err := readMickeyManifest(root, form)
	if err != nil {
		return nil, nil, err
	}
	if pose < 0 || pose >= len(manifest.Poses) {
		return nil, nil, errors.New("pose inválida")
	}
	name := manifest.Poses[pose].Image
	for _, frame := range manifest.Frames {
		if frame.Image != name {
			continue
		}
		if !filepath.IsLocal(frame.Image) || !filepath.IsLocal(frame.PaletteMap) {
			return nil, nil, errors.New("caminho inválido no catálogo")
		}
		directory := mickeyCatalogFolders[form]
		imageData, err := readMickeyCatalogFile(root, filepath.ToSlash(filepath.Join(directory, frame.Image)))
		if err != nil {
			return nil, nil, err
		}
		mapData, err := readMickeyCatalogFile(root, filepath.ToSlash(filepath.Join(directory, frame.PaletteMap)))
		if err != nil {
			return nil, nil, err
		}
		return decodeMickeyFrame(imageData, mapData)
	}
	return nil, nil, errors.New("pose sem imagem no catálogo")
}

func decodeMickeyFrame(imageData, data []byte) (image.Image, []uint16, error) {
	frame, err := png.Decode(bytes.NewReader(imageData))
	if err != nil {
		return nil, nil, err
	}
	if len(data) < 12 || string(data[:8]) != "MQ3PAL01" {
		return nil, nil, errors.New("mapa de paleta inválido")
	}
	width := int(binary.LittleEndian.Uint16(data[8:10]))
	height := int(binary.LittleEndian.Uint16(data[10:12]))
	if width != frame.Bounds().Dx() || height != frame.Bounds().Dy() || len(data) != 12+width*height*2 {
		return nil, nil, errors.New("mapa de paleta com dimensões incorretas")
	}
	indices := make([]uint16, width*height)
	for i := range indices {
		indices[i] = binary.LittleEndian.Uint16(data[12+i*2 : 14+i*2])
		if indices[i] > 256 {
			return nil, nil, errors.New("índice de paleta inválido")
		}
	}
	return frame, indices, nil
}

type mickeyEdits [4][16]uint16
type mickeyMasks [4]uint16

func encodeMickeyProfile(catalog mickeyCatalog, edits mickeyEdits, masks mickeyMasks) ([]byte, error) {
	if catalog.ROMHash != mickeyROMHash || catalog.TileCount != 64 {
		return nil, errors.New("catálogo incompatível")
	}
	digest, _ := hex.DecodeString(catalog.ROMHash)
	var buffer bytes.Buffer
	buffer.WriteString("MQ3MCL01")
	buffer.Write(digest)
	for form, name := range mickeyForms {
		fingerprints := catalog.Forms[name].Fingerprints
		if len(fingerprints) > 2048 {
			return nil, errors.New("muitas assinaturas")
		}
		_ = binary.Write(&buffer, binary.LittleEndian, uint16(len(fingerprints)))
		for _, fingerprint := range fingerprints {
			value, err := strconv.ParseUint(fingerprint, 16, 64)
			if err != nil {
				return nil, err
			}
			_ = binary.Write(&buffer, binary.LittleEndian, value)
		}
		if masks[form]&1 != 0 {
			return nil, errors.New("a transparência não pode ser recolorida")
		}
		_ = binary.Write(&buffer, binary.LittleEndian, masks[form])
		for _, value := range edits[form] {
			if value > 0x7FFF {
				return nil, errors.New("cor fora da faixa RGB555")
			}
			_ = binary.Write(&buffer, binary.LittleEndian, value)
		}
	}
	return buffer.Bytes(), nil
}

func decodeMickeyEdits(data []byte) (mickeyEdits, mickeyMasks, error) {
	var edits mickeyEdits
	var masks mickeyMasks
	if len(data) < 40 || string(data[:8]) != "MQ3MCL01" || hex.EncodeToString(data[8:40]) != mickeyROMHash {
		return edits, masks, errors.New("perfil de Mickey incompatível")
	}
	reader := bytes.NewReader(data[40:])
	for form := range mickeyForms {
		var count uint16
		if err := binary.Read(reader, binary.LittleEndian, &count); err != nil || count > 2048 {
			return edits, masks, errors.New("perfil de Mickey incompleto")
		}
		if _, err := io.CopyN(io.Discard, reader, int64(count)*8); err != nil {
			return edits, masks, err
		}
		if err := binary.Read(reader, binary.LittleEndian, &masks[form]); err != nil || masks[form]&1 != 0 {
			return edits, masks, errors.New("máscara de cores inválida")
		}
		for index := range edits[form] {
			if err := binary.Read(reader, binary.LittleEndian, &edits[form][index]); err != nil || edits[form][index] > 0x7FFF {
				return edits, masks, errors.New("cor inválida no perfil")
			}
		}
	}
	if reader.Len() != 0 {
		return edits, masks, errors.New("dados adicionais no perfil")
	}
	return edits, masks, nil
}

func quantizeMickeyColor(red, green, blue uint8) uint16 {
	r := (uint16(red)*31 + 127) / 255
	g := (uint16(green)*31 + 127) / 255
	b := (uint16(blue)*31 + 127) / 255
	return r | g<<5 | b<<10
}

func mickeyProfileReady(cachePath, builtPath string) bool {
	cache, cacheErr := os.ReadFile(cachePath)
	if errors.Is(cacheErr, os.ErrNotExist) {
		return builtPath == ""
	}
	if cacheErr != nil || builtPath == "" {
		return false
	}
	built, err := os.ReadFile(builtPath)
	return err == nil && bytes.Equal(cache, built)
}

func installedMickeyProfilePath(active installation) string {
	if active.ProfileFile == "" {
		return ""
	}
	if !filepath.IsLocal(active.ProfileFile) || filepath.Base(active.ProfileFile) != active.ProfileFile ||
		!strings.HasPrefix(active.ProfileFile, "mq3_mickey_") || filepath.Ext(active.ProfileFile) != ".dat" {
		return ""
	}
	return filepath.Join(active.Output, active.ProfileFile)
}

func sortedMickeyPaletteIndices(indices []uint16) []int {
	seen := make(map[int]bool)
	for _, index := range indices {
		if index > 0 {
			seen[int(index)-1] = true
		}
	}
	result := make([]int, 0, len(seen))
	for index := range seen {
		result = append(result, index)
	}
	sort.Ints(result)
	return result
}

func mickeyCatalogPath(settings string) string {
	return filepath.Join(filepath.Dir(settings), "mickey-catalog.txt")
}

func mickeyProfilePath(settings string) string {
	if root := mickeyCatalogRoot(settings); root != "" {
		if strings.EqualFold(filepath.Ext(root), ".zip") {
			return mickeySidecarPath(filepath.Dir(root))
		}
		if _, err := readMickeyCatalog(root); err == nil {
			return filepath.Join(root, "mickey-colors.dat")
		}
	}
	return filepath.Join(filepath.Dir(settings), "mickey-colors.dat")
}

func mickeyLegacyProfilePath(settings string) string {
	data, _ := os.ReadFile(mickeyCatalogPath(settings))
	if root := strings.TrimSpace(string(data)); root != "" && !strings.EqualFold(filepath.Ext(root), ".zip") {
		if _, err := readMickeyCatalog(root); err == nil {
			return filepath.Join(root, "mickey-colors.dat")
		}
	}
	return filepath.Join(filepath.Dir(settings), "mickey-colors.dat")
}

func mickeyReadyForPlay(settings, output string, active installation) bool {
	sidecar := mickeySidecarPath(output)
	if data, err := os.ReadFile(sidecar); err == nil {
		_, err = readMickeyFullProfile(data)
		return err == nil
	} else if !errors.Is(err, os.ErrNotExist) {
		return false
	}
	if active.ProfileFile == mickeyColorSidecar {
		return true
	}
	return mickeyProfileReady(mickeyLegacyProfilePath(settings), installedMickeyProfilePath(active))
}

func mickeyProfileForPlay(output string, active installation) (string, error) {
	sidecar := mickeySidecarPath(output)
	if data, err := os.ReadFile(sidecar); err == nil {
		if _, err := readMickeyFullProfile(data); err != nil {
			return "", err
		}
		return sidecar, nil
	} else if !errors.Is(err, os.ErrNotExist) {
		return "", err
	}
	if active.ProfileFile == mickeyColorSidecar {
		return "", nil
	}
	path := installedMickeyProfilePath(active)
	if path != "" {
		if _, err := os.Stat(path); err == nil {
			return path, nil
		} else if !errors.Is(err, os.ErrNotExist) {
			return "", err
		}
	}
	return "", nil
}

func mickeyCustomizationFile(settings, output string) (string, error) {
	sidecar := mickeySidecarPath(output)
	if info, err := os.Lstat(sidecar); err == nil {
		if !info.Mode().IsRegular() {
			return "", errors.New("arquivo de customização não é regular")
		}
		return sidecar, nil
	} else if !errors.Is(err, os.ErrNotExist) {
		return "", err
	}
	active := loadInstallation(settings)
	if strings.EqualFold(filepath.Clean(active.Output), filepath.Clean(output)) &&
		active.ProfileFile == mickeyColorSidecar {
		return "", nil
	}
	if strings.EqualFold(filepath.Clean(active.Output), filepath.Clean(output)) &&
		active.ProfileFile != mickeyColorSidecar {
		if previous := installedMickeyProfilePath(active); previous != "" {
			if info, err := os.Lstat(previous); err == nil {
				if !info.Mode().IsRegular() {
					return "", errors.New("arquivo de customização não é regular")
				}
				return previous, nil
			} else if !errors.Is(err, os.ErrNotExist) {
				return "", err
			}
		}
	}
	if legacy := mickeyLegacyProfilePath(settings); legacy != "" {
		if info, err := os.Lstat(legacy); err == nil {
			if !info.Mode().IsRegular() {
				return "", errors.New("arquivo de customização não é regular")
			}
			return legacy, nil
		} else if !errors.Is(err, os.ErrNotExist) {
			return "", err
		}
	}
	return "", nil
}

func clearMickeyCustomization(settings, output string) (bool, error) {
	path, err := mickeyCustomizationFile(settings, output)
	if err != nil || path == "" {
		return false, err
	}
	active := loadInstallation(settings)
	if strings.EqualFold(filepath.Clean(active.Output), filepath.Clean(output)) {
		active.ProfileFile = mickeyColorSidecar
		if err := saveInstallation(settings, active); err != nil {
			return false, err
		}
	}
	if err := os.Remove(path); err != nil {
		return false, err
	}
	return true, nil
}

func mickeyCatalogRoot(settings string) string {
	executable, _ := os.Executable()
	return mickeyCatalogRootForOutput(settings, loadInstallation(settings).Output, executable)
}

func mickeyCatalogRootFrom(settings, executable string) string {
	return mickeyCatalogRootForOutput(settings, loadInstallation(settings).Output, executable)
}

func mickeyCatalogRootForOutput(settings, output, executable string) string {
	data, _ := os.ReadFile(mickeyCatalogPath(settings))
	candidates := []string{}
	if executable != "" {
		candidates = append(candidates, filepath.Join(filepath.Dir(executable), mickeyCatalogArchive))
	}
	if output != "" {
		candidates = append(candidates, filepath.Join(output, mickeyCatalogArchive))
	}
	candidates = append(candidates, strings.TrimSpace(string(data)), filepath.Join(filepath.Dir(settings), "mickey-catalog"))
	if executable != "" {
		root := filepath.Dir(executable)
		for depth := 0; depth < 3; depth++ {
			candidates = append(candidates, root)
			parent := filepath.Dir(root)
			if parent == root {
				break
			}
			root = parent
		}
	}
	for _, root := range candidates {
		if root != "" {
			if _, err := readMickeyCatalog(root); err == nil {
				return root
			}
		}
	}
	return ""
}
