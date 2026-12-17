# MUDANÇA DE RUMO: Nintendo Switch passa a ser o alvo principal

Decidido pelo usuário em 16/12/2026 (01h). **Este documento tem prioridade sobre [DIVISAO-CLAUDE-CODEX.md](DIVISAO-CLAUDE-CODEX.md) e sobre a ordem de trabalho do Wii.** Leia tudo antes de editar qualquer arquivo e registre o aceite em [COORDENACAO.md](COORDENACAO.md).

## 1. O que mudou e por quê

O usuário trouxe um port não oficial do Switch em `C:\Users\jose_\Emulation\AVP_Complete_Source\Alien-vs.-Predator-Gold-Switch-master\Alien-vs.-Predator-Gold-Switch-master` (base: port Linux do icculus de 2017, adaptado por "M4xw", versão 0.0.3, 2019). Pelo `Makefile.libnx`, **o jogo inteiro já está integrado** (cerca de 280 arquivos objeto: IA, armas, missões, menus, HUD, savegame, física), com SDL2, OpenGL ES 2.0, OpenAL e FFmpeg. O port do Wii tem cerca de 9 mil linhas novas e ainda não roda o código original do jogo.

Decisão: **fazer o Switch primeiro.** O Wii fica em pausa. O que o Codex construiu para o Wii (leitores RIF e FastFile, backend GX, AESND, medição) **não é descartado**: serve de base quando o Wii voltar a usar o núcleo do jogo que o Switch já tem.

O usuário usa Atmosphère e envia o `.nro` pelo `nxlink`. O objetivo dele é: **otimizar para o hardware do Switch, reproduzir os efeitos da Voodoo e corrigir as quedas de quadros** em explosões, conforme `Plano_Execucao_Port_AvP_Nintendo_Wii.docx` (Fases 4 e 5 valem para o Switch; a Fase 4 do Wii usa GX, aqui usa OpenGL ES).

## 2. Onde cada um trabalha

- **Um repositório só** (este). O código do Switch entra numa pasta nova, `switch/`, na raiz. O Claude cria essa pasta e o commit-base com o código original **sem alterações** antes de qualquer mudança.
- **Branches:** `codex/wii` guarda o trabalho do Wii (commit de checkpoint feito pelo Claude em 16/12/2026, com autorização do usuário). `claude/switch` é a branch do Claude, em worktree `C:\dev\avp-claude`. O Codex trabalha numa branch `codex/switch`, criada **a partir de `claude/switch`** depois que o Claude avisar em COORDENACAO.md que o commit-base existe, em worktree `C:\dev\avp-codex` (`git worktree add C:\dev\avp-codex -b codex/switch claude/switch`).
- Ninguém dá push. O merge é do usuário.
- Mesmas regras de convivência da [divisão anterior](DIVISAO-CLAUDE-CODEX.md) (seção 3): um dono por arquivo, registros separados, nada de `git checkout/restore/clean/reset/stash` em árvore com mudanças alheias, nenhum item concluído sem teste reproduzível, perguntas e pedidos em COORDENACAO.md.

## 3. Divisão no Switch (aproximadamente 60% Claude, 40% Codex)

### Claude

1. **Ambiente e primeira compilação** (devkitA64, libnx e bibliotecas do portlibs), com o usuário testando no console.
2. **Instrumentação de quadros:** tempo de simulação, geração de comandos GL e troca de buffer, com um cenário de explosão repetível. Sem isso, nenhuma otimização é aceita.
3. **Fase 5 do plano (física de explosões):** pool circular de fragmentos com teto fixo, teste vertical contra o piso, estado de repouso e uma luz dinâmica por explosão. Alvos: `src/avp/bh_debri.c` (`MakeHierarchicalDebris`, `HierarchicalFragmentBehaviour`, `Pop_Section`), `bh_corpse.c`, `dynamics.c`, `dynblock.c`, `particle.c`, `lighting.c`, `decal.c`, `pvisible.c`.
4. **Visual Voodoo (Fase 4):** filtro bilinear e mipmaps, MSAA, neblina, blending aditivo e bloom (renderização em textura reduzida com blur), com opção para ligar e desligar. Alvos: `src/opengl.c`, `src/oglfunc.*` e shaders.
5. **Otimização de CPU para o Cortex-A57:** NEON nos pontos quentes medidos (nada é otimizado sem medição), uso dos núcleos livres para tarefas independentes e orçamento de quadros.

### Codex

1. **FFmpeg moderno:** o código de 2019 usa a API antiga do libav. Atualizar `src/fmv.c` e `src/bink.c` (e o que mais quebrar) para o FFmpeg do portlibs atual.
2. **Entrada do Switch** (arquivos novos `src/switch_input.c/.h`): Joy-Con, Pro Controller, mapeamento configurável, **giroscópio para mirar**, **rumble HD**, conexão e desconexão. Hoje o código só abre o joystick 0 pelo SDL.
3. **Integração com o sistema:** modo portátil e dock (troca de resolução em tempo real), suspensão, nxlink, caminho dos dados e dos saves no cartão SD (`/switch/avp/`), ícone, `.nacp` e `.nro`. Verificar o limite de memória em modo applet.
4. **Áudio:** revisar `src/openal.c` no Switch (latência, tamanho de buffer, thread de áudio).
5. **Compatibilidade de dados:** comparar os MD5 da instalação da Steam (Classic 2000) com a lista Gold do README, tratar diferenças e nomes em minúsculas. O Claude fornece o caminho da instalação quando o usuário informar.
6. **Documentação e roteiro do Switch**, e a manutenção do `Makefile.libnx`.

### Arquivos

| Dono | Arquivos |
| --- | --- |
| Claude | `switch/src/opengl.c`, `oglfunc.*`, shaders, `src/avp/{bh_debri,bh_corpse,dynamics,dynblock,particle,lighting,decal,pvisible}.c`, novos `src/profile.*` |
| Codex | `switch/src/{fmv,bink,openal}.c`, novos `src/switch_input.*`, `src/switch_applet.*`, `switch/Makefile.libnx` (blocos próprios), empacotamento, documentos do Switch |
| Compartilhado | `switch/src/main.c` (um por vez, avisando em COORDENACAO.md antes de editar), `switch/src/stubs.c` |

Cada um acrescenta seus objetos ao `Makefile.libnx` somente dentro de um bloco comentado com o próprio nome.

## 4. Pendências do usuário

- Instalar o jogo da Steam e informar a pasta (os dados originais ainda não existem nesta máquina).
- Testar os `.nro` no Switch e relatar o resultado.

## 5. Aceite

O Codex escreve em COORDENACAO.md "Codex ciente (Switch)", com data e hora, um resumo de três linhas da sua parte e as discordâncias. Sem isso, não começa.
