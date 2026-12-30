param([ValidateSet('provera','nina','parovi','rute','granice','hpc','stari_hpc','nina_hpc')][string]$Mode='provera')
$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath $PSScriptRoot
$names = @{
    provera='brza_provera'; nina='monte_carlo_ture'; parovi='parovi_9d'
    rute='studija'; granice='studija_vise_ucesnika'; hpc='monte_carlo_local'
    stari_hpc='hpc_proba'; nina_hpc='nina_hpc_280'
}
$name = $names[$Mode]
$source = "configs/hpc/$name.yaml"
$id = Get-Date -Format 'yyyyMMdd_HHmmss_fff'
$out = "results/outputs/${Mode}_$id"
[IO.Directory]::CreateDirectory((Join-Path $PSScriptRoot "results/outputs")) | Out-Null
$system = "$out.sistem.txt"
& ./tools/sistem.ps1 $system
if ($Mode -eq 'provera') {
    foreach ($program in 'test_advanced_mc','test_optimizer','test_monte_carlo','test_study','test_reference') {
        & "./bin/$program.exe" .
        if ($LASTEXITCODE -ne 0) { throw "Test failed: $program" }
    }
}
if ($Mode -in 'rute','granice') {
    & ./bin/study.exe $source routes $out
    if ($LASTEXITCODE -ne 0) { throw 'Route study failed' }
    & ./tools/uporedi.ps1 $out
    & ./tools/proveri_odluke.ps1 $out
} elseif ($Mode -eq 'parovi') {
    & ./bin/paired_mc.exe $source $out
    if ($LASTEXITCODE -ne 0) { throw 'Paired MC failed' }
    Get-Content "$out/mc_summary.csv"
} else {
    $yaml = [IO.File]::ReadAllText((Join-Path $PSScriptRoot $source))
    $config = "$out.yaml"
    [IO.File]::WriteAllText((Join-Path $PSScriptRoot $config), $yaml.Replace("results/outputs/$name",$out))
    if ($Mode -in 'hpc','stari_hpc') {
        & ./bin/main_hpc.exe $config
    } else {
        & ./bin/run_monte_carlo.exe $config --root .
    }
    if ($LASTEXITCODE -ne 0) { throw 'Monte Carlo run failed' }
    Copy-Item $config "$out/config.yaml"
    Get-Content "$out/benchmark.csv"
}
Move-Item $system "$out/sistem.txt"
Write-Host "Rezultati: $out"
