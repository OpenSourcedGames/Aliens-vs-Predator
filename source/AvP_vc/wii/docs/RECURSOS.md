# Caminhos de recursos do executável Gold

Este levantamento descreve o código-fonte fornecido. A disponibilidade de arquivos por edição depende do inventário de uma instalação de referência.

## Texturas e imagens

- `win95/chnkload.cpp` percorre `REBENVDT/BMPNAMES` em `load_rif_bitmaps`. Ignora as entradas marcadas como exclusivas de outras plataformas e mantém uma tabela que converte o índice do RIF no índice da imagem carregada. `avp/win95/Projload.cpp` aciona essa carga na conversão da fase e de hierarquias.
- `win95/CHNKTEXI.CPP` resolve imagens de caminho relativo em `Graphics` e nas raízes secundárias configuradas. Para imagens ligadas ao RIF, `CL_GetImageFileName` procura regras de ambiente e modo de jogo. `GetPath` também contém caminhos antigos de paleta e de ferramentas e acrescenta sufixos `.BM0` ou `.PG0`. O caminho de textura Direct3D usa `ffreadbuf` antes de recorrer à origem solta nos builds que a permitem.
- `awBmpLd.cpp`, `awPnmLd.cpp` e `awIffLd.cpp` implementam leitores selecionados pela assinatura, entre eles BMP, PNM binário e IFF/ILBM. O sufixo usado pela ferramenta de imagem, por si só, não identifica o conteúdo gravado. O Wii decodifica BMP não comprimido e PNM binário P4 a P6 em linhas RGBA8. A prévia monta os blocos de textura GX para o primeiro conjunto de materiais opacos compatíveis. IFF/ILBM, animação de textura e o caminho completo de nomes dependentes de modo e paleta continuam em aberto.
- Imagens de menus, barras de progresso e fontes também consultam FastFile em `avp/win95/Frontend/AvP_MenuGfx.cpp`, `avp/win95/progress_bar.cpp` e `avp/support/tallfont.cpp`. Esses consumidores precisam conservar a distinção entre imagem lógica, dados decodificados e superfície de apresentação.

## Sons e música

- `avp/PSNDPROJ.C` constrói os caminhos sob `SOUND` em `FindAndLoadWavFile`, consultando FastFile primeiro nas configurações habilitadas. O mesmo arquivo tem as configurações de diretório comum e secundário.
- `avp/win95/Psndplat.c` converte WAV solto ou empacotado em buffers DirectSound. Os caminhos `LoadWavFile` e `LoadWavFromFastFile` aceitam PCM de 8 ou 16 bits, mono ou estéreo. O leitor Wii produz PCM de 16 bits assinado em ordem nativa, em lotes, para que a saída de áudio possa consumir a amostra sem manter o WAV inteiro ou o pacote em memória.
- `LoadSounds` em `avp/PSNDPROJ.C` também usa o banco `fastfile/common.ffl` quando a edição está configurada para FastFiles. `ExtractWavFile` em `Psndplat.c` avança pelo comprimento declarado no RIFF de cada entrada. O leitor Wii indexa esse banco por ID e entrega um intervalo de leitura para o decodificador. O ASND reproduz os efeitos decodificados e mistura a saída em estéreo a 48 kHz.
- `avp/win95/Projload.cpp` registra a raiz de som de determinados RIFs e `avp/scream.cpp` carrega conjuntos de voz definidos por arquivos de dados. `winmain.c` inicia a reprodução de CD e carrega a lista de faixas por nível. O áudio do CD e as vozes precisam de integração própria da plataforma.

## Textos e vídeo

- `avp/LANGUAGE.C` escolhe o arquivo de idioma, incluindo `language.txt` em certas configurações e arquivos próprios das demonstrações. `LoadTextFile` em `avp/win95/PLATSUP.C` abre o caminho solto. O carregador de idioma trata a assinatura `REBCRIF1` como texto Huffman e depois extrai as strings delimitadas por aspas. Esse texto pode usar o mesmo contêiner de compressão das fases, mas seu conteúdo interno não é um RIF de geometria. Os créditos usam `credits.txt` em `AvP_Menus.c`.
- `AvP_Intro.cpp` e `AvP_Menus.c` requisitam vídeos em `FMVs`, como o vídeo de logos e as aberturas e encerramentos das campanhas. `win95/bink.c` chama Bink e também contém a animação do fundo do menu. `win95/smacker.c` contém caminhos Smacker de clipes e vídeos em texturas de cena. Ambos são ligados no projeto de PC. O Wii precisa de decodificação e apresentação adequadas para os formatos efetivamente presentes na edição de referência.

## Limites do acesso no Wii

Um recurso solto ou empacotado é exposto como um intervalo com cursor próprio. O leitor impede acesso à entrada adjacente no RFFL. A aplicação de diagnóstico usa o mesmo localizador para o RIF de Colony. Os leitores de mídia recebem o intervalo e seus buffers de saída do chamador. A regressão exercita os caminhos tanto em memória quanto no SD virtual.

O tamanho do arquivo no índice, o tráfego solicitado via `fread` e os saltos via `fseek` são medidas distintas. Os contadores da regressão cobrem as chamadas de leitura do conteúdo após a abertura da região. A busca no índice, o cache da biblioteca FAT e as transações do dispositivo podem produzir volumes diferentes de I/O.
