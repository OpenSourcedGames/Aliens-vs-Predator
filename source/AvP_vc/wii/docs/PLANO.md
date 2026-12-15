# Plano do porte para Nintendo Wii

O objetivo é executar no Wii o código de jogo liberado pela Rebellion com os dados originais do AvP Gold. A primeira versão jogável terá como recorte uma sessão da campanha Marine em Colony, cuja fase usa o arquivo `genshd1.rif`. Esse recorte foi escolhido para exercitar a cadeia de carregamento, a geometria, a colisão, a entrada e a apresentação antes de estender a cobertura às demais campanhas.

## Ciclo de quatro etapas — Da leitura RIF à primeira imagem GX

1. **Índices de polígonos.** Interpretar os registros de `SHPPOLYS`, conferir o terminador e validar as referências quando a forma possui um bloco de vértices local. Cobrir a ordem invertida entre os blocos de vértices e polígonos.
2. **Malha e prévia.** Montar a primeira forma que cabe no orçamento de diagnóstico, converter quadriláteros em triângulos e submeter as posições indexadas ao GX. Projetar a forma em coordenadas locais com enquadramento proporcional.
3. **Verificação no Dolphin.** Executar a regressão de RIF, FastFile e malha. Renderizar o mesmo quadrilátero sintético a partir de um RIF solto e de uma entrada FastFile. Verificar por leitura de pixel que a geometria aparece na imagem produzida pelo GX.
4. **Registro e entrega.** Atualizar as instruções de compilação, documentar o orçamento da prévia e preservar a evidência dos testes. Registrar a necessidade do arquivo original para ligar formas, objetos e transformações de Colony.

## Ciclo de oito etapas — Instâncias de objetos no GX

1. Revalidar o DOL e a suíte de 29 casos do ciclo anterior.
2. Ler o identificador de `SHPHEAD1` para a forma que entra na prévia.
3. Ler `RBOBJECT` e `OBJHEAD1` com limites de bloco e de nome.
4. Associar objetos à forma pelo identificador, cobrindo ordenação livre e identificadores ambíguos.
5. Converter o quaternion registrado pelo PC em uma matriz e tratar orientações inválidas.
6. Enquadrar a cena e desenhar múltiplas instâncias usando o mesmo buffer de vértices indexado.
7. Executar regressão com RIF simples e Huffman e confirmar o desenho no Dolphin com RIF solto e FastFile.
8. Documentar a validação, os limites do diagnóstico e o que falta para testar a fase original.

## Fase 0 — Compilação e inicialização homebrew

- Compilar e vincular um alvo devkitPPC com libogc e libfat sem alterações no projeto Win32.
- Produzir um `boot.dol` para PowerPC e verificar o ponto de entrada e a integridade das seções.
- Abrir o DOL no Dolphin e via Homebrew Channel. Confirmar vídeo, saída com Wii Remote e GameCube e mensagens para mídia ou arquivo ausente.
- Confirmar montagem de SD e USB com o arquivo da fase e registrar as versões das ferramentas usadas.

**Aceitação** — Compilação limpa reproduzível e execução registrada no Dolphin e no Wii. A compilação está concluída e o Dolphin já executa a suíte e o diagnóstico pelo SD virtual. A apresentação e a saída por controle ainda precisam de confirmação em hardware.

## Fase 1 — Recursos e carregamento de Colony

- Ler os contêineres RIF `REBINFF2` e `REBCRIF1` em little-endian e verificar tamanhos e limites de blocos. A regressão com arquivos sintéticos passou no Dolphin.
- Comparar o inventário de blocos de um `genshd1.rif` original com o resultado do carregador de referência. Levantar os tipos necessários para geometria, texturas, colisão, objetos e pontos de início.
- Adaptar o acesso FastFile a partir de `3dc/avp/win95/FFREAD.CPP` e `FFSTDIO.CPP`. A busca de Colony via `ffinfo.txt` e leitura de uma entrada delimitada já passaram pelo SD virtual. Aplicar o mesmo mecanismo ao acesso a texturas e áudio quando esses carregadores forem ligados ao motor.
- Converter os tipos de bloco necessários para as estruturas do motor com leitura explícita dos campos serializados. O diagnóstico de `REBSHAPE` já lê coordenadas de `SHPRAWVT` e contabiliza os registros de `SHPPOLYS`; resta carregar a geometria e aplicar as associações e transformações dos objetos. Portar os demais tipos quando uma fase ou funcionalidade exigir.
- Medir o tempo de montagem e carga em SD e USB, o pico de memória durante a carga e a memória recuperada ao descarregar a fase.

**Aceitação** — Colony carrega com geometria, colisão, ponto de início e recursos necessários ao primeiro cenário. Três ciclos de carga e descarga convergem para a mesma ocupação de memória.

## Fase 2 — Primeiro trecho jogável

- Ligar a inicialização de jogo, a simulação e o ciclo de quadro do projeto original à plataforma Wii. Substituir as dependências de Win32, assembly x86 e APIs de tempo usadas nesse caminho.
- Implementar a apresentação GX para geometria opaca, texturas, profundidade e HUD básico. Comparar enquadramento e orientação de texturas com a versão de PC.
- Mapear ações do motor para Wii Remote com Nunchuk e controle de GameCube, incluindo pausa e recuperação após desconexão.
- Implementar o caminho de áudio para os efeitos e a saída estéreo do trecho. Verificar que leitura de mídia e renderização não interrompam a alimentação do áudio.
- Exercitar movimento, colisão, combate, HUD, pausa e reinício em Colony.

**Aceitação** — É possível iniciar o trecho Marine, jogar, reiniciar e sair no Wii físico. Há um percurso repetível para medir desempenho e comparar alterações.

## Fase 3 — Campanhas e apresentação

- Portar menus, perfis, preferências e salvamentos, incluindo interrupção de gravação e recuperação do estado anterior.
- Completar os materiais e efeitos do renderizador, incluindo transparência, iluminação, visões e HUDs das três espécies.
- Portar música, diálogos, efeitos posicionais e a reprodução de vídeos usada pelos menus e campanhas.
- Validar progressão de fases, checkpoints e finais de Marine, Predator e Alien. Registrar diferenças de dados entre edições antes de declarar compatibilidade.

**Aceitação** — As três campanhas passam por uma execução do início ao fim e os salvamentos são recarregados após reiniciar o aplicativo.

## Fase 4 — Multiplayer e modos adicionais

- Inventariar os modos e recursos de rede presentes na edição Gold e mapear as dependências de DirectPlay.
- Adaptar transporte, sessão e lobby para as operações de rede disponíveis no Wii. Validar o protocolo e o formato dos pacotes antes de definir compatibilidade com o PC.
- Verificar criação e entrada em partidas, transições de mapas, desconexões e retomada em rede local.
- Cobrir os modos adicionais que estiverem presentes no código e nos dados da edição de referência.

**Aceitação** — Modos cobertos têm casos de teste registrados e partidas concluídas entre consoles em rede local. A interoperabilidade com PC tem uma verificação específica.

## Fase 5 — Otimização, compatibilidade e distribuição

- Medir CPU e GPU por quadro no percurso de Colony e em cenários intensos das três campanhas. Registrar mediana, percentil 95 e quadros que ultrapassam o orçamento.
- Medir memória em cada arena disponível, alocações transitórias e picos na troca de fase. Conferir estabilidade com sessões longas e carga e descarga repetidas.
- Ajustar lotes de geometria, trocas de estado GX, formatos de textura, streaming de áudio e tamanho dos buffers de mídia usando as medições como referência.
- Validar modos de vídeo NTSC e PAL, SD e USB, controles, áudio e salvamentos em Wii físico. Registrar o ambiente e os ajustes usados em cada teste.
- Empacotar o homebrew, listar os dados do jogo exigidos e publicar instruções de compilação e instalação junto com o pacote.

**Aceitação** — Executável e instalação reproduzíveis. Os resultados demonstram cumprimento dos orçamentos finais aprovados e cada campanha tem cobertura registrada de desempenho e estabilidade.

## Orçamentos e instrumentação

- **Quadro** — A primeira meta é 30 quadros por segundo, com orçamento de 33,3 ms por quadro. Registrar tempos de simulação, preparação de geometria, submissão GX e espera por vídeo. Medir separadamente a duração da fila de GPU antes de atribuir gargalos ao renderizador. Avaliar 60 quadros por segundo, com 16,7 ms por quadro, após medir cenas representativas no console.
- **Memória** — O Wii dispõe de 24 MiB em MEM1 e 64 MiB em MEM2. Registrar a capacidade efetivamente disponível ao homebrew antes de fixar os orçamentos do motor. Medir uso residente e pico por arena, incluindo buffers temporários e recursos retidos após a troca de fase. [Mapa de memória do Wii](https://www.wiibrew.org/wiki/Memory_map)
- **Mídia** — Medir tempo, bytes lidos e quantidade de operações ao carregar a mesma fase em SD e USB. A leitura RIF em fluxo já limita o armazenamento temporário da descompressão a uma tabela de 4 KiB e um buffer de 4 KiB, mais o estado do leitor.
- **Comparação** — Registrar modelo do console, modo de vídeo, configuração, mídia, fase, percurso e código compilado. Usar o Dolphin para testar comportamento e usar o Wii físico para aceitar desempenho e consumo de recursos.
