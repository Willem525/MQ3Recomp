# MQ3 Recomp v0.1.4

## Português

Esta versão corrige uma falha gráfica antiga que podia exibir Mickey com partes do sprite desencontradas por um quadro, especialmente durante a corrida. O problema também aparecia com cores personalizadas, mas não era causado pelo perfil de cores.

**Causa:** a janela da recompilação apresentava uma imagem no meio do VBlank. Nesse instante, o jogo já havia copiado os atributos dos objetos (OAM), mas ainda não havia terminado a cópia dos tiles OBJ. O resultado combinava a pose seguinte com os gráficos da pose anterior.

**Correção:** o runtime passou a contar as viradas reais do quadro LCD e a apresentar a imagem somente após a conclusão das atualizações de VBlank. A mudança é genérica para os sprites; não altera imagens, tiles da ROM nem perfis de customização. A versão interna do runtime avançou para **0.78.44**.

**Validação:** um teste com tiles e OAM sintéticos reproduziu o estado intermediário e verificou a apresentação após as duas cópias. A compilação Release e os 35 testes CTest passaram. Em três novas capturas F8 da variante corrigida, os 360 quadros analisados apresentaram atributos OAM correspondentes aos tiles, incluindo 191 quadros de corrida; não houve diferença de pixels OBJ nos quadros verificados. O usuário confirmou que não observou a falha e que a fluidez permaneceu normal. Como referência independente, 725 quadros de corrida do Mágico foram analisados no mGBA 0.10.5 instalado, sem o desencontro recorrente visto antes na recompilação.

O download da release contém apenas o instalador `mq3r-v0.1.4.exe`. Ele instala o launcher com a capa e o ícone já usados nas versões anteriores. A ROM não é distribuída. Após atualizar de uma versão anterior, clique em **Recompilar** uma vez para instalar o runtime corrigido; o save permanece na pasta de jogo escolhida.

## English

This release fixes a longstanding graphics bug that could show Mickey's sprite parts out of alignment for one frame, especially while running. It also occurred with custom colors, but the color profile was not the cause.

**Cause:** the recompiled game presented a frame during VBlank, after object attributes (OAM) had been copied but before the OBJ tile upload finished. That combined the next pose with the previous pose's graphics.

**Fix:** the runtime now tracks actual LCD frame boundaries and presents the image after VBlank updates complete. This is a general sprite timing fix; it does not replace game art, ROM tiles, or customization profiles. The internal runtime version is **0.78.44**.

**Validation:** a regression test using synthetic tiles and OAM reproduced the intermediate state and checked presentation after both copies. The Release build and all 35 CTest cases passed. Across three new F8 captures of the corrected build, all 360 analyzed frames had matching OAM attributes and tiles, including 191 running frames; no OBJ pixel differences were found in the checked frames. The player confirmed that the glitch was gone and gameplay remained smooth. An independent mGBA 0.10.5 reference capture contained 725 Magician running frames without the recurring mismatch previously seen in the recompiled game.

The release download contains only the `mq3r-v0.1.4.exe` installer. It installs the launcher with the same cover and icon as previous versions. The ROM is not distributed. After updating, click **Rebuild** once to install the corrected runtime; your save remains in the selected game folder.
