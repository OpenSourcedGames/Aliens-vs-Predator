# Campanhas da edição Gold no porte Wii

O seletor usa a ordem dos arrays `MarineEpisodes`, `PredatorEpisodes` e `AlienEpisodes`. Os nomes de arquivo vêm de `RifNamesForEnvironments` na posição numérica do enum, como nas funções `SetLevelToLoadFor*`. O teste `python -B wii/tests/dolphin_campaign.py --catalog` compara as 32 posições do catálogo Wii e a divisão entre fases básicas e bônus com os arquivos do PC. [Tabelas do PC](../../3dc/avp/win95/Frontend/AvP_EnvInfo.c) · [Enum e contagens](../../3dc/avp/win95/Frontend/AvP_EnvInfo.h)

Cada nome da tabela corresponde a `avp_rifs/<nome>.rif`. Guarde os RIFs soltos sob `apps/avp-gold/data` ou preserve as rotas do FastFile em `fastfile/ffinfo.txt`.

| Ordem | Marine | Predator | Alien |
| --- | --- | --- | --- |
| 1 | `derelict` | `fall` | `temple` |
| 2 | `genshd1` | `area52` | `escape` |
| 3 | `invasion` | `vaults` | `nost03` |
| 4 | `odobenus` | `furyall` | `stat101` |
| 5 | `sulaco` | `caverns` | `breakout` |
| 6 | `hangar` | `battle` | `invasion_a` (bônus) |
| 7 | `temple_m` (bônus) | `invasion_p` (bônus) | `derelict_a` (bônus) |
| 8 | `vaults_m` (bônus) | `escape_p` (bônus) | `sulaco_a` (bônus) |
| 9 | `nost03_m` (bônus) | `temple_p` (bônus) | `caverns_a` (bônus) |
| 10 | `stat101_m` (bônus) | `breakout_p` (bônus) | `furyall_a` (bônus) |
| 11 | `fall_m` (bônus) | `sulaco_p` (bônus) | |

## Recursos do jogo original

- Marine carrega `avp_huds/marwep.rif` e `avp_huds/marine.rif`. Predator usa `avp_huds/pred_hud.rif` e `avp_huds/predator.rif`. Alien usa `avp_huds/alien_hud.rif` e `avp_huds/alien.rif`. A fonte também tem um caminho de demonstração separado para os dois RIFs do Alien. [Carregador de jogador do PC](../../3dc/avp/win95/system.c)
- O PC usa o primeiro `AVPSTART` em `SPECLOBJ`. O RIF pode especificar o diretório de áudio em `SOUNDDIR` e as rotas locais em `AVPPATH2`. As texturas vêm dos nomes registrados pela fase e pelos modelos. O uso de nomes, estratégias e recursos por fase precisa ser verificado com os arquivos Gold instalados. [Carregador RIF do PC](../../3dc/avp/win95/Projload.cpp)
- Os efeitos de água pedem arquivos específicos em `Envrnmts`. `derelict` usa `derelict/water.RIM`, `genshd1` usa `GenShd1/colonywater.RIM`, `fall` e `fall_m` usam `fall/stream_water.RIM`, e `invasion_a` usa `Invasion/water2.RIM` e `Invasion/water-shaft.RIM`. A fonte prevê vídeo no cenário de `hangar` quando os efeitos FMV estão habilitados. [Texturas especiais](../../3dc/avp/win95/d3d_hud.cpp) · [Efeitos especiais](../../3dc/avp/win95/d3d_render.cpp)
- A campanha original usa textos localizados por episódio, vídeos de introdução e encerramento por espécie em `FMVs`, e listas de trilhas por nível em `CD Tracks.txt`. O perfil registra a melhor dificuldade concluída por episódio. Terminar todos os níveis básicos libera os dois primeiros bônus em Easy, quatro em Medium ou cinco em Hard, considerando o menor nível de dificuldade registrado nas conclusões. [Fluxo e desbloqueios](../../3dc/avp/win95/Frontend/AvP_Menus.c) · [Seleção de trilhas](../../3dc/avp/CDTrackSelection.cpp)

## Seletor de prévias no Wii

Crie o arquivo vazio `apps/avp-gold/data/wii-level-menu` para abrir o seletor. Esquerda e direita trocam a campanha, cima e baixo trocam a fase, e A abre o RIF. START no GameCube ou HOME no Wii Remote volta da fase ao seletor. Pressione novamente no seletor para encerrar o aplicativo. As fases bônus ficam disponíveis para diagnóstico.

Marine usa a simulação de movimento e combate já ligada ao porte. Predator usa a colisão, a postura e a movimentação terrestre, incluindo salto. O equipamento da campanha Predator ainda está em desenvolvimento. As fases Alien usam câmera livre quando há um ponto inicial e vista ortográfica quando ele falta. O modo direto sem o marcador abre Colony. O modo de diagnóstico `wii-memory` mede cada tentativa de carga e descarga selecionada.
