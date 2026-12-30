param(
    [ValidateSet('smoke','small','final')][string]$Mode = 'smoke',
    [ValidateRange(1,2147483647)][int]$Threads,
    [ValidateRange(1,2147483647)][int]$Replications,
    [ValidateSet(10,20,30,60,80,120)][int]$Epsilon,
    [ValidateRange(1,2147483647)][int]$MasterSeed,
    [ValidateRange(6,2147483647)][int]$PilotN,
    [ValidateSet('legacy','export','memory')][string]$IO = 'legacy',
    [ValidateSet('static','dynamic','guided')][string]$Schedule = 'dynamic',
    [ValidateRange(1,2147483647)][int]$Chunk = 1,
    [switch]$Matched
)
$ErrorActionPreference = 'Stop'
Push-Location -LiteralPath $PSScriptRoot
$priorPath = $env:Path
try {
    $clion = Join-Path $env:LOCALAPPDATA 'Programs/CLion/bin'
    $env:Path = "$clion/mingw/bin;$clion/ninja/win/x64;$env:Path"
    cmake -S . -B build-integration -G Ninja -DCMAKE_BUILD_TYPE=Release -DWITH_VIEWER=OFF
    if ($LASTEXITCODE) { throw 'Configuration failed' }
    cmake --build build-integration --target adaptive_mc --parallel 4
    if ($LASTEXITCODE) { throw 'Build failed' }
    $name = "adaptive_$Mode"
    $id = Get-Date -Format 'yyyyMMdd_HHmmss_fff'
    $out = "results/outputs/$($name)_$id"
    $yaml = [IO.File]::ReadAllText((Join-Path $PSScriptRoot "configs/hpc/$name.yaml"))
    if ($Threads) { $yaml = $yaml.Replace('threads: auto',"threads: $Threads") }
    if ($Replications) { $yaml = $yaml -replace 'replications: [0-9]+',"replications: $Replications" }
    if ($MasterSeed) { $yaml = $yaml -replace 'master_seed: [0-9]+',"master_seed: $MasterSeed" }
    if ($Epsilon) { $yaml = $yaml -replace 'epsilon_s: [0-9]+',"epsilon_s: $Epsilon" }
    if ($Matched) { $yaml = $yaml.Replace('matched: false','matched: true') }
    if ($PilotN) {
        if ($PilotN % 2) { throw 'PilotN must preserve complete antithetic pairs' }
        $yaml = $yaml -replace 'pilot_n: [0-9]+',"pilot_n: $PilotN"
    }
    if ($Schedule -eq 'static') { $Chunk = 0 }
    $yaml += "`nexecution:`n  optimized: true`n  io: $IO`n  schedule: $Schedule`n  chunk: $Chunk`n"
    $config = Join-Path $PSScriptRoot "build-integration/$($name)_$id.yaml"
    [IO.File]::WriteAllText($config,$yaml)
    & ./build-integration/adaptive_mc.exe $config $out
    if ($LASTEXITCODE) { throw 'Adaptive experiment failed' }
    Import-Csv "$out/comparison.csv" | Format-Table method,sampling_policy,mean_calls,mean_time_s,target_percent
    Write-Host "Rezultati su u $out"
} finally {
    $env:Path = $priorPath
    Pop-Location
}
