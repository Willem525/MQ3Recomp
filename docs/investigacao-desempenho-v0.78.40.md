# Investigação de frametime na fonte interna 0.78.40

## Medição disponível

O mGBA 0.10.5 é a versão estável atual segundo o
[site oficial](https://mgba.io/downloads.html). O usuário relata aproximadamente
60 FPS na maior parte do jogo e quedas para 40 FPS em Vulkan, sem usar F8.

O `log_data_mq3.txt` fornecido tem data de 05/12/2026. Nas dez janelas de
120 quadros anteriores às capturas F8, registra de 58,9 a 59,7 FPS, tempo
médio de execução guest entre 1,9 e 5,8 ms, composição entre 0,26 e 0,78 ms
e SDL entre 1,19 e 1,43 ms. As janelas de 32,1 e 41,6 FPS seguem três
salvamentos F8. Os piores quadros foram de 916,6 e 892,9 ms. O salvamento
das capturas é síncrono e integra o tempo rotulado como `compose`.
Esse arquivo demonstra o custo de F8, mas não demonstra as quedas sem F8
descritas pelo usuário.

O runtime compilado nesta branch foi executado localmente com a ROM do usuário,
sem copiar ROM ou save e usando vídeo e áudio dummy. O renderizador SDL foi
`software`. A execução ficou em 59,7 FPS, com 7 a 8 ms de guest, 0,76 a 0,9
ms de composição e 2,0 a 2,4 ms de SDL. A nova instrumentação mostrou de
5 a 7 ms de espera deliberada por quadro. O trabalho medido somou cerca de
9,9 a 11,5 ms. A tentativa de usar Vulkan offscreen falhou porque a
implementação instalada não oferece `VK_EXT_headless_surface`. Portanto,
**Vulkan na cena lenta ainda não foi reproduzido localmente**.

## Limite de quadros e custo dos sprites

`tests/boot_prefix.cpp` usa um período de 16.742.706 ns por quadro,
correspondente a aproximadamente 59,7275 FPS. A espera faz parte da
sincronização de jogo, vídeo e áudio. O intervalo entre quadros inclui essa
espera e não mede sozinho o custo de processamento. A instrumentação agora
acrescenta `pacing` e `work` ao log, preservando `guest`, `compose` e `SDL`.

Um benchmark sintético compilou a fonte original do pacote e a fonte da branch
com o mesmo MSVC Release. Cada cenário mediu 256 quadros após aquecimento.
Os resultados variaram entre três pares de execuções.

| Cena sintética | Fonte original, média por quadro | Branch atual, média por quadro |
| --- | ---: | ---: |
| Nenhum OBJ | 4 a 6 µs | 4 a 7 µs |
| 128 OBJ de 8×8 | 61 a 87 µs | 79 a 104 µs |
| 128 OBJ de 16×16 | 289 a 366 µs | 322 a 359 µs |
| 128 OBJ de 64×64 | 1,59 a 1,68 ms | 1,40 a 1,72 ms |

Esses cenários não incluem a carga real de CPU do jogo, a apresentação Vulkan
ou o estado visual relatado. A variação entre execuções impede atribuir uma
regressão ao tratamento de OBJ da branch. Nos dados disponíveis, o tempo
`guest` supera o tempo de composição dos sprites. O laço do runtime prepara e
despacha uma entrada por instrução guest e avança eventos de hardware após
cada operação. Otimizar esse caminho requer testes diferenciais de CPU,
interrupções e temporização antes de alterar a granularidade de execução.

O benchmark versionado pode ser compilado no Windows a partir da raiz da fonte.
Para comparar com a fonte-base, repita os comandos em uma extração isolada do
pacote original, apontando `MQ3_SOURCE_ROOT` para ela.

```powershell
$source = (Resolve-Path .).Path.Replace('\', '/')
cmake -S tools/video-benchmark -B build-sprite-benchmark -G "Visual Studio 17 2022" -A x64 "-DMQ3_SOURCE_ROOT=$source"
cmake --build build-sprite-benchmark --config Release --target sprite_benchmark
& build-sprite-benchmark/Release/sprite_benchmark.exe
```

O SHA-256 da DLL compilada com a nova instrumentação é
`16800A88F036D9906E4D8E9FB24901C77378E3B4EAB24531CAF880870D6D0545`.

## Próxima verificação

Obter um log novo de uma sessão Vulkan em que ocorra a queda sem F8. O log
deve mostrar se os quadros lentos se concentram em `guest`, `compose` ou
`SDL`. Reproduzir a mesma cena e sequência de entradas na recompilação e no
mGBA, com escala, sincronização e medição equivalentes. Só aplicar uma
otimização após confirmar o componente responsável e registrar o resultado
antes e depois.
