# Roteiro de 200 etapas do porte Wii

Itens marcados têm evidência no [registro de desenvolvimento](ETAPAS.md). Os itens que exigem dados originais ou hardware permanecem abertos até a verificação correspondente. Execute tarefas independentes enquanto essas dependências estiverem pendentes.

## Módulos e travessia RIF

- [x] 001 — Revalidar os 38 casos do último DOL
- [x] 002 — Ler os registros modernos VMDARRAY
- [x] 003 — Ler os pontos de passagem ADJMDLEP
- [x] 004 — Expor totais de módulos, ligações e passagens no diagnóstico
- [x] 005 — Testar contagens inválidas, registros cortados e RIF comprimido
- [x] 006 — Confirmar no Dolphin a leitura de um módulo por SD virtual
- [x] 007 — Registrar o contrato e os logs da leitura de módulos
- [x] 008 — Preservar o índice serializado do objeto no inventário
- [x] 009 — Construir uma consulta por índice de objeto
- [x] 010 — Tratar índices de objeto duplicados explicitamente
- [x] 011 — Resolver destinos de VMDARRAY pela tabela de objetos
- [x] 012 — Resolver destinos de ADJMDLEP pela tabela de objetos
- [x] 013 — Distinguir referências locais, ausentes e sentinelas
- [x] 014 — Preservar instruções de desvio e flags de ligações
- [x] 015 — Ler flags de módulo em MODFLAGS
- [x] 016 — Ler parâmetros acústicos de MODACOUS
- [x] 017 — Ler os limites e pontos de referência de uma área
- [x] 018 — Medir o custo da leitura de módulo em um RIF grande
- [ ] 019 — Comparar o grafo de Colony com a referência de PC
- [x] 020 — Validar o descarregamento dos dados de módulo

## Compatibilidade e acesso a dados

- [ ] 021 — Inventariar os arquivos da instalação Gold de referência
- [ ] 022 — Registrar assinaturas e variantes RIF encontradas na instalação
- [ ] 023 — Verificar diferenças de diretórios das edições Gold e Classic 2000
- [ ] 024 — Medir o tamanho dos FastFiles e a quantidade de entradas
- [ ] 025 — Comparar nomes de recursos com o índice da versão de PC
- [x] 026 — Mapear o caminho de leitura das texturas no código original
- [x] 027 — Mapear o caminho de leitura dos sons no código original
- [x] 028 — Mapear o caminho de leitura dos textos e vídeos
- [x] 029 — Ler regiões RFFL para uso por texturas e áudio
- [x] 030 — Medir chamadas e bytes lidos em SD
- [ ] 031 — Medir chamadas e bytes lidos em USB
- [x] 032 — Separar buffers por ciclo de vida de recurso
- [ ] 033 — Testar mídia ausente e mídia removida durante a carga
- [x] 034 — Testar arquivo solto ilegível com diagnóstico distinguível
- [x] 035 — Testar recuperação quando uma entrada do índice está ausente
- [ ] 036 — Validar a interpretação dos arquivos de configuração originais
- [x] 037 — Medir o efeito do cache de metadados
- [x] 038 — Aplicar cache de metadados se o ganho medido justificar
- [ ] 039 — Registrar a matriz de compatibilidade dos dados
- [ ] 040 — Comparar a taxa de carregamento com o Wii físico

## Objetos e geometria da fase

- [x] 041 — Decodificar vértices para um conjunto de formas reusáveis
- [x] 042 — Preservar a lista de índices e os limites por malha
- [x] 043 — Separar malhas estáticas de formas animadas
- [x] 044 — Relacionar múltiplas malhas a objetos diferentes
- [ ] 045 — Compatibilizar as coordenadas com a escala original do motor
- [ ] 046 — Comparar rotações de instâncias selecionadas com o PC
- [x] 047 — Ler coordenadas UV de SHPUVCRD
- [x] 048 — Ler referências de texturas de SHPTEXFN
- [x] 049 — Ler normais de vértices
- [x] 050 — Ler normais de polígonos
- [x] 051 — Conectar materiais serializados aos polígonos
- [x] 052 — Ler agrupamentos e hierarquias de objetos
- [x] 053 — Ler portas e objetos com transições de estado
- [x] 054 — Ler pontos de início de jogadores
- [x] 055 — Ler objetos de interação e seus identificadores
- [ ] 056 — Montar uma cena com múltiplos módulos de Colony
- [x] 057 — Confirmar que as instâncias compartilham geometria residente
- [x] 058 — Validar liberação de malhas após saída da fase
- [ ] 059 — Comparar capturas de referência de Colony
- [ ] 060 — Executar a carga de Colony em ciclos consecutivos no Wii

## Renderizador GX

- [ ] 061 — Conectar o ciclo de quadros do motor à plataforma Wii
- [ ] 062 — Separar a simulação da frequência de apresentação
- [x] 063 — Implantar superfícies opacas com profundidade
- [x] 064 — Ligar o gerenciamento de texturas ao GX
- [x] 065 — Testar alinhamento e cache dos buffers de textura
- [x] 066 — Validar orientação e repetição das UVs
- [x] 067 — Verificar ordens de desenhamento de materiais opacos
- [ ] 068 — Implementar transparência usada no mapa de referência
- [ ] 069 — Implementar desenho de sprites e partículas
- [ ] 070 — Portar o caminho de iluminação estática
- [ ] 071 — Portar fontes de iluminação dinâmica necessárias em Colony
- [x] 072 — Desenhar a arma e o HUD com a câmera do jogador
- [x] 073 — Conferir correção do enquadramento em 4:3 e 16:9
- [ ] 074 — Testar NTSC interlaçado
- [ ] 075 — Testar saída progressiva em hardware compatível
- [ ] 076 — Testar PAL e ritmo a 50 Hz
- [x] 077 — Instrumentar tempo de submissão GX
- [x] 078 — Instrumentar latência de GPU nos casos críticos
- [x] 079 — Medir mudanças de estado antes de agrupar lotes
- [ ] 080 — Comparar qualidade e desempenho do backend no Wii

## Simulação e controles

- [ ] 081 — Ligar a inicialização do motor ao alvo Wii
- [x] 082 — Portar funções de tempo usadas na simulação
- [x] 083 — Substituir trechos x86 no caminho de matemática do motor
- [x] 084 — Comparar operações de ponto fixo com a referência de PC
- [x] 085 — Conectar tabelas de colisão do primeiro módulo
- [x] 086 — Verificar colisão do jogador com pisos e paredes
- [x] 087 — Ligar transições entre módulos durante a movimentação
- [x] 088 — Validar movimentação do Marine no ponto de início
- [x] 089 — Ligar interações com portas e painéis
- [x] 090 — Portar mapeamento do controle GameCube
- [ ] 091 — Portar mapeamento Wii Remote com Nunchuk
- [x] 092 — Configurar inversão de câmera e sensibilidade
- [ ] 093 — Medir a resposta dos controles em cadências diferentes
- [x] 094 — Testar desconexão e reconexão de controle
- [x] 095 — Ligar pausa e retomada do motor
- [ ] 096 — Trazer a IA de combate utilizada no trecho de Colony
- [x] 097 — Ligar disparos, munição e dano
- [x] 098 — Confirmar morte e reinício do trecho
- [ ] 099 — Executar percurso repetível em Colony no Dolphin
- [ ] 100 — Executar o primeiro trecho jogável no Wii físico

## Áudio, interface e persistência

- [x] 101 — Definir o formato de dados enviado ao dispositivo de áudio
- [ ] 102 — Conectar efeitos sonoros originais ao mixer Wii
- [x] 103 — Testar sons mono, estéreo e posicionais
- [x] 104 — Validar sincronização de áudio com a simulação
- [ ] 105 — Ler a música usada nas fases de referência
- [ ] 106 — Reproduzir música sem interromper a carga de recursos
- [ ] 107 — Implementar troca de efeitos ambientais por módulo
- [ ] 108 — Verificar estabilidade do áudio durante o carregamento
- [ ] 109 — Portar leitura e layout das fontes de interface
- [ ] 110 — Ligar o menu inicial do código original
- [ ] 111 — Ligar seleção de campanha
- [ ] 112 — Ligar opções de vídeo, áudio e controle
- [ ] 113 — Ler arquivos de idioma da instalação de referência
- [ ] 114 — Validar escalonamento do HUD
- [ ] 115 — Ligar pausa e menus de fase ao controle
- [ ] 116 — Definir e testar o formato de preferências no Wii
- [ ] 117 — Portar estado de perfil e jogo salvo
- [ ] 118 — Validar atualização atômica de salvamentos
- [ ] 119 — Testar falta de espaço e corrupção de salvamento
- [ ] 120 — Verificar apresentação, menus e áudio em hardware

## Campanhas e apresentação completa

- [x] 121 — Catalogar a ordem e as dependências das fases Marine
- [x] 122 — Catalogar a ordem e as dependências das fases Predator
- [x] 123 — Catalogar a ordem e as dependências das fases Alien
- [ ] 124 — Validar objetivos e progressão de Colony
- [ ] 125 — Testar transições e checkpoints da campanha Marine
- [ ] 126 — Validar armas e inventário do Marine
- [ ] 127 — Validar movimento e ataques do Alien
- [ ] 128 — Validar movimento e equipamento do Predator
- [ ] 129 — Portar visões especiais da campanha Predator
- [ ] 130 — Portar sentidos e HUD específicos do Alien
- [ ] 131 — Verificar hierarquias animadas de inimigos
- [ ] 132 — Verificar efeitos dos chefes e criaturas especiais
- [ ] 133 — Validar scripts e eventos por fase
- [ ] 134 — Integrar a leitura dos vídeos autorizados da instalação
- [ ] 135 — Testar salto e retorno de vídeos quando o jogo permitir
- [ ] 136 — Verificar recarga de campanhas a partir dos salvamentos
- [ ] 137 — Encerrar a campanha Marine em sessão completa
- [ ] 138 — Encerrar a campanha Predator em sessão completa
- [ ] 139 — Encerrar a campanha Alien em sessão completa
- [ ] 140 — Registrar resultados de cobertura das três campanhas

## Multiplayer e modos adicionais

- [ ] 141 — Identificar os modos de rede da edição Gold
- [ ] 142 — Mapear dependências DirectPlay usadas pelo código
- [ ] 143 — Mapear os tipos e tamanhos dos pacotes originais
- [ ] 144 — Definir serialização de rede independente de endianness
- [ ] 145 — Implementar transporte local no Wii
- [ ] 146 — Conectar criação e descoberta de sessões
- [ ] 147 — Conectar seleção de mapa e regras no lobby
- [ ] 148 — Testar início de partida com dois clientes
- [ ] 149 — Testar sincronização de movimento e estados de combate
- [ ] 150 — Testar ingresso tardio onde o modo suportar
- [ ] 151 — Testar desconexão durante uma partida
- [ ] 152 — Testar reinício e troca de mapa
- [ ] 153 — Verificar mensagens, nomes e limites de interface
- [ ] 154 — Validar cenários de latência em rede local
- [ ] 155 — Testar modos adicionais encontrados no código e dados
- [ ] 156 — Medir uso de CPU e memória da sessão
- [ ] 157 — Testar dois Wiis físicos em rede local
- [ ] 158 — Testar interoperabilidade com a edição de PC compatível
- [ ] 159 — Registrar os modos suportados e suas limitações
- [ ] 160 — Reexecutar as sessões de regressão dos modos cobertos

## Desempenho e robustez

- [ ] 161 — Fixar os percursos de medição em três campanhas
- [x] 162 — Instrumentar tempo de simulação por quadro
- [x] 163 — Instrumentar tempo de desenho e espera da GPU
- [x] 164 — Registrar mediana, percentil 95 e estouros do orçamento
- [ ] 165 — Medir capacidade de MEM1 disponível ao homebrew
- [ ] 166 — Medir capacidade de MEM2 disponível ao homebrew
- [ ] 167 — Medir picos de memória na troca de fase
- [x] 168 — Medir retenção de recursos após descarregamento
- [x] 169 — Otimizar o gargalo dominante de simulação medido
- [x] 170 — Otimizar o gargalo dominante de submissão GX medido
- [x] 171 — Ajustar cache e formatos de textura com baseline registrado
- [ ] 172 — Otimizar o volume de leitura na transição de fase
- [ ] 173 — Testar sessão prolongada de jogabilidade
- [ ] 174 — Testar recuperação após interrupções recorrentes de mídia
- [ ] 175 — Medir áudio e renderização sob carga simultânea
- [ ] 176 — Comparar cadências de 30 e 60 FPS em cenários representativos
- [ ] 177 — Selecionar o orçamento final de quadros com dados do Wii
- [ ] 178 — Rever qualidade gráfica conforme o orçamento aprovado
- [ ] 179 — Rodar regressão de desempenho após o último ajuste
- [ ] 180 — Publicar internamente os resultados no registro do projeto

## Aceitação e distribuição

- [ ] 181 — Preparar um build release reproduzível
- [ ] 182 — Verificar assinaturas e seções dos artefatos DOL
- [ ] 183 — Preparar layout do Homebrew Channel
- [ ] 184 — Documentar a origem e organização dos dados exigidos
- [ ] 185 — Testar instalação do pacote em SD limpo
- [ ] 186 — Testar instalação equivalente em USB compatível
- [x] 187 — Testar mensagens quando os dados originais faltam
- [x] 188 — Testar navegação e saída com controle GameCube
- [ ] 189 — Testar navegação e saída com Wii Remote
- [ ] 190 — Executar matriz final de modos de vídeo no Wii
- [ ] 191 — Executar matriz final de salvamentos e perfis
- [ ] 192 — Confirmar compatibilidade com os dados documentados
- [ ] 193 — Revisar requisitos de redistribuição dos componentes
- [ ] 194 — Verificar que o pacote contém apenas os arquivos previstos
- [ ] 195 — Registrar versões de compilador e bibliotecas do release
- [ ] 196 — Verificar as instruções de compilação em ambiente novo
- [ ] 197 — Executar a suíte final no Dolphin
- [ ] 198 — Executar aceitação final das campanhas em hardware
- [ ] 199 — Consolidar limitações conhecidas e evidência de desempenho
- [ ] 200 — Fechar o registro das 200 etapas com os resultados confirmados
