param([switch]$NoVisualization)

$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot

& "$PSScriptRoot\START_WINDOWS.ps1" -NoVisualization -NoIntersection
if ($LASTEXITCODE -ne 0) { throw 'Build ili testovi nisu uspeli.' }

& ".\bin\crowdless.exe" belgrade configs\belgrade_full.yaml --root . --threads 8
if ($LASTEXITCODE -ne 0) { throw 'Gradska simulacija je prijavila bezbednosnu gresku.' }

$python = Get-ChildItem -LiteralPath (Join-Path $env:LOCALAPPDATA 'Programs\Python') `
    -Filter python.exe -Recurse -ErrorAction SilentlyContinue |
    Sort-Object FullName -Descending | Select-Object -First 1 -ExpandProperty FullName
if ($python -and -not $NoVisualization) {
    & $python -m pip install -r requirements.txt
    if ($LASTEXITCODE -eq 0) {
        & $python src\visualize_belgrade.py `
            results\outputs\belgrade_full\trajectories.csv `
            --nodes data\belgrade\nodes.csv --roads data\belgrade\roads.csv
    }
} elseif (-not $NoVisualization) {
    Write-Host 'Python nije pronadjen; trajectories.csv je napravljen.' -ForegroundColor Yellow
}
