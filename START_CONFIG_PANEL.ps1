$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot

$pythonRoot = Join-Path $env:USERPROFILE 'AppData\Local\Programs\Python'
$python = Get-ChildItem -LiteralPath $pythonRoot -Filter python.exe -Recurse `
    -ErrorAction SilentlyContinue |
    Sort-Object FullName -Descending |
    Select-Object -First 1 -ExpandProperty FullName

if (-not $python) {
    $pythonCommand = Get-Command python.exe -ErrorAction SilentlyContinue
    if ($pythonCommand) { $python = $pythonCommand.Source }
}
if (-not $python) {
    throw 'Python nije pronadjen. Instaliraj Python 3 i pokreni ponovo.'
}

& $python (Join-Path $PSScriptRoot 'src\config_panel.py') @args
exit $LASTEXITCODE
