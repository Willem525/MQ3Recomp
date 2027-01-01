package main

import (
	"bytes"
	"context"
	_ "embed"
	"errors"
	"fmt"
	"image/jpeg"
	"image/png"
	"os"
	"path/filepath"
	"runtime"
	"slices"
	"strings"
	"sync"
	"time"

	"github.com/lxn/walk"
	. "github.com/lxn/walk/declarative"
	"github.com/lxn/win"
	"golang.org/x/sys/windows"
)

var launcherVersion = "0.1.3"

//go:embed Source.zip
var source []byte

//go:embed default.bmp
var gameIcon []byte

//go:embed cover.jpg
var gameCover []byte

//go:embed language_flags.png
var languageFlags []byte

func main() {
	runtime.LockOSThread()
	if len(os.Args) >= 3 && os.Args[1] == runtimeWorkerFlag {
		if os.Getenv("MQ3_LAUNCHER_LANGUAGE") == english {
			launcherLanguage = english
		}
		code, err := runWorker(os.Args[2], os.Args[3:])
		if err != nil {
			fmt.Fprintln(os.Stderr, err)
		}
		os.Exit(code)
	}
	if len(os.Args) >= 2 && os.Args[1] == updateWorkerFlag {
		if err := runUpdateWorker(os.Args[2:]); err != nil {
			fmt.Fprintln(os.Stderr, err)
			walk.MsgBox(nil, "mq3r", err.Error(), walk.MsgBoxIconError)
			os.Exit(1)
		}
		return
	}
	if err := run(); err != nil {
		walk.MsgBox(nil, "mq3r", err.Error(), walk.MsgBoxIconError)
	}
}

func run() error {
	config, err := os.UserCacheDir()
	if err != nil {
		return err
	}
	settings := filepath.Join(config, "mq3r", "active.json")
	languagePath := filepath.Join(filepath.Dir(settings), "language.txt")
	language, languageSaved := readLanguage(languagePath)
	if languageSaved {
		launcherLanguage = language
	}
	name, err := windows.UTF16PtrFromString(`Local\MagicalQuest3-mq3r`)
	if err != nil {
		return err
	}
	lock, err := windows.CreateMutex(nil, false, name)
	if lock == 0 {
		return err
	}
	defer func() {
		if lock != 0 {
			_ = windows.CloseHandle(lock)
		}
	}()
	if err == windows.ERROR_ALREADY_EXISTS {
		return errors.New(tr("o mq3r já está aberto"))
	}
	if err != nil {
		return err
	}
	if !languageSaved {
		selected, err := pickLanguage(nil)
		if err != nil || selected == "" {
			return err
		}
		launcherLanguage = selected
		if err := saveLanguage(languagePath, selected); err != nil {
			return err
		}
	}
	rendererSettings := filepath.Join(filepath.Dir(settings), "renderer.txt")
	scaleSettings := filepath.Join(filepath.Dir(settings), "window-scale-720.txt")
	filterSettings := filepath.Join(filepath.Dir(settings), "antialiasing.txt")
	bindingsPath := filepath.Join(filepath.Dir(settings), "controls.json")
	bindings := loadBindings(bindingsPath)
	active := loadInstallation(settings)
	var window *walk.MainWindow
	var header *walk.CustomWidget
	var rom, destination *walk.LineEdit
	var romField, destinationField *walk.Composite
	var rendererButtons [2]*walk.CustomWidget
	var scaleButtons [3]*walk.CustomWidget
	var filterButtons [3]*walk.CustomWidget
	filterModes := [...]string{"1", "2", "4"}
	filterMode := filterModes[0]
	if data, err := os.ReadFile(filterSettings); err == nil {
		for _, mode := range filterModes {
			if strings.TrimSpace(string(data)) == mode {
				filterMode = mode
				break
			}
		}
	}
	windowModes := []string{"1", "2", "fullscreen"}
	windowMode := windowModes[0]
	if data, err := os.ReadFile(scaleSettings); err == nil {
		for _, mode := range windowModes {
			if strings.TrimSpace(string(data)) == mode {
				windowMode = mode
				break
			}
		}
	}
	var progress goldProgress
	var status *walk.Label
	var build, play, update, clear, logs, languageButton, chooseROM, chooseFolder, customize *walk.CustomWidget
	var action, requirementsReady, closeRequested, gameRunning, updateRunning bool
	var availableUpdate string
	captureContext, cancelCapture := context.WithCancel(context.Background())
	defer cancelCapture()
	var captures sync.WaitGroup
	var restartExecutable string
	drivers := [...]string{"vulkan", "opengl"}
	rendererIndex := 0
	if data, err := os.ReadFile(rendererSettings); err == nil {
		saved := strings.TrimSpace(strings.TrimPrefix(string(data), "\ufeff"))
		for i, driver := range drivers {
			if saved == driver {
				rendererIndex = i
			}
		}
	}
	showError := func(err error) { walk.MsgBox(window, "mq3r", err.Error(), walk.MsgBoxIconError) }
	fullscreenUpdateRequired := tr("Recompile o jogo para usar Tela cheia sem bordas.")
	filterUpdateRequired := tr("Recompile o jogo para usar antialiasing.")
	profileUpdateRequired := tr("Recompile o jogo para aplicar as cores de Mickey.")
	runtimeUpdateRequired := tr("Runtime anterior. Use Recompilar para atualizar.")
	fullscreenAvailable := func(installed installation) bool {
		if windowMode != "fullscreen" {
			return true
		}
		version, ok := versionParts(installed.Runtime)
		minimum := [3]uint64{0, 78, 7}
		return ok && slices.Compare(version[:], minimum[:]) >= 0
	}
	filterAvailable := func(installed installation) bool {
		if filterMode == "1" {
			return true
		}
		version, ok := versionParts(installed.Runtime)
		minimum := [3]uint64{0, 78, 41}
		return ok && slices.Compare(version[:], minimum[:]) >= 0
	}
	refresh := func() {
		build.SetEnabled(!action && requirementsReady)
		update.SetEnabled(!action)
		clear.SetEnabled(!action)
		languageButton.SetEnabled(!action)
		customize.SetEnabled(!action)
		for _, button := range rendererButtons {
			button.SetEnabled(!action)
			_ = button.Invalidate()
		}
		for _, button := range scaleButtons {
			button.SetEnabled(!action)
			_ = button.Invalidate()
		}
		for _, button := range filterButtons {
			button.SetEnabled(!action)
			_ = button.Invalidate()
		}
		chooseROM.SetEnabled(!action)
		chooseFolder.SetEnabled(!action)
		rom.SetReadOnly(action)
		destination.SetReadOnly(action)
		installed := findBuild(strings.TrimSpace(destination.Text()), active)
		profileReady := mickeyReadyForPlay(settings, strings.TrimSpace(destination.Text()), installed)
		ready := installed.Executable != "" && installed.Runtime == runtimeVersion && fullscreenAvailable(installed) && filterAvailable(installed) && profileReady
		romReady := ready && verifyROM(strings.TrimSpace(rom.Text())) == nil
		play.SetEnabled(!action && romReady)
		romRequired := tr("Compilação encontrada. Selecione uma ROM de GBA compatível.")
		if !action && installed.Executable != "" && installed.Runtime != runtimeVersion {
			status.SetText(runtimeUpdateRequired)
		} else if !action && installed.Executable != "" && !fullscreenAvailable(installed) {
			status.SetText(fullscreenUpdateRequired)
		} else if !action && installed.Executable != "" && !filterAvailable(installed) {
			status.SetText(filterUpdateRequired)
		} else if !action && installed.Executable != "" && !profileReady {
			status.SetText(profileUpdateRequired)
		} else if !action && ready && !romReady {
			status.SetText(romRequired)
		} else if status.Text() == runtimeUpdateRequired || status.Text() == fullscreenUpdateRequired || status.Text() == filterUpdateRequired || status.Text() == profileUpdateRequired || status.Text() == romRequired {
			if romReady {
				status.SetText(tr("Compilação existente pronta. Clique em Jogar."))
			} else {
				status.SetText(tr("Selecione a ROM e a pasta de destino."))
			}
		}
		for _, button := range []*walk.CustomWidget{build, play, update, clear, logs, languageButton, chooseROM, chooseFolder, customize} {
			_ = button.Invalidate()
		}
	}
	selectPath := func(folder bool) {
		dialog := walk.FileDialog{Title: tr("Selecione a ROM de GBA"), Filter: tr("ROM de GBA (*.gba)|*.gba")}
		var ok bool
		var err error
		if folder {
			dialog.Title = tr("Selecione a pasta de destino")
			ok, err = dialog.ShowBrowseFolder(window)
		} else {
			ok, err = dialog.ShowOpen(window)
		}
		if err != nil {
			showError(err)
			return
		}
		if !ok {
			return
		}
		if folder {
			destination.SetText(dialog.FilePath)
		} else {
			rom.SetText(dialog.FilePath)
		}
		refresh()
	}
	paths := func() (string, string, error) {
		romPath := strings.TrimSpace(rom.Text())
		root := strings.TrimSpace(destination.Text())
		if root == "" {
			return "", "", errors.New(tr("selecione a pasta de destino"))
		}
		if info, err := os.Stat(root); err != nil || !info.IsDir() {
			return "", "", errors.New(tr("selecione uma pasta de destino existente"))
		}
		return romPath, root, verifyROM(romPath)
	}
	startBuild := func() {
		romPath, root, err := paths()
		if err != nil {
			showError(err)
			return
		}
		if current := findBuild(root, active); current.Executable != "" {
			confirmed := false
			_, err := launcherChoice(window, tr("Confirmar recompilação"),
				tr("A pasta já tem uma compilação válida. Deseja substituir a versão ativa? O save será mantido."),
				tr("Cancelar"), tr("Recompilar"), func() {}, func() { confirmed = true })
			if err != nil {
				showError(err)
				return
			}
			if !confirmed {
				return
			}
		}
		file, err := openRunLog(root, compileLogName)
		if err != nil {
			showError(err)
			return
		}
		removeOldCompilationLogs(root)
		action = true
		progress.SetValue(0)
		status.SetText(tr("Compilando o jogo e o SDL3 incluído…"))
		refresh()
		go func() {
			err := buildGame(romPath, root, settings, file, func(value int) { window.Synchronize(func() { progress.SetValue(value) }) })
			if err != nil {
				fmt.Fprintln(file, err)
			}
			file.Close()
			window.Synchronize(func() {
				action = false
				if closeRequested {
					_ = window.Close()
					return
				}
				if err != nil {
					status.SetText(tr("Falha na recompilação. Consulte o log."))
					showError(err)
				} else {
					active = loadInstallation(settings)
					progress.SetValue(100)
					status.SetText(tr("Compilação pronta. Clique em Jogar."))
				}
				refresh()
			})
		}()
	}
	startGame := func() {
		romPath, root, err := paths()
		if err != nil {
			showError(err)
			return
		}
		selected := findBuild(root, active)
		if selected.Executable == "" {
			showError(errors.New(tr("nenhuma compilação válida encontrada")))
			return
		}
		if selected.Runtime != runtimeVersion {
			showError(errors.New(runtimeUpdateRequired))
			return
		}
		if !fullscreenAvailable(selected) {
			showError(fmt.Errorf("%s", fullscreenUpdateRequired))
			return
		}
		if !filterAvailable(selected) {
			showError(fmt.Errorf("%s", filterUpdateRequired))
			return
		}
		if !mickeyReadyForPlay(settings, root, selected) {
			showError(errors.New(profileUpdateRequired))
			return
		}
		profilePath, err := mickeyProfileForPlay(root, selected)
		if err != nil {
			showError(err)
			return
		}
		selected.Rom = romPath
		if err := saveInstallation(settings, selected); err != nil {
			showError(err)
			return
		}
		active = selected
		icon, err := os.CreateTemp("", "mq3r-icon-*.bmp")
		if err != nil {
			showError(err)
			return
		}
		_, writeErr := icon.Write(gameIcon)
		closeErr := icon.Close()
		if writeErr != nil || closeErr != nil {
			os.Remove(icon.Name())
			if writeErr != nil {
				showError(writeErr)
			} else {
				showError(closeErr)
			}
			return
		}
		game := filepath.Join(root, selected.Executable)
		cmd, err := runtimeCommand(context.Background(), game, romPath, "--window", "--save", filepath.Join(root, "MagicalQuest3.sav"))
		if err != nil {
			os.Remove(icon.Name())
			showError(err)
			return
		}
		file, err := openRunLog(root, gameLogName)
		if err != nil {
			os.Remove(icon.Name())
			showError(err)
			return
		}
		cmd.Dir = root
		cmd.Stdout, cmd.Stderr = file, file
		cmd.Env = append(cmd.Environ(), "SDL_RENDER_DRIVER="+drivers[rendererIndex], "MQ3_WINDOW_ICON="+icon.Name(), "MQ3_WINDOW_MODE="+windowMode,
			"MQ3_ANTIALIASING="+filterMode,
			"MQ3_KEY_BINDINGS="+encodeBindings(bindings.Keyboard), "MQ3_PAD_BINDINGS="+encodeBindings(bindings.Gamepad))
		if profilePath != "" {
			cmd.Env = append(cmd.Env, "MQ3_CHARACTER_PROFILE="+profilePath)
		}
		fmt.Fprintln(file, tr("Runtime iniciado:"), game)
		if err := cmd.Start(); err != nil {
			file.Close()
			os.Remove(icon.Name())
			showError(err)
			return
		}
		_ = os.Remove(filepath.Join(root, gameLogName)) // Retire the old launcher’s root-level log.
		action = true
		gameRunning = true
		progress.SetValue(0)
		status.SetText(tr("Jogo em execução."))
		refresh()
		go func() {
			err := cmd.Wait()
			fmt.Fprintln(file, tr("Código de saída:"), cmd.ProcessState.ExitCode())
			file.Close()
			os.Remove(icon.Name())
			window.Synchronize(func() {
				action = false
				gameRunning = false
				if closeRequested {
					_ = window.Close()
					return
				}
				if err != nil {
					status.SetText(tr("Jogo encerrado com erro. Consulte o log."))
				} else {
					status.SetText(tr("Jogo encerrado."))
				}
				refresh()
			})
		}()
	}
	startUpdate := func() {
		action, updateRunning = true, true
		status.SetText(tr("Procurando atualizações…"))
		refresh()
		go func() {
			ctx, cancel := context.WithTimeout(context.Background(), 30*time.Second)
			release, asset, err := findUpdate(ctx, launcherVersion)
			cancel()
			window.Synchronize(func() {
				if closeRequested {
					action, updateRunning = false, false
					_ = window.Close()
					return
				}
				if err != nil || release == nil {
					action, updateRunning = false, false
					if err != nil {
						status.SetText(tr("Falha ao verificar atualizações."))
						showError(err)
					} else {
						availableUpdate = ""
						status.SetText(tr("Nenhuma atualização disponível."))
					}
					refresh()
					return
				}
				confirmed := false
				_, err := launcherChoice(window, tr("Atualização disponível"),
					fmt.Sprintf(tr("A versão %s está disponível. Baixar e instalar? O launcher será reiniciado."), release.TagName),
					tr("Cancelar"), tr("Atualizar"), func() {}, func() { confirmed = true })
				if err != nil || !confirmed {
					action, updateRunning = false, false
					if err != nil {
						showError(err)
					}
					refresh()
					return
				}
				status.SetText(tr("Baixando atualização…"))
				go func(release updateRelease, asset updateAsset) {
					ctx, cancel := context.WithTimeout(context.Background(), 5*time.Minute)
					staged, err := stageUpdate(ctx, release, asset)
					cancel()
					if err == nil {
						err = startUpdateWorker(staged, asset.Digest)
					}
					window.Synchronize(func() {
						action, updateRunning = false, false
						if err != nil {
							status.SetText(tr("Falha na atualização."))
							showError(err)
							if closeRequested {
								_ = window.Close()
							}
							refresh()
							return
						}
						status.SetText(tr("Reiniciando o launcher atualizado…"))
						if err := window.Close(); err != nil {
							showError(err)
						}
					})
				}(*release, *asset)
			})
		}()
	}
	var controls *walk.Composite
	var compilerStatus, sdkStatus *walk.Label
	var checkStatus *walk.TextLabel
	var verify *walk.CustomWidget
	validatedPath := filepath.Join(filepath.Dir(settings), "requirements-ok")
	setStatus := func(label *walk.Label, found bool) {
		if found {
			label.SetText(tr("Instalado"))
			label.SetTextColor(walk.RGB(153, 227, 158))
		} else {
			label.SetText(tr("Em falta"))
			label.SetTextColor(walk.RGB(255, 150, 145))
		}
	}
	openTarget := func(target string) {
		link, err := windows.UTF16PtrFromString(target)
		if err == nil {
			err = windows.ShellExecute(windows.Handle(window.Handle()), nil, link, nil, nil, 1)
		}
		if err != nil {
			showError(err)
		}
	}
	checkRequirements := func(interactive bool) {
		verify.SetEnabled(false)
		checkStatus.SetText(tr("Verificando as ferramentas…"))
		go func() {
			vs := detectVisualStudio()
			sdk := hasWindowsSDK()
			compiler := vs.InstallationPath != ""
			ready := compiler && sdk
			window.Synchronize(func() {
				verify.SetEnabled(true)
				setStatus(compilerStatus, compiler)
				setStatus(sdkStatus, sdk)
				_, saved := os.Stat(validatedPath)
				unlocked := ready && (interactive || saved == nil)
				requirementsReady = unlocked
				setSectionEnabled(controls, unlocked)
				refresh()
				_ = verify.Invalidate()
				if unlocked {
					checkStatus.SetText(tr("Ferramentas verificadas."))
					if interactive {
						if err := os.MkdirAll(filepath.Dir(validatedPath), 0700); err == nil {
							_ = os.WriteFile(validatedPath, []byte("ok"), 0600)
						}
					}
					return
				}
				if !ready {
					_ = os.Remove(validatedPath)
				}
				if ready {
					checkStatus.SetText(tr("Clique em Verificar para liberar a compilação."))
				} else {
					checkStatus.SetText(tr("Instale as ferramentas em falta e clique em Verificar."))
				}
			})
		}()
	}
	var rendererChoices []Widget
	for index, label := range [...]string{"Vulkan", "OpenGL"} {
		rendererChoices = append(rendererChoices, themedButton(&rendererButtons[index], label, false,
			func() bool { return index == rendererIndex },
			func() {
				rendererIndex = index
				if err := os.MkdirAll(filepath.Dir(rendererSettings), 0700); err == nil {
					_ = os.WriteFile(rendererSettings, []byte(drivers[index]), 0600)
				}
				for _, button := range rendererButtons {
					_ = button.Invalidate()
				}
			}))
	}
	var scaleChoices []Widget
	for i, label := range []string{"720 × 480", "1440 × 960", tr("Tela cheia")} {
		mode := windowModes[i]
		scaleChoices = append(scaleChoices, themedButton(&scaleButtons[i], label, false,
			func() bool { return windowMode == mode }, func() {
				if err := os.MkdirAll(filepath.Dir(scaleSettings), 0700); err != nil {
					showError(err)
					return
				}
				if err := os.WriteFile(scaleSettings, []byte(mode), 0600); err != nil {
					showError(err)
					return
				}
				windowMode = mode
				refresh()
			}))
	}
	var filterChoices []Widget
	for index, label := range []string{tr("Nenhum"), "2x", "4x"} {
		mode := filterModes[index]
		filterChoices = append(filterChoices, themedButton(&filterButtons[index], label, false,
			func() bool { return filterMode == mode }, func() {
				if err := os.MkdirAll(filepath.Dir(filterSettings), 0700); err != nil {
					showError(err)
					return
				}
				if err := os.WriteFile(filterSettings, []byte(mode), 0600); err != nil {
					showError(err)
					return
				}
				filterMode = mode
				refresh()
			}))
	}
	coverImage, err := jpeg.Decode(bytes.NewReader(gameCover))
	if err != nil {
		return fmt.Errorf(tr("carregar capa: %w"), err)
	}
	cover, err := walk.NewBitmapFromImageForDPI(coverImage, 96)
	if err != nil {
		return fmt.Errorf(tr("criar imagem da capa: %w"), err)
	}
	defer cover.Dispose()

	flagImage, err := png.Decode(bytes.NewReader(languageFlags))
	if err != nil {
		return err
	}
	flags, err := walk.NewBitmapFromImageForDPI(flagImage, 96)
	if err != nil {
		return err
	}
	defer flags.Dispose()
	languageIcon := themedFlagButton(&languageButton, tr("Alterar idioma"), flags, func() {
		if action {
			return
		}
		selected, err := pickLanguage(window)
		if err != nil {
			showError(err)
			return
		}
		if selected == "" || selected == launcherLanguage {
			return
		}
		executable, err := os.Executable()
		if err != nil {
			showError(err)
			return
		}
		if err := saveLanguage(languagePath, selected); err != nil {
			showError(err)
			return
		}
		restartExecutable = executable
		if err := window.Close(); err != nil {
			restartExecutable = ""
			showError(err)
		}
	})

	toolRow := func(label **walk.Label, url string) Widget {
		download := themedButtonWithFocus(nil, "Download", func() string { return "Download" }, false, nil, func() { openTarget(url) }, gold)
		download.MinSize.Width, download.MaxSize.Width = 104, 104
		return Composite{Background: surface(plum), MinSize: Size{Height: themeButtonHeight},
			MaxSize: Size{Height: themeButtonHeight}, Layout: HBox{MarginsZero: true, Spacing: 8}, Children: []Widget{
				Label{AssignTo: label, TextColor: muted, Text: tr("A verificar")},
				HSpacer{},
				download,
			}}
	}
	requirements := framedSection(nil, "", 250, []Widget{
		ImageView{Image: cover, Mode: ImageViewModeZoom, Background: surface(plum),
			MinSize: Size{Height: 188}, MaxSize: Size{Height: 188},
			Accessibility: Accessibility{Name: tr("Capa de Magical Quest 3 para Game Boy Advance")}},
		Label{Text: tr("Requisitos"), TextColor: gold, Font: themeFont(14, true)},
		Label{TextColor: cream, Text: "Visual Studio Build Tools (x64)"},
		toolRow(&compilerStatus, "https://visualstudio.microsoft.com/downloads/#build-tools-for-visual-studio"),
		Label{TextColor: cream, Text: "Windows SDK (x64)"},
		toolRow(&sdkStatus, "https://learn.microsoft.com/pt-br/windows/apps/windows-sdk/downloads"),
		TextLabel{TextColor: muted, Font: themeFont(10, false), Text: tr("No Visual Studio, selecione Desenvolvimento para Desktop com C++.")},
		themedButton(&verify, tr("Verificar"), false, nil, func() { checkRequirements(true) }),
		TextLabel{TextColor: cream, AssignTo: &checkStatus, Font: themeFont(10, false)},
		VSpacer{},
	})
	requirements.MaxSize.Width = 250
	customizeButton := themedButton(&customize, tr("Customizar Personagens"), false, nil, func() {
		romPath, root, err := paths()
		if err != nil {
			showError(err)
			return
		}
		saved, err := showMickeyCustomizer(window, settings, root, romPath)
		if err != nil {
			showError(err)
			return
		}
		if saved {
			status.SetText(tr("Customização atualizada. Reinicie o jogo para aplicar."))
			refresh()
		}
	})
	installationSection := framedSection(nil, tr("Instalação"), 0, []Widget{
		Label{Font: themeFont(11, false), TextColor: cream, Text: tr("ROM de GBA")},
		Composite{MaxSize: Size{Height: themeButtonHeight}, Background: surface(plum), Layout: HBox{MarginsZero: true}, Children: []Widget{
			Composite{AssignTo: &romField, MinSize: Size{Height: themeButtonHeight}, MaxSize: Size{Height: themeButtonHeight},
				Background: surface(field), StretchFactor: 1, Layout: launcherPathLayout{}, Children: []Widget{
					LineEdit{Alignment: AlignHNearVCenter, Font: themeFont(11, false), Background: surface(field), TextColor: cream, AssignTo: &rom, Text: active.Rom, OnEditingFinished: func() {
						if window != nil {
							refresh()
						}
					}},
				}},
			compactButton(&chooseROM, tr("Selecionar…"), nil, func() { selectPath(false) }),
		}},
		Label{Font: themeFont(11, false), TextColor: cream, Text: tr("Pasta de destino")},
		Composite{MaxSize: Size{Height: themeButtonHeight}, Background: surface(plum), Layout: HBox{MarginsZero: true}, Children: []Widget{
			Composite{AssignTo: &destinationField, MinSize: Size{Height: themeButtonHeight}, MaxSize: Size{Height: themeButtonHeight},
				Background: surface(field), StretchFactor: 1, Layout: launcherPathLayout{}, Children: []Widget{
					LineEdit{Alignment: AlignHNearVCenter, Font: themeFont(11, false), Background: surface(field), TextColor: cream, AssignTo: &destination, Text: active.Output, OnEditingFinished: func() {
						if window != nil {
							refresh()
						}
					}},
				}},
			compactButton(&chooseFolder, tr("Selecionar…"), nil, func() { selectPath(true) }),
		}},
		customizeButton,
		VSpacer{},
	})
	videoSection := framedSection(nil, tr("Vídeo"), 0, []Widget{
		Label{Font: themeFont(11, false), TextColor: cream, Text: tr("Tamanho da janela")},
		Composite{MaxSize: Size{Height: themeButtonHeight}, Background: surface(plum), Layout: HBox{MarginsZero: true, Spacing: 6}, Children: scaleChoices},
		Label{Font: themeFont(11, false), TextColor: cream, Text: tr("Antialiasing")},
		Composite{MaxSize: Size{Height: themeButtonHeight}, Background: surface(plum), Layout: HBox{MarginsZero: true, Spacing: 6}, Children: filterChoices},
		Label{Font: themeFont(11, false), TextColor: cream, Text: tr("Renderizador")},
		Composite{MaxSize: Size{Height: themeButtonHeight}, Background: surface(plum), Layout: HBox{MarginsZero: true, Spacing: 6}, Children: rendererChoices},
		VSpacer{},
	})
	clearButton := themedIconButton(&clear, tr("Limpar caminhos"), broomIcon, func() {
		if err := os.Remove(settings); err != nil && !os.IsNotExist(err) {
			showError(err)
			return
		}
		active = installation{}
		rom.SetText("")
		destination.SetText("")
		progress.SetValue(0)
		status.SetText(tr("Instalação desvinculada."))
		refresh()
	})
	logsButton := themedIconButton(&logs, tr("Abrir pasta de logs"), paperIcon, func() {
		root := strings.TrimSpace(destination.Text())
		info, err := os.Stat(root)
		if err != nil || !info.IsDir() {
			showError(errors.New(tr("selecione uma pasta de destino válida para abrir os logs")))
			return
		}
		path := filepath.Join(root, "logs")
		if err := os.MkdirAll(path, 0700); err != nil {
			showError(err)
			return
		}
		openTarget(path)
	})
	controlSection := framedSection(&controls, tr("Controles"), 420, controlWidgets(bindingsPath, &bindings, &window, captureContext, &captures, func() (string, error) {
		if action {
			return "", errors.New(tr("encerre o jogo ou aguarde a operação em andamento"))
		}
		dir := strings.TrimSpace(destination.Text())
		installed := findBuild(dir, active)
		if installed.Executable == "" || installed.Runtime != runtimeVersion {
			return "", errors.New(tr("recompile o jogo com este launcher para habilitar a captura do controle"))
		}
		return filepath.Join(dir, installed.Executable), nil
	}, showError))
	playButton := themedButton(&play, tr("Jogar"), true, nil, startGame)
	buildButton := themedButton(&build, tr("Recompilar"), false, nil, startBuild)
	updateButton := themedButton(&update, tr("Atualizar"), false,
		func() bool { return availableUpdate != "" }, startUpdate)
	buildButton.MinSize.Width, buildButton.MaxSize.Width = 178, 178
	updateButton.MinSize.Width, updateButton.MaxSize.Width = 120, 120
	playButton.MinSize.Width, playButton.MaxSize.Width = 176, 176
	layout := MainWindow{
		AssignTo: &window, Title: "MQ3 - Recomp v" + launcherVersion,
		Size: Size{Width: launcherClientWidth, Height: launcherClientHeight},
		Font: themeFont(11, false), Background: surface(plum),
		Layout: VBox{Margins: Margins{Left: 18, Top: 10, Right: 18, Bottom: 16}, Spacing: 10},
		Children: []Widget{
			Composite{MinSize: Size{Height: themeHeaderHeight}, MaxSize: Size{Height: themeHeaderHeight},
				Background: surface(plum), Layout: launcherPathLayout{strip: headerStrip},
				Children: []Widget{themeHeader(&header), logsButton, clearButton, languageIcon}},

			Composite{Background: surface(plum), StretchFactor: 1, Layout: launcherPathLayout{strip: bodyStrip}, Children: []Widget{
				requirements,
				Composite{Background: surface(plum), Layout: launcherPathLayout{strip: middleStrip},
					Children: []Widget{installationSection, videoSection}},
				controlSection,
			}},
			Composite{Background: surface(plum), Layout: VBox{MarginsZero: true, Spacing: 4}, Children: []Widget{
				Label{TextColor: cream, AssignTo: &status, Text: tr("Selecione a ROM e a pasta de destino.")},
				Composite{Background: surface(plum), Layout: launcherPathLayout{strip: footerStrip}, Children: []Widget{
					progress.control(),
					updateButton,
					buildButton,
					playButton,
				}},
			}},
		},
	}
	if err := layout.Create(); err != nil {
		return err
	}
	for _, button := range []*walk.CustomWidget{logs, clear, languageButton} {
		button.FocusedChanged().Attach(func() { _ = button.Invalidate() })
	}

	// Keep the layout area when Windows replaces the resize frame.
	hwnd := window.Handle()
	style := win.GetWindowLong(hwnd, win.GWL_STYLE)
	fixedStyle := style &^ (win.WS_THICKFRAME | win.WS_MAXIMIZEBOX)
	win.SetWindowLong(hwnd, win.GWL_STYLE, fixedStyle)
	if win.GetWindowLong(hwnd, win.GWL_STYLE) != fixedStyle ||
		!win.SetWindowPos(hwnd, 0, 0, 0, 0, 0,
			win.SWP_NOSIZE|win.SWP_NOMOVE|win.SWP_NOZORDER|win.SWP_NOACTIVATE|win.SWP_FRAMECHANGED) {
		return errors.New(tr("não foi possível fixar o tamanho da janela"))
	}
	frame := window.BoundsPixels()
	resized := window.ClientBoundsPixels()
	frame.Width += window.IntFrom96DPI(launcherClientWidth) - resized.Width
	frame.Height += window.IntFrom96DPI(launcherClientHeight) - resized.Height
	if err := window.SetBoundsPixels(frame); err != nil {
		return err
	}
	themePathField(rom, romField)
	themePathField(destination, destinationField)
	controls.SetEnabled(false)
	window.Closing().Attach(func(canceled *bool, _ walk.CloseReason) {
		if action {
			closeRequested = true
			*canceled = true
			if gameRunning {
				status.SetText(tr("O launcher será fechado quando o jogo encerrar."))
			} else if updateRunning {
				status.SetText(tr("O launcher será fechado quando a atualização terminar."))
			} else {
				status.SetText(tr("O launcher será fechado quando a recompilação terminar."))
			}
		}
	})
	// Use the same primary icon that Explorer extracts from this executable.
	executable, err := os.Executable()
	if err != nil {
		return err
	}
	icon, err := walk.NewIconExtractedFromFileWithSize(executable, 0, 32)
	if err != nil {
		return fmt.Errorf(tr("carregar ícone do launcher: %w"), err)
	}
	defer icon.Dispose()
	if err := window.SetIcon(icon); err != nil {
		return fmt.Errorf(tr("definir ícone do launcher: %w"), err)
	}
	if installed := findBuild(active.Output, active); installed.Executable != "" {
		progress.SetValue(100)
		if installed.Runtime != runtimeVersion {
			status.SetText(tr("Runtime anterior. Use Recompilar para atualizar."))
		} else {
			status.SetText(tr("Compilação existente pronta."))
		}
	}
	refresh()
	window.Show()
	// Startup checks only announce newer releases. The user chooses whether to
	// download with the existing Update button; network failures stay silent.
	startupUpdateDone := make(chan struct{})
	go func() {
		ctx, cancel := context.WithTimeout(context.Background(), 10*time.Second)
		defer cancel()
		release, _, err := findUpdate(ctx, launcherVersion)
		if err != nil || release == nil {
			return
		}
		select {
		case <-startupUpdateDone:
			return
		default:
		}
		window.Synchronize(func() {
			if closeRequested || updateRunning {
				return
			}
			availableUpdate = release.TagName
			if !action {
				status.SetText(fmt.Sprintf(tr("Versão %s disponível. Clique em Atualizar se desejar."), release.TagName))
			}
			_ = update.Invalidate()
		})
	}()
	animationDone := make(chan struct{})
	go func() {
		ticker := time.NewTicker(50 * time.Millisecond)
		defer ticker.Stop()
		for {
			select {
			case <-animationDone:
				return
			case <-ticker.C:
				phase := time.Since(headerAnimationStart).Milliseconds() % 7000
				if phase < 350 || phase >= 1700 {
					continue
				}
				window.Synchronize(func() { _ = header.Invalidate() })
			}
		}
	}()
	checkRequirements(false)
	window.Run()
	close(startupUpdateDone)
	close(animationDone)
	cancelCapture()
	captures.Wait()
	if restartExecutable == "" {
		return nil
	}
	// The replacement must be able to acquire the single-instance mutex.
	if err := windows.CloseHandle(lock); err != nil {
		return fmt.Errorf(tr("liberar a instância atual do launcher: %w"), err)
	}
	lock = 0
	next := command(restartExecutable)
	if err := next.Start(); err != nil {
		return fmt.Errorf(tr("reabrir o launcher: %w"), err)
	}
	_ = next.Process.Release()
	return nil
}
