# mq3r 0.1.0-rc

Primeira candidata de distribuição baseada na fonte interna 0.78.40. O launcher
recompila localmente a ROM BMQE fornecida pelo usuário; nenhum conteúdo do jogo
faz parte do executável ou do repositório.

Asset Windows x64: `mq3r-v0.1.0-rc.exe` (52.843.520 bytes), SHA-256
`DCFEE45EE42EBEFB39D86FCA8F61212C5047903A54FD518AA943322616FD7331`.

## Mudanças

- O runtime deixa de atrasar a lógica do jogo em trechos com sprites próximos,
  conforme a comparação dos contadores de jogo e VBlank documentada em
  `docs/investigacao-desempenho-v0.78.40.md`.
- A composição genérica de janela OBJ foi corrigida e validada com dados
  sintéticos em `video_priority_differential`.
- O launcher preserva as opções de escala, renderizador, controles, ROM e
  destino e recebe o botão **Atualizar** para releases privadas autenticadas
  pelo GitHub CLI. O download exige tamanho e SHA-256 iguais aos informados
  pela API do GitHub, mantém uma cópia de recuperação e reinicia o launcher.
- Ícone e capa do launcher são formas geométricas originais. Nenhum recorte de
  sprite ou arte do jogo é distribuído.

## Validação local

- CMake/MSVC Release: 33 de 33 testes CTest passaram em 22/12/2026.
- O empacotador executou os testes Go do launcher antes de gerar o EXE; os
  testes de ordenação de versões, seleção de release, SHA-256 e substituição
  com cópia de recuperação passaram.
- O launcher 0.1.0-rc abriu no Windows, exibiu as opções existentes e o novo
  botão. Sem GitHub CLI instalado/autenticado, o botão mostrou a instrução de
  autenticação, como esperado.
- Uma troca local do executável por uma compilação sintética 0.1.0-rc.1
  produziu o hash da versão nova e preservou o hash da versão anterior na
  cópia de recuperação. O reinício visível pelo fluxo completo e o download
  autenticado de uma release privada ainda dependem de teste posterior.

## Teste de atualizações privadas

Instale o GitHub CLI e execute `gh auth login` com uma conta que tenha acesso
ao repositório. Abra `mq3r-v0.1.0-rc.exe` e clique em **Atualizar**. Sem uma
release posterior, a resposta esperada é "Nenhuma atualização disponível".
Para testar uma atualização real, publique depois uma candidata
`v0.1.0-rc.1` com o asset `mq3r-v0.1.0-rc.1.exe`; o launcher buscará inclusive
prereleases. O repositório continua privado e o token não é incorporado ao
launcher.

O save e a instalação do jogo ficam na pasta escolhida pelo usuário. Se uma
versão futura mudar o runtime interno, a recompilação local deverá ser
executada de novo. Esta candidata não afirma que o jogo inteiro foi concluído
ou que todas as funcionalidades foram testadas interativamente.
