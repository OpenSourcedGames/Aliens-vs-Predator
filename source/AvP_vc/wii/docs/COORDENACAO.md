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

(vazio)
