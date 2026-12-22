# MagicalQuest3 Recomp

Launcher 0.1.0-rc para recompilação local de Magical Quest 3 no Windows x64.

Usuários com acesso ao repositório privado podem baixar o executável em [Releases](https://github.com/Willem525/magicalquest3gbar/releases). Abra o launcher, verifique os requisitos e selecione a ROM americana compatível (BMQE) e a pasta de destino. Clique em **Recompilar** e, ao concluir, em **Jogar**.

A compilação requer Visual Studio Build Tools com MSVC x64 e Windows SDK. O launcher inclui CMake e SDL3. Cada jogador fornece sua própria ROM.

## Atualizações privadas

O botão **Atualizar** usa o [GitHub CLI](https://cli.github.com/) autenticado na conta que tem acesso a este repositório. Instale o `gh` e execute `gh auth login` uma vez. O launcher consulta inclusive releases candidatas, baixa o executável da versão superior, confere o tamanho e o SHA-256 informado pela API do GitHub, fecha a instância atual, preserva uma cópia do executável anterior ao lado dele e reinicia a nova versão. Nenhum token é incorporado ou salvo pelo launcher.

Para testar no próprio PC, instale a release `v0.1.0-rc`. Uma release futura `v0.1.0-rc.1` pode então ser publicada no mesmo repositório privado e instalada pelo botão. O jogo já recompilado e o save permanecem na pasta de destino selecionada. Caso a versão interna do runtime mude, use **Recompilar** após atualizar o launcher.

## Aviso de independência

**A ROM e os demais arquivos necessários para rodar o jogo não estão incluídos. Você precisa fornecer sua própria cópia descriptografada da ROM, e o jogo é recompilado a partir dela no seu PC.** O ícone e a capa do launcher usam arte geométrica original gerada no empacotamento.

**Este projeto não é afiliado à Nintendo, à Capcom ou à Disney, nem é endossado por elas.** O projeto não reivindica direitos sobre o jogo, seus personagens ou suas marcas.
