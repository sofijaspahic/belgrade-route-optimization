param([switch]$TestsOnly)
$ErrorActionPreference = 'Stop'
Push-Location -LiteralPath $PSScriptRoot
$priorPath = $env:Path
try {
    $clion = Join-Path $env:LOCALAPPDATA 'Programs/CLion/bin'
    $env:Path = "$clion/mingw/bin;$clion/ninja/win/x64;$env:Path"
    cmake -S . -B build-integration -G Ninja -DCMAKE_BUILD_TYPE=Release -DWITH_VIEWER=OFF
    if ($LASTEXITCODE) { throw 'CMake configuration failed' }
    cmake --build build-integration --parallel 4
    if ($LASTEXITCODE) { throw 'Build failed' }
    ctest --test-dir build-integration --output-on-failure
    if ($LASTEXITCODE) { throw 'Test failed' }
    if ($TestsOnly) { return }
    foreach ($file in 'nodes.csv','roads.csv','attractions_tourist.csv') {
        if (!(Test-Path -LiteralPath "data/belgrade/$file")) {
            throw "Missing data/belgrade/$file. See docs/INTEGRACIJA.md"
        }
    }
    $out = 'results/outputs/integracija_' + (Get-Date -Format 'yyyyMMdd_HHmmss_fff')
    New-Item -ItemType Directory -Path $out | Out-Null
    $config = "$out/config.yaml"
    $source = 'configs/hpc/integracija.yaml'
    $yaml = [IO.File]::ReadAllText((Join-Path $PSScriptRoot $source))
    $yaml = $yaml.Replace('results/outputs/integracija', $out).Replace($source, $config)
    [IO.File]::WriteAllText((Join-Path $PSScriptRoot $config), $yaml)
    & ./build-integration/run_monte_carlo.exe $config --root .
    if ($LASTEXITCODE) { throw 'Monte Carlo failed' }
    & ./build-integration/optimize_route.exe $config --root .
    if ($LASTEXITCODE) { throw 'Optimization failed' }
    $risk = Import-Csv "$out/risk.csv" -Encoding UTF8
    $match = @(Import-Csv "$out/optimization.csv" -Encoding UTF8 | Where-Object {
        $_.method -eq $risk.method -and $_.criterion -eq $risk.criterion -and
        [double]$_.lambda -eq [double]$risk.lambda -and $_.route -eq $risk.route
    })
    if ($match.Count -ne 1 -or [Math]::Abs([double]$match[0].objective_s - [double]$risk.objective_s) -gt 0.0001) {
        throw 'Standalone optimizer and simulator disagree'
    }
    Write-Host "Rezultati su u $out"
    Import-Csv "$out/evaluation_risk.csv" -Encoding UTF8 | Format-Table order,mean_s,p_late,cvar95_s,unfinished_tourists
} finally {
    $env:Path = $priorPath
    Pop-Location
}
