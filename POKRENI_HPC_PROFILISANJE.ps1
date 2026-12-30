param(
    [ValidateSet('smoke','small','strong','weak','size','schedule','ablation','overhead')]
    [string]$Mode = 'smoke',
    [int[]]$Threads,
    [int[]]$Scenarios,
    [int]$Repetitions,
    [int]$Warmups,
    [int]$MasterSeed,
    [int]$Tourists,
    [double]$Demand,
    [int]$Stops,
    [ValidateSet('dynamic','guided','static')][string]$Schedule,
    [int]$Chunk,
    [ValidateSet('legacy','export','memory')][string]$IO,
    [ValidateSet('baseline','optimized')][string]$Variant,
    [ValidateSet('plain','antithetic','stratified')][string]$Method,
    [string]$OutputDir,
    [switch]$NoProfile
)
$ErrorActionPreference = 'Stop'
Push-Location -LiteralPath $PSScriptRoot
$oldPath = $env:Path
try {
    $clion = Join-Path $env:LOCALAPPDATA 'Programs/CLion/bin'
    $env:Path = "$clion/mingw/bin;$clion/ninja/win/x64;$oldPath"
    cmake -S . -B build-integration -G Ninja -DCMAKE_BUILD_TYPE=Release -DWITH_VIEWER=OFF
    if ($LASTEXITCODE) { throw 'Configuration failed' }
    cmake --build build-integration --target profile_hpc --parallel 4
    if ($LASTEXITCODE) { throw 'Build failed' }
    $parameters = @('tools/benchmark_hpc.py','--mode',$Mode)
    foreach ($key in $PSBoundParameters.Keys) {
        if ($key -eq 'Mode') { continue }
        if ($key -eq 'NoProfile') {
            if ($NoProfile) { $parameters += '--no-profile' }
            continue
        }
        $option = switch ($key) {
            'MasterSeed' { 'master-seed' }
            'OutputDir' { 'output' }
            default { $key.ToLowerInvariant() }
        }
        $parameters += "--$option"
        $parameters += $PSBoundParameters[$key]
    }
    $pythonExe = Join-Path $env:USERPROFILE 'AppData/Local/Programs/Python/Python314/python.exe'
    if (Test-Path -LiteralPath $pythonExe) { & $pythonExe @parameters }
    elseif (Get-Command py -ErrorAction SilentlyContinue) { & py -3 @parameters }
    else { & python @parameters }
    if ($LASTEXITCODE) { throw 'Benchmark failed' }
} finally {
    $env:Path = $oldPath
    Pop-Location
}
