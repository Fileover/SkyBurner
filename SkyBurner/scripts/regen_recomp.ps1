$ErrorActionPreference = "Stop"
$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$skyburnerDir = Split-Path -Parent $scriptDir
$repoRoot = Split-Path -Parent $skyburnerDir

$genDir = Join-Path $skyburnerDir "src\recomp\generated"
if (Test-Path $genDir) {
    Get-ChildItem -Path $genDir -Filter "skyburner_cyc*.c" -ErrorAction SilentlyContinue | Remove-Item -Force
}

& "$repoRoot\NESRecomp\nesrecomp.exe" build `
    --rom "$repoRoot\rom\After Burner (Japan) (En).nes" `
    --output "$skyburnerDir\src\recomp" `
    --game "$skyburnerDir\src\recomp\game.toml" `
    --name skyburner `
    --force `
    --verbose
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

& "$repoRoot\NESRecomp\_internal\NESRecomp-core.exe" `
    --emit-cycle-interpreter "$skyburnerDir\src\core\cpu\cpu6502_interp.c"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
