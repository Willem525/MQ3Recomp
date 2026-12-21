# Magical Quest 3 Recompiler

Clean-room foundation for a static AOT recompilation project targeting Windows x64.
The project does not contain the game ROM or extracted game assets; users provide a
compatible ROM at runtime.

## Launcher para Windows x64 (v0.1)

1. Abra `mq3r.exe`. Na primeira compilação, selecione a ROM americana
   compatível (BMQE) e a pasta de destino.
2. Se a pasta já tiver uma compilação válida, **Jogar** pode reutilizá-la.
   Ao clicar em **Recompilar** nesse caso, confirme a troca da versão ativa.
   A barra dourada avança durante a compilação e fica cheia quando o jogo está pronto.
   A pasta selecionada recebe diretamente
   o módulo `mq3recomp_v<versão>.dll` e `SDL3-LICENSE.txt`. O launcher carrega
   a DLL em um processo separado quando você clica em **Jogar**.
   O arquivo `logs/log_comp_mq3.txt` é sobrescrito a cada recompilação.
   O arquivo `logs/log_data_mq3.txt` é sobrescrito a cada execução do jogo.
3. Clique em **Jogar**. Ao reabrir o launcher, os caminhos da instalação
   ativa já estarão preenchidos. **Jogar** usa essa instalação
   automaticamente. Em **Renderizador**, escolha Vulkan ou OpenGL
   antes de iniciar. A escolha é salva e não requer recompilação.
   **Limpar caminhos** desvincula a instalação sem apagar o jogo ou o save.
   Use **Recompilar** para atualizar ou trocar o destino.
   O próprio jogo salva o progresso em `MagicalQuest3.sav` na pasta escolhida.

O launcher incorpora os fontes do projeto, SDL3 3.2.0 e CMake 4.2.3 para Windows x64. A compilação local
requer Visual Studio 2022 Build Tools com **Desenvolvimento para Desktop com C++**,
MSVC x64 e Windows SDK. Em um terminal de desenvolvimento
x64 com Ninja disponível, o launcher usa Ninja. Fora desse terminal, o
CMake localiza o MSVC pelo gerador do Visual Studio. Depois da instalação, a pasta de
destino contém o runtime necessário para jogar. Mantenha a ROM no caminho registrado.

A instalação ativa é armazenada em `%LOCALAPPDATA%\mq3r\active.json`.
Para reconstruir o launcher a partir dos fontes, execute
`python launcher/package.py mq3r.exe --cmake-wheel cmake-4.2.3-py3-none-win_amd64.whl`
com Go 1.26 ou superior e `rsrc` no PATH. Obtenha a distribuição Windows x64
com `python -m pip download --no-deps --only-binary=:all: --platform win_amd64 cmake==4.2.3`. Instale o compilador de recursos com
`go install github.com/akavel/rsrc@v0.10.2`.

### Personalização visual

O launcher inclui o primeiro sprite de Mickey da folha fornecida como ícone
padrão. Ele aparece no executável e nas janelas do launcher e do jogo.
A interface é nativa do Windows e a recompilação chama o CMake diretamente.

### Versionamento

O desenvolvimento interno segue a série `0.77.x`. A compilação interna
`0.77.31` corresponde ao pacote de ajuste das abas entregue com o rótulo
`0.1.1`. A versão pública continua em `0.1`. Quando publicada, a próxima
release pública `0.1.1` reúne as mudanças acumuladas desde a `0.1`,
com foco em melhorias visuais no launcher e suporte ao remapeamento dos
botões do controle na aba **Controles**.

### Escala da janela

Em **Launcher**, abaixo da pasta de destino, selecione **1x** (720 × 480),
**2x** (1440 × 960) ou **Tela cheia** sem bordas, na resolução da área de
trabalho. A escolha é salva e aplicada ao abrir o jogo. A opção usa uma
janela comum sem bordas para alternar com outros aplicativos. Recompile
com a build interna `0.78.7` ou posterior para aplicar a mudança.

### Controles

Na aba **Controles**, clique no campo da ação desejada e pressione a tecla
ou o botão físico que quer usar. Pressione Esc para cancelar a captura de
teclado. Para configurar o controle, use o runtime da build interna
`0.77.34` ou posterior. Clique em **Salvar** para aplicar as preferências
na próxima vez que iniciar o jogo pelo launcher.

### Menu de pausa

Pressione **Esc** durante o jogo para pausar. O menu permite continuar,
ajustar o volume, reiniciar ou sair. Reiniciar e sair pedem confirmação.
**Esc** fica reservado para o menu e **F5** não reinicia o jogo.

## Milestones

### v0.1.0 — cartridge inspection
- External `.gba` loading, cartridge header and checksum validation.

### v0.2.0 — initial ARM/Thumb family decoder
- Initial recognition of ARM and Thumb instruction families and PC-relative branches.

### v0.3.0 — structured instruction decoding (in progress)
- ARM condition field, branch targets, BX register, SWI.
- ARM data-processing opcode, Rd/Rn/Rm/Rs, immediate rotation and shift metadata.
- ARM single/block/halfword transfer metadata, register lists, addressing bits.
- ARM multiply and swap operand metadata.
- Thumb immediate ALU, register ALU, shift, transfer, stack, push/pop and branch metadata.
- CTest cases for representative instruction encodings.

**Scope warning:** v0.3.0 is still a decoder foundation, not a complete validated
ARM7TDMI/Thumb disassembler. It does not execute instructions, perform static
control-flow recovery, generate x86-64 code, or make the game playable. Undefined,
unpredictable, reserved, and PC-special cases need further validation before a
translator may rely on this output.

## Build (Windows)

Requirements: Visual Studio 2022 Build Tools with C++ workload, CMake 3.24+, Ninja.

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

Run cartridge inspection:

```powershell
.\build\mq3recomp.exe "C:\path\to\your\Magical Quest 3.gba"
```

## Build (Linux development/test)

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

## ROM and asset policy

No ROM, extracted graphics, audio, or other copyrighted game assets are included in
this source tree or generated source archive. The user supplies the original ROM
separately at runtime.


## v0.3.0 verification record

Configured and built with CMake + Ninja using GCC 14.2 on Linux. The decoder test
suite passed after covering ARM branch/call conditions, data-processing operands,
rotated immediates, immediate shifts, single/block/halfword transfers, multiply,
SWI, and representative Thumb ALU, transfer, stack, and branch instructions.
The CLI was also run against the supplied BMQE ROM and reported its valid header
checksum and reset branch target `0x080000C0`.

This is not a Windows/MSVC validation and not a complete ARM7TDMI conformance suite.

### v0.4.0 — initial ARM control-flow discovery
- Worklist-based traversal from the GBA reset vector.
- Basic-block construction and direct/conditional branch edges.
- Call target plus return-continuation edges.
- Limited constant propagation for PC-relative ARM literal loads, resolving some `BX Rm` targets and the ARM/Thumb state bit.
- Bounds/alignment checks and configurable instruction/block caps.
- `--analyze-arm` CLI output with blocks, instructions, edges, and diagnostics.
- Synthetic tests for direct/conditional flow and analysis limits.

**Scope warning:** this is an initial ARM-state control-flow pass, not a complete
static recompiler. The narrow literal-load rule resolves only some indirect targets;
Thumb traversal, broader value analysis, code/data separation, and complete exception
semantics remain future work. No native x86-64 code is emitted in this milestone.

Build and test:

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
.\build\mq3recomp.exe --analyze-arm "C:\path\to\your\Magical Quest 3.gba"
```


### v0.4.0 verification record

Built with GCC 14.2, CMake, and Ninja on Linux. Both CTest targets passed, including
synthetic direct/conditional branch, bounds, instruction-cap, and literal-loaded BX
cases. Running `--analyze-arm` against the supplied 8 MiB BMQE ROM confirmed its
header checksum, reset target `0x080000C0`, and a literal-loaded `BX` at
`0x080000EC` resolving to `0x08000B1C` in Thumb state. The analyzer reports 2 ARM
blocks, 13 decoded instructions, 0 unrecognized instructions, and 2 edges.

This verification is Linux/GCC only; Windows/MSVC has not yet been tested. The Thumb
target is identified but not yet traversed.

### v0.5.0 — mixed ARM/Thumb control-flow traversal
- Unified worklist traversal tagged with ARM or Thumb execution state.
- ARM-to-Thumb and Thumb-to-ARM transitions through resolvable `BX Rm` pointers.
- Thumb 16-bit decoding during traversal, including conditional/unconditional branches,
  SWI, and paired Thumb `BL` decoding where the suffix is present.
- Thumb PC-relative literal-load constants and selected immediate `MOV` constants.
- Basic blocks now retain their ISA state; CLI accepts `--analyze` (the previous
  `--analyze-arm` spelling remains accepted for compatibility).
- Synthetic tests cover an ARM-to-Thumb transition and Thumb conditional control flow.

**Scope warning:** this remains conservative static discovery, not an execution engine
or a complete static recompiler. Register propagation is intentionally narrow; computed
pointers, most interworking sequences, exception handlers, code/data discrimination,
complete ARM7TDMI semantics, and native x86-64 emission are not implemented.

Build and test:

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
.\build\mq3recomp.exe --analyze "C:\path\to\your\Magical Quest 3.gba"
```

### v0.5.0 verification record
Built with GCC 14.2, CMake, and Ninja on Linux. Both CTest targets passed, including
synthetic ARM-to-Thumb and Thumb conditional-branch cases. The supplied BMQE ROM
analysis discovered 920 blocks, decoded 5,661 instructions, and recorded 1,305 CFG
edges. This is a static discovery result, not proof that every discovered byte is code.

### v0.6.0 — intra-block constant evaluation
- Evaluates a conservative subset of ARM data-processing operations (MOV, MVN, AND,
  EOR, SUB, RSB, ADD, ORR, BIC) when operands are known.
- Evaluates selected Thumb immediate/register ALU operations, shifts, MOV, ADD, SUB,
  NEG, MUL, and high-register MOV/ADD.
- Uses computed constants to resolve additional register-indirect branches when the
  target and ARM/Thumb state can be proven.
- Preserves register knowledge across supported instructions within a basic block;
  invalidates values when an instruction writes an unknown result.
- Reports resolved and unresolved indirect branch counts.
- Adds synthetic tests for computed ARM and Thumb branch targets.

**Scope warning:** this is intra-block constant evaluation, not full dataflow analysis.
It does not merge register states across CFG edges, model CPSR carry/condition flags,
track memory aliases or stack contents, distinguish all embedded data from code, or
emit native x86-64 instructions. Windows/MSVC validation remains outstanding.

### v0.6.0 verification record
Configured and built with GCC 14.2 using CMake + Ninja on Linux. Both CTest targets
passed, including computed ARM and Thumb indirect-branch cases. The supplied 8 MiB
BMQE ROM was analyzed successfully: 920 blocks, 5,661 decoded instructions, 1,305
CFG edges, 1 unrecognized instruction, 1 resolved indirect branch, and 95 unresolved
indirect branches. The totals are from this bounded static-discovery run and are not
a claim that every discovered byte is executable code.

### v0.7.0 — conservative inter-block constant propagation
- Adds a forward dataflow pass over the discovered mixed ARM/Thumb CFG.
- Carries known register constants over direct, conditional, and already-resolved
  indirect control-flow edges.
- At control-flow joins, retains a constant only when all reachable incoming paths
  agree; conflicting values become unknown.
- Reports dataflow iterations and the number of known register facts at block entries.
- Adds a synthetic test proving a literal-loaded constant crosses a direct branch.

**Scope warning:** this pass annotates facts on the existing graph; it does not yet
re-run discovery to decode newly resolved indirect targets. Calls and return-continuation
edges are excluded because call-clobber and ABI behavior are not modeled. CPSR flags,
memory aliases, stack values, complete code/data separation, and native x86-64 code
emission remain unimplemented.

Build and test:

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
.\build\mq3recomp.exe --analyze "C:\path\to\your\Magical Quest 3.gba"
```

### v0.7.0 verification record
Configured and built with GCC 14.2 using CMake + Ninja on Linux. Both CTest targets
passed (decoder and control-flow), including the new inter-block constant propagation
case. The supplied BMQE ROM was not present in this execution environment, so no new
ROM-wide counts are claimed for v0.7.0. MSVC/Windows validation remains outstanding.


## v0.8.0 — backend-neutral intermediate representation

This milestone adds a typed IR classification layer (`include/ir.hpp`, `src/ir.cpp`). It maps decoded ARM/Thumb instructions into backend-neutral operation classes while preserving the full source decode (raw encoding, address, ISA, operands, condition, and flow metadata). Unrecognized instructions remain as `Invalid` entries and are counted rather than silently discarded.

This is not an x86-64 code generator. Several operation classes remain broad semantic buckets; precise flag behavior, memory semantics, exceptions, and timing must be specified before native emission. The next milestone should refine per-op semantics and add a basic-block IR pipeline.

## v0.9.0 — CFG-to-IR lowering

- Adds `ir::lower_analysis`, converting the discovered mixed ARM/Thumb control-flow
  graph into an IR program containing ordered basic blocks and CFG edges.
- Preserves each block's GBA virtual address range, ARM/Thumb state, termination
  marker, and instruction order.
- Preserves edge source/target addresses and edge kinds. Endpoints intentionally remain
  source addresses, so unresolved or not-yet-decoded destinations are not fabricated
  into IR block identifiers.
- Carries analysis diagnostics and source instruction counters into the IR program;
  unrecognized instructions remain explicitly represented as `Invalid` operations.
- Keeps `lower_block` as a small convenience API for lowering a single instruction list.

**Scope warning:** this is structural CFG-to-IR lowering, not a semantic-complete IR
or native backend. The operation classes are still coarse, and precise register/flag
reads and writes, memory access descriptors, exception behavior, and ARM7TDMI timing
remain future work. No x86-64 machine code is emitted and the game is not yet playable.

### v0.9.0 verification record

Configured and built with GCC 14.2, CMake, and Ninja in Release mode. All 13 build
steps completed and all three CTest targets passed (decoder, control-flow, and IR).
Tests include a synthetic mixed ARM/Thumb CFG and verify block ranges, ISA state,
instruction order, edge metadata, counters, and diagnostic propagation. This run did
not include the BMQE ROM and does not constitute Windows/MSVC validation.


## v0.10.0 — explicit IR effects

This milestone enriches each lowered instruction with backend-neutral semantic
metadata:

- Architectural register read/write masks (r0-r15), including base-register
  writeback and register-list transfers.
- CPSR condition code plus conservative condition-flag read/write indicators.
- Memory effect descriptors for direction, access width, sign extension, base/index
  registers, displacement, pre/post-indexing, offset direction, and writeback.
- PC-relative literal loads and Thumb PUSH/POP expose their architectural base
  register; stack transfer size is derived from the encoded register list.

The metadata is derived from fields already supplied by the decoder. It is still
not a complete ARM7TDMI semantic model: e.g. exact per-instruction flag equations,
unaligned access behavior, exception details, cycle timing, and every corner case
remain outside this milestone. Memory addressing for some complex encodings is
intentionally conservative. Native x86-64 code generation and SDL3 integration
are not included.

### v0.10.0 verification record

Configured a Release build with CMake + Ninja using GCC 14.2.0. All 13 build
steps completed and all three CTest targets passed (decoder, control-flow, and IR).
The new IR tests cover register effects, condition flags, byte/halfword memory
widths, PC-relative literal loads, and Thumb stack transfers. MSVC/Windows has
not yet been validated.

## v0.11.0 — x86-64 emitter foundation

Adds a small x86-64 machine-code byte emitter with tested encodings for
`MOV r32, imm32`, register-register `ADD`, `SUB`, `XOR`, and `RET`. It supports
all sixteen architectural GPR encodings, including required REX prefixes for
R8–R15. The emitter produces bytes only: it does not allocate executable
memory, define a host ABI, map ARM guest state, translate IR, or execute game
code. Those remain explicit follow-up tasks. A dedicated byte-for-byte test
suite validates the emitted encodings.

### v0.12.0 — first restricted ARM-to-x86-64 translation
- Adds a block translator for a deliberately small ARM data-processing subset:
  unconditional, flag-neutral MOV, ADD, SUB, AND, EOR, and ORR forms.
- Supports immediate MOV/ADD/SUB and unshifted register operands, with guest r0-r7
  mapped to host R8-R15 in the emitted fragment.
- Unsupported instructions are rejected with address/mnemonic diagnostics; no bytes
  are emitted for a rejected instruction.
- Extends the x64 emitter with register MOV, immediate ADD/SUB, AND, and OR.
- Adds byte-exact translation tests and a rejection test for flag-setting ADDS.

**Scope warning:** this is not yet an executable guest function. The R8-R15 mapping
is a fragment-level convention, not an ABI-preserving wrapper; guest r8-r15, PC,
CPSR flags, conditional execution, Thumb ALU, memory, branches, exceptions, and
interworking are unsupported. The translator does not yet validate runtime
execution against an ARM interpreter. Never execute generated bytes from an
untrusted ROM; executable-memory management and validation are future work.

### v0.12.0 verification record
Configured and built with GCC 14.2 using CMake + Ninja on Linux. All 5 CTest
targets passed (decoder, control flow, IR, x64 emitter, and x64 translator). The
translator test verifies the exact emitted bytes for four ARM instructions and
confirms an ADDS instruction is rejected because CPSR flag emulation is absent.
No generated code was executed, no MSVC/Windows build was performed, and no ROM
analysis or gameplay validation was performed for this milestone.


### v0.13.0 — guest CPU state and reference interpreter
- Introduces an explicit ARM guest state (`r0-r15` plus `CPSR`) independent of
  host registers and host ABI conventions.
- Adds a portable reference interpreter for the same deliberately restricted
  ARM data-processing subset: flag-neutral MOV, ADD, SUB, AND, EOR, and ORR,
  with immediate MOV/ADD/SUB and unshifted register operands.
- Uses `uint32_t` operations for architectural 32-bit wraparound. The interpreter
  rejects conditional execution, flag-setting operations, unsupported opcodes,
  shifted operands, and PC operands without modifying guest state.
- Adds tests for arithmetic/logical semantics, CPSR preservation, wraparound,
  PC rejection, and the no-state-change guarantee on rejected instructions.

**Scope warning:** the reference interpreter is not a complete ARM7TDMI CPU. It
does not yet implement CPSR flags, condition evaluation, PC/pipeline semantics,
Thumb execution, memory, branches, exceptions, BIOS behavior, or ARM/Thumb
interworking. It is a semantic reference for the current narrow ALU subset only;
the x64 output is still not executed or differentially validated against it.

### v0.13.0 verification record
Configured and built with GCC 14.2 using CMake + Ninja on Linux. All 22 Ninja
compile/link steps completed and all 6 CTest targets passed. This includes the
new `guest_cpu_tests` target. No MSVC/Windows build was performed, no generated
native code was executed, and no ROM analysis or gameplay validation was
performed for this milestone.

### v0.14.0 — ARM ALU condition-code semantics
- Extends the portable reference interpreter to execute flag-setting ARM
  data-processing operations and update CPSR `N`, `Z`, `C`, and `V`.
- Implements arithmetic flags for `ADD`/`ADDS`, `SUB`/`SUBS`, `CMN`, and `CMP`,
  including carry/no-borrow and signed-overflow behavior.
- Implements `N`/`Z` updates for logical operations and preserves `C`/`V` for
  the currently accepted unshifted logical operand form.
- Adds the flag-only `TST`, `TEQ`, `CMP`, and `CMN` operations without writing
  a general-purpose destination register.
- Fixes ARM data-processing decoding so test/compare instructions retain their
  encoded `Rn` operand. This was necessary for correct CMP/CMN/TST/TEQ execution.
- Adds regression tests for carry, zero, negative, overflow, compare semantics,
  test semantics, and preservation of unaffected CPSR bits.

**Scope warning:** this is still a narrow ARM reference subset. Operand shifts,
condition evaluation, PC/pipeline behavior, Thumb, memory, branches, exceptions,
BIOS behavior, and interworking remain unsupported. For logical flag-setting
operations, only the current unshifted operand form is accepted; the ARM
immediate-rotation carry-out rule is not implemented. The x64 translator still
rejects flag-setting instructions, and emitted native code is not executed or
differentially validated in this milestone.

### v0.14.0 verification record
Configured a fresh Release build with GCC 14.2, CMake, and Ninja on Linux.
All 22 compile/link steps completed and all 6 CTest targets passed. No
MSVC/Windows build was performed, no generated native code was executed, and
no ROM analysis or gameplay validation was performed for this milestone.


### v0.15.0 — ARM Operand2 shifter and condition evaluation
- Implements immediate and register-specified LSL, LSR, ASR, ROR and RRX
  semantics for the supported data-processing interpreter subset, including
  the ARM edge cases for zero and 32-or-greater shift amounts.
- Logical flag-setting operations now take C from the barrel shifter when it
  produces a carry, while preserving C for unshifted/no-carry cases and always
  preserving V. Arithmetic operations continue to derive NZCV from arithmetic.
- Evaluates ARM condition codes EQ, NE, CS, CC, MI, PL, VS, VC, HI, LS, GE,
  LT, GT, LE and AL. Failed conditions are treated as skipped instructions;
  condition 0xF is rejected for this ARM7TDMI target. Skipped instructions are
  counted separately from executed and rejected instructions.
- Extends guest CPU tests for shift boundaries, RRX, register shifts and
  conditional execution.

**Scope warning:** this remains a partial ARM7TDMI interpreter. It still does
not implement the remaining data-processing opcodes (ADC/SBC/RSB/RSC/BIC/MVN),
PC operands, Thumb execution, memory, branches, exceptions, BIOS behavior or
interworking. The x64 translator does not yet implement the new shifter or
condition semantics, and generated x64 blocks are not executed.

### v0.15.0 verification record
Built with GCC 14.2, C++20, CMake and Ninja on Linux. All six CTest targets
passed, including expanded guest CPU tests. MSVC/Windows validation and ROM
compatibility/gameplay validation were not performed.


### v0.16.0 — carry-aware arithmetic and complete data-processing opcode set
- Adds `ADC`, `SBC`, `RSB`, and `RSC` to the ARM reference interpreter. Carry-in
  is consumed according to ARM semantics; subtraction uses `1-C` as borrow-in.
- Calculates arithmetic `N`, `Z`, `C`, and `V` for carry-aware operations,
  including unsigned carry/no-borrow and signed overflow boundaries. Signed
  overflow calculations use widened signed arithmetic without relying on
  implementation-defined conversion of out-of-range unsigned values.
- Adds `BIC` and `MVN`, completing all 16 ARM data-processing opcode families
  in the current supported operand/register subset.
- Retains the existing condition evaluation, Operand2 barrel-shifter handling,
  and explicit rejection of PC operands and unsupported instruction families.
- Adds regression tests for ADC carry-in and overflow, SBC borrow/no-borrow,
  RSB/RSC operand order, BIC masking, and MVN complement behavior.

**Scope warning:** completing the 16 data-processing opcode families does not
make this a complete ARM7TDMI interpreter. PC operands and their pipeline/writeback
semantics, Thumb instruction execution, memory transfers, branches, multiply,
exceptions, BIOS behavior, and ARM/Thumb interworking remain unsupported. The
x64 translator still implements only its earlier limited subset; no generated
native block is executed or differentially checked against this interpreter.

### v0.16.0 verification record
Configured a fresh Release build with GCC 14.2, C++20, CMake, and Ninja on Linux.
All 22 compile/link steps completed and all 6 CTest targets passed, including
expanded `guest_cpu_tests`. No MSVC/Windows build, native-code execution, ROM
analysis, or gameplay validation was performed for this milestone.

### v0.17.0 — checked guest RAM and ARM single-data transfers
- Adds `GuestMemory`, a sparse-by-region RAM abstraction that allocates only the
  GBA EWRAM (256 KiB at `0x02000000`) and IWRAM (32 KiB at `0x03000000`).
- Adds checked byte reads/writes and 32-bit little-endian reads/writes. ARM7TDMI
  unaligned word loads align down and rotate the fetched word right by 8 bits per
  low address bit; word stores align the destination down.
- Extends the reference interpreter with ARM `LDR`, `STR`, `LDRB`, and `STRB`,
  immediate or shifted-register offsets, pre-indexed and post-indexed addressing,
  increment/decrement, and base writeback.
- Conditional transfers are skipped using the existing NZCV condition evaluator.
  Unmapped accesses are rejected without committing base writeback. PC operands
  and base/destination overlap with writeback are rejected conservatively.
- Adds dedicated tests for little-endian access, unaligned word behavior, EWRAM/IWRAM
  boundaries, byte transfers, load/store execution, indexing, writeback and unmapped
  access handling.

**Scope warning:** this is not a complete GBA memory bus. Only EWRAM and IWRAM are
mapped; BIOS, I/O registers and their side effects, palette RAM, VRAM, OAM, cartridge
ROM, save memory, wait states, DMA, and address mirroring are not implemented. The
new memory transfers are implemented in the portable reference interpreter only;
the x64 translator does not yet emit native memory operations. Thumb transfers,
halfword/signed transfers, block transfers, PC-relative load semantics, and full
ARM7TDMI edge-case compatibility remain unsupported. No game ROM or assets are
included.

### v0.17.0 verification record
Configured a Release build with GCC 14.2, C++20, CMake and Ninja on Linux. All 13
incremental compile/link steps completed and all 7 CTest targets passed. The six
existing test targets remained green and the new `guest_memory_tests` target passed.
No MSVC/Windows build, native x64 execution, ROM analysis, or gameplay validation
was performed for this milestone.


### v0.18.0 — ARM/Thumb halfword and signed transfers
- Extends `GuestMemory` with checked 16-bit little-endian accesses. Halfword loads
  align down and rotate by eight bits for odd addresses; stores align down.
- Adds ARM `LDRH`, `STRH`, `LDRSB`, and `LDRSH` to the reference interpreter,
  including immediate/register offsets and pre/post-index/writeback metadata.
- Implements the ARM7TDMI odd-address `LDRSH` behavior as a signed-byte load.
- Adds Thumb register-offset `STRH`, `LDRH`, `LDRSB`, and `LDRSH`, plus immediate
  `LDRH`/`STRH`; existing Thumb word/byte immediate and stack-relative transfers
  are now routed through the same checked memory path.
- Adds tests for halfword endianness/alignment, sign extension, odd-address behavior,
  and representative ARM/Thumb transfer encodings.

**Scope warning:** only EWRAM and IWRAM are mapped. This is not a complete GBA bus;
I/O, BIOS, VRAM, palette, OAM, cartridge ROM, save memory, DMA, timing, and mirrors
remain absent. Thumb literal loads and multi-register transfers are not yet executed.
The x64 translator still emits no native memory-transfer operations, and generated
code is not executed or differentially validated. No ROM/assets are included.

Build and test:

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

### v0.19.0 — ARM/Thumb multiple-register transfers
- Reference interpreter executes ARM `LDM`/`STM` register lists with IA, IB, DA,
  and DB addressing and optional base writeback.
- Thumb `PUSH`/`POP` without PC and Thumb `LDMIA`/`STMIA` are executed, including
  stack-pointer/base updates and the optional LR element of `PUSH`.
- Multi-register operations validate the complete guest-memory range before
  committing register loads or stores; a failed range check leaves architectural
  registers and memory unchanged.
- Conservative rejection remains for empty lists, PC-containing lists, `POP {PC}`,
  ARM S-bit transfers, and base/list overlaps with writeback where behavior is
  unpredictable or requires unimplemented interworking/banked-register semantics.
- Adds dedicated tests for ARM IA/IB/DA/DB behavior, Thumb stack/multiple transfers,
  register ordering, writeback, and invalid-range atomicity.

Verification: configured and built in Release mode with GCC 14.2, C++20, CMake, and
Ninja on Linux. All 8 CTest targets passed. This does not establish MSVC/Windows
compatibility, native x64 execution, complete ARM7TDMI conformance, ROM-specific
correctness, or playable game status.


### v0.20.0 — ARM PC memory-transfer semantics
- ARM word `LDR pc` and `STR pc` are executed by the reference interpreter. Loads
  align the destination to a word boundary and retain ARM state; stores expose
  the ARM7TDMI pipelined PC value (`instruction address + 12`).
- ARM `LDM`/`STM` register lists may include `r15`. `LDM` stages the complete
  memory read before committing registers and writes a word-aligned ARM-state
  target; `STM` stores the pipelined PC value in register order.
- Thumb `POP {pc}`, Thumb multiple-transfer PC entries, ARM S-bit transfers, and
  ARM/Thumb interworking remain explicitly unsupported. This increment does not
  add branch dispatch or update the CPSR T bit; the caller must use the loaded
  `r15` value as the next block-dispatch target.
- Adds regression coverage for single and multiple ARM transfers involving PC.

Verification: clean Release build with GCC 14.2, C++20, CMake, and Ninja on Linux;
all CTest targets passed. MSVC/Windows, generated x64 execution, ROM-specific
behavior, and gameplay remain unverified.

### v0.21.0 — first native execution smoke test
- `native_block.hpp` / `native_block.cpp`: callable x86-64 test harness with
  Windows x64 and Linux SysV ABI wrappers, preserving R12-R15, and RW-to-RX
  executable memory protection. No interpreter fallback.
- Fix destination/second-source aliasing and reject nontrivial register shifts,
  including zero-encoded LSR/ASR/RRX.
- `native_block_tests`: six synthetic ARM instructions, all 16 registers and
  unchanged CPSR compared against the reference; unsupported block rejected
  without guest state mutation.
- Verified on Linux x86-64 GCC 14.2, 9/9 CTest suites. Windows/MSVC untested.
- This is an in-memory native-code smoke test, not an offline AOT executable,
  ROM boot, Thumb interworking, native memory operations or SDL3 integration.

Run from an x64 Native Tools Command Prompt for VS 2022 (CMake and Ninja on PATH):

```bat
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=cl
cmake --build build
ctest --test-dir build --output-on-failure
build\mq3_native_block_tests.exe
```

### v0.22.0 — native arithmetic NZCV

Unconditional ARM ADDS/SUBS with r0-r7 and immediate or unshifted register operands now update CPSR directly from x86-64 arithmetic flags. ARM subtraction carry is the inverse of x86 borrow. CPSR low 28 bits are preserved. The fragment ABI uses RCX as GuestState pointer, RAX/RDX as scratch and R8-R15 as guest r0-r7. The wrapper adapts SysV to this ABI; Windows already receives the pointer in RCX. Layout assertions protect the CPSR offset. Other flag-setting operations, conditional execution, PC dispatch and native memory operations remain unsupported. This is an in-memory native test harness, not a standalone AOT game executable.

`native_flags_tests` compares 5,704 single-instruction cases and a multi-instruction block against the reference interpreter, including signed overflow, carry, borrow, zero, aliasing and CPSR preservation. Linux x86-64 GCC 14.2 Release validated; Windows/MSVC remains untested. No ROM is needed for these tests.

## v0.23.0 — Native ARM predication and comparisons

The native translator supports all 15 normal ARM conditions for its existing ALU subset, plus CMP/CMN with immediate or unshifted register operands (r0-r7). Generated x86-64 code reads the current guest NZCV nibble and branches over the instruction body when its condition fails. Comparisons update NZCV without writing a guest register. Unsupported instructions are rejected even when their predicate would be false. B/BL, PC advancement, multi-block dispatch, Thumb and standalone AOT remain pending. The native_condition_tests suite compares 6,720 cases against the reference interpreter.

## v0.24.0 — native ARM control flow

Terminal ARM B/BL instructions emit native conditional PC updates and BL link
updates. `run_native_program` indexes explicitly supplied contiguous ARM blocks,
validates their translation before execution, dispatches by guest PC, and stops
at an explicit exit, missing block or block budget. Straight-line fallthrough
is advanced by the C++ dispatcher. No interpreter fallback is used. Blocks are
translated and mapped on each invocation; this is not yet standalone AOT or a
ROM-backed dispatcher. BX, subroutine returns and Thumb interworking remain
unsupported. Test: `mq3_native_program_tests` (synthetic loop, conditional BL,
exit, budget and missing block). No ROM is required.

## v0.25.0 — Hybrid native memory execution

`native_memory.hpp` adds a GuestMemory-enabled overload of `execute_native_block`;
`native_program.hpp` adds a corresponding program dispatcher overload. ARM ALU
and terminal branches execute generated x86-64 fragments, while ARM LDR/STR and
LDRB/STRB use checked compiled C++ bus helpers (no interpreter fallback).
Supported transfers use immediate offsets, pre/post indexing, add/subtract,
writeback and conditions, with r0-r14 base/data registers. PC transfers,
register offsets, unprivileged post-index encodings and overlapping writeback
are rejected before execution. Runtime memory errors throw; prior successful
instructions are not rolled back. Only EWRAM/IWRAM are mapped. The hybrid path
currently emits one native fragment per non-memory instruction, not direct
machine-code bus calls or an independent AOT executable.

`mq3_native_memory_tests` checks 2880 differential cases across both RAM regions,
all 15 conditions and 16 NZCV states, plus a mixed native program and rejection
cases. Linux x86-64 GCC 14.2 Release build: 13/13 CTest passed. Windows/MSVC,
ROM boot and SDL3 remain unvalidated.

## v0.26.0 — Native ARM/Thumb interworking
- Native BX (ARM conditional and Thumb register form, r0-r14), CPSR T update,
  target alignment and BX LR returns. BLX and BX PC are not supported.
- Dispatcher keys blocks by guest address and ISA; supports Thumb 16-bit blocks,
  immediate MOVS/CMP/ADDS/SUBS and conditional/unconditional B.
- ARM memory-enabled dispatch can cross into native Thumb blocks; Thumb memory
  instructions, POP PC, Thumb BL and other Thumb ALU forms remain unsupported.
- The synthetic mixed-mode program exercises ARM BL, BX into Thumb, a Thumb
  countdown loop and BX LR back to ARM. Tests use explicit expected states,
  not the reference interpreter for interworking.
- Runtime machine-code generation remains in use; no standalone AOT executable,
  ROM boot, SDL3 or Windows/MSVC validation yet.
- Run `ctest --test-dir build --output-on-failure` or `mq3_interworking_tests`.

## v0.27.0 — Prepared native programs

`x64::PreparedProgram` compiles all supplied blocks at construction and owns their RX allocations through shared RAII handles. `run` performs lookup by guest PC and CPSR T bit, without translation or executable allocation in the dispatch loop. The source block vector may be destroyed after construction. Hybrid ARM memory blocks retain decoded transfer descriptors and precompile their non-memory fragments; each run supplies its own GuestMemory. The legacy run_native_program overloads prepare once per invocation. Reuse a PreparedProgram across invocations to avoid repeated preparation.

The new prepared_program_tests covers 200 ARM/Thumb runs (same address, distinct ISA), budget/resume, hybrid reuse with separate RAM instances, duplicate keys and memory mode mismatch. All 15 CTest suites passed on Linux x86-64 GCC 14.2. Windows/MSVC not tested. This is in-process preparation, not persistent disk cache or standalone AOT output; no ROM boot or new instruction coverage.

## v0.28.0 — persisted native blocks (experimental)

`PreparedProgram::export_file` writes a versioned little-endian MQ3AOT file with
host ABI tag, block count, guest PC/ISA, fallthrough PC, branch marker and callable
x86-64 bytes. `load_trusted_file` maps these bytes RX without translating again.
Only trusted locally generated artifacts may be loaded: structural validation is
not machine-code verification or authentication. Treat these files as executables.
The format currently excludes hybrid memory blocks and is not a PE executable.
Windows ABI support is not tested. No original game ROM was used.

Separate-process synthetic test (from build directory):

```
mq3_artifact_tests export synthetic.mq3aot
mq3_artifact_tests load synthetic.mq3aot
```

On Windows use `mq3_artifact_tests.exe`; on Linux prefix `./`.
CTest fixtures automatically run export before load. The loader executes 100
ARM countdown loops and rejects an invalid header. The same executable is used
for both modes; the translator remains linked but is not invoked by load.

## v0.29.0 — Separate compiler and runtime demo

`mq3compiler demo.mq3aot` exports a fixed synthetic ARM countdown loop.
`mq3runtime demo.mq3aot` loads trusted local native code and checks 100 countdown runs.
The runtime links only `mq3_runtime`, not `mq3_cpu`. The format is unchanged from
v0.28.0. This is a synthetic demonstration, not a ROM compiler or general-purpose
runner. Hybrid memory artifact export and static executable linking remain pending.
Never load untrusted artifacts: they contain executable machine code.

## v0.30.0 — persisted memory operations

`mq3compiler --memory memory.mq3aot` exports a synthetic ARM program;
`mq3runtime --memory memory.mq3aot` runs it 200 times across EWRAM/IWRAM.
Format version 2 retains the ABI marker and uses zero code length for a
five-u32 memory descriptor (condition, rn, rd, immediate offset, flags).
Flags bits 0–4 mean add, pre-index, load, byte, writeback. Runtime binds
checked C++ helpers without decoding guest instructions. Version 1 remains
supported. Version 2 splits blocks into individual instruction entries;
its execution budget counts entries rather than original basic blocks.
Only trusted locally generated artifacts may be loaded: native bytes are
not sandboxed. This is not yet a linked AOT executable or a ROM boot test.

## v0.31.0 — build-time linked synthetic demo

`mq3_static_export` translates a synthetic ARM SUBS/BNE loop at build time and emits assembly byte directives. CMake assembles and links the generated function into `mq3_static_demo`, which does not link mq3_cpu or mq3_runtime. It directly calls the linked function and checks PC, r0 and NZCV over 100 runs (5050 calls). No external artifact, ROM, or executable-memory allocation is needed for this demo. Linux x86-64 tested; MSVC x64 MASM path is experimental and untested. Native host builds only. Windows unwind metadata is not supplied by the generated function; do not unwind through it. This is not yet a game executable, and static memory helpers and general block dispatch remain future work.

Build with CMake + Ninja as above, then run `ctest --test-dir build --output-on-failure` or `build/mq3_static_demo` (Windows: `build\\mq3_static_demo.exe`).

### v0.32.0 — static mixed demo
`mq3_static_mixed` dispatches six statically linked synthetic ARM/Thumb blocks by PC and CPSR T, then exercises checked RAM store/load helpers in both RAM regions. No external AOT artifact or translator is required. The dispatch table and memory descriptors are handwritten for this demo; memory operations are not yet entries in the static dispatch table. Windows MASM remains untested.

### v0.33.0 — ROM compatibility probe
Run `mq3_rom_probe <local-rom.gba>` to validate BMQE, fixed header byte and header checksum, then analyze up to 4096 instructions and 1024 blocks from 0x08000000. Reports translator coverage and rejected blocks; success means the probe completed, not that the ROM is playable. Header validation is not cryptographic identity verification. No ROM or generated code is exported. The static dispatch table remains manual.

### v0.34.0 — exact target ROM identity
`mq3_rom_probe` and `mq3recomp` now require the external 8 MiB BMQE revision 0 ROM with the SHA-256 pinned in `src/rom_identity.cpp`. The generic loader remains reusable; synthetic demos do not require a ROM. The `mq3_rom` library is independent of the translator and can be linked by the future game runtime. No original ROM or derived machine code is included. SHA-256 verifies identity with the supplied reference, not provenance. Run `ctest --test-dir build --output-on-failure` and `mq3_rom_probe <path>` locally. Windows/MSVC not tested.

### v0.35.0 — native logical operations and PSR decoding guard

ARM AND/EOR/ORR/MOV with optional S, TST/TEQ, unshifted register operands and rotated immediates. Logical flags preserve V and preserve C unless the immediate rotation supplies carry. TST/TEQ additionally accept high Rn, including PC+8. Shifted register operands remain unsupported. MRS/MSR encodings are explicitly rejected rather than misdecoded as data processing; privileged modes and banked registers are not implemented. Tests: 17,392 differential cases, 16 independent PC cases, four PSR rejection checks. Linux GCC 14.2: 25/25 CTest. Target ROM probe: 87 supported, 550 rejected, 74 unresolved; first blocker is MSR, not TEQ. No game code executed or included. Windows/MASM untested.

### v0.36.0 — PSR runtime foundation

Adds banked SP/LR, FIQ r8–r12 and SPSR storage, and an explicit ARM PSR transfer helper with conditional execution and privilege checks. The caller must initialize CPSR to a valid mode (e.g. 0x1f). Reserved field writes and CPSR T changes are rejected. This helper is not yet wired into AOT dispatch or the decoder; exception entry/return and full PSR semantics remain pending. Existing register offsets are preserved; rebuild all components together. Synthetic tests exercise mode transitions, flags, SPSR and user restrictions.

### v0.37.0 — external cartridge bus
`GuestMemory::attach_rom` owns a read-only copy of externally supplied bytes. The
three Game Pak windows map the available bytes at offsets modulo 32 MiB;
out-of-image accesses fail (no open-bus or cartridge mirroring simulation).
Multi-register stores preflight writable ranges. The optional real-ROM test
validates identity before mapping: `mq3_rom_bus_tests path/to/game.gba`.
No ROM is bundled. PC-relative AOT loads and PSR dispatch remain pending.

### v0.38.0: boot prefix diagnostic
`mq3_boot_prefix` runs a synthetic seven-instruction test by default. Pass the
external verified target ROM path to test its reset branch and initial stack
setup through 0x080000D8. Native ALU/branch code is prepared in memory before
execution; PSR and literal loads use C++ helpers. This is not a statically
linked game executable. Artifact v2 rejects PSR and PC-relative transfers.
The initial CPU mode is explicitly System, not a BIOS simulation.

### v0.39.0
The boot-prefix test now prepares 13 ARM instructions and checks the transition to Thumb, the return address and the IRQ handler pointer in IWRAM. Native translation adds flag-neutral ADD immediate from PC to r0-r7 and unshifted MOV LR,PC. Run `mq3_boot_prefix <verified ROM path>` for the real-ROM test; without arguments it uses synthetic instructions. This is a bounded test with runtime-prepared native code, not a statically linked game executable. Thumb target execution, BIOS, hardware timing, SDL3 and Windows validation remain pending.

### v0.40.0
Prepared in-memory hybrid execution supports single-instruction Thumb PUSH/POP, literal LDR and paired BL helpers. The original-ROM boot test advances through six additional decoded operations to 0x08118D9C. Paired BL is treated as one operation; interrupt timing between halves is not modeled. Artifact v2 does not support these helpers. The real ROM is required locally and is not distributed. Windows remains untested.

### v0.41.0
Independent partial Thumb SWI 01 HLE: selective clearing of EWRAM, IWRAM (preserving top 512 bytes), palette RAM, VRAM and OAM. Graphics regions are checked byte arrays, not hardware-accurate buses. I/O reset flags (bits 5–7) are explicitly rejected before any mutation; the real boot requests 0xff and cannot yet proceed. No BIOS or ROM assets are included. Synthetic reset test and prior boot-prefix test are available. Linux x86-64 tested; Windows unverified.

### v0.42.0
Provisional 1 KiB I/O backing store and selective reset groups for SWI 01, including forced blank and initial released keys. This is not hardware-accurate: register masks, read-only behavior, DMA, timers, IRQ, audio and serial side effects remain unimplemented. The real external ROM boot-prefix test now verifies SWI and BX LR returning to 0x08000B6A (21 decoded operations total). Windows/MSVC remains unverified. No original assets are included.

### v0.43.0 — video memory store widths
In the existing palette, VRAM and OAM windows, byte stores now replicate the
written byte into the aligned halfword in palette RAM and BG VRAM. OAM and
OBJ VRAM ignore byte stores. The OBJ boundary follows DISPCNT modes 0–2
(64 KiB) and 3–5 (80 KiB). Halfword and word stores retain their aligned,
little-endian behavior. See [GBATEK, Writing 8bit Data to Video Memory](https://pcy.be/tmp/img/gbatek.pdf).

The guest memory tests cover both boundaries, forced blank, odd addresses
and wide stores. The Linux x86-64 suite was built and run with GCC 14.2
directly. Windows/MSVC and the original ROM were not tested for this release.
Video memory aliases, PPU rendering and display timing remain future work.

### v0.44.0 — video memory aliases and keypad input
Palette RAM and OAM alias every 1 KiB throughout their bus windows. The VRAM
window repeats every 128 KiB, with its upper 32 KiB mapping to the same
storage as its preceding 32 KiB. This is a basic alias model. It does not model
mode-dependent inaccessible ranges or display timing.

The runtime can publish a 10-bit host button mask via
`GuestMemory::set_pressed_keys`. Guest reads see the active-low KEYINPUT
register. Guest stores leave those bits alone, including word stores that
also update adjacent KEYCNT. The keypad IRQ and SDL3 event loop are pending.

Native x86-64 lowering covers additional Thumb arithmetic, logical operations
and immediate shifts, including the flag behavior for encoded zero shifts.
The prepared runtime also handles single-instruction Thumb memory transfers
with immediate offsets and checked HLE implementations of SWI 0B (CpuSet)
and SWI 0C (CpuFastSet). The copy helpers operate on mapped memory with aligned
addresses. They do not model BIOS timing or register clobbers. The serialized
AOT format has no new transfer descriptors.

`mq3_boot_prefix <verified-rom.gba> --trace` continues from the existing
21-operation boot checkpoint and traces up to 4096 additional operations.
With the verified external ROM it executed 1796 more operations and stopped
at the Thumb stack-pointer adjustment at `0x08117CA2`. The trace prepares
code in memory for diagnosis. The original ROM is required separately.
Windows/MSVC, game rendering and SDL3 input remain unverified.

### v0.45.0 — Thumb stack operations and boot up to VCOUNT polling

Native Thumb code can adjust SP, form PC/SP-relative addresses, move between
low and high registers, return via MOV PC without changing ISA, and multiply
32-bit values. MUL updates N/Z and preserves C/V in this runtime model.

The prepared runtime adds SP-relative word transfers and Thumb LDMIA/STMIA
with nonempty lists that exclude the base register. These bus operations
check the full mapped range before updating guest state or memory. The
new transfer helpers are still limited to prepared in-memory execution.

With the verified external ROM, `mq3_boot_prefix <rom.gba> --trace` executes
the 21-operation prefix and then reaches the 65536-operation trace limit.
The observed loop at 0x08117E04–0x08117E08 polls VCOUNT (0x04000006) for
scanline 159. The provisional I/O model does not advance VCOUNT, so LCD
scanline timing is the next boot dependency. Windows/MSVC remains unverified.

### v0.46.0 — LCD scanline clock and real-ROM polling

GuestMemory::advance_lcd accepts elapsed LCD cycles. Reads of VCOUNT and
DISPSTAT expose the line number, blanking intervals and scanline comparison.
Only the diagnostic trace currently drives this clock, using a provisional
four cycles per completed operation. It caches prepared code for cartridge
addresses and allows up to two million steps. Pixel output, LCD interrupts,
and CPU/bus cycle accounting are pending.

The verified external ROM leaves the scanline-159 polling loop. With writes
to the 16 KiB BIOS ROM window ignored, the trace completes 134798 operations
after the 21-operation checkpoint. It then stops at Thumb PC 0x08118140
on a word read from 0x00000034. Protected BIOS readback remains unimplemented.

### v0.47.0 — protected BIOS reads and Thumb transfers

The supported HLE software interrupts publish a protected BIOS read latch.
Data reads from the 16 KiB BIOS window then return bytes from the latched
word according to their address and bus access width. The implementation
models the SWI return state, with no requirement for a BIOS image.
Reference: https://sources.debian.org/src/mgba/0.8.4%2Bdfsg-2/src/gba/bios.c

Thumb BIC and MVN emit native x86-64 instructions. The prepared Thumb
runtime reuses the existing reference semantics for register-offset
transfers, including signed loads.

The verified cartridge reached SWI 05 (VBlankIntrWait) at PC 0x08118DA2
after 136416 diagnostic operations following the 21-operation boot prefix.
VBlank interrupt delivery and SWI 05 are pending.

### v0.48.0 — VBlank wait and interrupt request

The LCD clock requests VBlank at the start of line 160 when enabled in
DISPSTAT. IF supports write-one-to-clear. Thumb SWI 05 models the wait
by advancing directly to the next VBlank edge when the display and IE
enable it, then consuming that request. IRQ vector entry and the guest
IRQ handler remain pending.

The verified ROM passes the previous SWI 05 stop and runs to the two-million
operation trace limit. At 0x08118E3C it is polling the DMA3 enable bit
at 0x040000DE. DMA transfers are pending.

### v0.49.0 — immediate DMA3 to RAM and video memory

DMA3 supports synchronous 16-bit and 32-bit immediate transfers to mapped
RAM and video memory, with address stepping, the zero-count convention
and optional completion IRQ requests. It preflights the transfer before
copying and clears the enable bit on completion. Scheduled DMA, DMA
timing and EEPROM are pending.

The verified ROM progresses past the previous DMA wait and stops when
a subsequent nine-halfword DMA3 command targets the Game Pak EEPROM
window at 0x0D000000. The trace stops at 0x08118E22 after 136555 operations
following the 21-operation prefix.

### v0.50.0 — Game Pak EEPROM over DMA3

The bus handles serial EEPROM reads and writes over DMA3 with 6-bit and
14-bit command addresses. It returns the four dummy bits and the 64 data
bits in order. EEPROM starts erased and retains data for the lifetime of
GuestMemory. Save-file persistence and programming delays are pending.
The trailing command bit is accepted as either value for compatibility
with commands observed during boot. Thumb ADD now accepts high registers
with a non-PC destination and preserves CPSR.

The verified ROM passes the previous EEPROM DMA stop and reaches the
two-million-operation trace limit at 0x08002972, in a polling loop.

### v0.51.0 — IRQ delivery in the boot trace

The trace checks IME, IE, IF and the CPU IRQ mask between operations.
It models the BIOS IRQ wrapper, runs the guest interrupt handler from
the address at 0x03007FFC and restores the interrupted state on return.
RAM instructions are fetched fresh. Unsupported ARM ALU operations in
RAM can use the reference interpreter. Prepared ARM programs also reuse
reference behavior for halfword and multiple-register bus transfers
without PC in the register list.

The verified ROM completes one IRQ and exits the previous polling loop.
The trace then stops at SWI 11 (LZ77UnCompWram), PC 0x08118D98, after
232200 operations beyond the initial 21-operation checkpoint. The IRQ
wrapper is limited to the diagnostic runner.

### v0.52.0 — BIOS LZ77 and Thumb high-register CMP

Thumb SWI 11 and SWI 12 decode BIOS LZ77 streams into RAM or, for SWI 12,
VRAM. Decoding validates the destination, input and back-references
before writing output. The halfword path zero-pads odd-length output.
The runtime models the BIOS result and protected read latch; BIOS
timing and register clobbers are outside this implementation.

The verified external ROM passes the previous decompression stop and the
subsequent high-register CMP. At the 2,000,000-operation trace limit,
it is polling at 0x08002976 after 25 IRQ entries. Rendering and interactive
play remain pending.

### v0.53.0 — boot memory watch and disconnected serial status

Run `mq3_boot_prefix <rom.gba> --trace 0203005e` to report the initial
value and changes to an aligned 16-bit address during the trace. The
trace summary reports IRQ entries as well as the final PC.

In disconnected multiplayer serial mode, receive registers read as
0xFFFF and the read-only connection and player ID bits reflect an
unconnected parent. Serial transfer timing and link peers remain
unimplemented. See https://mgba-emu.github.io/gbatek/#sio-multi-player-mode.

The verified ROM repeatedly sets the word at 0x0203005E to one around
0x080011AE and clears it before re-entering the wait. At the 2,000,000-step
limit, the trace recorded 25 IRQ entries. The PC at 0x08002976 reflects
an active recurring wait. The trace provides no framebuffer output.

### v0.54.0 — mode 0 background rendering

GuestMemory can render a 240×160 BGR555 snapshot of mode 0 text
backgrounds. The renderer composites enabled layers with scrolling,
screen-block layout, tile flips, palette selection, transparency,
priority and forced blank. Sprite, window and blend composition and
an interactive output path remain pending.

The verified ROM enables BG0 and BG1. At the two-million-operation
trace limit, the snapshot contains 37,805 pixels different from the
backdrop. The trace prints the pixel count and leaves the image local
to memory. Synthetic coverage checks 4bpp and 8bpp composition and
forced blank.

### v0.55.0 — regular sprites in mode 0

The snapshot compositor renders regular, opaque-mode OBJ entries with
4bpp and 8bpp palettes, 1D and 2D tile mapping, flips, wrapped screen
coordinates, transparency and OAM ordering. Affine sprites, OBJ windows,
semitransparent blending and mosaic effects remain pending.

Synthetic tests verify sprite palette lookup, flips, ordering and
background priority. The verified ROM still renders 37,805 non-backdrop
pixels at the diagnostic checkpoint, where the game enables backgrounds
only. Interactive display and control validation remain pending.

### v0.56.0 — SDL3 boot preview

Configure an x86-64 build with SDL3 installed and discoverable by CMake.
Build and launch the optional preview with the verified external ROM.

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DMQ3_BUILD_SDL_WINDOW=ON
cmake --build build --target mq3_boot_window
.\build\mq3_boot_window.exe "C:\Games\game.gba" --window
```

Arrow keys map to the D-pad, Z to A, X to B, Enter to Start, Backspace
to Select, and A/S to L/R. Esc closes the preview. The preview uses
the boot diagnostic execution path and samples input and mode 0 output
at a provisional interval of 70,224 guest operations. Other display
modes, audio, and a verified progression into gameplay are pending.

### v0.57.0 — reproducible Start probe and Thumb register shifts

Use `mq3_boot_prefix <rom.gba> --trace-long` for a 20-million-operation
control run, or `--trace-start` for the same budget with alternating
two-frame Start presses and releases beginning at frame interval 44.
The trace reports fingerprints for the execution path and the final
mode 0 snapshot when it reaches the budget.

The prepared Thumb runtime handles register-specified LSL, LSR, ASR
and ROR. The verified ROM responds to the scripted Start input and
passes the Thumb LSR at 0x08117826. It then stops at ARM UMULL at
0x08116BE4 after 15,577,979 operations past the boot prefix. The
no-input run completes the full budget. SDL3 window validation and
interactive gameplay remain pending.

### v0.58.0 — ARM multiply in the prepared runtime

The ARM reference execution path handles MUL, MLA, UMULL, UMLAL, SMULL
and SMLAL, including condition checks and optional N/Z updates. It keeps
C/V as a modeling choice. Prepared ARM blocks can use these operations
through their reference helper. Artifact export and static code generation
for the multiply family remain pending.

The verified ROM passes the earlier UMULL stop and a subsequent ARM MUL
in IWRAM. With scripted Start it reaches 20 million operations and 280 IRQ
entries, with final mode 0 fingerprint 0xbfa8d536. The no-input
control at that budget produced 0x71af0e54.
A separate diagnostic run with the budget raised to 60 million reached
837 IRQ entries and final snapshot fingerprint 0x1a4218c7.

### v0.59.0 — optional external GBA BIOS

Append `--bios gba_bios.bin` to a ROM command, for example
`mq3_boot_prefix game.gba --trace-start --bios gba_bios.bin`.
The diagnostic validates the 16 KiB image by SHA-256 and uses its
prefetched words for protected BIOS reads after startup, SWI and IRQ
transitions. BIOS calls and IRQ entry/return still use the existing HLE
path. The BIOS and cartridge are external files.

The supplied BIOS and ROM reached 20 million operations with scripted
Start, 280 IRQ entries and the same final frame fingerprint as v0.58.0.

### v0.60.0 — directional input probe

Run `mq3_boot_prefix game.gba --trace-movement --bios gba_bios.bin`
to replay the Start sequence and then alternate Right and Left for
24 sampling intervals each. Directional input begins at interval 285.
Use `--trace-movement-control` with the same files and budget for a
Start-only comparison. Both commands execute up to 32 million operations
and report execution and framebuffer fingerprints. The interval is based
on diagnostic operation count. These probes do not classify game scenes
or establish player movement by themselves.

With the supplied ROM and BIOS, both runs reached 32 million operations
and 451 IRQ entries. The execution fingerprint (0x970bc561) and frame
fingerprint (0xcba1825c) matched. The tested Left/Right sequence produced
no observed change to control flow or final frame.

`--trace-confirm` adds brief A presses to the directional sequence.
The confirmation run with the supplied BIOS and ROM produced a different
execution fingerprint (0x33f0aa9b), with the same final frame fingerprint.

### v0.61.0 — intermediate frame diagnostics

The 32-million-operation input probes now report the pre-input KEYINPUT,
DISPCNT, IRQ count, mode 0 image fingerprint and rolling execution
fingerprint at each 70,224-operation sampling interval. With the verified
ROM and BIOS, the directional and A-confirmation probes matched across
all 456 sampled image fingerprints. Their execution fingerprints first
differed at sample 361 (25,350,864 operations). These are sampled images
from the mode 0 renderer, with its existing rendering limitations.

### v0.62.0 — affine sprites and OAM diagnostics

The mode 0 compositor now applies the signed 8.8 OBJ matrix and renders
the normal or double-size bounding box for opaque affine sprites.
Synthetic tests cover matrix lookup and centering. Input comparison
traces also include a fingerprint of all 1 KiB of OAM at each sample.
Blend and window effects remain pending.

The two 32-million-operation traces with the supplied BIOS and ROM
matched on all 456 sampled OAM and image fingerprints. The sampled
images also matched the corresponding pre-affine renderer results.

### v0.63.0 — extended boot trace and RAM code cache

`mq3_boot_prefix game.gba --trace-extended --bios gba_bios.bin` replays
the confirmation inputs for up to 96 million operations. The trace
reuses prepared RAM instructions only when the address, ISA and fetched
instruction bytes match. This includes both halfwords for a Thumb BL,
so replacing guest code cannot reuse a stale translation.

The 32-million-operation confirmation trace matched v0.62.0 byte for
byte with caching enabled.
With the supplied external BIOS and ROM, the extended run reached its
96-million-operation limit with 1,310 IRQ entries and final mode 0
fingerprint 0xf0731ebb. The trace does not identify the game scene.

### v0.64.0 — local frame snapshots and first stage verification

A diagnostic trace accepts an optional final `--snapshot frame.ppm`
argument. The runner writes a 240 x 160 RGB PPM using exclusive creation
and rejects an existing output path. The option supports mode 0.

```
mq3_boot_prefix game.gba --trace-extended --bios gba_bios.bin --snapshot frame.ppm
```

With the supplied ROM and BIOS, the 32-million-operation confirmation
snapshot shows the title screen. The 96-million-operation snapshot
shows a stage with Mickey, Donald and the gameplay HUD. Directional
response inside the stage and the SDL3 window remain unverified.
The source package excludes screenshots, ROM and BIOS.

### v0.65.0 — controlled stage input test

`--trace-stage-idle` and `--trace-stage-right` replay the same inputs through
the 96-million-operation stage checkpoint. At the next input sample the
idle run releases all buttons and the right run holds only Right. Both
stop at 98 million operations and accept `--bios` and `--snapshot`.

Both runs reached the limit with 1,339 IRQ entries using the supplied
ROM and BIOS. Holding Right changed the character positions and scrolled
the camera relative to the idle capture. This verifies directional
response in the stage using the diagnostic runner. The SDL3 window
still requires build and interactive verification.

### v0.66.0 — direct stage window and A input probe

The optional SDL3 runner accepts `--window-stage`. It runs the verified
boot input sequence up to the known stage checkpoint, opens the window
at the next sampling interval, and hands control to the keyboard.
Use `mq3_boot_window game.gba --window-stage --bios gba_bios.bin`.

The headless runner adds `--trace-stage-jump` to compare pulses of A
against the existing idle and Right probes. It accepts the same local
BIOS and snapshot options. SDL3 is required to build the window target.

The headless A probe completed 98 million operations with the verified
ROM and BIOS. Its final frame shows Mickey airborne at the same camera
position as the v0.65.0 idle capture. The SDL3 target could not be built
in the validation environment because SDL3 was unavailable.

### v0.67.0 — interactive stage prototype

The SDL3 window tracks key-down and key-up events and clears held keys
when it loses focus. A quick press and release in one poll still reaches
the guest for one input interval. Use `--window-stage` to boot into the
validated stage, then use the arrow keys to move and Z to jump.

The Linux x86-64 Release build links SDL 3.2.0. All 30 CTest tests passed.
An SDL offscreen run presented 55 stage frames and exited cleanly.
With queued Right and Z events, its frame stream diverged from the
idle run. Windows/MSVC validation, sound, and fully static game
translation remain pending. Supply the verified ROM separately, with
the original BIOS as an optional external file.

The Linux SDL3 runner also opened a real X11 window on a virtual
display. XTEST keyboard events reached SDL through X11. Right changed
the presented frame stream relative to idle, Z changed it relative to
a Right-only run, and Escape closed the window with exit code zero.
This is the first verified interactive stage milestone on Linux.

### v0.68.0 — window pacing

The SDL3 window targets a 16.742706 ms presentation interval using a
monotonic nanosecond deadline. It preserves the deadline across small
scheduling delays and resets it after a full missed interval to avoid
catch-up bursts. The guest timing model still uses the diagnostic
operation budget and approximate LCD cycles. SDL 3.2 or newer is
required for the optional window target.

The Linux Release run reached 300 presented stage frames on the virtual
X11 display. SDL received Right and Z press/release events through
XTEST, and Escape ended the run normally. All 30 CTest tests passed.
Windows/MSVC validation remains pending.

### v0.69.0 — SDL3 input regression test

The optional SDL3 build now includes a CTest case for Right press,
hold and release, a quick A tap, focus loss and Escape. It uses SDL's
dummy video driver and software renderer with synthetic guest memory.
All 31 tests passed on Linux x86-64.

A separate SDL offscreen run with the supplied ROM and BIOS presented
1,200 stage frames, processed scripted Right and Z key events, and
exited normally. Stage completion and Windows/MSVC remain unverified.

### v0.70.0 — persistent EEPROM

Append `--save game.sav` to the SDL3 window command to load or create an
8,192-byte raw EEPROM image.

```
mq3_boot_window game.gba --window-stage --bios gba_bios.bin --save game.sav
```

A missing save starts erased. A clean exit writes changes to a temporary
file before replacing the save. Files of the wrong size are rejected.
The runner uses a sibling `game.sav.lock` directory to prevent concurrent
access. A forced termination may leave that directory behind. Remove a
stale lock only after all instances using that save have closed. Changes
made since the last clean exit can be lost on forced termination.

Linux synthetic checks covered creation, replacement, reload, rejected
concurrent opens and malformed input. Windows/MSVC remains unverified.

A run with the supplied ROM and BIOS created an EEPROM file on clean
exit. The next run reopened that file and reached the stage window.
All 31 CTest cases passed.

### v0.71.0 — periodic EEPROM checkpoints

With `--save`, the SDL3 runner checks for EEPROM changes when the window
opens and about once per second thereafter. New values are committed
through the existing temporary-file replacement, with a final flush
on a normal exit. A crash can leave the lock directory behind and lose
changes since the last successful checkpoint. These checks do not model
power-loss durability.

With the supplied ROM and BIOS, a forced exit after 30 presented stage
frames left a complete 8 KiB save. After removing the stale test lock,
a new process loaded the save and played through the 55-frame SDL smoke
test. All 31 CTest tests passed on Linux x86-64.

### v0.72.0 — 512-byte EEPROM save compatibility

The window runner accepts raw EEPROM saves of 512 or 8,192 bytes.
A 512-byte file loads with the remaining EEPROM bytes erased and
retains its original size while changes stay in the first 512 bytes.
A write beyond that area expands the file to 8,192 bytes when needed
to preserve data. New files continue to use the 8,192-byte format.

The new CTest case covers loading and preserving a small file, expanding
and reopening it, rejecting concurrent access, and preserving malformed
input. Windows/MSVC validation remains pending.

### v0.75.0 — abertura original, desempenho e camadas do GBA

O launcher inicia o cartucho desde a abertura. O modo de diagnóstico que
simula entradas até a primeira fase continua disponível pela linha de comando
com `--window-stage`. O arquivo de EEPROM do jogo é carregado normalmente.

O loop mantém um cache dos blocos mais acessados com validação do endereço,
modo ARM/Thumb e, para código na RAM, dos bytes da instrução. A renderização
ganhou fundos afins nos modos 1 e 2 e mistura alfa para fundos e sprites
semitransparentes. Efeitos por linha, janelas do PPU e áudio ainda são
limitações do runtime.

### v0.75.1 — controles conectados durante o jogo

O launcher usa o suporte a gamepads do SDL3. Controles compatíveis podem
ser conectados e removidos enquanto a janela está aberta. No DualShock 4,
use o direcional ou o analógico esquerdo para mover, X para A do GBA,
Círculo para B, Options para Start e Share para Select. Os botões de ombro
L1 e R1 correspondem a L e R.

### v0.76.0 — áudio PCM, efeito da água e custo dos sprites

O runtime envia ao SDL3 o áudio estéreo dos FIFOs Direct Sound A e B,
alimentados por DMA1/DMA2 e sincronizados pelos temporizadores 0 e 1.
Os canais PSG do GBA e a cascata de temporizadores seguem pendentes.

O renderizador aplica as janelas retangulares WIN0/WIN1, inclusive a
máscara de efeitos de cor, e suporta a transferência HBlank de DMA0
para pares de registradores de rolagem. A busca de sprites evita regiões
horizontais fora da tela e lê os atributos diretamente da OAM.

O launcher verifica o executável e o marcador da instalação da tentativa
atual. Se essa tentativa falhar, a interface informa que **Iniciar jogo**
pode abrir uma versão anterior.

### v0.77.3 — desempenho gráfico e diagnóstico por quadro

A composição GBA continua em CPU. O SDL3 seleciona o renderizador disponível,
com preferência pelo Direct3D no Windows, e apresenta a textura de 240 × 160.
O runtime lê cada trecho de 8 pixels de um tile de fundo com uma única consulta
ao mapa e acelera leituras de RAM e ROM comuns, preservando os caminhos de I/O
e EEPROM. O log do jogo informa o backend do SDL e, a cada 120 quadros,
o FPS e o tempo de execução do jogo, composição e apresentação.

### v0.77.8 — salvamento pelo menu de pausa

A espera pelo VBlank mantém a interrupção pendente para que o manipulador
do cartucho avance a sequência usada pelo menu Save. O log distingue
pedidos de escrita na EEPROM de alterações efetivamente gravadas no
arquivo. DMA3 usa cópia direta para trechos contíguos compatíveis, e a
rotina de HBlank só recalcula eventos ao cruzar o próximo limite.

### v0.77.9 — custo de execução na CPU

CpuSet e CpuFastSet usam cópia direta para regiões contíguas compatíveis.
A execução continua usando o barramento em transferências sobrepostas,
I/O, EEPROM e cruzamentos de regiões. Instruções ARM executadas pelo
interpretador em RAM têm a preparação reutilizada enquanto os bytes
permanecem iguais. O cache também executa diretamente a entrada preparada.

### Padrão visual do launcher

Novos botões usam o componente compartilhado do tema, com altura de 34
unidades de interface, cantos arredondados e os mesmos estados de foco,
pressionado e desabilitado. A largura é definida pelo espaço da coluna.
