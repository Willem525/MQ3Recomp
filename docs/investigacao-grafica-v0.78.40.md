# Investigação gráfica da fonte interna 0.78.40

## Procedência e linha de base

A fonte foi recebida no pacote `MagicalQuest3-Recomp-v0.78.40-fonte.zip`, com
SHA-256 `CC9882A69AE208283C4227C5A7EF1D63F3A98D409508948DBDCF436227D1B79C`.
`CMakeLists.txt`, `launcher/main_windows.go` e `launcher/runtime_windows.go`
identificam a versão interna 0.78.40. O README da distribuição foi preservado.
O README do pacote foi importado como `README-fonte-v0.78.40.md`. O texto desse
README ainda menciona versões 0.77.x e não foi usado para definir a versão.

A importação começou do commit `10ebe7d99d7df0772d280a8e9c73c193f0a0ee7e`
em uma branch separada. O commit `69c6e38` registra a fonte-base e o commit
`3355a43` contém a mudança gráfica e os testes. Não foram importados ROM,
BIOS, save, capturas do jogo, executáveis, imagens opcionais do launcher,
imagens de exemplo da SDL3 ou resultados de compilação. A imagem de bandeiras
usada pelo `go:embed` do launcher foi preservada.

MSVC 19.44.35230, Windows SDK 10.0.26100, CMake 3.31.12 e o gerador Visual
Studio 17 2022 foram usados no Windows x64. A configuração de núcleo, com
`MQ3_BUILD_SDL_WINDOW=OFF`, compilou em Release. Antes da primeira mudança,
CTest passou em 31 de 31 testes, em 3,29 segundos. A configuração completa com
SDL3 incluída compilou os alvos principais, mas falhou na ligação de
`mq3_boot_window_tests` porque a entrada `main()` não correspondia à assinatura
esperada por `SDL_main.h`. A assinatura do teste foi corrigida no segundo commit.

Os comandos de configuração e validação foram os seguintes. O `ctest.exe`
usado veio da instalação do CMake no Visual Studio 2022 Build Tools.

```powershell
cmake -S . -B build-core-baseline -G "Visual Studio 17 2022" -A x64 -DMQ3_BUILD_SDL_WINDOW=OFF
cmake --build build-core-baseline --config Release --parallel 8
ctest --test-dir build-core-baseline -C Release --output-on-failure
cmake -S . -B build-baseline -G "Visual Studio 17 2022" -A x64 -DMQ3_BUILD_SDL_WINDOW=ON -DMQ3_USE_BUNDLED_SDL3=ON
cmake --build build-baseline --config Release --parallel 8
ctest --test-dir build-baseline -C Release --output-on-failure
```

## Teste diferencial sintético

O teste `video_priority_differential` compara pixels produzidos pelo runtime
com um resultado calculado diretamente das regras de camadas e janelas do
[GBATEK](https://rust-console.github.io/gbatek-gbaonly/). Os dados de tiles,
paleta, OAM e registradores são sintéticos. As 16 combinações de prioridade
entre BG0 e BG1 passaram antes da mudança. Isso descartou a hipótese inicial
de que o runtime ignorava a prioridade dos fundos.

O caso de janela OBJ falhou na fonte-base. Com BG0 visível fora da janela e
oculto dentro dela, um único pixel opaco do OBJ em modo janela deveria mostrar
o backdrop. O runtime mostrou BG0 nos dois pixels amostrados. A causa está em
`render_frame()`, que reconhecia apenas WIN0/WIN1 e descartava OBJs em modo
janela. A correção aplica a máscara dos pixels opacos antes dos fundos e mantém
WIN0/WIN1 acima da janela OBJ. O mesmo teste passou depois da mudança,
incluindo transparência do OBJ e precedência de WIN0.

Na configuração completa corrigida, a compilação Release passou e CTest passou
em 33 de 33 testes, em 3,50 segundos. O teste `boot_window_input` usou os
drivers SDL dummy/software. Não houve validação interativa de Vulkan, áudio,
controle ou execução do jogo. O launcher Go não foi compilado. O comando `go`
não está instalado neste ambiente, e `launcher/package.py` exige as imagens
`cover.jpg`, `default.bmp` e `launcher.ico`, que a fonte recebida não inclui.

## Relação com os defeitos relatados

Foram lidos somente registradores e atributos de 720 quadros em seis capturas
locais já existentes. Nenhum desses quadros ativou a janela OBJ e nenhum
continha um OBJ nesse modo. As capturas mostraram modo 0 com WIN0, quatro
camadas BG e OBJ habilitados. Portanto, a correção de janela OBJ resolve uma
divergência reproduzível do runtime, mas **não explica os defeitos relatados no
sprite do personagem ou na textura do pilar** com a evidência disponível.
Capturas, ROM e saves não foram copiados para o repositório.

## Desempenho sintético

`tools/video-benchmark` compila o mesmo cenário de 256 quadros medidos com o
runtime original e o corrigido. Foram feitos três pares de execuções Release.
Com a janela OBJ desligada, os tempos médios por quadro ficaram entre 169 e
201 µs na fonte-base e entre 167 e 221 µs na fonte corrigida. A variação das
execuções impede concluir uma regressão nesse cenário. Com a janela OBJ
ligada, os intervalos foram de 169 a 212 µs na fonte-base e de 206 a 278 µs
na fonte corrigida. O trabalho adicional de rasterizar a máscara é esperado.
Esses números medem somente composição sintética, sem apresentação SDL ou
execução do jogo. Não constituem uma comparação de FPS do jogo.

O SHA-256 da DLL `mq3_boot_window.dll` compilada após a mudança é
`9ED60010EC6679CF4F976B00475519B3922BFD178209AE8F09160999F0F93D9C`.
O SHA-256 do executável do teste diferencial é
`5C3C6972DE3BDB3C8F6CB11FC380A72044B58BCF5318F780E0887A6FE4B49DB0`.

## Comparação local do pilar na primeira fase

O usuário posicionou o executável fornecido da recompilação 0.78.40 e o mGBA
0.10.5 no mesmo setor da primeira fase. O mGBA salvou um PNG nativo de
240 × 160 pixels com F12; o executável fornecido salvou uma folha BMP de
120 quadros com F8. Essas capturas ficaram apenas no computador local e não
foram adicionadas ao Git. A comparação é entre o executável fornecido e o mGBA;
ela não mede diretamente a DLL compilada nesta branch.

O cenário no quadro 119 da recompilação está 36 pixels à direita e 2 pixels
acima do cenário da referência. Depois dessa translação, a região que cobre o
miolo e as bordas externas visíveis do pilar, `x=135..179`, `y=2..94` na
referência, coincidiu em **4.185 de 4.185 pixels RGB**. Em uma região central
menor, `x=141..164`, `y=30..79`, os 120 quadros da folha coincidiram com a
referência após a mesma translação. O jogador e o HUD foram excluídos, pois
estavam em fases e posições diferentes. A comparação não cobre outros setores
ou movimentos de câmera.

Um teste diferencial reutilizável foi adicionado em `tools/frame-diff.py`. Ele
aceita dois quadros nativos, ou uma folha de quadros como candidata, e informa
a contagem exata de pixels e o erro RGB médio. Exige Pillow. Exemplo com
arquivos locais não versionados:

```powershell
python tools/frame-diff.py referencia.png recomp.bmp --frame-index 119 --roi 135 2 45 93 --dx 36 --dy -2 --require-exact
```

Na captura inspecionada, a textura do pilar não apresentou deslocamento nos
pixels nativos. A janela do mGBA exibia o jogo em 480 × 320 (2×), e a da
recompilação em 1440 × 960 (6×). Ambas têm proporção 3:2; a ampliação maior,
com `SDL_SCALEMODE_NEAREST` na recompilação, evidencia os degraus dos pixels e
é compatível com a impressão de borda menos lisa. O filtro usado pelo mGBA na
janela não foi isolado nesta medição. Não há base para alterar o rasterizador
do pilar a partir desta captura.

O usuário informou, após inspecionar as duas janelas, que já não vê diferença
no sprite do Mickey. Caso o pilar apresente uma divergência em outra cena ou
durante o movimento da câmera, será necessário capturar o quadro específico e
comparar primeiro os pixels nativos, depois os registradores, OAM, paleta e
VRAM do primeiro ponto divergente. Um eventual defeito confirmado deverá gerar
um caso sintético reduzido antes de outra alteração no runtime.
