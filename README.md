# MagicalQuest3 Recomp

**Português** · [English](README.en.md)

Launcher 0.1.1 para recompilação local de Magical Quest 3 no Windows x64.

Baixe `MQ3-Recomp-Setup-v0.1.1.exe` em [Releases](https://github.com/Willem525/magicalquest3gbar/releases). O instalador inclui o launcher correspondente, instala em `%LocalAppData%\Programs\MQ3 Recomp` sem exigir administrador e cria o atalho **MQ3 Recomp** na área de trabalho. Abra o launcher, verifique os requisitos e selecione a ROM americana compatível (BMQE) e a pasta de destino. Clique em **Recompilar** e, ao concluir, em **Jogar**.

A compilação requer Visual Studio Build Tools com MSVC x64 e Windows SDK. O launcher inclui CMake e SDL3. Cada jogador fornece sua própria ROM.

Em **Vídeo**, escolha o tamanho da janela, o antialiasing (**Nenhum**, **2x** ou **4x**) e o renderizador. As opções de antialiasing usam um filtro de bordas para arte em pixels. Para usá-las com uma compilação anterior à versão interna 0.78.41, clique em **Recompilar**.

Durante o jogo, pressione **ESC** para abrir o menu de pausa. Nele você pode continuar, ajustar o volume, reiniciar o jogo ou sair para a área de trabalho. Reiniciar e sair exigem confirmação.

## Atualizações

O botão **Atualizar** consulta a API pública de Releases do GitHub por HTTPS, baixa a versão superior do asset `mq3r-vVERSÃO.exe`, confere o tamanho e o SHA-256 informado pela API, fecha a instância atual, preserva uma cópia do executável anterior ao lado dele e reinicia a nova versão. O atalho continua apontando para o launcher instalado. Não exige GitHub CLI, conta ou token.

Instalações da RC anterior ainda usam o mecanismo antigo para obter versões estáveis; também é possível baixá-las diretamente em Releases. A partir da 0.1.0, o botão usa apenas HTTPS. O jogo já recompilado e o save permanecem na pasta de destino selecionada. A versão 0.1.1 requer **Recompilar** uma vez para instalar o runtime 0.78.42, que recupera automaticamente o lock do save após um encerramento inesperado.

## Aviso de independência

**A ROM e os demais arquivos necessários para rodar o jogo não estão incluídos. Você precisa fornecer sua própria cópia descriptografada da ROM, e o jogo é recompilado a partir dela no seu PC.**

**Este projeto não é afiliado à Nintendo, à Capcom ou à Disney, nem é endossado por elas.** O projeto não reivindica direitos sobre o jogo, seus personagens ou suas marcas.
