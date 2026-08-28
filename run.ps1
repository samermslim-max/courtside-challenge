$ErrorActionPreference = 'Stop'
$game = Join-Path $PSScriptRoot 'build\BasketballGame.exe'
if (-not (Test-Path -LiteralPath $game)) {
    & (Join-Path $PSScriptRoot 'build.ps1')
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
& $game

