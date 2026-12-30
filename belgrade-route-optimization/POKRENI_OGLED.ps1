# Runs one configuration with main_hpc.exe and keeps every run in its own folder.
param(
    [Parameter(Mandatory = $true)][string]$Name,
    [string]$Program = (Join-Path $PSScriptRoot 'main_hpc.exe')
)

$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath $PSScriptRoot
if (-not (Test-Path -LiteralPath $Program)) { throw "Nedostaje program: $Program" }
if (-not (Test-Path -LiteralPath 'data/belgrade/roads.csv')) { throw 'Nedostaje mapa u data/belgrade. Raspakuj ceo ZIP.' }

$run = $Name + '_' + (Get-Date -Format 'yyyyMMdd_HHmmss')
$out = "results/outputs/$run"
[IO.Directory]::CreateDirectory((Join-Path $PSScriptRoot 'results/outputs')) | Out-Null

# File.WriteAllText writes UTF-8 without a BOM, which the YAML reader expects.
$config = Join-Path $PSScriptRoot "$out.yaml"
$yaml = [IO.File]::ReadAllText((Join-Path $PSScriptRoot "configs/hpc/$Name.yaml"))
[IO.File]::WriteAllText($config, $yaml.Replace("results/outputs/$Name", $out))

# The processor decides how much speedup is possible, so it is saved with the results.
try {
    Get-CimInstance Win32_Processor |
        Select-Object Name, NumberOfCores, NumberOfLogicalProcessors, MaxClockSpeed |
        Format-List | Out-String | Tee-Object -FilePath "$out.sistem.txt" | Write-Host
} catch { Write-Host 'Podaci o procesoru nisu dostupni.' }

& $Program "$out.yaml" | Tee-Object -FilePath "$out.log.txt"
if ($LASTEXITCODE -ne 0) { throw "Program je prijavio gresku (kod $LASTEXITCODE)." }

Copy-Item -LiteralPath $config -Destination "$out/config.yaml"
foreach ($file in "$out.sistem.txt", "$out.log.txt") {
    if (Test-Path -LiteralPath $file) { Move-Item -LiteralPath $file -Destination $out }
}
Remove-Item -LiteralPath $config
Write-Host ''
Write-Host "Rezultati: $out"
