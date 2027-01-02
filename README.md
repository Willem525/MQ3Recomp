# MagicalQuest3 Recomp - GBA

**Português** · [English](README.en.md)

Launcher 0.1.4 para recompilação local de Magical Quest 3 no Windows x64.

Baixe o instalador `mq3r-v0.1.4.exe` em [Releases](https://github.com/Willem525/MQ3Recomp/releases). Ele inclui o launcher correspondente, instala em `%LocalAppData%\Programs\MQ3 Recomp` sem exigir administrador e cria o atalho **MQ3 Recomp** na área de trabalho. Abra o launcher, verifique os requisitos e selecione a ROM americana compatível (BMQE) e a pasta de destino. Clique em **Recompilar** e, ao concluir, em **Jogar**.

A compilação requer Visual Studio Build Tools com MSVC x64 e Windows SDK. O launcher inclui CMake e SDL3. Cada jogador fornece sua própria ROM.

Em **Vídeo**, escolha o tamanho da janela, o antialiasing (**Nenhum**, **2x** ou **4x**) e o renderizador. As opções de antialiasing usam um filtro de bordas para arte em pixels.

A versão 0.1.4 corrige uma falha gráfica antiga que podia mostrar Mickey com partes do sprite desencontradas por um quadro. O runtime agora apresenta cada imagem na virada do quadro LCD, após as cópias de atributos e tiles feitas durante o VBlank.

Durante o jogo, pressione **ESC** para abrir o menu de pausa. Nele você pode continuar, ajustar o volume, reiniciar o jogo ou sair para a área de trabalho. Reiniciar e sair exigem confirmação.

## Customizar personagens

No launcher, clique em **Customizar Personagens**. Na primeira abertura, ele gera localmente um catálogo das quatro formas de Mickey usando a ROM selecionada e o guarda ao lado do launcher instalado. Escolha uma cor, clique na pose parada, salve e reinicie o jogo para aplicar a mudança. Não é necessário recompilar a cada edição. **Limpar customização existente** remove o perfil de cores após confirmação. O jogo também funciona sem abrir o editor ou salvar um perfil.

| Personagem | Base | Cavaleiro | Alpinista | Mágico |
| --- | --- | --- | --- | --- |
| **Mickey** | ![Mickey Base](docs/images/mickey-base.png)<br>Editável | ![Mickey Cavaleiro](docs/images/mickey-knight.png)<br>Editável | ![Mickey Alpinista](docs/images/mickey-climber.png)<br>Editável | ![Mickey Mágico](docs/images/mickey-magician.png)<br>Editável |
| **Donald** | ![Donald Base bloqueado](docs/images/donald-base-locked.png)<br>Bloqueado | ![Donald Cavaleiro bloqueado](docs/images/donald-knight-locked.png)<br>Bloqueado | ![Donald Alpinista bloqueado](docs/images/donald-climber-locked.png)<br>Bloqueado | ![Donald Mágico bloqueado](docs/images/donald-magician-locked.png)<br>Bloqueado |

As imagens mostram as poses paradas das formas de Mickey e as silhuetas bloqueadas de Donald. A customização está em fase inicial: as cores de partes que compartilham um índice de paleta podem mudar juntas, e alguma animação pode manter a cor original. A edição precisa por setores será desenvolvida nas próximas versões. Donald vem na sequência.

## Roadmap

1. **Customização de personagens:** ampliar a cobertura das animações de Mickey, separar cores por setores e habilitar as quatro formas de Donald.
2. **Validação gráfica:** ampliar testes diferenciais reproduzíveis para as poses e os setores editáveis.
3. **Netplay:** estudar sincronização determinística, implementar um protótipo e validá-lo em sessões de jogo. Netplay ainda não está disponível.

## Atualizações

Ao abrir, o launcher consulta as Releases públicas do GitHub e avisa se houver versão superior. A atualização é opcional. O botão **Atualizar** baixa o instalador `mq3r-vVERSÃO.exe` por HTTPS, confere o tamanho e o SHA-256 informado pela API, fecha o launcher e aplica a atualização diretamente. O atalho continua apontando para o launcher instalado. Não exige GitHub CLI, conta ou token.

O botão **Atualizar** das versões anteriores compatíveis encontra o instalador 0.1.4. O save permanece na pasta de destino selecionada. Após atualizar, clique em **Recompilar** uma vez para instalar o runtime corrigido (0.78.44). A compilação recupera automaticamente o lock do save após um encerramento inesperado.

## Aviso de independência

**A ROM e os demais arquivos necessários para rodar o jogo não estão incluídos. Você precisa fornecer sua própria cópia descriptografada da ROM, e o jogo é recompilado a partir dela no seu PC.**

**Este projeto não é afiliado à Nintendo, à Capcom ou à Disney, nem é endossado por elas.** O projeto não reivindica direitos sobre o jogo, seus personagens ou suas marcas.
