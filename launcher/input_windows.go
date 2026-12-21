package main

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"sync"
	"time"

	"github.com/lxn/walk"
	. "github.com/lxn/walk/declarative"
	"github.com/lxn/win"
)

const inputCount = 10

type inputBindings struct {
	Keyboard [inputCount]int
	Gamepad  [inputCount]int
}

var defaultBindings = inputBindings{
	Keyboard: [inputCount]int{29, 27, 42, 40, 79, 80, 82, 81, 22, 4},
	Gamepad:  [inputCount]int{0, 1, 4, 6, 14, 13, 11, 12, 10, 9},
}

type inputChoice struct {
	value int
	label string
}

func keyboardChoices() []inputChoice {
	choices := []inputChoice{{0, "Sem tecla"}}
	for letter := 'A'; letter <= 'Z'; letter++ {
		choices = append(choices, inputChoice{int(letter-'A') + 4, string(letter)})
	}
	for i, number := range "1234567890" {
		choices = append(choices, inputChoice{30 + i, string(number)})
	}
	return append(choices, inputChoice{40, "Enter"}, inputChoice{42, "Backspace"}, inputChoice{43, "Tab"},
		inputChoice{44, "Espaço"}, inputChoice{54, "Vírgula"}, inputChoice{55, "Ponto"},
		inputChoice{79, "Seta Direita"}, inputChoice{80, "Seta Esquerda"}, inputChoice{81, "Seta Para Baixo"},
		inputChoice{82, "Seta Para Cima"}, inputChoice{224, "Ctrl esquerdo"}, inputChoice{225, "Shift esquerdo"},
		inputChoice{228, "Ctrl direito"}, inputChoice{229, "Shift direito"})
}

var gamepadChoices = []inputChoice{
	{-1, "Sem botão"}, {0, "Inferior (A / X)"}, {1, "Direito (B / ○)"}, {2, "Esquerdo (X / □)"},
	{3, "Superior (Y / △)"}, {4, "Voltar / Share"}, {6, "Start / Options"},
	{7, "Analógico esq. (clique)"}, {8, "Analógico dir. (clique)"},
	{9, "LB / L1"}, {10, "RB / R1"}, {11, "Direcional Cima"}, {12, "Direcional Baixo"}, {13, "Direcional Esquerda"}, {14, "Direcional Direita"},
	{5, "Guia"}, {15, "Botão Extra 1"}, {16, "Paddle Direito 1"}, {17, "Paddle Esquerdo 1"},
	{18, "Paddle Direito 2"}, {19, "Paddle Esquerdo 2"}, {20, "Touchpad"},
	{21, "Botão Extra 2"}, {22, "Botão Extra 3"}, {23, "Botão Extra 4"}, {24, "Botão Extra 5"}, {25, "Botão Extra 6"},
}

func choiceIndex(choices []inputChoice, value int) int {
	for i, c := range choices {
		if c.value == value {
			return i
		}
	}
	return -1
}

func loadBindings(path string) inputBindings {
	result := defaultBindings
	data, err := os.ReadFile(path)
	if err != nil || json.Unmarshal(data, &result) != nil {
		return defaultBindings
	}
	keys := keyboardChoices()
	for i := range inputCount {
		if choiceIndex(keys, result.Keyboard[i]) < 0 {
			result.Keyboard[i] = defaultBindings.Keyboard[i]
		}
		if choiceIndex(gamepadChoices, result.Gamepad[i]) < 0 {
			result.Gamepad[i] = defaultBindings.Gamepad[i]
		}
	}
	return result
}

func saveBindings(path string, settings inputBindings) error {
	if err := os.MkdirAll(filepath.Dir(path), 0700); err != nil {
		return err
	}
	tmp, err := os.CreateTemp(filepath.Dir(path), "controls-*.json")
	if err != nil {
		return err
	}
	defer os.Remove(tmp.Name())
	err = json.NewEncoder(tmp).Encode(settings)
	closeErr := tmp.Close()
	if err != nil {
		return err
	}
	if closeErr != nil {
		return closeErr
	}
	return os.Rename(tmp.Name(), path)
}

func encodeBindings(values [inputCount]int) string {
	var entries [inputCount]string
	for i, value := range values {
		entries[i] = strconv.Itoa(value)
	}
	return strings.Join(entries[:], ",")
}

func captureGamepad(parent context.Context, runtimePath string) (int, error) {
	ctx, cancel := context.WithTimeout(parent, 12*time.Second)
	defer cancel()
	cmd, err := runtimeCommand(ctx, runtimePath, "--capture-gamepad")
	if err != nil {
		return 0, err
	}
	data, err := cmd.Output()
	if ctx.Err() != nil {
		return 0, errors.New(tr("a captura do controle não respondeu"))
	}
	if err != nil {
		return 0, errors.New(tr("não foi possível iniciar a captura. Recompile o jogo com este launcher"))
	}
	button, err := strconv.Atoi(strings.TrimSpace(string(data)))
	if err != nil || button < 0 || choiceIndex(gamepadChoices, button) < 0 {
		return 0, errors.New(tr("nenhum botão do controle foi detectado"))
	}
	return button, nil
}

// Translate supported Windows keys to the SDL scancodes used by the game.
func keyboardScancode(key walk.Key) (int, bool) {
	switch {
	case key >= 'A' && key <= 'Z':
		return int(key-'A') + 4, true
	case key >= '1' && key <= '9':
		return int(key-'1') + 30, true
	case key == '0':
		return 39, true
	}
	switch int(key) {
	case win.VK_RETURN:
		return 40, true
	case win.VK_BACK:
		return 42, true
	case win.VK_TAB:
		return 43, true
	case win.VK_SPACE:
		return 44, true
	case win.VK_OEM_COMMA:
		return 54, true
	case win.VK_OEM_PERIOD:
		return 55, true
	case win.VK_RIGHT:
		return 79, true
	case win.VK_LEFT:
		return 80, true
	case win.VK_DOWN:
		return 81, true
	case win.VK_UP:
		return 82, true
	case win.VK_LCONTROL:
		return 224, true
	case win.VK_RCONTROL:
		return 228, true
	case win.VK_LSHIFT:
		return 225, true
	case win.VK_RSHIFT:
		return 229, true
	case win.VK_CONTROL:
		if win.GetKeyState(win.VK_RCONTROL) < 0 {
			return 228, true
		}
		return 224, true
	case win.VK_SHIFT:
		if win.GetKeyState(win.VK_RSHIFT) < 0 {
			return 229, true
		}
		return 225, true
	}
	return 0, false
}

func controlWidgets(path string, current *inputBindings, window **walk.MainWindow, captureContext context.Context, captures *sync.WaitGroup, capturePath func() (string, error), report func(error)) []Widget {
	keys := keyboardChoices()
	var keyboard, pad [inputCount]*walk.CustomWidget
	pending := *current
	var status *walk.Label
	capturing := -1
	keyboardCapture := -1
	var suppressRelease [inputCount]bool
	heading := func(text string, column int) Label {
		return Label{Row: 0, Column: column, Font: themeFont(11, true), TextColor: cream, Text: text}
	}
	cells := []Widget{heading(tr("Ação"), 0), heading(tr("Teclado"), 1), heading(tr("Controle"), 2)}
	for i, action := range []string{"A", "B", "Select", "Start", tr("Direita"), tr("Esquerda"), tr("Cima"), tr("Baixo"), "R", "L"} {
		startKeyboard := func() {
			if capturing >= 0 {
				return
			}
			previous := keyboardCapture
			keyboardCapture = i
			suppressRelease[i] = false
			_ = keyboard[i].SetFocus()
			_ = keyboard[i].Invalidate()
			if previous >= 0 && previous != i {
				_ = keyboard[previous].Invalidate()
			}
			status.SetText(tr("Pressione uma tecla. Esc cancela."))
		}
		key := themedButtonText(&keyboard[i], fmt.Sprintf(tr("%s no teclado"), action), func() string {
			if keyboardCapture == i {
				return tr("Pressione uma tecla…")
			}
			return tr(keys[choiceIndex(keys, pending.Keyboard[i])].label)
		}, false, nil, startKeyboard)
		key.Row, key.Column = i+1, 1
		key.MinSize.Width = 157
		key.OnKeyDown = func(pressed walk.Key) {
			if keyboardCapture != i {
				return
			}
			if pressed == walk.KeyEscape {
				status.SetText(tr("Captura de tecla cancelada."))
			} else if scan, ok := keyboardScancode(pressed); ok {
				pending.Keyboard[i] = scan
				status.SetText(tr("Clique em Salvar para aplicar a alteração."))
			} else {
				status.SetText(tr("Tecla indisponível. Tente outra ou pressione Esc."))
				return
			}
			keyboardCapture = -1
			suppressRelease[i] = true
			_ = keyboard[i].Invalidate()
		}
		key.OnKeyUp = func(released walk.Key) {
			if suppressRelease[i] {
				suppressRelease[i] = false
				return
			}
			if keyboardCapture != i && (released == walk.KeyReturn || released == walk.KeySpace) {
				startKeyboard()
			}
		}
		button := themedButtonText(&pad[i], fmt.Sprintf(tr("%s no controle"), action), func() string {
			if capturing == i {
				return tr("Pressione um botão…")
			}
			return tr(gamepadChoices[choiceIndex(gamepadChoices, pending.Gamepad[i])].label)
		}, false, nil, func() {
			if capturing >= 0 {
				return
			}
			if keyboardCapture >= 0 {
				previous := keyboardCapture
				keyboardCapture = -1
				_ = keyboard[previous].Invalidate()
			}
			runtimePath, err := capturePath()
			if err != nil {
				report(err)
				return
			}
			capturing = i
			_ = pad[i].Invalidate()
			status.SetText(tr("Pressione um botão no controle."))
			captures.Add(1)
			go func() {
				button, err := captureGamepad(captureContext, runtimePath)
				captures.Done()
				if captureContext.Err() != nil {
					return
				}
				(*window).Synchronize(func() {
					capturing = -1
					if err != nil {
						status.SetText(err.Error())
					} else {
						pending.Gamepad[i] = button
						status.SetText(tr("Clique em Salvar para aplicar a alteração."))
					}
					_ = pad[i].Invalidate()
				})
			}()
		})
		button.Row, button.Column = i+1, 2
		button.MinSize.Width = 157
		cells = append(cells, Label{Row: i + 1, Column: 0, Font: themeFont(11, false), TextColor: cream, MinSize: Size{Width: 90}, Text: action}, key, button)
	}
	return []Widget{
		Composite{Layout: Grid{Columns: 3, MarginsZero: true, Spacing: 4}, Children: cells},
		VSpacer{},
		Label{AssignTo: &status, Font: themeFont(10, false), TextColor: cream, Text: tr("Clique em um campo e pressione uma tecla ou botão.")},
		Composite{MaxSize: Size{Height: themeButtonHeight}, Layout: HBox{MarginsZero: true, Spacing: 8}, Children: []Widget{
			themedButton(nil, tr("Restaurar padrões"), false, nil, func() {
				if capturing >= 0 {
					return
				}
				keyboardCapture = -1
				pending = defaultBindings
				for i := range inputCount {
					_ = keyboard[i].Invalidate()
					_ = pad[i].Invalidate()
				}
				status.SetText(tr("Clique em Salvar para aplicar os padrões."))
			}),
			themedButton(nil, tr("Salvar"), true, nil, func() {
				if capturing >= 0 {
					return
				}
				if keyboardCapture >= 0 {
					previous := keyboardCapture
					keyboardCapture = -1
					_ = keyboard[previous].Invalidate()
				}
				if err := saveBindings(path, pending); err != nil {
					report(err)
					return
				}
				*current = pending
				status.SetText(tr("Controles salvos para a próxima execução."))
			}),
		}},
	}
}
