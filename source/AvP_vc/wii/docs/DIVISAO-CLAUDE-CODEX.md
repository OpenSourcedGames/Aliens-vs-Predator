# Divisão de trabalho Claude × Codex

> **SUPERADO EM PARTE (16/12/2026, 01h).** O alvo principal passou a ser o Nintendo Switch. Leia primeiro [SWITCH-PIVO.md](SWITCH-PIVO.md). As regras de convivência da seção 3 abaixo continuam valendo. A divisão de itens do Wii (seções 4 a 6) fica em pausa e volta quando o Wii for retomado.

Criado em 16/12/2026. **Leitura obrigatória antes de qualquer edição.** O Codex retoma às 04:40 (Brasília) e só começa depois de registrar o aceite em [COORDENACAO.md](COORDENACAO.md).

Documentos relacionados: [Plano do porte](PLANO.md) · [Registro do Codex](EXECUCAO-WII.md) · [Roteiro de 200 etapas](ROTEIRO-200.md) · [Evidências](ETAPAS.md) · `Plano_Execucao_Port_AvP_Nintendo_Wii.docx` na raiz do repositório.

## 1. Onde estamos (verificado em 16/12/2026)

- **Build.** Uma cópia da árvore de trabalho compilou `make all tests` com devkitPPC em 6 s. `boot.dol` (718.688 bytes) e `rif-tests.dol` (648.736 bytes) saíram com o mesmo SHA-256 dos arquivos presentes na pasta (prefixos `87A507BF9907` e `0C1E052F7E47`). A suíte não foi reexecutada no Dolphin nesta verificação.
- **Roteiro.** 83 das 200 etapas estão marcadas. Há 117 abertas.
- **Reorganização sem commit.** O Codex moveu o código para `avp_core/` e `backend_wii/`. Há 60 arquivos antigos apagados do local original, 17 modificados e 7 itens novos sem rastreamento. Nada foi perdido: cada arquivo apagado tem destino novo (`audio_wii.*` virou `avp_core/audio.h` e `backend_wii/audio.c`). Tudo isso está fora do histórico do Git.
- **Tamanho real.** O port tem cerca de 9 mil linhas novas (`avp_core` 5,9 mil, `backend_wii` 3,0 mil). O código original em `3dc/` tem cerca de 346 mil linhas. O `Makefile` compila apenas quatro arquivos originais: `3dc/Maths.c`, `3dc/TABLES.C`, `3dc/avp/extents.c` e `3dc/win95/md5.c`, além do trecho de colisão extraído de `Dynamics.c` para `nrbb_polygon.inl`.
- **O que isso significa.** IA de combate, armas, missões, menus, HUD e o laço de jogo originais **ainda não rodam no Wii**. O que existe são reimplementações mínimas (`avp_core/engine/alien.c`, `combat.c`, `player_motion.c`) e uma prévia de cena. As 83 etapas são verdadeiras, mas a parte mais difícil do porte está à frente.
- **Dependências do Windows no original.** Arquivos de `3dc/` que citam: `windows.h` 16, DirectDraw/Direct3D 35, DirectSound 31, DirectPlay 31, assembly x86 8, `mmsystem` 3.
- **Dados originais.** Não há instalação do AvP Gold nesta máquina (busca em Downloads, Documentos, OneDrive, Emulation e pastas da Steam). Só existem pacotes de sons de terceiros e SDs sintéticos. Todo teste até aqui usou dados sintéticos.
- **Ponto de retomada do Codex.** A última seção de [EXECUCAO-WII.md](EXECUCAO-WII.md): integrar a iluminação no GX, preparar neblina e efeitos aditivos, medir cópia, CMPR e bilinear, testar recarga de ativos com música e avaliar o Locked Cache L1.

## 2. Decisão estratégica

O objetivo de [PLANO.md](PLANO.md) é executar no Wii o código de jogo liberado pela Rebellion. A Fase 5 do documento da raiz altera `STRATEGYBLOCK` e `DYNAMICBLOCK` (fragmentos, colisão, luzes), que só existem no código original. Por isso:

- **Claude** leva o código original ao PowerPC: camada de compatibilidade, Dynamics, entidades, IA, armas, menus, campanhas. As reimplementações mínimas de `avp_core/engine/` servem de andaime e são substituídas item a item pelo original, com a troca registrada.
- **Codex** continua o backend Wii e a camada de dados que o código original vai usar: GX, áudio, entrada, memória, I/O, leitores RIF e FastFile, medição e empacotamento.

O usuário confirma esta leitura. Se não confirmar, a divisão deve ser revista antes de começar.

## 3. Regras para um não furar o trabalho do outro

1. **Um dono por arquivo.** A seção 4 define os donos. Não edite arquivo do outro. Precisa de mudança? Escreva em [COORDENACAO.md](COORDENACAO.md).
2. **Branches e diretórios separados.** Codex: branch `codex/wii`, no diretório atual. Claude: branch `claude/core`, num worktree em `C:\dev\avp-claude`, fora do OneDrive. Ninguém dá push na `master`. O merge é feito pelo usuário.
3. **Passo 0 (pendente, depende do usuário).** Um commit de checkpoint do trabalho atual do Codex na branch `codex/wii`. Sem ele, o worktree do Claude não enxerga a reorganização.
4. **Contratos entre camadas.** `avp_core/platform.h` e `avp_core/audio.h` já existem. O Claude abrirá RFCs para `render.h`, `input.h` e `file.h` antes de ligar o jogo original. O núcleo só chama o backend por esses headers. Quem precisa alterar um contrato abre uma RFC em COORDENACAO.md. Sem resposta, não altera.
5. **Makefile.** Claude edita só as variáveis `ENGINE_*`, `CORE_*`, `GAME_*` e as regras de `avp_core/engine/`, `avp_core/game/` e `3dc/`. Codex edita só `ASSET_*`, `BACKEND_*` e as regras de `backend_wii/` e dos testes de backend. Variável nova leva o prefixo do dono.
6. **Registros separados.** Codex: `EXECUCAO-WII.md` e `ETAPAS.md`. Claude: `EXECUCAO-CLAUDE.md` e `ETAPAS-CLAUDE.md`. No `ROTEIRO-200.md`, cada um marca `[x]` só nos próprios itens. Itens do usuário só o usuário marca.
7. **Nenhum item vira `[x]` sem evidência reproduzível** (comando e resultado registrados). Dado sintético não fecha item que exige dado original ou Wii físico.
8. **Dolphin.** Perfis do Codex começam com `avp-cx-`, os do Claude com `avp-cl-`, dentro de `C:\Users\jose_\Emulation`. Cada um usa só os seus. Nunca encerre processo do outro.
9. **Build.** Cada worktree tem o próprio `build/`. Não rode `make clean` na pasta do outro. `boot.dol`, `boot.elf` e `build/` são artefatos e não vão para o Git.
10. **Passagem de bastão.** Ao fechar um bloco, escreva em COORDENACAO.md: o que mudou, arquivos tocados, como testar e o que o outro precisa fazer.
11. **Em dúvida sobre o dono, não edite. Pergunte.**

## 4. Propriedade de arquivos

Caminhos relativos a `source/AvP_vc/`.

| Caminho | Dono | Observação |
| --- | --- | --- |
| `3dc/**` (código original) | Claude | Adaptações para PowerPC. Mudanças na plataforma ficam em `avp_core/` quando possível. |
| `wii/avp_core/engine/**` | Claude | Andaime atual, a ser substituído pelo original. |
| `wii/avp_core/game/**` (novo) | Claude | Código original adaptado. |
| `wii/avp_core/platform.h` | Claude define, Codex implementa | Contrato. Mudança só por RFC. |
| `wii/avp_core/audio.h` | Claude define, Codex implementa | Contrato. |
| `wii/avp_core/render.h`, `input.h`, `file.h` (novos) | Claude define, Codex implementa | Contratos, via RFC. |
| `wii/avp_core/rif_*`, `fastfile.*`, `asset_*`, `media_decode.*`, `sound_bank.*`, `cd_tracks.*`, `campaign_catalog.*`, `scene_transform.*`, `hierarchy_pose.*`, `preview_camera.*` | Codex | Camada de dados. O Claude consome, não altera. |
| `wii/backend_wii/**` | Codex | GX, áudio, entrada, memória, FAT, vídeo. |
| `wii/tools/**`, `wii/build/`, empacotamento | Codex | |
| `wii/tests/` de backend e dados (`audio_wii_test.c`, `memory_wii_test.c`, `cmpr_test.py`, `media_test.c`, `rif_*_test.c`, `dolphin_audio/camera/texture_formats/profile/memory.py`) | Codex | |
| `wii/tests/` de simulação (`engine_test.c`, `dolphin_collision/combat/alien*/predator/restart/door.py`) e testes novos `claude_*` | Claude | |
| `wii/Makefile` | Dividido | Regra 5. |
| `wii/docs/EXECUCAO-WII.md`, `ETAPAS.md` | Codex | |
| `wii/docs/EXECUCAO-CLAUDE.md`, `ETAPAS-CLAUDE.md`, esta divisão e COORDENACAO.md | Claude cria. Ambos escrevem em COORDENACAO.md. | |
| `wii/docs/ROTEIRO-200.md`, `PLANO.md`, `README.md` | Compartilhados | Só os itens do próprio dono. |
| `Plano_Execucao_Port_AvP_Nintendo_Wii.docx`, `AGENTS.md` | Usuário | |

## 5. Divisão do trabalho

Proporção por esforço estimado: **Claude 61%, Codex 39%**. O Codex tem mais itens (62 contra 47), mas os do Claude pesam mais (campanhas, física, laço de jogo, código original). Itens do usuário: 19.

### 5.1 Claude: 47 itens

| Item | Descrição | Peso |
| --- | --- | --- |
| 036 | Validar a interpretação dos arquivos de configuração originais | alto |
| 045 | Compatibilizar as coordenadas com a escala original do motor | alto |
| 046 | Comparar rotações de instâncias selecionadas com o PC | alto |
| 061 | Conectar o ciclo de quadros do motor à plataforma Wii | alto |
| 062 | Separar a simulação da frequência de apresentação | alto |
| 081 | Ligar a inicialização do motor ao alvo Wii | alto |
| 096 | Trazer a IA de combate utilizada no trecho de Colony | alto |
| 099 | Executar percurso repetível em Colony no Dolphin | alto |
| 107 | Implementar troca de efeitos ambientais por módulo | normal |
| 109 | Portar leitura e layout das fontes de interface | normal |
| 110 | Ligar o menu inicial do código original | alto |
| 111 | Ligar seleção de campanha | alto |
| 112 | Ligar opções de vídeo, áudio e controle | alto |
| 115 | Ligar pausa e menus de fase ao controle | normal |
| 117 | Portar estado de perfil e jogo salvo | alto |
| 124 | Validar objetivos e progressão de Colony | alto |
| 125 | Testar transições e checkpoints da campanha Marine | alto |
| 126 | Validar armas e inventário do Marine | alto |
| 127 | Validar movimento e ataques do Alien | alto |
| 128 | Validar movimento e equipamento do Predator | alto |
| 129 | Portar visões especiais da campanha Predator | alto |
| 130 | Portar sentidos e HUD específicos do Alien | alto |
| 131 | Verificar hierarquias animadas de inimigos | alto |
| 132 | Verificar efeitos dos chefes e criaturas especiais | alto |
| 133 | Validar scripts e eventos por fase | alto |
| 136 | Verificar recarga de campanhas a partir dos salvamentos | normal |
| 137 | Encerrar a campanha Marine em sessão completa | alto |
| 138 | Encerrar a campanha Predator em sessão completa | alto |
| 139 | Encerrar a campanha Alien em sessão completa | alto |
| 140 | Registrar resultados de cobertura das três campanhas | normal |
| 141 | Identificar os modos de rede da edição Gold | alto |
| 142 | Mapear dependências DirectPlay usadas pelo código | alto |
| 143 | Mapear os tipos e tamanhos dos pacotes originais | alto |
| 144 | Definir serialização de rede independente de endianness | alto |
| 147 | Conectar seleção de mapa e regras no lobby | alto |
| 149 | Testar sincronização de movimento e estados de combate | alto |
| 153 | Verificar mensagens, nomes e limites de interface | normal |
| 155 | Testar modos adicionais encontrados no código e dados | alto |
| 159 | Registrar os modos suportados e suas limitações | normal |
| 191 | Executar matriz final de salvamentos e perfis | normal |
| 192 | Confirmar compatibilidade com os dados documentados | normal |
| 199 | Consolidar limitações conhecidas e evidência de desempenho | normal |
| 200 | Fechar o registro das 200 etapas com os resultados confirmados | normal |
| P1 | Pool circular de fragmentos (gibs), teto fixo, reciclando o mais antigo (Plano, Fase 5.1) | alto |
| P2 | Colisão simplificada de fragmentos: teste vertical contra o piso do setor (Plano, Fase 5.2) | alto |
| P3 | Estado de repouso do fragmento após o primeiro contato ou velocidade mínima (Plano, Fase 5.3) | normal |
| P4 | Uma luz dinâmica por explosão, sem luz nos fragmentos e respingos (Plano, Fase 5.4) | normal |

### 5.2 Codex: 62 itens

| Item | Descrição | Peso |
| --- | --- | --- |
| 019 | Comparar o grafo de Colony com a referência de PC | normal |
| 021 | Inventariar os arquivos da instalação Gold de referência | normal |
| 022 | Registrar assinaturas e variantes RIF encontradas na instalação | normal |
| 023 | Verificar diferenças de diretórios das edições Gold e Classic 2000 | normal |
| 024 | Medir o tamanho dos FastFiles e a quantidade de entradas | normal |
| 025 | Comparar nomes de recursos com o índice da versão de PC | normal |
| 033 | Testar mídia ausente e mídia removida durante a carga | normal |
| 039 | Registrar a matriz de compatibilidade dos dados | normal |
| 056 | Montar uma cena com múltiplos módulos de Colony | normal |
| 068 | Implementar transparência usada no mapa de referência | normal |
| 069 | Implementar desenho de sprites e partículas | normal |
| 070 | Portar o caminho de iluminação estática | normal |
| 071 | Portar fontes de iluminação dinâmica necessárias em Colony | normal |
| 091 | Portar mapeamento Wii Remote com Nunchuk | normal |
| 093 | Medir a resposta dos controles em cadências diferentes | normal |
| 102 | Conectar efeitos sonoros originais ao mixer Wii | normal |
| 105 | Ler a música usada nas fases de referência | normal |
| 106 | Reproduzir música sem interromper a carga de recursos | normal |
| 108 | Verificar estabilidade do áudio durante o carregamento | normal |
| 113 | Ler arquivos de idioma da instalação de referência | normal |
| 114 | Validar escalonamento do HUD | normal |
| 116 | Definir e testar o formato de preferências no Wii | normal |
| 118 | Validar atualização atômica de salvamentos | alto |
| 119 | Testar falta de espaço e corrupção de salvamento | alto |
| 134 | Integrar a leitura dos vídeos autorizados da instalação | normal |
| 135 | Testar salto e retorno de vídeos quando o jogo permitir | normal |
| 145 | Implementar transporte local no Wii | normal |
| 146 | Conectar criação e descoberta de sessões | normal |
| 148 | Testar início de partida com dois clientes | normal |
| 150 | Testar ingresso tardio onde o modo suportar | normal |
| 151 | Testar desconexão durante uma partida | normal |
| 152 | Testar reinício e troca de mapa | normal |
| 154 | Validar cenários de latência em rede local | normal |
| 156 | Medir uso de CPU e memória da sessão | normal |
| 160 | Reexecutar as sessões de regressão dos modos cobertos | normal |
| 161 | Fixar os percursos de medição em três campanhas | normal |
| 165 | Medir capacidade de MEM1 disponível ao homebrew | normal |
| 166 | Medir capacidade de MEM2 disponível ao homebrew | normal |
| 167 | Medir picos de memória na troca de fase | normal |
| 172 | Otimizar o volume de leitura na transição de fase | normal |
| 174 | Testar recuperação após interrupções recorrentes de mídia | normal |
| 175 | Medir áudio e renderização sob carga simultânea | normal |
| 176 | Comparar cadências de 30 e 60 FPS em cenários representativos | normal |
| 178 | Rever qualidade gráfica conforme o orçamento aprovado | normal |
| 179 | Rodar regressão de desempenho após o último ajuste | normal |
| 180 | Publicar internamente os resultados no registro do projeto | normal |
| 181 | Preparar um build release reproduzível | normal |
| 182 | Verificar assinaturas e seções dos artefatos DOL | normal |
| 183 | Preparar layout do Homebrew Channel | normal |
| 184 | Documentar a origem e organização dos dados exigidos | normal |
| 189 | Testar navegação e saída com Wii Remote | normal |
| 194 | Verificar que o pacote contém apenas os arquivos previstos | normal |
| 195 | Registrar versões de compilador e bibliotecas do release | normal |
| 196 | Verificar as instruções de compilação em ambiente novo | normal |
| 197 | Executar a suíte final no Dolphin | normal |
| F1 | Neblina por pixel com GX_SetFog (Plano, Fase 4.2) | normal |
| F2 | Blending aditivo para flares, luzes e explosões (Plano, Fase 4.2) | normal |
| F3 | Passe de bloom 160x120 com sobreposição aditiva via TEV (Plano, Fase 4.2) | alto |
| L1 | Locked Cache L1: avaliar um caminho com transferência mensurável (Plano, Fase 2) | normal |
| K1 | Mapeamento do Classic Controller em twin-stick (Plano, Fase 6.1) | normal |
| K2 | Mira por infravermelho do Wii Remote com zona morta configurável (Plano, Fase 6.1) | alto |
| B1 | Barras de tempo de CPU e GPU na tela e teste de estresse com 15+ Aliens e lança-granadas (Plano, Fase 6.2) | normal |

### 5.3 Usuário (dados originais e Wii físico): 19 itens

| Item | Descrição | Peso |
| --- | --- | --- |
| 031 | Medir chamadas e bytes lidos em USB | normal |
| 040 | Comparar a taxa de carregamento com o Wii físico | normal |
| 059 | Comparar capturas de referência de Colony | normal |
| 060 | Executar a carga de Colony em ciclos consecutivos no Wii | normal |
| 074 | Testar NTSC interlaçado | normal |
| 075 | Testar saída progressiva em hardware compatível | normal |
| 076 | Testar PAL e ritmo a 50 Hz | normal |
| 080 | Comparar qualidade e desempenho do backend no Wii | normal |
| 100 | Executar o primeiro trecho jogável no Wii físico | normal |
| 120 | Verificar apresentação, menus e áudio em hardware | normal |
| 157 | Testar dois Wiis físicos em rede local | normal |
| 158 | Testar interoperabilidade com a edição de PC compatível | normal |
| 173 | Testar sessão prolongada de jogabilidade | normal |
| 177 | Selecionar o orçamento final de quadros com dados do Wii | normal |
| 185 | Testar instalação do pacote em SD limpo | normal |
| 186 | Testar instalação equivalente em USB compatível | normal |
| 190 | Executar matriz final de modos de vídeo no Wii | normal |
| 193 | Revisar requisitos de redistribuição dos componentes | normal |
| 198 | Executar aceitação final das campanhas em hardware | normal |

Para esses itens os agentes preparam o teste e o procedimento, e o usuário executa e informa o resultado.

## 6. Ordem de trabalho

**Claude (marcos, sem datas):**

- M0. Worktree e baseline: build e suíte verdes antes de qualquer mudança.
- M1. Camada de compatibilidade e primeiros arquivos originais no PowerPC (tipos, matemática, listas de entidades), com testes comparando com a referência x86, como já é feito em `engine_x86_reference.ps1`.
- M2. Dynamics e fragmentos originais no PowerPC, depois P1 a P4 (física de explosões) com medição antes e depois.
- M3. Laço de jogo original (061, 062, 081), IA de combate (096) e armas.
- M4. Menus, perfis e salvamentos (109 a 119), com o Codex cuidando da gravação atômica (118, 119).
- M5. Campanhas Marine, Predator e Alien (124 a 140).
- M6. Análise de rede e multiplayer (141 a 159).

**Codex:**

1. Aceite em COORDENACAO.md e passo 0.
2. Fechar o ponto de retomada atual: iluminação, F1, F2, F3, medições de cópia, CMPR e bilinear.
3. K1 e K2 (controles), 102 a 108 (áudio com dados reais quando houver), 019 a 040 (compatibilidade de dados).
4. L1, desempenho (161 a 180), B1 e empacotamento (181 a 197).

O Claude publicará cedo as RFCs de `render.h` e `input.h`, porque o Codex precisa delas antes de M3.

## 7. Bloqueios que dependem do usuário

1. **Instalação do AvP Gold.** Sem ela, nenhum item de verificação com dados reais fecha. Informar o caminho, ou copiar `avp_rifs`, `fastfile` e `3dc/CD Tracks.txt`.
2. **Wii físico.** Itens da tabela 5.3.
3. **Passo 0.** Autorizar o commit de checkpoint.
4. **OneDrive.** O repositório está dentro do OneDrive. Isso arrisca sincronizar `build/` e `.git` no meio de uma compilação. Recomendo mover o repositório para fora do OneDrive ou excluir a pasta da sincronização.
5. **Confirmar a decisão da seção 2.**

## 8. Aceite do Codex

Antes de editar qualquer arquivo, o Codex escreve em COORDENACAO.md uma entrada "Codex ciente" com data e hora, um resumo da sua parte em três linhas e suas discordâncias. Sem essa entrada, não começa.
