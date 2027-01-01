# AGENTS.md — MagicalQuest3-Recomp

Instruções permanentes para o Codex e demais agentes que trabalhem neste repositório.

## 1. Objetivo e limites

- Manter e evoluir o projeto de recompilação estática AOT de instruções ARM7TDMI (ARM/Thumb) para x86-64, com execução em Windows 10/11 x64.
- Preservar C++20, MSVC/Visual Studio Build Tools, Windows SDK, CMake, Ninja e SDL3; preservar os backends gráficos e as dependências existentes salvo decisão explícita.
- A ROM BMQE compatível deve ser fornecida localmente pelo usuário. Não incluir ROM, BIOS, assets, sprites, mapas, áudio, código derivado do jogo ou outros materiais proprietários no Git, nas releases ou nos artefatos compartilhados. Não recriar conteúdo visual específico do jogo. Usar dados sintéticos de teste para validar o hardware e o tradutor.
- Exceção específica autorizada pelo usuário para a versão 0.1.2: incluir no launcher apenas as quatro paletas RGB555 iniciais de Mickey. Gerar prévias, assinaturas e o catálogo de personagens localmente a partir da ROM fornecida pelo jogador; não incluir esses dados gerados na distribuição.
- Exceção permanente autorizada pelo usuário: manter `launcher/assets/cover.jpg` e `launcher/assets/launcher.ico`, já fornecidos e validados, no Git e em todos os executáveis do launcher e instalador publicados. Conferir ambos antes de cada publicação; não anexar os arquivos de arte isolados à release.
- Exceção específica autorizada para o README: mostrar as quatro poses paradas de Mickey extraídas localmente da ROM fornecida e as quatro silhuetas bloqueadas de Donald em `docs/images/`. Não publicar ROM, capturas F8, bancos de tiles, saves ou outros dados gerados.
- Manter o aviso de independência em relação à Nintendo, à Capcom e à Disney.
- Não publicar releases, tags de distribuição, modificar a visibilidade do repositório, reescrever histórico nem alterar permissões sem autorização específica. Em 22/12/2026, o usuário autorizou tornar o repositório público e publicar a versão 0.1.0 após validação.

## 2. Estado inicial verificado (21/12/2026)

- Repositório na verificação inicial: Willem525/magicalquest3gbar; renomeado para Willem525/MQ3Recomp em 22/12/2026. Branch principal: main.
- Antes da inclusão deste documento, main continha apenas README.md (commit e5c0371979d0eaab4bab763e75baa509cf3a832c). Release mais recente: v0.1.1, de 04/12/2026.
- Último pacote interno localizado nos arquivos do usuário: mq3r-v0.78.40.zip (05/12/2026). Seu ZIP contém apenas mq3r-v0.78.40.exe; não há árvore de fontes diretamente acessível no ZIP. Não presumir que a versão interna está no Git ou que o executável é suficiente para recompilar.
- Também foi localizado MagicalQuest3-Recomp-v0.76.0.zip, contendo CMakeLists.txt, include/, src/, tests/, launcher/ e vendor/SDL3-3.2.0/. É uma referência histórica, não a base atual confirmada. Não substituir a série 0.78.x por essa versão.
- Bloqueio inicial: obter a árvore de fontes autorais mais recente (0.78.40 ou posterior, se existir) de uma pasta de desenvolvimento ou backup do usuário. Validar seu número de versão, estrutura e procedência. Não inferir que o código foi recuperado de um executável e não executar binários de origem desconhecida.
- Nenhum teste de compilação ou jogo foi executado nesta preparação documental. Os problemas abaixo foram relatados anteriormente, não reproduzidos nesta auditoria.

## 3. Continuidade e preservação

1. Antes de alterar arquivos, executar git status, identificar branch/HEAD, verificar instruções AGENTS.md adicionais e ler README, CMakeLists, presets, documentação, testes, logs e mudanças recentes existentes.
2. Se a árvore de código ainda não estiver presente, solicitar a fonte atual. Não iniciar um projeto novo nem assumir a release v0.1.1 como versão interna.
3. Na importação da fonte, preparar uma branch de trabalho separada, conferir a lista de arquivos e excluir ROM/BIOS/assets de terceiros, dados de usuário, dumps, saves, caminhos absolutos, chaves, binários, builds e arquivos gerados. Preservar o README da distribuição e as licenças de dependências. Não importar indiscriminadamente um ZIP ou executável. Solicitar a validação do usuário se a versão da fonte divergir.
4. Registrar a versão-base, SHA e hash dos artefatos permitidos; obter uma linha de base de testes e desempenho antes da primeira correção.
5. Trabalhar em mudanças pequenas e revisáveis; preservar alterações do usuário e funcionalidades já validadas. Não apagar soluções anteriores, não usar reset destrutivo, force-push ou reestruturações abrangentes sem necessidade comprovada.
6. Manter o versionamento interno 0.78.x (ou série posterior efetivamente encontrada), separado da versão de distribuição 0.1.x. Só avançar a versão quando houver uma mudança rastreável. Não renomear artefatos por suposição.

## 4. Prioridade técnica atual

P0 — Divergências de sprites (relato: Mickey) e composição de tiles/texturas (relato: pilar). Tratar como problemas de fidelidade do runtime gráfico, não como solicitação de recriação de arte ou de cenas. Confirmar a versão que apresenta o defeito e reproduzir localmente com material fornecido pelo usuário; não substituir sprites, texturas nem incorporar dados originais.

- Investigar os componentes genéricos de renderização GBA: endereçamento e limites de memória gráfica, atributos OBJ/BG, transparência, ordenação, transformações e sincronização. As hipóteses não são diagnósticos confirmados.
- Criar casos mínimos com tiles/sprites sintéticos próprios, comparar o estado gráfico e a saída esperada e identificar a primeira divergência observável.
- Usar, se disponível e autorizado, mGBA como referência independente para testes diferenciais gerais, respeitando licenças. Reproduzir entradas, estado inicial e instante de comparação; não compartilhar ROMs, capturas proprietárias ou dumps de conteúdo.
- Corrigir a causa genérica no componente responsável; evitar hacks por fase, personagem, endereço específico ou imagem, correções de aparência sem evidência e alterações que mascarem problemas de temporização.
- Adicionar teste de regressão reproduzível com dados sintéticos e registrar resultado antes/depois.

P1 — Preservar áudio, tela de título, inputs, desempenho e estabilidade previamente relatados como satisfatórios; revalidar, não presumir. Investigar outros crashes/artefatos somente quando confirmados na versão-base.

P2 — Auditar a fidelidade do compilador AOT e reduzir fallbacks interpretativos com segurança. Manter separadas a tradução de instruções, a execução nativa e os serviços de hardware.

## 5. Engenharia AOT e qualidade

- Auditar a cadeia real de decodificação ARM/Thumb, IR, descoberta de blocos, emissão/compilação x86-64, despacho e integração com runtime. Não pressupor a arquitetura de uma versão que ainda não foi examinada.
- Validar semântica de CPU com microtestes sintéticos: registradores, flags, estados ARM/Thumb, saltos, chamadas/retornos, acessos de memória, alinhamento, exceções e interrupções. Comparar resultados com uma referência independente.
- Medir cobertura dinâmica AOT (instruções guest executadas em blocos AOT / total, explicando o denominador); distinguir execução AOT, interpretação, eventuais caminhos JIT e helpers de hardware. Não afirmar execução integralmente estática sem evidência; não remover fallbacks corretos só para melhorar uma métrica.
- Verificar MMIO, DMA, timers e eventos de vídeo/áudio com testes independentes. Preservar a ordem e a temporização que afetam o estado do hardware.
- Evitar dependências e otimizações prematuras. Priorizar correção funcional, comportamento determinístico, segurança de memória e manutenção.

## 6. Build, testes e desempenho

- Descobrir os comandos reais na fonte importada. Não inventar presets, targets, paths ou dependências. Em Windows x64, verificar MSVC, SDK, CMake, Ninja e SDL3; seguir a configuração existente.
- Quando compatível, configurar com CMake, compilar e rodar CTest, por exemplo: cmake --build <build-dir> --config Release; ctest --test-dir <build-dir> -C Release --output-on-failure. Ajustar ao gerador real.
- Executar testes unitários e diferenciais sintéticos, smoke tests e regressões. Para Windows/Vulkan/controle/áudio, registrar validação local real ou solicitar teste ao usuário. Ambiente Linux não substitui a validação Windows.
- Registrar os comandos, versão das ferramentas, saída, contagem de testes, falhas e limitações. Distinguir PASS, FAIL, NÃO EXECUTADO e BLOQUEADO. Não declarar teste, FPS, compilação ou correção sem evidência.
- Comparar desempenho na mesma configuração de renderer, resolução e cenário sintético/reproduzível. Medir frametime médio, percentis, piores frames, cobertura AOT e regressões; preservar estabilidade antes de otimizar.

## 7. Launcher e experiência existente

- Preservar o fluxo Requisitos / Launcher / Controles, seleção e validação dos caminhos, reuso de recompilação válida, confirmação antes de sobrescrever e tema roxo/dourado.
- Preservar as escalas 1x, 2x e tela cheia sem bordas, escolha do renderer, remapeamento de teclado/controle e ESC reservado ao menu de pausa, volume, reinício e saída com confirmação, quando presentes na fonte recuperada.
- Não adicionar BIOS ou manter caminhos pessoais em distribuição. Não persistir dados pessoais em Git. Manter o fluxo existente de log de compilação (preferencialmente um último log, log_data_mq3.txt) e nomes internos convencionados.
- Não alterar o mecanismo de atualização ou publicar versões automaticamente. Confirmar compatibilidade dos runtimes e saves antes de mudar formatos.

## 8. Fluxo de trabalho e relatório de cada ciclo

- Usar o raciocínio mais alto disponível para arquitetura, investigação e AOT; o modelo e o nível de raciocínio são escolhidos externamente, não por este arquivo.
- Avançar autonomamente em tarefas reversíveis dentro do escopo autorizado. Solicitar intervenção apenas se houver bloqueio real, teste local necessário, versão incerta ou ação irreversível/externa não autorizada.
- Encerrar cada ciclo com: versão/commit base; hipótese e causa raiz (confirmada ou não); arquivos alterados; comandos e resultados de testes; comparação de desempenho quando pertinente; riscos/regressões; pendências; próximo passo e instruções precisas para validação local.
- Critério para considerar um marco concluído: reprodução documentada, mudança mínima ligada à causa raiz, regressão sintética passando, testes executáveis no ambiente passando ou limitações explicitadas, e confirmação local do usuário quando necessária. Não declarar o jogo completo/terminável ou 100% AOT sem comprovação.
- Não fazer releases, alterar a visibilidade, enviar material proprietário, ou mesclar branches sem autorização específica.
