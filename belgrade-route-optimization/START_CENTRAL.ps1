param([switch]$NoVisualization)

$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot

& "$PSScriptRoot\START_WINDOWS.ps1" -NoVisualization -NoIntersection
if ($LASTEXITCODE -ne 0) { throw 'Build ili testovi nisu uspeli.' }

& ".\bin\crowdless.exe" belgrade configs\belgrade_central.yaml --root . --threads 4
if ($LASTEXITCODE -ne 0) { throw 'Centralni scenario je prijavio bezbednosnu gresku.' }

$python = Get-ChildItem -LiteralPath (Join-Path $env:LOCALAPPDATA 'Programs\Python') `
    -Filter python.exe -Recurse -ErrorAction SilentlyContinue |
    Sort-Object FullName -Descending | Select-Object -First 1 -ExpandProperty FullName
if (-not $python) {
    $pythonCommand = Get-Command python -ErrorAction SilentlyContinue
    if ($pythonCommand) { $python = $pythonCommand.Source }
}
if (-not $NoVisualization -and $python) {
    & $python src\visualize_belgrade.py `
        results\outputs\belgrade_central\trajectories.csv `
        --nodes data\belgrade\nodes.csv `
        --roads data\belgrade\roads.csv `
        --attractions data\belgrade\attractions_central.csv
}
