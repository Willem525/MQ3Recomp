package main

import (
	"fmt"
	"os"
	"path/filepath"
	"strings"

	"github.com/lxn/walk"
	. "github.com/lxn/walk/declarative"
)

const (
	portuguese = "pt-BR"
	english    = "en"
)

var launcherLanguage = portuguese

func tr(text string) string {
	if launcherLanguage == english {
		if translated, ok := englishText[text]; ok {
			return translated
		}
	}
	return text
}

var englishText = map[string]string{
	"Versão %s disponível. Clique em Atualizar se desejar.":                                    "Version %s is available. Click Update when you want to install it.",
	"Customizar Personagens":                                                                   "Customize Characters",
	"Recompile o jogo para aplicar as cores de Mickey.":                                        "Rebuild the game to apply Mickey's colors.",
	"Customização atualizada. Reinicie o jogo para aplicar.":                                   "Customization updated. Restart the game to apply it.",
	"Limpar customização existente":                                                            "Clear existing customization",
	"Não há customização salva para apagar.":                                                   "There is no saved customization to clear.",
	"Apagar a customização existente? Não será possível restaurar a configuração após apagar.": "Delete the existing customization? You cannot restore it after deletion.",
	"O catálogo de personagens ainda não foi gerado a partir da ROM local.":                    "The character catalog has not yet been generated from the local ROM.",
	"Esta forma está em desenvolvimento e permanece bloqueada.":                                "This form is in development and remains locked.",
	"Cavaleiro":      "Knight",
	"Alpinista":      "Climber",
	"Mágico":         "Magician",
	"Roupa e chapéu": "Outfit and hat",
	"Escolha uma cor e clique em uma seção mapeada do personagem.":         "Choose a color and click a mapped character section.",
	"Esta parte ainda não tem uma seção mapeada.":                          "This part does not have a mapped section yet.",
	"Seção %s aplicada às animações desta forma. Salve e recompile.":       "Section %s applied to this form's animations. Save and rebuild.",
	"Seção %s aplicada às animações desta forma. Salve e reinicie o jogo.": "Section %s applied to this form's animations. Save and restart the game.",
	"Pose parada: %s": "Idle pose: %s",
	"Escolha uma cor e clique no personagem. A cor será usada nas demais animações.": "Choose a color and click the character. The color will apply to the other animations.",
	"Clique no personagem para aplicar a cor escolhida.":                             "Click the character to apply the selected color.",
	"Cor %d aplicada às animações desta forma. Salve e recompile.":                   "Color %d applied to this form's animations. Save and rebuild.",
	"Cor %d aplicada às animações desta forma. Salve e reinicie o jogo.":             "Color %d applied to this form's animations. Save and restart the game.",
	"Escolher cor": "Choose color",
	"Salvar cores": "Save colors",
	"O launcher será fechado quando o jogo encerrar.":         "The launcher will close when the game exits.",
	"O launcher será fechado quando a atualização terminar.":  "The launcher will close when the update finishes.",
	"O launcher será fechado quando a recompilação terminar.": "The launcher will close when the rebuild finishes.",
	"liberar a instância atual do launcher: %w":               "release the current launcher instance: %w",
	"reabrir o launcher: %w":                                  "reopen the launcher: %w",
	"Alterar idioma":                                          "Change language",
	"Antialiasing":                                            "Antialiasing",
	"Nenhum":                                                  "None",
	"Atualizar":                                               "Update",
	"Atualização disponível":                                  "Update available",
	"A versão %s está disponível. Baixar e instalar? O launcher será reiniciado.": "Version %s is available. Download and install it? The launcher will restart.",
	"Baixando atualização…":                                    "Downloading update…",
	"Falha ao verificar atualizações.":                         "Could not check for updates.",
	"Falha na atualização.":                                    "Update failed.",
	"Nenhuma atualização disponível.":                          "No update available.",
	"O arquivo baixado não corresponde ao SHA-256 da release.": "The downloaded file does not match the release SHA-256.",
	"Procurando atualizações…":                                 "Checking for updates…",
	"Reiniciando o launcher atualizado…":                       "Restarting the updated launcher…",
	"%s no controle":                                           "%s on the controller",
	"%s no teclado":                                            "%s on the keyboard",
	"%w; a compilação anterior está em %s: %v":                 "%w; the previous build is at %s: %v",
	"%w; não foi possível remover %s: %v":                      "%w; could not remove %s: %v",
	"A pasta já tem uma compilação válida. Deseja substituir a versão ativa? O save será mantido.": "This folder already has a valid build. Replace the active build? Your save will be kept.",
	"A verificar":                         "Checking",
	"Abrir pasta de logs":                 "Open log folder",
	"Aguarde a conclusão da operação.":    "Wait for the current operation to finish.",
	"Analógico dir. (clique)":             "Right Stick Click",
	"Analógico esq. (clique)":             "Left Stick Click",
	"Ação":                                "Action",
	"Baixo":                               "Down",
	"Botão Extra 1":                       "Extra Button 1",
	"Botão Extra 2":                       "Extra Button 2",
	"Botão Extra 3":                       "Extra Button 3",
	"Botão Extra 4":                       "Extra Button 4",
	"Botão Extra 5":                       "Extra Button 5",
	"Botão Extra 6":                       "Extra Button 6",
	"CMake incluído: 4.2.3 (Windows x64)": "Bundled CMake: 4.2.3 (Windows x64)",
	"Cancelar":                            "Cancel",
	"Capa de Magical Quest 3 para Game Boy Advance":               "Magical Quest 3 Game Boy Advance cover art",
	"Captura de tecla cancelada.":                                 "Key capture canceled.",
	"Cima":                                                        "Up",
	"Clique em Salvar para aplicar a alteração.":                  "Click Save to apply the change.",
	"Clique em Salvar para aplicar os padrões.":                   "Click Save to apply the defaults.",
	"Clique em Verificar para liberar a compilação.":              "Click Check to enable rebuilding.",
	"Clique em um campo e pressione uma tecla ou botão.":          "Click a field and press a key or button.",
	"Compilando o jogo e o SDL3 incluído…":                        "Building the game and bundled SDL3…",
	"Compilação encontrada. Selecione uma ROM de GBA compatível.": "Build found. Select a compatible GBA ROM.",
	"Compilação existente pronta.":                                "Existing build is ready.",
	"Compilação existente pronta. Clique em Jogar.":               "Existing build is ready. Click Play.",
	"Compilação pronta. Clique em Jogar.":                         "Build ready. Click Play.",
	"Confirmar recompilação":                                      "Confirm rebuild",
	"Controle":                                                    "Controller",
	"Controles":                                                   "Controls",
	"Controles salvos para a próxima execução.":                   "Controls saved for the next launch.",
	"Ctrl direito":                                                "Right Ctrl",
	"Ctrl esquerdo":                                               "Left Ctrl",
	"Código de saída:":                                            "Exit code:",
	"Direcional Baixo":                                            "D-Pad Down",
	"Direcional Cima":                                             "D-Pad Up",
	"Direcional Direita":                                          "D-Pad Right",
	"Direcional Esquerda":                                         "D-Pad Left",
	"Direita":                                                     "Right",
	"Direito (B / ○)":                                             "Right (B / ○)",
	"Em falta":                                                    "Missing",
	"Tamanho da janela":                                           "Window size",
	"Espaço":                                                      "Space",
	"Esquerda":                                                    "Left",
	"Esquerdo (X / □)":                                            "Left (X / □)",
	"Executável ativo:":                                           "Active executable:",
	"Falha na recompilação. Consulte o log.":                      "Rebuild failed. See the log.",
	"Ferramentas verificadas.":                                    "Build tools verified.",
	"Guia":                                                        "Guide",
	"Inferior (A / X)":                                            "Bottom (A / X)",
	"Instalado":                                                   "Installed",
	"Instalação":                                                  "Installation",
	"Instalação desvinculada.":                                    "Installation unlinked.",
	"Instale as ferramentas em falta e clique em Verificar.": "Install the missing tools and click Check.",
	"Jogar":             "Play",
	"Jogo em execução.": "Game is running.",
	"Jogo encerrado com erro. Consulte o log.": "The game exited with an error. See the log.",
	"Jogo encerrado.":                          "Game closed.",
	"Limpar caminhos":                          "Clear paths",
	"No Visual Studio, selecione Desenvolvimento para Desktop com C++.": "In Visual Studio, select Desktop development with C++.",
	"Paddle Direito 1":                  "Right Paddle 1",
	"Paddle Direito 2":                  "Right Paddle 2",
	"Paddle Esquerdo 1":                 "Left Paddle 1",
	"Paddle Esquerdo 2":                 "Left Paddle 2",
	"Pasta de destino":                  "Output folder",
	"Ponto":                             "Period",
	"Pressionar":                        "Press",
	"Pressione um botão no controle.":   "Press a button on the controller.",
	"Pressione um botão…":               "Press a button…",
	"Pressione uma tecla. Esc cancela.": "Press a key. Esc cancels.",
	"Pressione uma tecla…":              "Press a key…",
	"Progresso da compilação":           "Build progress",
	"ROM de GBA":                        "GBA ROM",
	"ROM de GBA (*.gba)|*.gba":          "GBA ROM (*.gba)|*.gba",
	"Recompilar":                        "Rebuild",
	"Recompile o jogo para usar Tela cheia sem bordas.": "Recompile the game to use borderless fullscreen.",
	"Recompile o jogo para usar antialiasing.":          "Rebuild the game to use antialiasing.",
	"Renderizador":      "Renderer",
	"Requisitos":        "Requirements",
	"Restaurar padrões": "Restore defaults",
	"Runtime anterior. Use Recompilar para atualizar.": "Older runtime. Click Rebuild to update.",
	"Runtime iniciado:":                     "Runtime started:",
	"Salvar":                                "Save",
	"Selecionar…":                           "Browse…",
	"Selecione a ROM de GBA":                "Select the GBA ROM",
	"Selecione a ROM e a pasta de destino.": "Select the ROM and output folder.",
	"Selecione a pasta de destino":          "Select the output folder",
	"Sem botão":                             "Unbound",
	"Sem tecla":                             "Unbound",
	"Seta Direita":                          "Right Arrow",
	"Seta Esquerda":                         "Left Arrow",
	"Seta Para Baixo":                       "Down Arrow",
	"Seta Para Cima":                        "Up Arrow",
	"Shift direito":                         "Right Shift",
	"Shift esquerdo":                        "Left Shift",
	"Superior (Y / △)":                      "Top (Y / △)",
	"Tecla indisponível. Tente outra ou pressione Esc.": "Unsupported key. Try another key or press Esc.",
	"Teclado":                     "Keyboard",
	"Tela cheia":                  "Fullscreen",
	"Verificando as ferramentas…": "Checking build tools…",
	"Verificar":                   "Check",
	"Voltar / Share":              "Back / Share",
	"Vídeo":                       "Video",
	"Vírgula":                     "Comma",
	"a ROM não corresponde à revisão suportada":                                 "the ROM does not match the supported revision",
	"a captura do controle não respondeu":                                       "controller input capture timed out",
	"carregar capa: %w":                                                         "load cover art: %w",
	"carregar módulo do jogo: %w":                                               "load game module: %w",
	"carregar ícone do launcher: %w":                                            "load launcher icon: %w",
	"compilação: %w":                                                            "build: %w",
	"configuração: %w":                                                          "configuration: %w",
	"criar imagem da capa: %w":                                                  "create cover image: %w",
	"cópia de recuperação já existe: %s":                                        "a recovery copy already exists: %s",
	"definir ícone do launcher: %w":                                             "set launcher icon: %w",
	"encerre o jogo ou aguarde a operação em andamento":                         "close the game or wait for the current operation",
	"entrada inválida: %s":                                                      "invalid entry: %s",
	"extração do CMake incluído: %w":                                            "extract bundled CMake: %w",
	"instalação: %w":                                                            "installation: %w",
	"localizar entrada do jogo: %w":                                             "find game entry point: %w",
	"módulo de jogo inválido":                                                   "invalid game module",
	"nenhum botão do controle foi detectado":                                    "no controller button detected",
	"nenhuma compilação válida encontrada":                                      "no valid build found",
	"não foi possível fixar o tamanho da janela":                                "could not lock the window size",
	"não foi possível iniciar a captura. Recompile o jogo com este launcher":    "could not start input capture. Rebuild the game with this launcher",
	"o destino da compilação não é um arquivo regular: %s":                      "the build destination is not a regular file: %s",
	"o mq3r já está aberto":                                                     "mq3r is already open",
	"o módulo compilado não confirmou a versão %s (saída: %q)":                  "the compiled module did not confirm version %s (output: %q)",
	"recompile o jogo com este launcher para habilitar a captura do controle":   "rebuild the game with this launcher to enable controller input capture",
	"salvar idioma: %w":                                                         "save language: %w",
	"selecione a pasta de destino":                                              "select the output folder",
	"selecione uma ROM válida: %w":                                              "select a valid ROM: %w",
	"selecione uma pasta de destino existente":                                  "select an existing output folder",
	"selecione uma pasta de destino válida para abrir os logs":                  "select a valid output folder to open logs",
	"verificação do módulo compilado: %w":                                       "verify the compiled module: %w",
	"verifique o Visual Studio Build Tools e o Windows SDK na seção Requisitos": "check Visual Studio Build Tools and Windows SDK in the Requirements section",
}

func readLanguage(path string) (string, bool) {
	data, err := os.ReadFile(path)
	if err != nil {
		return portuguese, false
	}
	language := strings.TrimSpace(string(data))
	return language, language == portuguese || language == english
}

func pickLanguage(owner walk.Form) (string, error) {
	picked := portuguese
	choose := func(value string) func() { return func() { picked = value } }
	accepted, err := launcherChoice(owner, "Idioma / Language",
		"Escolha seu idioma. / Choose your language.",
		"Português (Brasil)", "English", choose(portuguese), choose(english))
	if err != nil || !accepted {
		return "", err
	}
	return picked, nil
}

func saveLanguage(path, language string) error {
	if err := os.MkdirAll(filepath.Dir(path), 0700); err != nil {
		return fmt.Errorf(tr("salvar idioma: %w"), err)
	}
	if err := os.WriteFile(path, []byte(language+"\n"), 0600); err != nil {
		return fmt.Errorf(tr("salvar idioma: %w"), err)
	}
	return nil
}

func launcherChoice(owner walk.Form, title, message, left, right string, chooseLeft, chooseRight func()) (bool, error) {
	var dialog *walk.Dialog
	button := func(label string, primary bool, choose func()) Widget {
		return themedButton(nil, label, primary, nil, func() {
			choose()
			dialog.Accept()
		})
	}
	layout := Dialog{
		AssignTo: &dialog, Title: title, FixedSize: true, Size: Size{Width: 460, Height: 150},
		Background: surface(plum), Font: themeFont(11, false),
		Layout: VBox{Margins: Margins{Left: 18, Top: 16, Right: 18, Bottom: 16}, Spacing: 12},
		Children: []Widget{
			TextLabel{TextColor: cream, Text: message},
			Composite{Background: surface(plum), Layout: HBox{MarginsZero: true, Spacing: 8},
				Children: []Widget{button(left, false, chooseLeft), button(right, true, chooseRight)}},
		},
	}
	result, err := layout.Run(owner)
	return result == walk.DlgCmdOK, err
}
