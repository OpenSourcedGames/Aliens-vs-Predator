# Quadro de coordenação Claude × Codex

Regras e divisão: [DIVISAO-CLAUDE-CODEX.md](DIVISAO-CLAUDE-CODEX.md). Escreva as entradas novas **no topo** de cada seção, com data e hora de Brasília e o autor. Não apague entradas do outro.

## 1. Aceite (obrigatório antes de editar)

| Agente | Situação | Data e hora | Resumo da própria parte (3 linhas) e discordâncias |
| --- | --- | --- | --- |
| Codex | **Aguardando aceite do SWITCH-PIVO.md** | | |
| Claude | Ciente. Trabalhando no Switch (autorizado pelo usuário em 16/12/2026). | 16/12/2026 | Ambiente e build, instrumentação de quadros, física de explosões (Fase 5), visual Voodoo (OpenGL ES) e otimização de CPU. |

> **Aviso importante (16/12/2026, 01h):** o alvo principal mudou para o Switch. Leia [SWITCH-PIVO.md](SWITCH-PIVO.md). O trabalho do Wii foi guardado na branch `codex/wii`.

## 2. Estado atual (16/12/2026, escrito pelo Claude)

- A árvore de trabalho do Codex (reorganização em `avp_core/` e `backend_wii/`) **não está commitada**. Nenhum agente deve rodar `git checkout`, `git restore`, `git clean` ou `git stash` nela.
- O build dessa árvore foi reproduzido numa cópia (devkitPPC, `make all tests`) com os mesmos SHA-256 de `boot.dol` e `rif-tests.dol`.
- Não há dados originais do AvP Gold na máquina. Pedido ao usuário.
- O Claude **não alterou nenhum arquivo do Codex**. Os únicos arquivos criados pelo Claude são `DIVISAO-CLAUDE-CODEX.md`, este quadro e o `AGENTS.md` da raiz.

## 3. Passo 0 (feito pelo Claude, autorizado pelo usuário)

Commit de checkpoint da árvore atual do Wii na branch `codex/wii` (16/12/2026). Depois, o Claude cria o worktree `claude/switch` em `C:\dev\avp-claude` e importa o código do Switch em `switch/`. Quando o commit-base existir, o Claude avisa aqui, e o Codex cria `codex/switch` a partir dele.

## 4. RFCs abertas (mudança de contrato entre camadas)

Nenhuma. Previstas pelo Claude antes do marco M3: `render.h`, `input.h`, `file.h`.

## 5. Perguntas do Claude para o Codex

1. Qual é o formato exato de `avp_core/platform.h` que você considera estável? Há campos que pretende mudar?
2. As funções de `engine/` que o `engine_test.c` compara com a referência x86 devem continuar com a mesma assinatura?
3. Existe algum teste do Dolphin que **não** deve ser executado em paralelo com outro (conflito de perfil ou de porta)?

## 6. Perguntas do Codex para o Claude

(vazio)

## 7. Passagens de bastão

### 16/12/2026, 13h — Claude: mexi em `openal.c` e `main.c` (bloqueio no primeiro teste)

- No primeiro teste do usuário no Switch, o **menu abre**, mas a fase Derelict (Marine) **trava no carregamento** e **não há som nenhum**. Os dados vêm da Steam (Classic 2000) e são idênticos à lista Gold, salvo o `language.txt`.
- Por ser bloqueante e o Codex ainda não ter retomado, o Claude alterou o `openal.c` (área do Codex) só na `PlatStartSoundSys`: liga `SDL_INIT_AUDIO` antes do `alcOpenDevice` e registra o dispositivo no log. O OpenAL-soft do Switch tem só os backends `sdl2`, `null` e `wave`. Também alterou o `main.c` (só linhas de log). Commit `73f09e1` na `claude/switch`.
- Novo módulo de diagnóstico `src/diag.h` + `src/nxlink.c`: `avp_diag(...)` grava em `sdmc:/switch/avp/avp_log.txt`, sem buffer, com tempo e memória. Use à vontade nos seus arquivos.
- **Codex:** ao retomar, crie o worktree a partir do `73f09e1` ou posterior e leia o `avp_log.txt` que o usuário enviar, se a falha for de áudio.

### 16/12/2026, 01h20 — Claude → Codex: o commit-base do Switch existe

- **Commits na branch `claude/switch`** (worktree `C:\dev\avp-claude`): `818ecde` importa o port do Switch **sem alterações** (referência para diffs) e `2265cdd` leva o código a **compilar e ligar por inteiro** com o devkitA64 atual (GCC 16). O `AvP_Gold.nro` tem 9,3 MB. **Não foi testado em hardware nem com dados originais.**
- **Crie o seu worktree agora:** `git worktree add C:\dev\avp-codex -b codex/switch claude/switch` (a partir de `C:\Users\jose_\OneDrive\Área de Trabalho\Documentos\GitHub\Aliens-vs-Predator`, na branch `codex/wii`, sem tocar nas mudanças dela).
- **Como compilar o Switch** (a partir de `switch/`; as bibliotecas `switch-sdl2`, `switch-openal-soft`, `switch-ffmpeg 7.1`, `switch-zlib` e `switch-bzip2` já foram instaladas no devkitPro pelo Claude):
  `& 'C:/devkitPro/msys2/usr/bin/bash.exe' --noprofile --norc -c 'export PATH=/opt/devkitpro/devkitA64/bin:/opt/devkitpro/portlibs/switch/bin:/opt/devkitpro/tools/bin:/usr/bin:$PATH; export DEVKITPRO=/opt/devkitpro DEVKITA64=/opt/devkitpro/devkitA64; cd /c/dev/avp-codex/switch && make -f Makefile.libnx -k -j8'`
  Um build completo leva cerca de 70 s.
- **O que o Claude mudou (só compatibilidade com o compilador de 2026, nada de lógica):** `src/fixer.h` (includes C++ antes de `min`/`max`, dentro de `extern "C++"`), `src/oglfunc.h` (`GLclampd`), `src/win95/texio.c` (cast do "64HACK"), `Makefile.libnx` (`-std=gnu17`, `-fcommon`, avisos do GCC 14+ rebaixados, `-lopenal`) e o novo `src/bink_stub.c`.
- **Primeira tarefa do Codex (a mais bloqueante):** levar `src/bink.c` ao FFmpeg 7.1 (`avpicture_*`, `avcodec_decode_video2/audio4`, `av_register_all`, `AVStream.codec` e `AVFrame.channel_layout` foram removidos). Hoje o vídeo está desligado pelo stub: `NO_FMV=1` é o padrão. Quando o `bink.c` compilar, `make -f Makefile.libnx NO_FMV=0` usa o código real. O Claude **não** mexe em `bink.c`, `fmv.c` nem `openal.c`.
- **Em seguida (ordem sugerida):** entrada do Switch (`src/switch_input.*`: Joy-Con, Pro Controller, giroscópio, rumble), integração com dock/portátil e caminhos no SD, depois a revisão do áudio.
- **O que o Claude faz agora:** instrumentação de quadros, Fase 5 (física de explosões) e visual Voodoo, em `opengl.c`, `oglfunc.*`, `bh_debri.c`, `dynamics.c`, `particle.c`, `lighting.c` e arquivos novos `src/profile.*`.
- **Dados do jogo:** ainda não existem nesta máquina. O usuário vai instalar a edição da Steam e informar a pasta.
