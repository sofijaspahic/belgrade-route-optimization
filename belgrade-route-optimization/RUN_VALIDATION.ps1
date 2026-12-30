param([switch]$SkipBuild)

$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot

if (-not $SkipBuild) {
    & "$PSScriptRoot\START_WINDOWS.ps1" -NoVisualization -NoIntersection
    if ($LASTEXITCODE -ne 0) { throw 'Build ili CTest nisu uspeli.' }
}

$python = Get-ChildItem -LiteralPath (Join-Path $env:LOCALAPPDATA 'Programs\Python') `
    -Filter python.exe -Recurse -ErrorAction SilentlyContinue |
    Sort-Object FullName -Descending | Select-Object -First 1 -ExpandProperty FullName
if (-not $python) {
    $command = Get-Command python -ErrorAction SilentlyContinue
    if ($command) { $python = $command.Source }
}
if (-not $python) { throw 'Python nije pronadjen.' }

& $python tests\run_comprehensive_validation.py
if ($LASTEXITCODE -ne 0) { throw 'Kompletna validacija nije prosla.' }

Write-Host 'Smart Belgrade: kompletna validacija je prosla.' -ForegroundColor Green
