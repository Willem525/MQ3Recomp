# Customização local de cores de Mickey

**Estado 0.1.2:** as quatro formas de Mickey aceitam edição por índice de
paleta; as de Donald continuam bloqueadas. A ordem é Base, Cavaleiro,
Alpinista, Mágico. Todos os pixels opacos das quatro prévias paradas podem
ser selecionados. A cor de um índice compartilhado pode mudar outras partes
ou efeitos, e nem todas as animações foram verificadas. A edição precisa por
setor ainda é experimental em catálogos privados locais: três regiões
auditadas do Cavaleiro (vermelho e dourado do escudo, dourado da pena) e uma
região da roupa e do chapéu do Mágico. A proposta para completar o mapeamento está em
[mapeamento-personagens.md](mapeamento-personagens.md).

A auditoria de 106 poses do Cavaleiro classifica as máscaras selecionadas
nessas poses, mas não comprova que todas as tonalidades e estados vistos em
gameplay estejam cobertos. A expansão experimental da sombra da pena elevou
os setores disponíveis na prévia de 129 para 159 dos 1.169 pixels opacos do
Cavaleiro; no Mágico, a roupa e o chapéu ocupam 25 de 816. Os demais pixels
opacos da pose parada podem receber cor por paleta, sem garantia de separar
partes de cor igual. A separação completa ainda não foi atingida.

`tools/rom_character_section_shades.py` acrescenta tons adjacentes somente
quando a chave de origem nunca aparece fora da região proposta em nenhuma
pose reconstruída. A sombra da pena acrescentou 1.667 chaves, sem colisão com
o escudo nem vazamento nas 106 poses ou em duas capturas F8 antigas (120
quadros cada). Um perfil local preservou todas as cores anteriores e foi
carregado pelo C++. O relato ingame de uma pena que recupera o dourado ainda
precisa de validação; essa expansão não deve ser chamada de correção desse
relato até que o movimento seja reproduzido e comparado.

`tools/rom_character_capture_gaps.py` compara regras de um setor revisado com
capturas F8 e relata apenas contagens e números de quadros. Nas duas capturas
antigas do Cavaleiro (120 quadros cada, com correspondência OBJ única em todos),
a regra anterior deixou 3.600 e 2.503 pixels de sombra adjacentes à pena sem
regra. A extensão local reduziu essa contagem a zero nas mesmas capturas. A
ferramenta sinaliza candidatos por proximidade; zero candidatos nessas duas
sessões não prova cobertura de toda a jogatina nem identifica o quadro relatado
pelo usuário.

A capa clara do Mágico foi examinada separadamente na pose parada: 70 pixels
visíveis pertencem a dois componentes claros da região, mas as mesmas chaves
de tile não reaparecem nas outras 77 poses reconstruídas sem estado anterior.
Os números de objeto OAM também mudam entre poses. Um rastreador geométrico
gerou propostas para essas poses, porém encontrou 95 chaves de origem em
conflito e uma pose ainda depende do estado gráfico anterior. Essas propostas
permanecem privadas e não geram regras de recoloração.

A revisão de setor agora aceita `select_many` no catálogo privado para incluir
mais de um componente desconectado da mesma parte numa pose. O teste sintético
confirma a união e rejeita cliques repetidos no mesmo componente ou chaves
reutilizadas fora dele. Na pose parada do Mágico, dois cliques na capa clara
selecionaram 70 chaves de origem. O perfil não foi gerado: restam 76 poses sem
revisão e uma referência que depende de gráficos anteriores. O encoder rejeitou
esse levantamento incompleto.

O runtime em desenvolvimento também aceita o formato local `MQ3MCL02`, com
regras de cor por pixel de tile. O carregador mantém compatibilidade com
`MQ3MCL01` e rejeita regras sobrepostas. O teste sintético confirma que um
pixel pode mudar sem alterar o vizinho de mesma paleta, inclusive com OBJ
espelhado nas duas direções e tiles na segunda linha. Ao editar uma seção
auditada, o launcher grava `MQ3MCL02` e preserva as outras edições do perfil.
Uma antiga edição global
dos mesmos índices de paleta pode coexistir com a edição de seção; o setor
revisado prevalece no runtime, e a paleta fornece a alternativa nos outros
pixels. Essa alternativa pode recolorir efeitos que compartilhem a paleta.
Nenhuma mudança de formato
é necessária para saves do jogo.

O mapeamento em desenvolvimento distingue **parte** (por exemplo, escudo,
bastão ou corpo) de **região de cor** dentro dela. O inventário privado de
componentes registra de quais pixels de origem cada pose é composta; uma
atribuição liga componentes a nomes de partes. Uma troca de cor deve usar a
região escolhida dentro da parte, em todas as poses correspondentes. A
opção de cor uniforme para uma parte substitui também os tons escurecidos
daquela parte pela mesma cor RGB555. Contornos ou detalhes que devam preservar
outro tom exigem referências separadas. Essa opção ainda depende de um atlas
semântico completo e verificado antes de aparecer no launcher.
A auditoria bloqueia perfis com poses faltantes, componentes sem rótulo ou
pixels de origem atribuídos a partes conflitantes. Ainda faltam atribuições
semânticas e os estados gráficos herdados antes de expor esse fluxo no
launcher.
O gerador experimental aceita uma edição na forma `(forma, parte, tom de
paleta)` e só escreve regras `MQ3MCL02` quando o catálogo local inteiro dessa
forma passa na auditoria. O catálogo real atual é recusado por essa trava.

Em um microbenchmark sintético de 16 objetos 16×16 e 1.000 quadros, três
execuções do renderizador nesta revisão levaram 32,22–36,53 µs/quadro sem
perfil, 48,50–57,00 µs/quadro com o perfil de paleta e 66,33–76,84
µs/quadro com uma regra de tile por setor. A medição mostra custo adicional
nesse cenário de teste; não usa o perfil real de 740 tiles, não representa
frametime de gameplay nem valida desempenho em Vulkan.

Ao clicar em **Customizar Personagens** pela primeira vez, o launcher gera
`mq3_character_catalog.zip` da ROM selecionada na pasta em que o instalador já
o instalou (`%LOCALAPPDATA%\Programs\MQ3 Recomp` na instalação padrão). As
quatro paletas iniciais autorizadas pelo usuário ficam embutidas no launcher;
as imagens e as assinaturas de tiles são calculadas da ROM no computador do
jogador. O ZIP local não entra no Git ou na release. Um catálogo privado
anterior ao lado da compilação do jogo ainda pode ser lido. Catálogos privados
com seções mapeadas usam regras por tile, que prevalecem sobre a paleta nas
regiões correspondentes. A ausência do catálogo não impede iniciar ou jogar
sem customização.

**Salvar cores** grava `mq3_mickey_colors.dat` ao lado do jogo. O launcher
carrega esse arquivo ao iniciar o runtime, sem recompilar após cada alteração;
é necessário reiniciar o jogo. O botão **Limpar customização existente** pede
confirmação de perda definitiva antes de remover somente o perfil ativo. O
runtime sem perfil conserva a renderização original. O teste local confirmou
salvamento do arquivo separado, carregamento pelo C++ e aplicação visual do
Mágico e de parte do Cavaleiro; foi relatada uma animação em que o dourado da
pena do Cavaleiro reaparece. A causa ainda está em investigação diferencial.

O editor mostra somente a pose parada de cada forma. O manifesto local define
`default_pose` com o índice zero-based dessa pose; quando o campo está
ausente, a primeira pose é usada. As regras de setor usam pixels de origem
das demais poses, sem editar cada quadro manualmente.

## Falhas conhecidas desta prévia

- Um clique fora dos setores revisados muda o índice de paleta compartilhado.
  Outras partes do personagem ou efeitos com o mesmo índice podem mudar junto.
- Uma animação ou tonalidade ainda não coberta pode aparecer com a cor original.
  O relato anterior sobre a pena do Cavaleiro permanece em validação.
- A geração do catálogo precisa da ROM BMQE compatível e de permissão de
  escrita na pasta do launcher. Uma falha nessa etapa não impede jogar sem
  customização.

O runtime registra os últimos 120 quadros em `logs/f8_video_*.bin` quando F8 é
pressionado. Para inspecionar os OBJ observados, use:

```powershell
python tools/character_frames.py logs/f8_video_EXEMPLO.bin --inspect --region 60 40 90 110
```

Após conferir a região e o banco OBJ do personagem, exporte cada forma para
um diretório privado ignorado pelo Git:

```powershell
python tools/character_frames.py logs/f8_video_EXEMPLO.bin --region 60 40 90 110 --palette-banks 0 --character Mickey --form base --out build-character-catalog/mickey-base-intro
```

Repita para as demais formas, usando `armor1`, `armor2` e `armor3` e os nomes
dos diretórios acima. Quando houver mais de uma captura para a mesma forma,
passe todos os BINs no mesmo comando. Uma captura só contém os quadros que
foram efetivamente executados. Confira se a região não seleciona outro OBJ.

Gere então as assinaturas locais para distinguir as formas na VRAM. Para cobrir
tiles ainda não vistos em F8, gere primeiro o índice local dos bancos com
`tools/rom_character_banks.py --catalog build-character-catalog/rom-graphics-index.json`
e passe-o ao gerador de assinaturas:

```powershell
python tools/character_forms.py --rom ROM_LOCAL.gba --graphics-index build-character-catalog/rom-graphics-index.json --capture base BASE.bin --capture knight CAVALEIRO.bin --capture climber ALPINISTA_1.bin --capture climber ALPINISTA_2.bin --capture magician MAGICO.bin --out build-character-catalog/mickey-form-fingerprints.json
```

O catálogo e o perfil contêm dados derivados da ROM e das capturas. Mantenha-os
no computador do usuário em `build-*` ou fora do repositório; não os adicione
ao Git, a releases nem a artefatos compartilhados. O leitor de perfis verifica
o hash da ROM suportada, o formato, os limites e os índices de cor. A detecção
da forma requer uma assinatura observada e unívoca; sem ela, a renderização
permanece original naquele quadro.

## Validação diferencial e limites

`character_frames.py --reference-bmp ... --require-exact` compara os pixels
OBJ selecionados com o BMP F8 correspondente. A comparação ignora pixels
cobertos por outro OBJ, mas não elimina automaticamente oclusão por BG, janela
ou efeitos de mistura. As assinaturas foram verificadas em quadros separados
das mesmas capturas; isso não demonstra cobertura de toda a campanha. A
captura de movimento do Cavaleiro tem 46 poses visuais distintas. Com as
assinaturas só das capturas, 46/120 quadros dessa sessão ficaram sem forma
identificada; com os bancos completos da ROM, todos os 120 foram identificados.
Isso melhora a detecção da forma, mas a troca global de paleta continua sem
separar setores como escudo e pena. A inspeção local da pose parada do
Cavaleiro confirmou que o vermelho principal dessas duas partes usa o mesmo
índice de paleta em regiões desconectadas. Essa é a causa da alteração
conjunta no protótipo atual. A edição por setor depende do vínculo dos
blocos gráficos com OAM e scripts de animação. Esse vínculo já está catalogado
localmente; 22 referências de poses de Mickey também dependem de tiles
mantidos de uma animação anterior. Ainda falta determinar as transições
alcançáveis, atribuir e validar cada setor em todas as poses antes de
substituir o perfil global de paleta. O perfil atual permanece como protótipo
local e não fornece a garantia de separar escudo e pena durante o jogo.

Donald aparece bloqueado no editor desta etapa.
