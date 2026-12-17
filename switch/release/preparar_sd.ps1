<#
  Aliens versus Predator Gold - Nintendo Switch (v0.1.0-beta)
  Prepara a pasta do cartao SD a partir da SUA copia do jogo para PC
  (Steam "Aliens versus Predator Classic 2000" ou a edicao Gold em CD).

  O port precisa dos arquivos de dados com nomes em minusculas. Este script copia
  so o necessario (avp_huds, avp_rifs, fastfile, fmvs e 3 arquivos de texto),
  colocando tudo em minusculas. A sua instalacao original NAO e alterada.

  Uso (PowerShell):
    .\preparar_sd.ps1 -Jogo "C:\Program Files (x86)\Steam\steamapps\common\Aliens versus Predator Classic" -Destino "E:\switch\avp"

  -Destino pode ser a pasta /switch/avp do cartao SD ou uma pasta no PC para copiar depois.
  Em seguida coloque o AvP_Gold.nro dentro da mesma pasta.
#>
param(
    [Parameter(Mandatory = $true)][string]$Jogo,
    [Parameter(Mandatory = $true)][string]$Destino
)

$ErrorActionPreference = 'Stop'

foreach ($pasta in 'avp_huds', 'avp_rifs', 'fastfile') {
    if (-not (Test-Path (Join-Path $Jogo $pasta))) {
        throw "A pasta '$pasta' nao existe em '$Jogo'. Informe a pasta de instalacao do jogo para PC."
    }
}

New-Item -ItemType Directory -Force $Destino | Out-Null
$n = 0
foreach ($pasta in 'avp_huds', 'avp_rifs', 'fastfile', 'fmvs') {
    $origem = Get-ChildItem $Jogo -Directory | Where-Object { $_.Name -ieq $pasta } | Select-Object -First 1
    if (-not $origem) { Write-Host "Aviso: pasta '$pasta' nao encontrada (os videos e a musica ficarao de fora)."; continue }
    Get-ChildItem $origem.FullName -File -Recurse | ForEach-Object {
        $relativo = $_.FullName.Substring($origem.FullName.Length + 1).ToLower()
        $alvo = Join-Path (Join-Path $Destino $pasta) $relativo
        New-Item -ItemType Directory -Force (Split-Path $alvo) | Out-Null
        Copy-Item $_.FullName $alvo -Force
        $n++
    }
}
foreach ($arquivo in 'language.txt', 'cd tracks.txt', 'default.cfg') {
    $origem = Get-ChildItem $Jogo -File | Where-Object { $_.Name -ieq $arquivo } | Select-Object -First 1
    if ($origem) { Copy-Item $origem.FullName (Join-Path $Destino $arquivo) -Force; $n++ }
}

Write-Host "Pronto: $n arquivos copiados para $Destino"
Write-Host "Agora copie o AvP_Gold.nro para essa mesma pasta e coloque tudo em /switch/avp/ no cartao SD."
