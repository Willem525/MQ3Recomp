# Plano de mapeamento integral de poses

## Objetivo

Identificar, diretamente da ROM BMQE fornecida localmente pelo usuário, todos
os quadros e sequências de animação de Mickey e Donald nas quatro formas. O
resultado será um catálogo **privado**, gerado no computador do usuário, que
permita pintar uma região na pose parada e associá-la às demais poses sem
trocar globalmente a cor da paleta. ROM, tiles e assinaturas extraídas não
entram no Git, no launcher distribuído nem nas releases. A pedido do usuário,
somente as oito prévias de pose parada em `docs/images/` são publicadas no README.

## Evidência inicial

Trechos consecutivos de tiles OBJ das capturas F8 coincidem byte a byte com
blocos de gráficos da ROM. Uma tabela local contém oito referências a blocos
delimitados por tamanho. As quatro referências de Mickey foram associadas às
formas por comparação com as capturas; Donald base também foi associado.
O scanner também encontrou, para os oito bancos, listas monotônicas de limites
de blocos gráficos. Há 598 blocos nos quatro bancos de Mickey e 564 nos de
Donald; três destes últimos têm comprimento zero. Os blocos formam pares:
299 pares para Mickey e 282 para Donald. Nas cinco capturas F8 consultadas,
cada quadro tem o primeiro bloco do par no início da VRAM OBJ e o segundo em
outra faixa da VRAM OBJ. A comparação byte a byte das duas cópias passou em
840/840 quadros em sete capturas F8 locais, sem fonte ambígua, com
`verify_paired_capture`. O
catálogo privado gerado em `build-*` contém os deslocamentos e o SHA-256 da
ROM local, sem copiar os gráficos. Um par gráfico ainda não define uma pose
visual completa: OAM determina posição, tamanho, inversão e sobreposição dos
objetos; scripts de animação determinam a sequência e as transições.
Uma inspeção preliminar da captura de movimento do Cavaleiro associou 16 pares
gráficos a 22 disposições OAM após normalizar a posição na tela. A seleção dos
objetos dessa inspeção ainda é heurística; o dado já mostra por que o
identificador do par sozinho não basta para definir onde pintar um setor.

O interpretador de animação da ROM seleciona uma tabela por tipo de ator e
forma. Cada registro normal tem duração, referência a um descritor OAM e
referência ao par de blocos gráficos. O scanner
`tools/rom_character_poses.py`, alimentado pelos limites já encontrados,
enumerou 308 sequências, 1.030 referências de quadros e 749 descritores OAM
distintos nas oito formas. Os descritores contêm grupos de objetos de quatro
bytes; a verificação estrutural e de limites passou para todos os 749. Nenhum
descritor analisado invade o início de outro, e 512 terminam exatamente no
início do próximo descritor referenciado.
O comparador `tools/rom_character_diff.py` identificou um único descritor
compatível em 840/840 quadros das mesmas sete capturas, verificando o par
gráfico e todos os atributos OAM dos objetos do personagem. A checagem inclui
objetos omitidos pelo recorte vertical, translação, espelhamento horizontal,
tamanho, prioridade e banco de paleta. Ela ainda não compara o framebuffer
completo, composição com BG nem a aplicação de cores por setor.
O gerador local `tools/rom_character_preview.py` monta uma pose a partir do
par gráfico e do descritor, usando paleta de uma captura do usuário. Ele usa
o mapeamento OBJ 2D observado na captura. Em uma pose base de Mickey,
os 686 pixels visíveis do personagem foram reproduzidos sem diferenças em
relação ao recorte OBJ F8; esse resultado vale somente para o quadro
comparado. A imagem gerada fica em `build-*`, fora do Git.

### Estado gráfico mantido entre quadros

As duas cópias de cada par gráfico têm comprimento variável. Elas sobrescrevem
o começo de duas áreas OBJ, mas os tiles fora desses comprimentos continuam na
VRAM. A prévia que iniciava cada quadro com VRAM vazia divergiu em 12 dos 840
quadros capturados; a causa foi a falta desse estado anterior no **modelo de
prévia**, não uma falha demonstrada no runtime do jogo. A reconstrução agora
reproduz as cópias na ordem dos quadros e rejeita uma prévia quando o histórico
necessário não foi informado.

No comparador diferencial, o primeiro quadro de cada uma das sete capturas F8
forneceu a VRAM inicial. A reprodução das cópias da ROM nos **833 quadros
seguintes** coincidiu nos 1.705.984 bytes OBJ verificados. Com esse estado,
os atributos OAM dos 840 quadros continuaram exatos e os 719.036 pixels OBJ
visíveis isolados tiveram zero diferença. Os sete quadros iniciais foram
usados como sementes, portanto essa comparação não prova seu estado anterior.
Os dois recortes de pixels usam o mesmo renderizador de análise e não medem
composição com BG, framebuffer final, cores editadas ou desempenho do jogo.
Um teste sintético corrompe um tile retido e confirma que o comparador detecta
a divergência.

O analisador `tools/rom_character_graphics.py` encontra 71 referências de
quadros de Mickey que leem tiles não copiados no próprio quadro. Em 22 delas,
distribuídas por seis animações, nem os quadros anteriores da **mesma** animação
fornecem todos os tiles necessários. Todas as outras referências catalogadas
de Donald podem ser reconstruídas a partir do próprio script. Para as seis
animações dependentes, os scripts possíveis como predecessores produzem,
respectivamente, 4, 3, 8, 12, 6 e 10 estados completos distintos. A tabela
estática ainda não estabelece quais transições são alcançáveis; algumas
sequências precedentes também deixam tiles por inicializar. Não é seguro
escolher arbitrariamente um predecessor nem aplicar uma máscara de cor nessas
poses. A prévia aceita `--preceding-animation NUMERO` para um histórico
conhecido e falha se ele não fornecer os tiles necessários.

`tools/rom_character_variants.py` enumera, para cada uma dessas 22 referências,
os estados **completos** produzidos por um único script anterior. Agrupa
predecessores que deixam os mesmos tiles necessários e, com as paletas locais
das capturas, compara a imagem visível e as chaves de origem. No catálogo
privado atual são 69 estados candidatos para Mickey Base, 20 para Cavaleiro,
seis para Mágico e dez para Alpinista: **105** ao todo. Todos os 22 quadros
têm múltiplas variantes visíveis nesse conjunto. Em todos também existem
scripts anteriores que, isoladamente, não preenchem os tiles exigidos; eles
podem depender de uma história ainda mais longa e permanecem marcados como
incompletos. Nenhuma dessas contagens estabelece quais transições o jogo
realmente executa. O perfil por partes continua bloqueado nesses quadros.

Uma busca adicional trata cada script como uma escrita parcial de tiles e
calcula estados possíveis após sequências arbitrárias de scripts. Ela é um
limite superior conservador, pois ainda não conhece as transições reais.
O teste sintético confirma que duas animações podem fornecer tiles diferentes
à mesma pose. Na ROM local, as 22 buscas atingiram o limite de **10.000
estados por pose** sem convergir; portanto suas contagens são limites
inferiores, não cobertura completa. Enumerar combinações sem descobrir o
grafo de transições não é uma rota viável para habilitar o perfil.

`tools/rom_character_retained_envelope.py` oferece um limite finito por tile
para essa investigação. Ele reúne os conteúdos de 32 bytes que cada par
gráfico catalogado pode escrever nos tiles lidos por uma pose, mas não escritos
por seu próprio par. Inclui um tile zerado como semente conservadora e imprime
somente contagens. Na animação 6, quadro 0, do Mágico, 14 tiles são herdados:
o banco dessa forma fornece 447 variantes de conteúdo somadas entre os tiles;
todos os bancos das oito formas fornecem 4.533. Isso evita o produto de estados
inteiros que excedeu 10.000, mas continua sendo um limite superior do modelo
de cópias conhecido, não uma lista de transições alcançáveis.

Os seis predecessores completos já catalogados para esse quadro produzem seis
imagens distintas. Entre eles, 535 pixels visíveis mantêm a mesma chave de
origem e vêm dos tiles escritos pelo próprio quadro; a união das imagens tem
1.399 posições visíveis, das quais 864 variam entre os estados. Há ainda 15
predecessores que, isoladamente, não preenchem todos os tiles requeridos. Um
replay determinístico com troca para Mágico e avanço sobre a plataforma não
selecionou essa animação até 550 milhões de operações. Por isso, nenhum desses
seis estados foi escolhido como representante universal da pose herdada.
Um segundo roteiro iniciou o avanço somente depois de a transformação terminar
e também não selecionou a animação 6 em 500 milhões de operações. A tentativa
permanece marcada como não reproduzida, sem inferir que a pose seja inalcançável.
O auditor filtra capturas pela correspondência única da forma antes de comparar
tiles. Nas oito capturas F8 privadas consultadas, 120 dos 960 quadros eram do
Mágico; as 1.680 amostras dos 14 tiles herdados nesses quadros pertenciam ao
limite dos bancos catalogados. As demais 840 imagens não validam essa forma.
O teste ainda não observou a animação 6 nem prova que não existam outras
escritas em VRAM OBJ durante a campanha.

### Transições observadas em reprodução determinística

O probe headless agora aceita observar um campo de RAM, uma tabela de campos
ou chamadas em um PC escolhido. Dois roteiros de entrada, um de movimento
contínuo e outro com saltos, foram executados por 220 milhões de operações
cada um após o checkpoint da primeira fase. Para cada roteiro houve uma
execução observando o tipo de ator e outra observando o índice da animação.
`tools/rom_character_trace.py` só une os dois logs quando orçamento,
fingerprint do caminho executado e fingerprint do quadro final coincidem.
Quando recebe o catálogo privado de variantes, ele também informa quantas
referências de pose dependentes foram observadas, verificando antes o hash da
ROM registrado nos dois catálogos.
`tests/rom_character_trace_tests.py` usa logs inteiramente sintéticos para
verificar a junção, ignorar o temporizador no byte alto e rejeitar trajetórias
divergentes.

No ator observado de Mickey Base, o roteiro de movimento registrou oito
índices de animação e dez arestas distintas; o de saltos registrou nove
índices e treze arestas. A união tem dez índices dos 40 catalogados. Nenhum
dos dois atingiu as animações 36 e 39, que contêm as 18 referências de quadros
da Base dependentes de tiles anteriores. Os logs e grafos ficam em
`build-character-catalog/` e não são exportados. Os fingerprints conferem as
duas observações da mesma trajetória, mas não provam ausência de outras
transições nem equivalência com mGBA. As duas trajetórias foram repetidas com
logs que trazem o SHA-256 da ROM; o extrator o compara entre as execuções e com
o catálogo. Logs legados sem hash permanecem apenas como diagnóstico privado.
O teste headless usa tempo de hardware
aproximado, então esse grafo é somente uma amostra de execução. A saída ainda
não habilita uma máscara por parte no runtime.

Outra execução de cada roteiro observou as chamadas ao seletor de animação
no mesmo caminho, com o mesmo SHA-256 da ROM e os mesmos fingerprints. Depois
de remover a supressão de chamadas repetidas no probe, o extrator atribuiu
**19 de 19** mudanças válidas do roteiro de movimento e **99 de 99** do
roteiro com saltos a essas chamadas. No roteiro com saltos, as 103 chamadas
registradas vieram de dois locais observados; quatro não mudaram o índice.
Uma inspeção estática
local encontrou outros locais candidatos de chamada, mas isso não prova que
sejam alcançáveis. No caminho observado, 65 saídas do seletor comum puderam
ser conferidas diretamente com a tabela de índices da ROM. Essa tabela não
contém os dois índices dependentes de Mickey Base. Seus comandos de fim de
script tratam o avanço dentro da animação; não identificam um script
predecessor. Portanto, ainda é necessário investigar os outros caminhos que
podem selecionar essas animações antes de reduzir o conjunto de estados OBJ.

`tools/rom_character_selector.py` verifica o SHA-256 da ROM e dos catálogos,
infere o tamanho regular das oito tabelas e lista seus índices de saída como
**candidatos**, sem supor alcançabilidade. As tabelas locais têm 156 entradas
por forma e todos os valores analisados são índices válidos. Das seis
animações de Mickey com poses dependentes, a tabela comum contém uma do
Cavaleiro, a do Mágico e a do Alpinista. Ela não contém as duas da Base nem a
outra do Cavaleiro. Isso concentra a investigação de outros caminhos de
seleção nessas três animações, mas não elimina a necessidade de reconstruir
e rotular todas as poses verificadas.

```powershell
python tools/rom_character_selector.py --rom ROM_LOCAL.gba --pose-catalog build-character-catalog/rom-character-poses.json --variant-catalog build-character-catalog/rom-character-variants-v2.json --selector-master-offset DESLOCAMENTO_LOCAL --out build-character-catalog/rom-character-selector.json
```

Para repetir a extração, executar o mesmo modo duas vezes no probe com a ROM
local verificada: uma com o endereço do campo de tipo e outra com o campo de
animação do mesmo ator. Os endereços devem ser descobertos localmente e não
ficam no repositório. Exemplo de união dos logs locais:

```powershell
python tools/rom_character_trace.py --type-log build-character-catalog/tipo.txt --animation-log build-character-catalog/animacao.txt --call-log build-character-catalog/chamadas.txt --call-kind setter --actor-address ENDERECO_LOCAL_DO_ATOR --pose-catalog build-character-catalog/rom-character-poses.json --variant-catalog build-character-catalog/rom-character-variants-v2.json --form-type 2 --out build-character-catalog/transicoes.json
```

O probe também aceita `--trace-stage-script-long --stage-inputs ARQUIVO`.
O arquivo de entrada contém linhas `QUADRO TECLAS_HEX`, em ordem crescente,
contadas desde o primeiro quadro após o checkpoint da fase. Cada linha mantém
o conjunto de botões indicado até a próxima; antes da primeira, nenhum botão
fica pressionado. `--watch-address ENDERECO` ou `--watch-pc ENDERECO` registra
os estados na mesma execução. Os logs novos incluem hash da sequência
normalizada de botões, que o extrator confere junto com o hash da ROM e os
fingerprints. Um roteiro inválido com quadros duplicados foi rejeitado antes
da execução da ROM.

Roteiros sintéticos de ataque, pulo com ataque e baixo com ataque, mais uma
sequência pseudoaleatória de semente fixa, foram repetidos com observações de
tipo, animação e chamadas. Juntos com os roteiros anteriores, eles observaram
**21 dos 40** índices de Mickey Base. O roteiro de pulo com ataque trouxe
quatro índices antes ausentes e atribuiu 89/89 mudanças ao seletor; a sequência
de semente fixa trouxe mais cinco e atribuiu 72/72. Nenhuma dessas execuções
atingiu os índices 36 ou 39. Outras sementes foram usadas apenas como triagem
de índices, sem validação de tipo, e não aumentam essa cobertura confirmada.
Isso continua sendo cobertura de entradas executadas, não prova de que os
outros scripts sejam inalcançáveis.

Dois roteiros sintéticos dessa campanha estão versionados em
`tests/data/stage-jump-attack.txt` e `tests/data/stage-random-1.txt`. Ambos
foram executados novamente a partir desses caminhos; a sequência de mudanças
de animação, o fingerprint do caminho e o do quadro final coincidiram com as
execuções privadas originais. O primeiro repetiu também o mesmo hash de
entrada. Esses arquivos contêm apenas números de quadros e botões GBA.
Exemplo de reprodução, mantendo a ROM e o log somente na máquina local:

```powershell
& build-character-catalog/native/Release/mq3_boot_prefix.exe ROM_LOCAL.gba --trace-stage-script-long --stage-inputs tests/data/stage-jump-attack.txt --watch-address ENDERECO_LOCAL_DO_CAMPO > build-character-catalog/trace-local.txt
```

Uma leitura estática dos locais que chamam o seletor encontrou outros
caminhos condicionais e leituras de tabelas auxiliares. Esses locais são
candidatos, não transições comprovadas. A busca seguinte precisa verificar
escritas diretas do campo de animação e chamadas indiretas antes de concluir
se os três scripts dependentes ausentes da tabela comum são usados no jogo.

### Reprodução com save local

O probe headless aceita `--eeprom-readonly COPIA_LOCAL.sav` em um trace. Ele
valida 512 ou 8192 bytes, carrega a imagem em memória sem criar lock nem gravar
o arquivo e inclui o SHA-256 da cópia no log. O extrator só une traces quando
esse hash também coincide. A cópia e todos os logs ficam em `build-*`, fora do
Git; o save original fornecido pelo usuário não é modificado.

Com a mesma ROM e o mesmo roteiro de entradas, o save fornecido mudou os
fingerprints do caminho e do quadro final em relação ao replay sem save. Um
quadro local e o campo de tipo do ator confirmaram que ele inicia o Cavaleiro.
A sequência L, depois R, espaçada para completar a transformação, percorreu
Cavaleiro → Alpinista → Mágico → Base → Cavaleiro. Isso confirma uma rota
reproduzível para observar as quatro formas, não a cobertura de todas as suas
animações.

No roteiro pseudoaleatório com o save, o Cavaleiro exibiu 20 dos 33 índices
catalogados, com 105 mudanças atribuídas à rotina que recebe o índice final.
A animação dependente 11
foi observada duas vezes após a 10; nesse contexto, a análise de VRAM aponta
um único grupo completo de predecessores para o quadro herdado. A animação
dependente 22 ainda não havia sido observada nesse roteiro. Replays que
trocaram de forma antes do
roteiro observaram 11 dos 60 índices do Alpinista e 11 dos 22 do Mágico, com
78/78 e 51/51 mudanças atribuídas, respectivamente. A amostragem curta após
cada transformação limita essas contagens. O extrator agora ignora a variação
do temporizador que mantém o mesmo índice durante a troca de forma; um teste
sintético cobre esse caso.

O orçamento opcional `--budget-operations N` ajusta somente o roteiro headless
de entradas, de 98 milhões até no máximo um bilhão de operações; o padrão de
220 milhões não mudou. Quatro replays locais de 400 milhões repetiram entradas
numéricas a partir do save, com as trocas de forma antes das sequências de
Alpinista, Mágico e Base. O Cavaleiro passou a **23/33** índices observados,
incluindo três novos. Alpinista e Mágico ficaram em **11/60** e **11/22**;
o replay da Base após três transformações mostrou **10/40** índices, sem
acrescentar um índice dependente à campanha anterior. Repetir o mesmo roteiro
por mais tempo não estabelece alcançabilidade completa: o estado e a posição
do personagem continuam condicionando as transições.

A tabela local do seletor contém a animação dependente 22 do Cavaleiro em uma
única posição de entrada. Uma inspeção de chamada direta encontrou um caminho
que fornece esse valor ao seletor depois de um contador de estado. A mesma
posição aponta para quadros únicos do Mágico e do Alpinista; isso sozinho não
identifica a ação representada.

Um roteiro determinístico de teste, partindo da cópia privada do save e
segurando direita, atingiu a tela de Game Over. Entre 135 e 145 milhões de
operações, o indicador de vidas caiu de `x2` para `x1`, enquanto os corações
visíveis permaneceram preenchidos. O seletor não recebeu a entrada `0x30`
da animação 22 nesse percurso; após 203 milhões de operações passou a receber
`0x94` durante a tela de Game Over. Portanto, esse roteiro testa queda/perda
de vida, não a reação ao dano descrita pelo usuário. Um
roteiro com direita e pulo contínuos também não selecionou `0x30`. O handler
que, depois de um contador, solicita `0x30` não foi executado no roteiro de
queda. Os traces e quadros usados nessa distinção permanecem somente em
`build-*`.

Com a indicação do usuário de esperar o polvo, dois roteiros saíram do mesmo
save, seguraram direita por **140** ou **160** quadros de entrada e então
ficaram parados. Ambos mostraram o chefe e selecionaram a entrada `0x30` da
tabela do Cavaleiro, que grava `0x2c` no estado de animação: índice **22**.
Os grafos de RAM, com tipo do ator e animação observados no mesmo replay,
registraram **21 → 22** uma vez em cada roteiro. Na captura local logo após a
transição, Mickey é lançado para trás e ainda há corações preenchidos; a
queda e a perda de vida ocorrem depois. Assim, o quadro 22 foi **confirmado
como reação a dano não fatal nesse encontro**. Ainda não foi verificado se o
mesmo quadro também aparece quando os corações acabam.

O roteiro privado de 140 quadros contém somente `0 10` e `140 0`, no formato
`QUADRO TECLAS_HEX`; `0x10` é direita. Com a cópia local do save, o trace de
500 milhões de operações selecionou o índice 22 após **363.862.279**
operações. O roteiro de 160 quadros (`0 10`, `160 0`) repetiu a seleção após
**435.217.361** operações. Os arquivos de ROM, save, log e imagem permanecem
fora do controle de versão. No controle de posição com **180** quadros de
direita, Mickey entrou na água e o seletor não escolheu o índice 22 até o
mesmo orçamento; isso delimita a condição de espera perto do polvo.

O predecessor 21 corresponde a um único grupo completo de tiles OBJ herdados
no catálogo privado (grupo 6). A reconstrução da faixa vermelha do escudo
selecionou **48 chaves** nesse quadro. O levantamento com os grafos do ataque
para cima e do polvo juntos classifica as 106 referências de poses do
Cavaleiro: **105 selecionadas, uma sem essa faixa, nenhuma dependência
pendente, ambiguidade ou conflito de chave**. Isso se refere apenas à faixa
vermelha e aos estados herdados observados; não completa o escudo nem as
outras partes. `rom_character_sections.py` aceita múltiplos
`--observed-graph` e conserva conflitos entre estados herdados de replays
diferentes, em vez de escolher um silenciosamente.

O trace do ataque para cima observa a rotina que recebe o índice de animação
final (`--call-kind setter`). O trace do polvo observa a entrada da tabela
(`--call-kind selector`), que exige o inventário local de slots. Distinguir os
dois tipos de chamada evita comparar `0x30` diretamente a `0x2c` e perder a
atribuição da animação 22. Nos replays do polvo, **35/43** e **32/38** mudanças
de índice foram atribuídas a essa entrada; a animação 22 foi atribuída uma
vez em cada. As demais mudanças exigem investigação separada, sem inferir
que usaram essa mesma chamada.

Para priorizar poses prováveis sem presumir que os demais scripts são mortos,
`rom_character_part_assignments.py --observed-graph ... --part ...` cruza os
índices vistos com o inventário semântico. O relatório distingue referências
renderizadas sem rótulo de estados que dependem de VRAM anterior e procura
reuso de chaves de pixels selecionadas em todas as poses reconstruíveis,
inclusive fora do replay. Na faixa vermelha do escudo do Cavaleiro, **78 das
80 referências de poses pertencentes às 23 animações observadas** já têm
rótulo. Uma pose reconstruída não tem a faixa identificada e a pose 11 depende
de estado anterior; as 1.226 chaves selecionadas não colidem com componentes
sem esse rótulo nas poses reconstruíveis. Isso é cobertura dessa faixa, não
do escudo inteiro nem dos outros setores. O trace registra índices de
animação, não prova que todos os quadros de cada script foram exibidos. As
poses herdadas e o reuso nelas seguem desconhecidos. Por isso ainda não foi
ativado um perfil parcial no launcher ou no runtime.

O usuário identificou um modo concreto de alcançar a pose dependente 11:
segurar cima antes de atacar em gameplay. Um roteiro local com cima e pulsos
de ataque reproduziu **17 transições 10 → 11** no Cavaleiro; as 100 mudanças
de índice desse replay foram atribuídas à rotina que recebe o índice final.
Com o catálogo de estados
herdados, `rom_character_sections.py` agora aceita somente um predecessor cujo
grupo completo tenha sido confirmado pelo grafo diferencial. Nesse caminho,
reconstruiu a pose 11 com o predecessor 10, selecionou **39 chaves** da faixa
vermelha do escudo e separou o vermelho do bastão. A inspeção privada da pose
confirmou a posição da seleção. O levantamento da faixa passou a registrar
104 poses classificadas, uma sem a faixa e uma referência dependente ainda sem
estado confirmado (animação 22), entre as 106 referências do Cavaleiro naquele
replay. O trace posterior do polvo resolveu essa referência como descrito
acima. Os relatórios e as imagens de inspeção permanecem em `build-*`.

Exemplo, usando somente uma cópia local do save e mantendo a saída privada:

```powershell
& build-character-catalog/native/Release/mq3_boot_prefix.exe ROM_LOCAL.gba --trace-stage-script-long --stage-inputs tests/data/stage-random-1.txt --watch-address ENDERECO_LOCAL_DO_CAMPO --eeprom-readonly build-character-catalog/save-readonly-copy.sav > build-character-catalog/trace-com-save.txt

python tools/rom_character_part_assignments.py --inventory build-character-catalog/parts-mickey-v4/type-03.json --assignments build-character-catalog/knight-parts-initial.json --observed-graph build-character-catalog/trace-save-long-knight-graph.json --part shield
```

Ainda é necessário identificar os comandos e estados que selecionam os demais
índices, resolver as poses dependentes das outras formas e rotular as partes
em cada pose antes de habilitar a pintura por setor para o usuário.

O manifesto contém somente identificadores, contagens e hashes derivados,
sem bytes de tiles nem imagens, e fica em `build-*`. Exemplo local:

```powershell
python tools/rom_character_variants.py --rom ROM_LOCAL.gba --graphics-index build-character-catalog/rom-graphics-index.json --pose-catalog build-character-catalog/rom-character-poses.json --capture 2 BASE.bin --capture 3 CAVALEIRO.bin --capture 4 MAGICO.bin --capture 5 ALPINISTA.bin --out build-character-catalog/rom-character-variants.json
```

Com a ROM local e os índices privados já gerados, as verificações podem ser
repetidas sem exportar pixels ou dumps:

```powershell
python tools/rom_character_graphics.py --rom ROM_LOCAL.gba --graphics-index build-character-catalog/rom-graphics-index.json --pose-catalog build-character-catalog/rom-character-poses.json
python tools/rom_character_diff.py --rom ROM_LOCAL.gba --graphics-index build-character-catalog/rom-graphics-index.json --pose-catalog build-character-catalog/rom-character-poses.json --verify-stateful-vram --capture TIPO CAPTURA_F8_LOCAL.bin
python -m unittest discover -s tests -p '*_tests.py'
```

| Forma | Sequências | Referências de quadros | Pares referenciados |
| --- | ---: | ---: | ---: |
| Mickey base | 40 | 148 | 84/84 |
| Mickey cavaleiro | 33 | 106 | 64/64 |
| Mickey mágico | 22 | 78 | 63/63 |
| Mickey alpinista | 60 | 160 | 88/88 |
| Donald base | 48 | 140 | 86/86 |
| Donald, forma ainda sem nome 1 | 29 | 105 | 50/51 |
| Donald, forma ainda sem nome 2 | 25 | 106 | 54/55 |
| Donald, forma ainda sem nome 3 | 51 | 187 | 89/90 |

Os quatro bancos de Mickey cobrem 299/299 pares nas sequências encontradas.
Cada uma das três formas sem nome de Donald tem um par gráfico sem referência
na tabela principal; os pares têm bytes de gráficos, por isso não foram
descartados como vazios. Um deles aparece em um registro de animação sem
referência na tabela; os outros dois não tiveram referência estática direta
encontrada. Ainda é preciso investigar caminhos de inicialização e outras
tabelas antes de concluir se esses pares são alcançáveis.

O índice privado fica em `build-character-catalog/rom-character-poses.json`,
ignorado pelo Git. Contém apenas offsets, durações e limites, sem pixels,
imagens ou bytes dos sprites. O comando de reprodução para a revisão local
analisada é:

```powershell
python tools/rom_character_poses.py --rom ROM_LOCAL.gba --graphics-index build-character-catalog/rom-graphics-index.json --animation-master-offset 0x235a10 --bank-master-offset 0x23fda4 --descriptor-base-offset 0x3c5394 --first-entry 2 --entry-count 8 --catalog build-character-catalog/rom-character-poses.json
```

O scanner confere o SHA-256 da ROM contra o índice de gráficos, valida cada
referência de par e descritor e mostra separadamente os pares sem uso. Os
endereços do comando são específicos desta revisão local; uma ROM diferente
exige nova investigação das tabelas. Essa validação estrutural não prova que
o layout OAM foi reconstruído visualmente ou que cada setor de cor tem
correspondência segura nas demais poses.

O scanner genérico inicial está em `tools/rom_character_banks.py`. Ele cruza
sequências de quatro tiles das capturas com a ROM, exige limites válidos para
cada bloco e procura uma tabela que reúna os bancos encontrados. Exemplo local:

```powershell
python tools/rom_character_banks.py --rom ROM_LOCAL.gba --capture mickey_base BASE.bin --capture mickey_knight CAVALEIRO.bin --capture donald_base DONALD.bin
```

O resultado lista somente rótulos, endereços e tamanhos. Os três bancos ainda
sem captura identificada aparecem como `unassigned` e não recebem nomes por
suposição.

Com `--catalog build-character-catalog/rom-graphics-index.json`, o scanner
grava também os limites dos blocos em um arquivo local ignorado pelo Git.
`--verify-pairs` compara as duas partes de cada par com os quadros F8. Esse
índice pode alimentar `tools/character_forms.py --graphics-index ...` para
calcular assinaturas de todos os tiles dos quatro bancos de Mickey. Nas quatro
capturas F8 de 120 quadros cada, o reconhecimento passou de 434/480 para
480/480; os 46 quadros antes desconhecidos eram da captura de movimento do
Cavaleiro. Esta comparação só valida as formas observadas nas capturas, sem
provar a cobertura de toda animação nem a aplicação de cores por setor.

A posição de um tile na VRAM não identifica uma parte fixa do personagem: a
mesma posição pode conter escudo em um quadro e outra parte em outro. Por isso,
um balde por setor não pode ser implementado como substituição de paleta ou
como regra global baseada no número do tile.

O analisador de OBJ agora consegue associar cada pixel visível a uma chave
formada pela impressão digital dos 32 bytes do tile de origem e pela posição
do pixel nesse tile. Um teste sintético confirma que dois objetos com a mesma
cor de paleta recebem chaves diferentes quando seus tiles diferem, e que a
reutilização exata do mesmo tile preserva a chave. Na captura local da pose
parada do Cavaleiro, os dois maiores componentes vermelhos, nas posições do
escudo e da esfera do bastão, produziram 45 e 26 chaves, sem interseção. Isso valida a
separação **nessa pose**. Na captura local de movimento, 3.957 de 6.845
amostras vermelhas visíveis não reutilizaram nenhuma dessas chaves; 631 das
702 chaves distintas ficaram sem classificação por cópia exata. Portanto,
propagar só por identidade de tile deixaria a maior parte dos pixels dessas
animações sem mapeamento. A correspondência semântica dos novos tiles continua
pendente; colisões ou reutilização da mesma imagem em setores diferentes
precisam ser detectadas antes de gerar um perfil para o jogo.

Uma segunda tentativa uniu chaves que aparecem no mesmo componente de cor em
poses diferentes. `tools/rom_character_sectors.py` marca todo grupo que ligue
dois setores conhecidos como ambíguo. O teste sintético exercita propagação e
conflito. Na captura de movimento, o grafo acrescentou 29 chaves ao setor do
escudo, nenhuma ao da esfera do bastão e deixou 602 chaves sem rótulo. Ao reconstruir
localmente todas as 106 referências de poses do Cavaleiro, incluindo estados
alternativos completos para as duas dependentes de animação anterior, foram
obtidos 124 estados e 3.321 chaves vermelhas distintas. O grafo classificou
104 como escudo e 26 como esfera do bastão; 3.191 ficaram sem rótulo. Não houve conflito
entre as duas sementes, mas ausência de conflito **não** valida os rótulos
novos. As animações precedentes usadas nessa enumeração são candidatas
estruturais, não transições confirmadas do jogo. A ligação por componente é
insuficiente para cumprir a exigência de todas as poses.

### Experimento de máscara do escudo do Cavaleiro

A organização dos grupos OAM varia entre as poses; a posição do objeto na
lista não identifica de forma estável o escudo. Um detector privado examinou
o padrão de cores local: a região vermelha do escudo acompanha uma faixa
amarela por vários pixels. Ele selecionou um componente candidato em 103 das
106 referências de poses do Cavaleiro. Dos três restantes, um não tem
vermelho visível no escudo, outro contém o escudo diagonal sem a faixa
amarela ao lado e o último depende de gráficos anteriores. A inspeção local
permitiu anotar o componente diagonal no catálogo **privado**.

Das 106 referências, 104 conseguem montar todos os tiles usados a partir do
próprio script. Nessas 104, as chaves dos componentes candidatos do escudo
não colidiram com chaves dos demais componentes vermelhos. As outras duas
referências leem tiles herdados. Ao combinar cada uma delas com todo script
anterior estruturalmente possível, surgiram 124 estados no total; várias
combinações exibem fragmentos que ainda não foram demonstrados como estados
alcançáveis no jogo. Essa enumeração não substitui uma análise das transições
do ator. O exame do interpretador da ROM confirmou que a seleção da animação
depende do estado do ator, fora dos registros de quadros aqui catalogados.

Uma máscara candidata local reuniu 1.441 chaves de pixel em 156 tiles de
origem. Na captura F8 de movimento do Cavaleiro, ela marcou a região do
escudo em 14 das 16 poses distintas; nas outras duas, não havia vermelho do
escudo visível no recorte. Isso foi inspecionado localmente, sem uma máscara
independente de referência para todos os pixels. O perfil e as imagens de
análise ficam em `build-*`, fora do Git. O procedimento ainda precisa ser
generalizado para qualquer região escolhida pelo usuário e para as demais
formas, além de resolver estados herdados alcançáveis e medir desempenho.

### Seções e partes semânticas

`tools/rom_character_sections.py` agora registra uma seção nomeada a partir
de um pixel da pose parada e tenta associar o mesmo componente de cor a cada
pose reconstruível. O arquivo privado contém o identificador da pose, as
chaves de origem selecionadas e os casos ausentes ou ambíguos. Em Cavaleiro,
a seção vermelha do escudo foi selecionada em 103 poses independentes, ficou
ausente em uma e deixou duas dependentes do histórico; reuniu 1.435 chaves
sem conflito com outros componentes da mesma cor nesse conjunto. O gerador
de perfil `profile_from_sections` exige que a lista coincida com o catálogo
inteiro de poses, que todas estejam classificadas e que seções distintas não
partilhem uma chave de pixel. Ele recusou os catálogos locais incompletos.

A inspeção do atlas corrigiu uma identificação inicial: o componente vermelho
superior testado como “pena” acompanha o objeto segurado pelo personagem.
A pena do capacete precisa de outra semente. Uma tentativa com seu amarelo
claro e limiar reduzido classificou 49 poses, mas marcou também partes do
escudo e outros detalhes; essas propostas não são máscaras aceitas. O modelo
de vizinhança de cores, sozinho, não basta para reconhecer toda parte.

Com os grafos observados **10 → 11** e **21 → 22**, `rom_character_parts.py`
reconstruiu as **106/106** referências do Cavaleiro: 35.744 componentes,
113.623 pixels visíveis e nenhum pixel fora do suporte atual. As 104 poses
anteriormente renderizadas permaneceram idênticas no inventário; só os quadros
11/0 e 22/0 foram acrescentados, com 359 e 509 componentes. O inventário
privado registra o predecessor observado de cada um. Isso completa a entrada
para rotular as partes, sem tornar seus rótulos automaticamente corretos.

Uma segunda seção experimental partiu do amarelo do escudo na pose parada.
O detector selecionou **104** poses sem conflito de chave. A comparação com a
faixa vermelha mostrou que suas máscaras ficam a no máximo dois pixels de
distância nas caixas de componentes correspondentes (3 sobrepostas, 68 a um
pixel, 33 a dois). As duas poses restantes foram revisadas no atlas privado:
em 2/0, um único componente amarelo grande pertence ao escudo, que não mostra
a faixa vermelha; em 2/1, o amarelo visível pertence à pena, e o painel do
escudo não tem essa faixa. `rom_character_sections.py --pose-annotations`
aceita essas duas decisões em um arquivo privado, confere a ROM e a seção,
audita colisões de chave e registra as decisões no relatório. O resultado
ficou em **105 poses selecionadas, uma ausência, nenhuma ambiguidade,
dependência pendente ou colisão**. O gerador aceitou as faixas vermelha e
amarela juntas em um perfil `MQ3MCL02` local de teste, com a mesma cor para
ambas. Esse perfil não foi instalado nem ativado no launcher.
As duas faixas aparecem juntas em 104 poses; nas outras duas aparece uma ou
outra. Nenhuma referência do catálogo fica sem ambas.

A primeira triagem da pena não produziu máscara aprovada. Depois de retirar o amarelo mapeado no
escudo, as 106 poses apresentam de zero a seis componentes conexos residuais
desse índice de paleta. Em algumas animações, a região principal da pena usa
outro tom; escolher o maior componente amarelo em toda pose deixaria pixels
sem pintura ou selecionaria detalhes alheios. O bastão, o corpo, as bordas do
escudo e as demais formas também permanecem pendentes.

`rom_character_sections.py --palette-index` agora permite agrupar vários tons
numa região candidata conexa de oito vizinhos. Uma semente vermelha na pose
parada foi inicialmente interpretada como pena, mas a revisão do atlas inteiro
mostrou que ela pertence à **esfera do bastão**. A pesquisa vermelha de 106
poses foi descartada como máscara da pena. O usuário também confirmou que o
vermelho à frente do bastão é distinto da pena. Essa correção impede que o
editor aplique a cor da pena à arma.

`--part-inventory` reaproveita uma decisão revisada somente nas poses cuja
imagem completa tem o mesmo SHA-256. O processo renderiza novamente cada pose
e verifica o hash antes de usar a decisão; as chaves dos pixels continuam
calculadas para cada pose. Para regiões com vários tons, o relatório só aceita
`complete: true` quando todas as poses tiverem uma decisão revisada.

A semente correta da **pena amarela** foi examinada nas 69 imagens distintas
das 106 poses reconstruídas. Após separar a faixa amarela já mapeada do
escudo, o maior componente dourado residual representou a pena em cada imagem
revisada. As anotações privadas de referência, propagadas apenas entre imagens
idênticas, selecionaram **106/106 poses**, sem ausência, ambiguidade, estado
herdado pendente ou colisão de chave. A pena inclui os índices de paleta 10 e
11, para que seus dois tons possam receber a mesma cor. Junto das faixas
vermelha e amarela do escudo, o gerador aceitou um perfil `MQ3MCL02` privado,
somente em memória, com **52.154 bytes** e sem interseção entre os três setores.
Esse experimento ainda não verifica o comportamento no jogo nem as outras
partes do Cavaleiro.

### Rastreamento genérico de regiões

As anotações de 69 imagens foram usadas como **referência de comparação**, não
como o mecanismo planejado de edição. `tools/rom_character_region_tracking.py`
extrai regiões conectadas de vários tons, descreve posição e tamanho em relação
à silhueta, distribuição de cores, forma e cores vizinhas, e atribui os nomes
em conjunto. Cada região só pode receber um nome. A ferramenta
`tools/rom_character_region_survey.py` produz propostas privadas para qualquer
forma e conjunto de setores clicados; sua saída é explicitamente não verificada
e não pode ser instalada diretamente como perfil. `--auto-shades` sugere tons
vizinhos da paleta OBJ por proximidade de matiz e saturação; no Cavaleiro,
partiu do amarelo clicado e reuniu os índices 10 e 11. A saída foi idêntica à
gerada com esses dois índices informados manualmente. A sugestão de tons ainda
precisa de revisão em outras paletas.

Com apenas dois cliques na pose 0/0, um na pena e outro no escudo, a atribuição
conjunta escolheu as duas regiões corretas nas **105 poses restantes** do
Cavaleiro, inclusive a única pose em que a faixa amarela do escudo está
ausente. Em todas elas, as chaves da pena coincidiram exatamente com a máscara
revisada; as chaves do tom claro do escudo também coincidiram após filtrar esse
tom na região prevista. O catálogo gerado contém 106 propostas, zero colisão
de chaves e estado `verified: false`. A medição é restrita a esses dois setores
e a esta forma; outras partes, formas, variações de paleta e estados em jogo
continuam pendentes de testes diferenciais. A regra de identificação de forma
do runtime reconheceu **Cavaleiro em 106/106** estados OBJ reconstruídos; essa
auditoria usa as mesmas impressões digitais do catálogo e ainda requer
validação direta no executável. A substituição por chave de pixel muda somente
o valor de cor renderizado, mantendo geometria, espelhamento e transparência.
Um teste sintético do runtime confirma que dois tons da mesma região recebem
uma cor uniforme e que o detalhe vizinho e o pixel transparente não mudam.

#### Ausência de partes e segunda família de cores

O teste seguinte usou duas sementes vermelhas na pose parada: faixa do escudo
e esfera do bastão. A primeira versão do rastreador reproduziu a máscara
revisada do escudo em **87/106** poses. Nas demais, a esfera estava ausente ou
em outra posição; a atribuição forçada deslocava o nome do escudo para um
componente vermelho do corpo. Acrescentar a proporção própria da região
(largura/altura), sem regra específica para arma ou personagem, elevou a
correspondência da faixa do escudo a **106/106** poses. A pesquisa de tons da
paleta agrupou automaticamente os índices vermelhos 2, 3 e 4.

Uma penalidade fixa para declarar a esfera ausente, testada com custos 2,5,
3,0 e 3,5, não melhorou a comparação do escudo e produziu conflitos de chave;
essa abordagem não foi adotada. A ferramenta agora pode comparar as regiões
previstas entre poses e marcar para revisão as que não se ligam à semente por
semelhança suficiente, sem afirmar que a parte desapareceu. Numa revisão visual
privada de 48 referências de poses (18 com a esfera ausente e 30 com a esfera
presente), uma distância de ligação experimental de 1,5 marcou **17 das 18
ausências** para revisão; a outra já não tinha candidato. Também marcou **2
das 30 presenças**. Nenhuma das ausências revisadas ficou como proposta sem
alerta. Essa triagem ainda precisa de calibração e de validação em outras
formas; não autoriza pintar automaticamente a esfera em todas as poses.

#### Verificação em outra forma

O mesmo rastreador foi aplicado ao Mágico, com dois cliques vermelhos na pose
parada, um no alto do chapéu e outro na roupa. A paleta local sugeriu os mesmos
três índices vermelhos, mas a geometria não se comporta como no Cavaleiro:
alguns quadros juntam regiões da mesma família de cor, outros exibem uma
região vermelha distante do personagem. Das 78 referências dessa forma, 77
puderam ser reconstruídas sem estado gráfico anterior; a outra continua
marcada como dependente de uma transição não observada. As 77 referências
reconstruídas contêm 65 imagens distintas, que delimitam o volume de revisão
visual independente nessa forma. A primeira atribuição
forçada gerou 183 chaves de pixel usadas tanto por um setor proposto quanto
por uma região não selecionada. Nenhuma dessas propostas pode virar regra de
cor estática com segurança.
Em duas poses examinadas, as quatro regiões vermelhas da pose parada se tornam
uma só região conexa de 405 ou 389 pixels, distribuída por 7 ou 6 objetos
OAM visíveis, respectivamente. Uma medição anterior confundiu índices de tile
com índices de objeto e contou incorretamente 16 ou 15; esses números foram
descartados. Os limites de OAM ajudam a examinar a fusão, mas não bastam para
separar semanticamente a roupa e o chapéu: cada parte também atravessa vários
objetos na pose parada, e objetos podem conter pixels de regiões distintas.
Usar apenas os pixels das outras cores para normalizar a posição do corpo foi
testado como alternativa; não mudou nenhuma máscara proposta para o Mágico e
manteve os 183 conflitos, portanto não foi adotado.
Separar pela conexão de quatro vizinhos também não resolve as duas fusões:
elas continuam com 405 e 389 pixels numa única região. Separar por objeto OAM,
cor e conexão produz entre 96 e 131 fragmentos vermelhos nas poses examinadas,
pequenos demais para representar diretamente um setor. Como controle, uma
auditoria das 106 poses do Cavaleiro encontrou 1.725 fragmentos OAM/cor nos
dois tons dourados e nenhum fragmento misturando as duas máscaras revisadas ou
uma máscara revisada com pixels de fora. Assim, esses limites são candidatos
úteis para montar setores, mas ainda falta associar os fragmentos entre poses.
Uma auditoria adicional da faixa vermelha revisada do escudo nas mesmas 106
poses encontrou 43 combinações distintas de índices OAM e 51 combinações de
índices de tile para o setor. Mesmo escolhendo os índices separadamente em
cada pose, pintar toda a cor vermelha nesses objetos atingiria 43 pixels fora
do setor em 7 poses; pelos tiles, 11 pixels em 3 poses. Ao tentar reutilizar
um endereço `(tile, pixel)` em todas as poses, 590 das 946 chaves selecionadas
também nomeariam pixels vermelhos externos. Acrescentar o índice OAM à chave
ainda deixa 212 colisões entre 1.959 chaves selecionadas. Portanto, índices
OAM e posições na VRAM são pistas de localização, não identificadores estáveis
da parte. A chave de conteúdo do tile e pixel local continua sendo a unidade
de aplicação depois de a máscara semântica ser verificada.

`rom_character_region_survey.py` agora indica, em cada proposta afetada, se a
chave de origem também aparece fora do setor. Também marca ambos os setores
quando há menos regiões candidatas do que nomes, pois uma parte pode estar
ausente **ou** fundida com outra. Uma terceira checagem marca atribuições
conjuntas que precisaram dar a um setor uma região mais parecida com outro
setor. No levantamento do Mágico, 37 propostas do chapéu e 4 da roupa
receberam algum alerta, com 183 chaves conflitantes ao todo. Essas condições
podem se sobrepor na mesma proposta.
Uma distância de ligação experimental de 1,5, útil para a esfera do bastão no
Cavaleiro, marcaria 71 propostas do chapéu e 21 da roupa. Isso mostra que esse
limiar não pode ser aplicado indistintamente às formas. Alertas identificam
incerteza, mas a ausência de alerta não valida semanticamente uma máscara.
O relatório também mede o reuso exato das chaves de pixel dos setores clicados
na pose inicial. No Mágico, nem o chapéu nem a roupa tiveram uma chave dessas
em qualquer das outras 76 poses reconstruídas. No Cavaleiro, o setor vermelho
do escudo teve 84 amostras correspondentes em 3 das 105 poses restantes; a
esfera do bastão não teve nenhuma. Há reuso entre alguns quadros consecutivos
do Mágico (29 de 56 pares), porém não há uma ponte exata partindo da pose
parada. A identidade de tile sozinha não propaga a edição. Um reuso eventual
também não prova identidade semântica: a auditoria de conflitos continua
obrigatória.

Um experimento de rastreamento que substituía a referência da pose parada pela
região do quadro anterior falhou no controle revisado: a pena dourada do
Cavaleiro caiu de 106/106 para 95/106 máscaras exatas, com 53 chaves extras e
355 ausentes. A seleção por pose parada foi preservada. A opção
`--temporal-audit` agora compara as duas propostas sem trocar a máscara; quando
divergem, marca o quadro para revisão. No mesmo controle, pena e escudo
continuaram exatos em 106/106 poses cada, com uma divergência temporal extra
na pena. Nas propostas claras do Mágico, a auditoria sinalizou 21, 16, 24 e 9
divergências temporais para quatro regiões com nomes então provisórios
(capa superior, capa inferior, luva e cabeça), depois corrigidos visualmente;
persistem 95 chaves conflitantes. Esses números priorizam revisão, não
validam nem recolorem os setores.

`--part` permite agrupar duas regiões de referência desconectadas sob um
mesmo nome, mas esse recurso exige que ambas pertençam visualmente à mesma
parte. A primeira tentativa no Mágico chamou quatro componentes claros da
pose parada de capa superior, capa inferior, luva e cabeça. A inspeção
ampliada da pose parada mostrou que **esses nomes não descrevem as regiões
clicadas**: a primeira está na mão estendida e a última no adorno do chapéu.
Portanto, o agrupamento das duas primeiras como “capa” e as conclusões
semânticas derivadas dele foram invalidados. Os números históricos de 94
chaves conflitantes, 63 chaves contrariadas por exclusões e 26 propostas
alertadas descrevem apenas esse experimento mal rotulado; não são evidência
de colisão real entre partes do personagem. Uma das duas exclusões visuais
era também inadequada: ela excluía a mão de uma referência chamada “capa”,
embora a própria referência estivesse na mão. O arquivo privado anterior
não deve ser usado como verdade de referência.

O inventário geométrico permanece útil: as 77 poses reconstruídas contêm 946
componentes claros, divididos em 580 grupos ligados por reuso exato de pixel
de tile. Os quatro componentes clicados na pose parada ficam em grupos
isolados, sem alcançar outras poses. A auditoria de fontes precisa ser refeita
com nomes visualmente revisados antes de qualquer perfil. `--negative-annotations`
continua disponível para registrar exclusões realmente verificadas, com hash
da ROM e forma; não atribui nomes automaticamente.

Uma normalização geométrica opcional, `--actor-anchor-shade`, usa o maior
componente conexo dos índices informados como referência de posição e escala.
O experimento com três tons vermelhos da roupa teve âncora nas 77 poses, mas
foi avaliado contra os rótulos inválidos acima; por isso, a variação de 94
para 81 conflitos não demonstra ganho semântico. O ajuste de peso da borda
preservou 106/106 máscaras revisadas do Cavaleiro quando passou de 0,5 a 1,0,
mas os alertas do Mágico continuaram ligados aos mesmos rótulos inválidos.
Pesos maiores perderam uma máscara do Cavaleiro ou aumentaram conflitos. O
contexto direcional da borda foi calculado para comparação, mas seus pesos
experimentais também perderam uma máscara do Cavaleiro. Essas opções não foram
aplicadas à geração de perfil ou ao runtime.

O levantamento aceita também `--positive-annotations`, com cliques privados
revisados que **avaliam** uma proposta sem forçar sua atribuição. Depois de
renomear provisoriamente a região inicial da mão como `glove` e a do adorno do
chapéu como `hat_trim`, duas poses visualmente revisadas da mão produziram um
acerto e uma falha de correspondência: em uma delas, o rastreador escolheu
outra região e deixou a mão correta sem rótulo. Uma exclusão visual do
elemento carregado em relação ao adorno do chapéu sinalizou 13 propostas e
29 chaves. O relatório corrigido ainda contém 95 chaves conflitantes, das
quais 35 aparecem em propostas de duas partes nomeadas; esses números exigem
revisão das próprias propostas e não autorizam edição em jogo. A pose
dependente de estado gráfico anterior permanece fora desse levantamento.

`--constrain-positive-annotations` testa uma atribuição conjunta que fixa
apenas componentes clicados e revisados; os outros setores continuam passando
pelo mesmo algoritmo. Três cliques privados na mão estendida, em duas poses
de animação distintas, fizeram os três controles positivos coincidirem por
construção. Uma
única pose antes atribuía essa mão à região provisória `cape_tail`; ao fixar
o componente correto como `glove`, as 35 chaves atribuídas a ambas as partes
deixaram de colidir. Restaram 60 chaves selecionadas em algumas poses e sem
rótulo em outras, além de 29 chaves da exclusão do elemento carregado em
relação ao adorno do chapéu. Isso confirma uma falha concreta de atribuição
na pose corrigida, sem provar a cobertura das demais poses. As âncoras ficam
em arquivo privado; o algoritmo e o runtime não contêm IDs de animação nem
gráficos do jogo.

O próximo passo é separar genericamente regiões que se tocam, usando limites
de objetos OAM, vizinhança e continuidade de quadros como evidência, e auditar
o reuso de cada chave de tile antes de gerar regras. Se uma mesma chave
corresponder a partes diferentes em contextos distintos, o formato de regra
precisará incluir contexto de pose/objeto em vez de substituir a chave
globalmente. Essa decisão depende de comparações diferenciais e de medição
de custo no runtime; o editor por setores continua bloqueado até lá.
O levantamento agora grava as chaves propostas separadas por índice de paleta.
`tools/rom_character_region_diff.py` compara esses conjuntos com máscaras
revisadas locais e informa poses exatas, ausências e chaves extras/faltantes,
sem imprimir os fingerprints. No Cavaleiro, os três controles disponíveis
passaram em **106/106** poses cada: vermelho do escudo, dourado da pena e
dourado do escudo, incluindo as ausências revisadas. A comparação é
reproduzível sobre o atlas reconstruído, mas não substitui uma referência
independente de framebuffer do mGBA ou a validação em jogo.

Para permitir referências para **escudo, bastão, corpo e demais partes**,
`tools/rom_character_parts.py` inventariou cada componente visível por cor,
objeto OAM e conexão local. Nas quatro formas de Mickey, as 470 poses
reconstruíveis somaram 147.694 componentes e 404.036 amostras de pixels OBJ;
nenhuma amostra ficou fora dos tiles e da paleta suportados pelo protótipo.
`tools/rom_character_part_assignments.py` associa esses componentes a nomes
de partes e audita pixels sem rótulo, estados herdados e chaves de origem
reutilizadas em partes diferentes. O primeiro vínculo privado da faixa
vermelha do escudo atribuiu 262 componentes e 3.680 amostras visíveis, sem
componentes cortados ou conflito de chave. Isso **não** rotula o escudo todo:
as demais cores do escudo e todas as outras partes seguem pendentes. O
inventário, as atribuições e as imagens de inspeção ficam em `build-*`.

O formato de atribuições mantém o nome da parte separado do índice de cor.
Assim, uma edição pode escolher o tom de paleta dentro de `shield`, `staff`
ou `body` e manter outro uso do mesmo tom inalterado. A função
`profile_from_part_assignments` só gera `MQ3MCL02` se o inventário coincidir
com todas as poses da ROM, todas as partes estiverem rotuladas, nenhum pixel
estiver fora do suporte do runtime e não houver conflito entre partes. Um
teste sintético confirmou a troca de um tom da mesma parte em duas poses; o
catálogo privado real foi recusado porque ainda tem partes e estados sem
mapeamento. O primeiro rascunho local do Cavaleiro contém os nomes `shield`,
`staff`, `plume` e `body`, mas apenas 264 de 34.876 componentes estão
rotulados; isso não representa cobertura funcional.

A função agora aceita uma cor por `(forma, parte)`. Isso atribui **exatamente a
mesma cor** a todos os índices de paleta rotulados naquela parte, inclusive
tons escurecidos em outros quadros. O teste sintético cobre duas tonalidades da
mesma parte em poses diferentes e confirma que outra parte com o mesmo índice
de paleta não muda. O modo anterior por `(forma, parte, índice)` continua
disponível; misturar os dois modos na mesma parte é rejeitado. Contorno e
detalhes que devam conservar outra cor precisam ser rotulados como partes ou
regiões próprias. O editor instalado ainda usa o perfil global de paleta: a
edição uniforme por parte só poderá ser habilitada depois do mapeamento.

`rom_character_part_assignments.py --proposals-out` registra separadamente
sugestões de rótulos por identidade exata de pixels de tiles. Nenhuma sugestão
conta como rótulo verificado. Com as 264 atribuições iniciais do Cavaleiro,
esse método sugeriu **zero** dos 34.612 componentes restantes: 66 têm origem
reutilizada por componentes diferentes e 34.546 não têm todas as chaves
conhecidas. Isso confirma que a identidade exata sozinha não propaga as partes
para as poses novas; correspondência espacial e validação independente ainda
são necessárias. Os resultados permanecem somente no diretório privado.

O inventário privado também registra SHA-256 da imagem visível e da máscara
espacial de cada componente. `--pose-proposals-out` sugere o mesmo rótulo
apenas quando **a pose inteira** e **a máscara do componente** coincidem; a
origem do tile pode ser diferente. No atlas local completo, as 264 atribuições
iniciais do Cavaleiro já cobriam todos os componentes dessas poses repetidas,
portanto o segundo método também sugeriu zero rótulos novos. Ele reduz
retrabalho depois que mais partes forem identificadas, mas não resolve as
poses visualmente distintas nem autoriza um perfil parcial.

O inventário também pode comparar a silhueta (canal alfa) quando uma sombra
troca as cores sem alterar a forma. Com as atribuições iniciais do Cavaleiro,
esse critério ainda sugeriu zero componentes novos: a máscara local das partes
conhecidas muda junto das poses disponíveis. Assim, nem igualdade da imagem,
nem da silhueta, nem do tile de origem resolve a correspondência geral.

Os rótulos iniciais do Cavaleiro ocupam objetos OBJ distintos nas amostras
parada e andando. Isso torna o objeto um filtro útil para candidatos, mas não
uma parte inteira: nos 264 grupos objeto/pose que já contêm um componente
rotulado, há outros 9.626 componentes sem rótulo. Pintar o objeto completo
nesse estágio atingiria regiões não verificadas. A seleção precisa continuar
no nível das regiões visíveis e da proveniência dos pixels.

O gerador `tools/rom_character_atlas.py` organizou as quatro formas de Mickey
em um atlas privado: 470 das 492 referências de quadros foram reconstruídas
com o próprio script (130 Base, 104 Cavaleiro, 77 Mágico e 159 Alpinista).
Essas imagens correspondem a 337 imagens distintas; quadros repetidos ainda
contam como referências separadas. As 22 referências restantes são marcadas
como dependentes de estado gráfico anterior e não recebem imagem inventada.
Uma medição adicional tomou uma pose parada identificada em captura para
cada forma e procurou as mesmas chaves de pixel de tile nas poses
reconstruíveis. Elas cobriram apenas 1,58% dos pixels OBJ visíveis da Base,
1,30% do Cavaleiro, 1,44% do Mágico e 5,32% do Alpinista. Esses números são
de pixels visíveis de todas as cores, não da região que o usuário escolherá.
Eles demonstram que copiar as chaves da pose parada, sem estabelecer a
correspondência das partes nas demais poses, não implementa a propagação.
Nenhuma das sete capturas F8 usadas na comparação diferencial contém uma
dessas referências dependentes. Os contatos e manifestos gerados permanecem
em `build-*`, ignorado pelo Git. Exemplo de geração local:

```powershell
python tools/rom_character_atlas.py --rom ROM_LOCAL.gba --graphics-index build-character-catalog/rom-graphics-index.json --pose-catalog build-character-catalog/rom-character-poses.json --capture 2 BASE.bin --capture 3 CAVALEIRO.bin --capture 4 MAGICO.bin --capture 5 ALPINISTA.bin --out build-character-catalog/atlas-mickey
```

Os deslocamentos de quadros já observados dentro dos bancos têm intervalos
variáveis. A enumeração integral depende dos descritores de animação; dividir
o banco em quadros de tamanho fixo produziria poses incorretas.

## Experimento local: roupa do Mágico em cor única

A roupa vermelha e o chapéu podem ser tratados como uma única região de cor
para este protótipo. Na inspeção local dos quadros reconstruíveis do Mágico,
os índices OBJ 4bpp brutos 1, 2 e 3 correspondem aos vermelhos da roupa e do
chapéu; a capa branca/cinza usa outros tons e permanece separada. Os efeitos
vermelhos ficam com suas cores originais. Essa classificação depende da
inspeção do material local e não é uma regra genérica para outras formas.

`tools/rom_character_uniform.py` gera as regras de pixel de tile a partir do
banco da ROM fornecida pelo usuário, sem gravar gráficos ou assinaturas no
repositório. Pode gerar `mickey-uniform-section.json` para o editor local e
preservar outras edições de um perfil local `MQ3MCL01` ou `MQ3MCL02` com
`--palette-profile`. O catálogo e a captura devem ter o mesmo
hash da ROM. Com `--pose-catalog` e `--audit-capture`, a ferramenta exige uma
única correspondência OAM do personagem em cada quadro da forma, e bloqueia
a gravação se a regra atingir outro OBJ ou deixar um pixel da cor selecionada
do personagem sem cobertura.

Na captura F8 local examinada, os 120 quadros foram identificados e tiveram
correspondência OAM única: 33.567 pixels OBJ visíveis do personagem foram
selecionados, zero de outros objetos e zero pixels dos índices selecionados
ficaram sem regra. O perfil privado contém 14.018 chaves de pixel de origem
em 740 tiles. Isso é evidência para essa captura, não validação de todas as
transições, efeitos ou condições de jogo. O perfil demonstrativo usa uma cor
arbitrária e não foi instalado no jogo do usuário.

Exemplo de auditoria e geração local, com arquivos privados em `build-*`:

```powershell
python tools/rom_character_uniform.py --rom ROM_LOCAL.gba --graphics-index build-character-catalog/rom-graphics-index.json --catalog build-character-catalog/mickey-form-fingerprints-rom.json --pose-catalog build-character-catalog/rom-character-poses.json --audit-capture CAPTURA_LOCAL.bin --form magician --palette-index 1 --palette-index 2 --palette-index 3 --color 00CC55 --section-name "Roupa e chapéu" --section-out build-character-catalog/mickey-uniform-section.json --out build-character-catalog/magician-uniform-demo.dat
```

O editor local lê esse arquivo privado e oferece a cor uniforme na pose
parada do Mágico. `tools/rom_character_apply_section.py` aplica outra cor ao
mesmo catálogo sem reler a ROM, preservando as demais edições. Ainda falta
validar visualmente a saída composta do jogo em Windows/Vulkan e medir o
custo real. As demais partes e Donald continuam exigindo identificação
semântica independente, sobretudo quando duas partes compartilham o mesmo
índice de paleta.

## Etapas

1. Criar um scanner local de ROM que encontre os bancos delimitados por
   tamanho e confira seus limites, referências e SHA-256 da revisão suportada.
   Cruzar sequências de tiles com as capturas existentes e identificar os oito
   bancos sem salvar os bytes do jogo no código. **Bancos e limites dos blocos
   identificados; nomes de três formas de Donald ainda pendentes.**
2. Descobrir os descritores que selecionam gráficos, OAM, paleta, duração e
   transições. Seguir as referências estáticas e, se necessário, adicionar um
   trace opcional e local das cópias ROM→VRAM e das alterações de OAM. O trace
   serve para validar a interpretação das tabelas, não para depender de o
   usuário executar cada animação. **Duração, pares gráficos e estrutura dos
   descritores OAM catalogados; efeitos completos dos comandos de controle,
   paletas e saída visual ainda pendentes.**
3. Percorrer o grafo completo dos scripts de animação. Enumerar todas as poses,
   variantes de direção, inversões, transformações e formas referenciadas;
   registrar referências inválidas, duplicatas e quadros inacessíveis. Gerar
   imagens e máscaras apenas em uma pasta `build-*` ignorada pelo Git.
4. Reconstruir cada quadro com as regras genéricas de OBJ do GBA e comparar
   sequências conhecidas com F8 e, quando houver estado inicial equivalente,
   com a referência mGBA. Usar dados sintéticos nos testes versionados.
5. Implementar a seleção de setor na pose parada. Propagar essa região pelas
   sequências usando correspondência genérica de regiões e atribuição conjunta
   dos setores. Usar tiles de origem, vizinhança, forma e continuidade entre
   quadros como evidências, auditar colisões e revisar apenas propostas
   incertas. Não aplicar uma mudança onde o setor não foi identificado com
   segurança.
6. Só integrar o perfil ao runtime e ao launcher quando todas as poses
   alcançáveis estiverem enumeradas e as máscaras de cada setor escolhido
   tiverem cobertura verificada. O teste de regressão deve demonstrar que a
   região editada muda e que regiões com a mesma cor, como escudo e pena,
   permanecem independentes.

## Critério de conclusão

O scanner precisa alcançar todas as referências de animação das oito formas,
com lista de quadros e resultados diferenciais reproduzíveis. O editor precisa
mostrar a pose parada, gravar a edição por setor e verificar a aplicação em
todos os quadros catalogados. O jogo sem perfil deve produzir a mesma saída de
antes. A validação local no Windows deve confirmar o comportamento em jogo e
o custo por quadro; sem essas evidências, a cobertura permanece pendente.
