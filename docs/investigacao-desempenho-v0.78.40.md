# Investigação da desaceleração do jogo na fonte interna 0.78.40

## Sintoma e linha de base

O usuário observou movimento em câmera lenta perto de sprites durante uma partida em Vulkan, embora o contador da recompilação permanecesse perto de 60 FPS. A primeira captura de log, de 05/12/2026, continha travadas após F8; ela não representava o jogo normal. O log novo, de 21/12/2026, contém 38 janelas de 120 quadros sem F8: a média variou de 58,5925 a 59,74 FPS, com apenas dois quadros isolados acima de 20 ms (45,446 e 55,6597 ms). O maior tempo médio por quadro foi 5,45 ms no guest, 0,74 ms na composição e 1,20 ms no SDL. A lentidão percebida não era uma sequência sustentada de apresentações a 40 FPS.

O mGBA 0.10.5, disponível no [site oficial](https://mgba.io/downloads.html), foi usado como referência independente. A ROM e o save carregados nos dois programas eram os mesmos arquivos locais do usuário; os saves tinham SHA-256 idêntico. Nenhuma ROM, imagem do jogo, save ou dump de RAM foi incluído no repositório.

## Diferencial de progresso do jogo

Na partida ativa do mGBA, cinco amostras de RAM separadas por 30 quadros revelaram dois contadores que avançaram exatamente 30 unidades em cada intervalo. Um deles acompanhava o progresso da lógica; o outro acompanhava o relógio de quadros. Uma leitura temporária desses contadores foi adicionada apenas ao executável de diagnóstico da recompilação. A leitura foi removida do código final.

| Condição observada | Atualizações da lógica em 120 quadros apresentados | Avanço do relógio de quadros | FPS apresentado |
| --- | ---: | ---: | ---: |
| Base, primeira fase com sprites próximos | 65 a 80 | 119 | ~59,7 |
| Variante diagnóstica, mesma região e save | 119 | 119 | ~59,7 |

Na base, o intervalo de 65 a 80 atualizações por 120 quadros corresponde a aproximadamente 32–40 atualizações de jogo por segundo, coerente com a sensação relatada. Em uma janela da base com 65 atualizações, o p95 foi 16,75 ms, nenhum quadro excedeu 20 ms, e o trabalho `guest + compose + SDL` ficou em 6,35 ms por quadro. Na variante, janelas com 119 atualizações tiveram trabalho típico de 8–9 ms por quadro, ainda abaixo do período de 16,74 ms. O usuário jogou a variante na primeira fase e confirmou que a desaceleração desapareceu.

As rotas até a fase foram feitas manualmente. Não há ainda uma sequência de entradas automatizada que alinhe exatamente o mesmo quadro do mGBA e da recompilação. A comparação confirma o mecanismo da desaceleração na recompilação e a resposta ao ajuste de relógio, mas não certifica fidelidade ciclo a ciclo nem todos os trechos do jogo.

## Causa e mudança

O laço em `tests/boot_prefix.cpp` atribuía quatro ciclos a toda instrução guest e apresentava um quadro após 70.224 operações. Com mais trabalho de jogo por VBlank, esse orçamento podia terminar antes da atualização da lógica, embora a apresentação continuasse regular. O relógio fixo de quatro ciclos era explicitamente provisório no código; ele não modelava ciclos de instrução e esperas de barramento.

A mudança usa dois ciclos nominais por operação e 140.448 operações por quadro, preservando os 280.896 ciclos do período GBA e a cadência SDL de aproximadamente 59,7275 FPS. Isso é uma correção genérica do orçamento de CPU da recompilação, sem regras por fase, sprite, endereço ou personagem. A documentação do [mGBA sobre contagem de ciclos](https://mgba.io/2015/06/27/cycle-counting-prefetch/) explica por que instruções ARM/Thumb, acesso à memória, waitstates e prefetch têm custos variáveis. Dois ciclos continuam sendo uma aproximação; um modelo fiel de CPU e barramento permanece trabalho futuro.

O log de vídeo agora registra p95, p99 e quantos quadros excederam 20 e 25 ms por janela. Esses campos ajudam a separar travadas de apresentação de desaceleração da lógica. O mecanismo de F8, áudio, controles e composição gráfica não foi alterado nesta correção.

## Verificação

No Windows x64, a compilação MSVC Release terminou sem erro com `cmake --build build-baseline --config Release --parallel 8`. Em seguida, `ctest --test-dir build-baseline -C Release --output-on-failure` passou nos 33 testes, inclusive o diferencial gráfico sintético. A variante foi executada localmente com SDL Vulkan e áudio ativo na primeira fase. A DLL final, já sem a leitura temporária de RAM, também iniciou em Vulkan: após um pico isolado de 51,94 ms na primeira janela, as seis janelas seguintes ficaram em ~59,73 FPS e não tiveram quadros acima de 20 ms. O SHA-256 dessa DLL é `695E413A1B89D40BB7FE6603AA0DAFCEC739B24B5755BD81ACF93E33B6CEE87F`.

O benchmark sintético de composição de OBJ da investigação anterior não apontou a causa desta desaceleração: mesmo com 128 OBJ de 64×64, a composição ficou em torno de 1,4–1,7 ms por quadro. A causa observada foi a relação entre operações guest e relógio emulado, não o custo de desenhar sprites no host.

## Limites e próximos testes

- Repetir uma sequência fixa de entradas e comparar estados de CPU, RAM, vídeo e áudio com o mGBA em pontos definidos.
- Substituir o custo nominal por temporização de instrução ARM/Thumb, acesso ao barramento, waitstates e prefetch, com casos sintéticos diferenciais.
- Verificar visualmente sprite e pilar, áudio, controles, save e outros estágios na DLL final. Os 33 testes não cobrem uma partida completa nem comprovam a correção das divergências gráficas ainda relatadas.

Não foi criada release nem alterada a visibilidade do repositório.
