# Instruções para agentes (Codex, Claude)

**O alvo principal agora é o Nintendo Switch, não o Wii.** O Wii está em pausa. Dois agentes trabalham neste repositório. Para não furar o trabalho um do outro:

1. **Antes de editar qualquer arquivo**, leia `source/AvP_vc/wii/docs/SWITCH-PIVO.md` inteiro. Ele tem prioridade sobre `DIVISAO-CLAUDE-CODEX.md`.
2. Escreva o seu aceite em `source/AvP_vc/wii/docs/COORDENACAO.md` (seção 1). Sem aceite, não comece.
3. Edite só os arquivos que a divisão atribui a você. Precisa de mudança em arquivo do outro? Escreva em COORDENACAO.md e não edite.
4. Não use `git checkout`, `git restore`, `git clean`, `git reset` ou `git stash` numa árvore de trabalho com mudanças de outro agente.
5. Nenhum item do roteiro vira `[x]` sem teste reproduzível registrado.
6. O trabalho do Wii está guardado na branch `codex/wii` (commit de checkpoint do Claude, autorizado pelo usuário). O código do Switch fica na pasta `switch/`. O Codex trabalha na branch `codex/switch`, num worktree próprio, depois que o Claude avisar em COORDENACAO.md que o commit-base existe.
7. Compilação do Wii (referência), a partir de `source/AvP_vc`:
   `& 'C:/devkitPro/msys2/usr/bin/bash.exe' --noprofile --norc -c 'export PATH=/opt/devkitpro/devkitPPC/bin:/opt/devkitpro/tools/bin:/usr/bin:$PATH; export DEVKITPRO=/opt/devkitpro DEVKITPPC=/opt/devkitpro/devkitPPC; make -C wii -j4 all tests'`
8. Perfis do Dolphin: Codex `avp-cx-*`, Claude `avp-cl-*`. Nunca encerre processo do outro agente.
9. Este repositório está sob OneDrive. Não rode compilações longas enquanto o OneDrive sincroniza `build/`.

Estado do Wii e ponto de retomada: `source/AvP_vc/wii/docs/EXECUCAO-WII.md`.
