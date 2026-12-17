# Execução do novo plano Wii

Este registro acompanha `Plano_Execucao_Port_AvP_Nintendo_Wii.docx`, na raiz do repositório, com SHA-256 `0516419BF6FC5760FBD4C951CF1DA7482B42498F9F2804C9C13E559E55B9C701`. O roteiro de 200 etapas continua como registro de entrega. As fases abaixo vêm do novo documento e registram o que falta para cada etapa de engenharia. [Roteiro de 200 etapas](ROTEIRO-200.md) · [Evidências acumuladas](ETAPAS.md)

## Checkpoint de 16/12/2026

O DOL devkitPPC já roda no Dolphin. Há 83 etapas verificadas no roteiro, com avanços adicionais no backend Wii. O seletor, o primeiro combate Marine, o movimento do Predator, a instrumentação de quadro, as arenas de memória, o áudio AESND e a leitura assíncrona de música têm testes registrados. O novo plano prioriza separar o backend e medir o custo de vídeo, áudio e I/O antes de avançar no equipamento do Predator.

| Fase do documento | Situação e critério de aceitação |
| --- | --- |
| 1. Toolchain e fronteiras de plataforma | Build PPC com `-O3` verificado. Apresentação GX, entrada, volumes FAT, relógio, diagnóstico, áudio e memória do Wii ficam em `backend_wii`. `make core` compila o núcleo sem os includes da libogc e das bibliotecas do Wii. O build completo, a suíte PowerPC, o seletor e o replay denso passaram após a mudança. |
| 2. Memória e endianness | Os leitores RIF, FastFile, BMP e WAV convertem little-endian. O heap padrão fica em MEM1 e texturas GX e amostras PCM usam um pool de 6 MiB em MEM2. No Dolphin passaram os testes de endereço, alinhamento, exaustão, reúso, áudio e descarregamento de texturas. Medir as arenas no Wii físico e avaliar o Locked Cache L1 em um caminho com transferência e custo de cache mensuráveis. |
| 3. I/O e DSP | O backend AESND usa PCM em MEM2. As capturas HLE e LLE no Dolphin verificaram efeitos, pitch, panorama, pausa, retomada, parada e reinício. A música usa uma fila circular de oito blocos em MEM2 abastecida por uma thread LWP, com seleção por `CD Tracks.txt`. O replay da porta verificou música e efeitos junto com o GX, incluindo a sequência de faixas, cancelamento e WAV truncado. Estender a fila às cargas dinâmicas, verificar remoção do cartão e medir a latência no Wii físico. |
| 4. GX e visual | Há envio GX nativo, listas de exibição, materiais e cache de texturas. A cena CMPR passou de 128 para 48 KiB e o filtro bilinear passou em IA8 e CMPR. O EFB RGB565/Z16 com AA opcional e o filtro de cópia passaram em 480i e 480p no Dolphin. Implementar iluminação suave, neblina, blending aditivo e passe de bloom. Comparar qualidade e tempos no Wii físico. |
| 5. Física e explosões | O motor já mede tempos de colisão e separa geometria estática de poses móveis. Integrar granadas e efeitos, depois verificar reciclagem de fragmentos, teste vertical de piso, repouso e orçamento de uma luz por explosão. |
| 6. Controles, hardware e entrega | GameCube foi testado no Dolphin. Implementar mira IR e Classic Controller e validar os caminhos do Wii Remote. Integrar as barras de tempo ao teste de estresse, rodar o cenário no Wii físico e empacotar `boot.dol`, `icon.png` e `meta.xml`. |
| Switch | O apêndice entra após estabilizar e verificar o Wii. Continuar reduzindo dependências de plataforma no núcleo. |

### Build e validação do checkpoint

- O projeto gera `boot.dol` e `rif-tests.dol` com `-mcpu=750 -meabi -mhard-float -O3`. `-ffast-math` foi aplicado à preparação de posições GX com entradas finitas. As verificações numéricas dos leitores e a ordem das operações de física continuam protegidas. O ELF linka `ps_guMtxConcat` da libogc, e o código de simulação que consulta relógio, logs e áudio usa interfaces sem headers da libogc.
- Os leitores de inteiros nos dados binários usam `__builtin_bswap16` e `__builtin_bswap32` em big-endian, com cópia que preserva acesso desalinhado. A suíte verificou os dados RIF e de mídia no PowerPC, 1.024 vetores de referência x86 e a saída de áudio DSP. O replay do Predator verificou colisão, postura, salto e retorno ao seletor. O replay de texturas verificou RGB565, IA8, RGBA8 e os pixels do rifle.
- A comparação entre `avp-plan-o2-20261215-234245/aspect-0` e `avp-plan-o3-20261215-234519/aspect-0` usou o mesmo RIF sintético de 3.602 polígonos e o mesmo DTM. Com a mesma rota e o mesmo dano, o percentil 95 da simulação caiu de 213 para 154 µs e o trabalho total por quadro caiu de 610 para 551 µs. O DOL final tem 709.280 bytes. A comparação mede o conjunto de mudanças no relógio emulado do Dolphin.

### Ponto de retomada

Integrar a iluminação da fase de referência no GX e preparar a comparação de neblina e efeitos aditivos. Os perfis `avp-gx-dense-*-20261216-002926/aspect-0` são a referência para comparar o mesmo combate com e sem AA. Medir o custo da cópia, do CMPR e do filtro bilinear com dados originais e no Wii físico. Testar a recarga de ativos com música ativa e avaliar uma transferência representativa para Locked Cache L1. Atualizar este registro a cada verificação concluída.
