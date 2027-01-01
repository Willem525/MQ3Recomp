package main

import (
	"errors"
	"image"
	"image/color"
	"os"
	"path/filepath"
	"unsafe"

	"github.com/lxn/walk"
	. "github.com/lxn/walk/declarative"
	"github.com/lxn/win"
)

var mickeyFormLabels = [...]string{"Base", "Cavaleiro", "Alpinista", "Mágico"}

func mickeyFormEditable(form int) bool {
	return form >= 0 && form < len(mickeyFormLabels)
}

func expandMickeyColor(value uint16) color.RGBA {
	expand := func(channel uint16) uint8 { return uint8((channel << 3) | (channel >> 2)) }
	return color.RGBA{R: expand(value & 31), G: expand((value >> 5) & 31), B: expand((value >> 10) & 31), A: 255}
}

func mickeyPreviewBitmap(frame image.Image, indices []uint16, profile mickeyProfile, sections []mickeySection, form int, locked bool) (*walk.Bitmap, error) {
	bounds := frame.Bounds()
	width, height := bounds.Dx(), bounds.Dy()
	if width <= 0 || height <= 0 || width*height != len(indices) || form < 0 || form >= 4 {
		return nil, errors.New("quadro de Mickey inválido")
	}
	const scale = 5
	preview := image.NewRGBA(image.Rect(0, 0, width*scale, height*scale))
	sectionColors := make(map[*mickeySection]uint16)
	for i := range sections {
		section := &sections[i]
		if section.Form == form && len(section.PreviewPixels) != 0 && section.PreviewSize != [2]int{width, height} {
			return nil, errors.New("prévia da seção não corresponde à pose parada")
		}
		if section.Form == form {
			if value, ok := profile.sectionColor(*section); ok {
				sectionColors[section] = value
			}
		}
	}
	for y := 0; y < height; y++ {
		for x := 0; x < width; x++ {
			pixel := color.RGBAModel.Convert(frame.At(bounds.Min.X+x, bounds.Min.Y+y)).(color.RGBA)
			index := indices[y*width+x]
			if locked && pixel.A != 0 {
				pixel.R, pixel.G, pixel.B = 0, 0, 0
			} else if index > 0 && index <= 16 {
				section := sectionAtPreviewPixel(sections, form, int(index)-1, y*width+x)
				if value, ok := sectionColors[section]; ok {
					pixel = expandMickeyColor(value)
				} else if profile.Masks[form]&(1<<(index-1)) != 0 {
					pixel = expandMickeyColor(profile.Colors[form][index-1])
				}
			}
			for dy := 0; dy < scale; dy++ {
				for dx := 0; dx < scale; dx++ {
					preview.SetRGBA(x*scale+dx, y*scale+dy, pixel)
				}
			}
		}
	}
	return walk.NewBitmapFromImageForDPI(preview, 96)
}
func paintCharacterLock(canvas *walk.Canvas, bounds walk.Rectangle) error {
	center := bounds.Width / 2
	top := bounds.Height/2 - 22
	// A small vector padlock keeps the unavailable state visible at every DPI.
	for _, rectangle := range []walk.Rectangle{
		{X: center - 15, Y: top, Width: 30, Height: 5},
		{X: center - 15, Y: top + 4, Width: 5, Height: 19},
		{X: center + 10, Y: top + 4, Width: 5, Height: 19},
	} {
		if err := fill(canvas, rectangle, gold); err != nil {
			return err
		}
	}
	if err := roundFill(canvas, walk.Rectangle{X: center - 21, Y: top + 18, Width: 42, Height: 31}, gold, 7); err != nil {
		return err
	}
	if err := fill(canvas, walk.Rectangle{X: center - 2, Y: top + 28, Width: 4, Height: 11}, plum); err != nil {
		return err
	}
	return nil
}

func chooseMickeyCatalog(settings, output, romPath string) (string, mickeyCatalog, error) {
	executable, err := os.Executable()
	if err != nil {
		return "", mickeyCatalog{}, err
	}
	root := mickeyCatalogRootForOutput(settings, output, executable)
	if root == "" {
		root = filepath.Join(filepath.Dir(executable), mickeyCatalogArchive)
		if err := generateMickeyCatalogFromROM(romPath, root); err != nil {
			return "", mickeyCatalog{}, err
		}
	}
	catalog, err := readMickeyCatalog(root)
	return root, catalog, err
}

func showMickeyCustomizer(owner walk.Form, settings, output, romPath string) (bool, error) {
	root, catalog, err := chooseMickeyCatalog(settings, output, romPath)
	if err != nil || root == "" {
		return false, err
	}
	sections, err := readMickeySections(root)
	if err != nil {
		return false, err
	}
	var profile mickeyProfile
	profilePath := mickeySidecarPath(output)
	data, readErr := os.ReadFile(profilePath)
	if errors.Is(readErr, os.ErrNotExist) {
		active := loadInstallation(settings)
		if active.ProfileFile != mickeyColorSidecar {
			if active.Output == output {
				if previous := installedMickeyProfilePath(active); previous != "" {
					data, readErr = os.ReadFile(previous)
				}
			}
			if errors.Is(readErr, os.ErrNotExist) {
				data, readErr = os.ReadFile(mickeyLegacyProfilePath(settings))
			}
		}
	}
	if readErr == nil {
		profile, err = readMickeyFullProfile(data)
		if err != nil {
			return false, err
		}
		if string(data[:8]) == "MQ3MCL02" && len(sections) == 0 {
			return false, errors.New("perfil por seção sem catálogo local correspondente")
		}
	} else if !errors.Is(readErr, os.ErrNotExist) {
		return false, readErr
	}
	if len(sections) != 0 {
		catalog, err = readMickeyBankCatalog(root)
		if err != nil {
			return false, err
		}
	}

	var dialog *walk.Dialog
	var preview *walk.CustomWidget
	var formButtons [2][4]*walk.CustomWidget
	var colorButton, saveButton *walk.CustomWidget
	var picture *walk.Bitmap
	var currentFrame image.Image
	var currentIndices []uint16
	currentCharacter, currentForm := 0, 0
	chosenColor := walk.RGB(0, 200, 255)
	saved := false
	defer func() {
		if picture != nil {
			picture.Dispose()
		}
	}()

	updatePicture := func() error {
		if picture != nil {
			picture.Dispose()
			picture = nil
		}
		if currentFrame != nil {
			bitmap, err := mickeyPreviewBitmap(currentFrame, currentIndices, profile, sections,
				currentForm, !mickeyFormEditable(currentForm))
			if err != nil {
				return err
			}
			picture = bitmap
		}
		if preview != nil {
			_ = preview.Invalidate()
		}
		return nil
	}
	selectForm := func(character, form int) error {
		var frame image.Image
		var indices []uint16
		if character == 0 {
			manifest, err := readMickeyManifest(root, form)
			if err != nil {
				return err
			}
			frame, indices, err = readMickeyCatalogFrame(root, form, manifest.DefaultPose)
			if err != nil {
				return err
			}
		}
		currentCharacter, currentForm, currentFrame, currentIndices = character, form, frame, indices
		if err := updatePicture(); err != nil {
			return err
		}
		for _, row := range formButtons {
			for _, button := range row {
				if button != nil {
					_ = button.Invalidate()
				}
			}
		}
		for _, button := range []*walk.CustomWidget{colorButton, saveButton} {
			if button != nil {
				button.SetEnabled(character == 0 && mickeyFormEditable(form))
			}
		}
		return nil
	}
	if err := selectForm(0, 3); err != nil {
		return false, err
	}
	showError := func(err error) { walk.MsgBox(dialog, "MQ3 Recomp", err.Error(), walk.MsgBoxIconError) }
	var choices [2][]Widget
	for character := range choices {
		for index, label := range mickeyFormLabels {
			person, form := character, index
			caption := tr(label)
			if person == 1 || !mickeyFormEditable(form) {
				caption += "  🔒"
			}
			choices[person] = append(choices[person], themedButton(&formButtons[person][form], caption, false,
				func() bool { return currentCharacter == person && currentForm == form },
				func() {
					if err := selectForm(person, form); err != nil {
						showError(err)
					}
				}))
		}
	}
	var customColors [16]win.COLORREF
	chooseColor := func() {
		if currentCharacter != 0 || !mickeyFormEditable(currentForm) {
			return
		}
		choice := win.CHOOSECOLOR{LStructSize: uint32(unsafe.Sizeof(win.CHOOSECOLOR{})),
			HwndOwner: dialog.Handle(), LpCustColors: &customColors, Flags: win.CC_FULLOPEN | win.CC_RGBINIT,
			RgbResult: win.COLORREF(uint32(chosenColor.R()) | uint32(chosenColor.G())<<8 | uint32(chosenColor.B())<<16)}
		if win.ChooseColor(&choice) {
			chosenColor = walk.RGB(uint8(choice.RgbResult), uint8(choice.RgbResult>>8), uint8(choice.RgbResult>>16))
		}
	}
	store := func() {
		if currentCharacter != 0 || !mickeyFormEditable(currentForm) {
			return
		}
		data, err := encodeMickeyFullProfile(catalog, profile)
		if err != nil {
			showError(err)
			return
		}
		if err := saveMickeySidecar(profilePath, data); err != nil {
			showError(err)
			return
		}
		saved = true
		dialog.Accept()
	}
	clear := func() {
		path, err := mickeyCustomizationFile(settings, output)
		if err != nil {
			showError(err)
			return
		}
		if path == "" {
			walk.MsgBox(dialog, "MQ3 Recomp", tr("Não há customização salva para apagar."), walk.MsgBoxIconInformation)
			return
		}
		if walk.MsgBox(dialog, "MQ3 Recomp",
			tr("Apagar a customização existente? Não será possível restaurar a configuração após apagar."),
			walk.MsgBoxYesNo|walk.MsgBoxIconWarning) != walk.DlgCmdYes {
			return
		}
		removed, err := clearMickeyCustomization(settings, output)
		if err != nil {
			showError(err)
			return
		}
		if removed {
			profile = mickeyProfile{}
			saved = true
			dialog.Accept()
		}
	}
	layout := Dialog{
		AssignTo: &dialog, Title: tr("Customizar Personagens"), FixedSize: true,
		MinSize: Size{Width: 670, Height: 590}, Size: Size{Width: 670, Height: 590},
		Background: surface(plum), Font: themeFont(11, false),
		Layout: VBox{Margins: Margins{Left: 18, Top: 14, Right: 18, Bottom: 16}, Spacing: 10},
		Children: []Widget{
			Label{Text: "Mickey", TextColor: gold, Font: themeFont(18, true)},
			Composite{Background: surface(plum), Layout: HBox{MarginsZero: true, Spacing: 7}, Children: choices[0]},
			Label{Text: "Donald", TextColor: gold, Font: themeFont(18, true)},
			Composite{Background: surface(plum), Layout: HBox{MarginsZero: true, Spacing: 7}, Children: choices[1]},
			CustomWidget{AssignTo: &preview, Background: surface(field), MinSize: Size{Width: 620, Height: 285},
				PaintMode: PaintBuffered, InvalidatesOnResize: true,
				PaintPixels: func(canvas *walk.Canvas, bounds walk.Rectangle) error {
					if picture != nil {
						size := picture.Size()
						if err := canvas.DrawImagePixels(picture, walk.Point{X: (bounds.Width - size.Width) / 2, Y: (bounds.Height - size.Height) / 2}); err != nil {
							return err
						}
					}
					if currentCharacter != 0 || !mickeyFormEditable(currentForm) {
						return paintCharacterLock(canvas, bounds)
					}
					return nil
				},
				OnMouseDown: func(x, y int, button walk.MouseButton) {
					if button != walk.LeftButton || currentCharacter != 0 || !mickeyFormEditable(currentForm) || currentFrame == nil || picture == nil {
						return
					}
					bounds := preview.ClientBoundsPixels()
					size := picture.Size()
					left, top := (bounds.Width-size.Width)/2, (bounds.Height-size.Height)/2
					px, py := (x-left)/5, (y-top)/5
					width, height := currentFrame.Bounds().Dx(), currentFrame.Bounds().Dy()
					if x < left || y < top || px < 0 || py < 0 || px >= width || py >= height {
						return
					}
					index := int(currentIndices[py*width+px]) - 1
					if index < 1 || index > 15 {
						return
					}
					value := quantizeMickeyColor(chosenColor.R(), chosenColor.G(), chosenColor.B())
					if err := profile.paintPreviewPixel(sections, currentForm, index, py*width+px, value); err != nil {
						showError(err)
						return
					}
					if err := updatePicture(); err != nil {
						showError(err)
						return
					}
				}},
			Composite{Background: surface(plum), Layout: HBox{MarginsZero: true, Spacing: 8}, Children: []Widget{
				themedButton(&colorButton, tr("Escolher cor"), false, nil, chooseColor),
				themedButton(&saveButton, tr("Salvar cores"), true, nil, store),
				themedButton(nil, tr("Limpar customização existente"), false, nil, clear),
			}},
		},
	}
	_, err = layout.Run(owner)
	return saved, err
}
