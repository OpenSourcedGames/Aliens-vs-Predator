# Aliens versus Predator Gold para Wii

Este alvo homebrew usa devkitPPC, libogc e libfat. A prévia lê geometria, objetos e módulos de um RIF simples ou Huffman e desenha a cena pelo GX. Nas cenas sintéticas validadas no Dolphin, o Marine caminha, salta, colide com paredes e aciona uma porta por painel. A tela de diagnóstico exibe os totais de dados carregados e o tempo de leitura. A execução de Colony com os dados originais ainda precisa ser verificada.

O [plano do porte](docs/PLANO.md) detalha as fases e seus critérios de aceitação. O [roteiro de 200 etapas](docs/ROTEIRO-200.md) acompanha as tarefas verificáveis. O [registro de etapas](docs/ETAPAS.md) documenta as implementações, os resultados de compilação e os testes de execução pendentes. O [mapa de recursos](docs/RECURSOS.md) relaciona os caminhos de mídia aos carregadores originais de PC.

O [registro de execução do novo plano Wii](docs/EXECUCAO-WII.md) acompanha as fases do documento da raiz, com evidências, pendências e o ponto de retomada.

## Compilação

Instale o grupo `wii-dev` do [devkitPro](https://github.com/devkitPro/installer/releases). No Windows, use o terminal MSYS2 fornecido pelo instalador. Na pasta `source/AvP_vc/wii`, execute:

```sh
make
```

O alvo gera `boot.dol` nesta pasta. Copie-o para `apps/avp-gold/boot.dol` em um cartão SD ou pendrive FAT e abra o aplicativo pelo Homebrew Channel.

Use `make core` para compilar apenas o núcleo em PowerPC. `avp_core/` contém a simulação e os leitores de dados. `backend_wii/` reúne GX, controles, volumes FAT, áudio e serviços do console.

Para testar a leitura, copie `avp_rifs/genshd1.rif` da sua instalação de AvP Gold para `apps/avp-gold/data/avp_rifs/genshd1.rif` no mesmo volume. Pressione **HOME** no Wii Remote ou **START** no controle de GameCube para sair.

Crie `apps/avp-gold/data/wii-level-menu` como arquivo vazio para escolher outros RIFs das três campanhas. Use o direcional e pressione **A** para abrir a fase. **START** ou **HOME** volta ao seletor e encerra o aplicativo quando usado novamente no seletor. O catálogo documenta a ordem das fases principais, os bônus e os recursos da versão de PC. [Campanhas e seletor](docs/CAMPANHAS.md)

Se esse recurso estiver dentro de um FastFile, copie o diretório `fastfile` para `apps/avp-gold/data/fastfile`, incluindo `ffinfo.txt` e os arquivos referenciados por ele. A aplicação tenta primeiro o RIF solto. Em seguida, usa os prefixos do `ffinfo.txt` para localizar a entrada e passa somente o intervalo da fase ao leitor.

Para pré-converter texturas opacas, use Python com Pillow e execute `python wii/tools/convert_cmpr.py <dados-extraidos> <destino>/wii-textures` na pasta `source/AvP_vc`. Preserve os caminhos relativos de origem, como `textures/gun.bmp`. Copie o diretório gerado `wii-textures` para `apps/avp-gold/data/`. A prévia procura `wii-textures/textures/gun.bmp.tpl` para esse material e usa o carregador existente se o TPL estiver ausente ou inválido. O conversor aceita BMP, PPM e PNM, informa quanto mudou a cor e pula texturas com transparência ou erro acima dos limites. Use um diretório de destino novo quando atualizar um conjunto de texturas.

O GX aplica filtro bilinear às texturas da prévia. Para comparar com o filtro de vizinho mais próximo, crie o arquivo vazio `apps/avp-gold/data/wii-nearest-textures` e reabra a fase. No Dolphin, gere e verifique uma cena de bordas com `dolphin_texture_formats.py <perfil> --filter bilinear` e depois com `--filter nearest`. Acrescente `--cmpr` para a textura comprimida e `--minify` para testar redução. Use os mesmos argumentos na preparação e na verificação com `--check`.

Em 480i ou 480p, o arquivo vazio `apps/avp-gold/data/wii-video-aa` habilita a antisserrilha do GX na prévia. O raster interno passa a 640 × 248 e a saída continua em 640 × 480. Para comparar a cópia com e sem filtro vertical, use `apps/avp-gold/data/wii-video-copy-sharp` para selecionar a cópia direta. Cada opção é lida ao abrir a fase.

No Dolphin, use `dolphin_texture_formats.py <perfil> --video default` para o controle, ou escolha `aa`, `sharp` ou `aa-sharp`. Acrescente `--interlaced` para 480i. Para a sonda de XFB, habilite a cópia para RAM com `XFBToTextureEnable=False` em `[Hacks]` no perfil gráfico e permita o filtro de cópia com `DisableCopyFilter=False` em `[Enhancements]`. Após o replay, adicione `--check` mantendo as opções da geração.

O diagnóstico procura objetos vinculados às malhas locais carregadas. O GX desenha as instâncias com as posições e orientações registradas, compartilhando um vetor de vértices por malha. Se nenhuma malha tiver uma instância utilizável, a primeira aparece no espaço local. O limite inicial da prévia é de 128 malhas em até 4 MiB de geometria residente e 256 instâncias. A prévia aplica texturas opacas compatíveis com os nomes de recursos encontrados no volume. As faces sem textura utilizável permanecem com cor sólida. O canal **OSReport EXI** registra os totais e as leituras de pixel. Para usar as leituras no Dolphin, habilite o acesso da CPU ao EFB no perfil de teste.

Com um ponto inicial `AVPSTART` válido, a prévia abre em perspectiva. No GameCube, use o analógico esquerdo para deslocar e o C-Stick para olhar. No Wii Remote com Nunchuk, use o analógico para deslocar e o direcional para olhar. Quando o RIF tem módulos com polígonos carregados, o movimento usa a caixa de colisão do Marine, aplica gravidade e atualiza o módulo que contém o personagem. Pressione Y no GameCube ou C no Nunchuk para saltar. Segure X no GameCube ou Z no Nunchuk para agachar. Depois de soltar, o Marine se levanta assim que há espaço acima. Na câmera livre de arquivos sem esses módulos, Y/X ou C/Z sobem e descem. Os arquivos sem um início utilizável abrem a prévia ortográfica.

Para ajustar a mira, crie `apps/avp-gold/data/wii-controls.cfg` no volume que forneceu o RIF. Este exemplo usa 175% da velocidade de rotação e inverte o eixo vertical.

```text
avp-camera 1
sensitivity=175
invert_y=1
```

O intervalo de `sensitivity` é de 25 a 300. Use `invert_y=0` para manter a direção vertical padrão. A prévia lê o arquivo ao abrir. Arquivos ausentes ou inválidos deixam a sensibilidade em 100% e a inversão desligada. As opções valem para os dois controles e preservam a velocidade de deslocamento.

## Testes de RIF e FastFile

`make tests` gera `rif-tests.dol`, que pode ser aberto no Dolphin ou copiado como `apps/avp-rif-tests/boot.dol`. A tela registra o resultado de cada caso. A suíte gera os arquivos sintéticos em memória. No Dolphin, habilite **OSReport EXI** e a gravação em arquivo para preservar os resultados em `Logs/dolphin.log`.

Para exercitar a saída de áudio, execute `python wii/tests/dolphin_audio.py prepare <pasta-do-SD-virtual>` da raiz do código. Habilite o SD virtual com sincronização de pastas e, na seção `[DSP]` do perfil do Dolphin, defina `DumpAudio=True` e `DumpAudioSilent=True`. Abra `rif-tests.dol` e aguarde `AVP: suite RIF OK` no log. Encerre a emulação para finalizar os arquivos em `Dump/Audio`. Rode `python wii/tests/dolphin_audio.py check <wav-dsp-de-48-kHz>` no WAV DSP de 48 kHz, normalmente o arquivo que termina em `_dspdump1.wav`. O verificador mede as quatro frequências e a separação de canais.

Para repetir a verificação da câmera no Dolphin ARM64 para Windows, execute `python wii/tests/dolphin_camera.py <perfil> --cpu arm64` da raiz do código. Use `--widescreen` para gerar o replay em 16:9. Configure o perfil com o SD virtual sincronizado à subpasta `sd` gerada e inicie o `boot.dol` com `--movie <perfil>/camera.dtm`. O log registra a projeção, as cores amostradas, os quadros atualizados pelo controle e a reconexão. Para controlar a prévia manualmente, abra o mesmo DOL com o perfil e sem o replay.

Para testar múltiplas formas e texturas no mesmo quadro, execute `python wii/tests/dolphin_meshes.py <pasta-do-SD-virtual>` da raiz do código e abra `boot.dol` em um perfil com acesso ao EFB. O log da cena deve registrar três malhas, quatro instâncias, duas texturas e os pixels laterais `32,192,64` e `224,48,96`.

Use `--check` no gerador para conferir os pixels e os contadores GX no log do perfil que contém o SD virtual. Acrescente `--mixed` aos dois comandos para inserir um lote sólido entre lotes que usam a mesma textura. O log registra mudanças de modo e de recursos por quadro, tempo de submissão e espera por `GX_DrawDone` na abertura da prévia, na primeira atualização da vista e no primeiro quadro com animação.

Para reproduzir a queda, a caminhada entre módulos e o salto, execute `python -B wii/tests/dolphin_collision.py <perfil> --cpu arm64` e use a subpasta `sd` gerada como SD virtual. Abra `boot.dol` com o `camera.dtm` desse perfil. O log registra os dois módulos, o apoio no piso, a transição de 17 para 53, o contato com a parede e a aterrissagem após o salto.

Acrescente `--crouch` à geração do perfil para testar um vão baixo. Execute o replay com o mesmo procedimento e valide o registro com `python -B wii/tests/dolphin_collision.py <perfil> --check-crouch`. O teste verifica o bloqueio em pé, a passagem agachado, o salto contra o teto e a volta à postura em pé após a saída.

Para testar uma porta vinculada a um painel, gere o perfil com `python -B wii/tests/dolphin_door.py <perfil> --cpu arm64` e abra o DOL com esse SD virtual e `camera.dtm`. Verifique o resultado com `python -B wii/tests/dolphin_door.py <perfil> --check`. Para testar manualmente, abra o DOL com o mesmo perfil e pressione A mirando o painel pelo lado de entrada.

Pressione Z no GameCube ou + no Wii Remote para pausar e retomar a prévia em primeira pessoa. O ícone de pausa aparece sobre a cena congelada. Para testar a pausa no meio da abertura de uma porta, acrescente `--pause` tanto à geração do perfil de porta quanto à verificação do replay. Mantenha o acesso da CPU ao EFB habilitado para validar as cores do ícone.

Acrescente `--audio left` ou `--audio right` à geração e à verificação do perfil de porta para carregar três tons sintéticos do banco `common.ffl`. No Dolphin, ative a captura de áudio DSP descrita acima. Depois do replay, passe o WAV de 48 kHz a `dolphin_door.py <perfil> --check --audio left --capture <wav>` ou use `right` para o perfil correspondente. Com `--pause` nos dois comandos, a verificação também cobre o silêncio durante a pausa e o retorno do som contínuo na retomada.

Para usar a seleção de música do AvP Gold, copie `3dc/CD Tracks.txt` para `apps/avp-gold/data/` e coloque suas faixas extraídas em `apps/avp-gold/data/music/`, com nomes como `track01.wav` e `track02.wav`. Use WAV PCM de 8 ou 16 bits, mono ou estéreo, de até 48 kHz. Os números nos nomes seguem a tabela. A prévia usa a lista da fase, recorre à lista da espécie quando a fase não tem faixas próprias e avança para a próxima faixa disponível ao concluir cada uma.

Um WAV com o nome do RIF, como `music/genshd1.wav` para Colony, tem prioridade sobre a tabela e toca uma única vez. A música pausa junto com a cena.

No replay de porta com `--audio left --pause`, acrescente `--music end`, `--music cancel` ou `--music invalid` à geração e à verificação para testar, respectivamente, o fim da faixa, o cancelamento ao sair e a recuperação de um WAV truncado. Passe a captura DSP aos casos com áudio e use `Backend=No audio output` no perfil do Dolphin para gravar sem reprodução nos alto-falantes.

Use `--music cd` para testar a seleção e a repetição das faixas pela tabela, com uma entrada ausente entre duas faixas válidas.

Para comparar o ponto fixo com a versão de PC, execute `wii/tests/engine_x86_reference.ps1 <pasta-do-SD-virtual>` no Windows PowerShell x86. Em Windows de 64 bits, o executável x86 fica em `C:\Windows\SysWOW64\WindowsPowerShell\v1.0\powershell.exe`. Abra `rif-tests.dol` no Dolphin com o SD virtual que recebeu o arquivo. O log deve registrar `AVP motor: OK referencia x86 em 1024 de 1024 vetores`.

Na prévia com colisão, **R** no GameCube ou **B** no Wii Remote dispara o rifle de pulso. A mira indica a direção do tiro e a recarga começa automaticamente quando o carregador esvazia. Para testar os alvos e o bloqueio pela porta, gere um perfil com `python -B wii/tests/dolphin_combat.py <perfil> --cpu arm64`, abra `boot.dol` com o SD e o `camera.dtm` gerados e valide o replay com `python -B wii/tests/dolphin_combat.py <perfil> --check`.

Quando o Marine morre em um volume de dano, pressione **A** para reiniciar a cena no ponto inicial. Para verificar a morte e o reinício, gere o perfil com `python -B wii/tests/dolphin_restart.py <perfil> --cpu arm64` e valide o replay com `python -B wii/tests/dolphin_restart.py <perfil> --check`. Acrescente `--instant` aos dois comandos para usar um volume de morte instantânea.

Para verificar uma hierarquia animada, gere o perfil com `python -B wii/tests/dolphin_hierarchy.py <perfil> --cpu arm64`. Abra `boot.dol` com o SD virtual e o `camera.dtm` desse perfil. A prévia ortográfica reproduz a sequência e sai com START ou HOME. Após o replay, execute `python -B wii/tests/dolphin_hierarchy.py <perfil> --check` para conferir os vínculos, os pixels do ciclo e o vetor de posições compartilhado.

A prévia do Marine procura `apps/avp-gold/data/avp_huds/marwep.rif`, inclusive dentro de FastFile. Quando encontra o modelo `Pulse Rifle`, desenha a arma em primeira pessoa com as sequências de disparo e recarga. O HUD mostra saúde, armadura, cartuchos no carregador e carregadores de reserva. Para reproduzir o teste, execute `python -B wii/tests/dolphin_hud.py <perfil> --cpu arm64`, abra o DOL com o SD e o replay gerados e use `python -B wii/tests/dolphin_hud.py <perfil> --check`. Acrescente `--archive` aos dois comandos para testar o FastFile.

Um RIF com um registro ativo de Alien padrão pode carregar a biblioteca `avp_huds/hnpcalien.rif` para um encontro em primeira pessoa. Gere o perfil com `python -B wii/tests/dolphin_alien.py <perfil> --cpu arm64`, abra o DOL com o SD virtual e o replay, e valide com `python -B wii/tests/dolphin_alien.py <perfil> --check`. Use `--death` nos dois comandos para verificar a morte do Marine e o reinício.

Para medir a prévia em primeira pessoa, crie o arquivo vazio `apps/avp-gold/data/wii-profile` e inicie um novo trecho. Ao sair com START ou HOME, as linhas `AVP perfil:` mostram mediana, percentil 95, máximo e número de amostras acima do orçamento nominal do modo de vídeo. A coleta cobre até 4.096 quadros ativos. O tempo total vai do início da simulação até a entrega do framebuffer e exclui a espera pelo VSync. Os tempos de submissão e espera do GX consideram os quadros que realmente redesenham, excluídos os quadros com leitura de pixels do EFB. O comando `python -B wii/tests/dolphin_profile.py <perfil> --cpu arm64` gera um exemplo com a perseguição do Alien. Após o replay, acrescente `--check` para validar o log.

As linhas `AVP memoria:` mostram na inicialização os bytes livres nas arenas MEM1 e MEM2 e a ocupação do heap C. Para medir o ciclo de vida de uma fase, crie o arquivo vazio `apps/avp-gold/data/wii-memory` antes de iniciar o DOL. Nesse modo de diagnóstico, START ou HOME descarrega a cena, que é reaberta até completar três ciclos na mesma sessão. O resumo registra o maior valor nos pontos amostrados e a diferença de heap ativo após cada descarga. Remova o arquivo para voltar à saída em um ciclo. Para reproduzir no Dolphin, use `python -B wii/tests/dolphin_memory.py <perfil> --cpu arm64` e acrescente `--check` após o replay. A opção `--audio` nos dois comandos verifica a descarga com o som de uma porta em movimento.

Em um ambiente POSIX com compilador C e `fmemopen`, a suíte de leitores de mídia e RIF pode ser executada diretamente a partir desta pasta:

```sh
cc -std=gnu11 -O2 -Wall -Wextra avp_core/rif_probe.c avp_core/fastfile.c avp_core/asset_reader.c avp_core/asset_source.c \
   avp_core/scene_transform.c avp_core/rif_topology.c avp_core/media_decode.c avp_core/rif_material.c \
   avp_core/preview_camera.c avp_core/rif_mesh_set.c avp_core/rif_strategy.c ../3dc/win95/md5.c \
   tests/rif_probe_test.c tests/media_test.c tests/rif_material_test.c \
   -lm -o /tmp/avp-rif-tests
/tmp/avp-rif-tests
```
