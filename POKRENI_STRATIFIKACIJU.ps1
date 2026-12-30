param(
    [ValidateSet('smoke','small','final')][string]$Mode = 'smoke',
    [ValidateRange(1,2147483647)][int]$Threads,
    [ValidateRange(1,2147483647)][int]$Replications
)
$ErrorActionPreference = 'Stop'
Push-Location -LiteralPath $PSScriptRoot
$priorPath = $env:Path
try {
    $clion = Join-Path $env:LOCALAPPDATA 'Programs/CLion/bin'
    $env:Path = "$clion/mingw/bin;$clion/ninja/win/x64;$env:Path"
    cmake -S . -B build-integration -G Ninja -DCMAKE_BUILD_TYPE=Release -DWITH_VIEWER=OFF
    if ($LASTEXITCODE) { throw 'CMake configuration failed' }
    cmake --build build-integration --target compare_mc --parallel 4
    if ($LASTEXITCODE) { throw 'Build failed' }
    $name = "stratified_$Mode"
    $out = "results/outputs/${name}_$(Get-Date -Format 'yyyyMMdd_HHmmss_fff')"
    $template = Join-Path $PSScriptRoot "configs/hpc/$name.yaml"
    $yaml = [IO.File]::ReadAllText($template)
    if ($Threads) { $yaml = $yaml.Replace('threads: auto',"threads: $Threads") }
    if ($Replications) { $yaml = $yaml -replace 'replications: [0-9]+',"replications: $Replications" }
    $cfg = Join-Path $PSScriptRoot "build-integration/$([IO.Path]::GetFileName($out)).yaml"
    [IO.File]::WriteAllText($cfg, $yaml)
    & ./build-integration/compare_mc.exe $cfg $out
    if ($LASTEXITCODE) { throw 'Comparison failed' }
    Import-Csv "$out/replications.csv" | Format-Table method,rep,n,threads,mean_s,se_s,p_incomplete,runtime_s
    Write-Host "Rezultati su u $out"
} finally {
    $env:Path = $priorPath
    Pop-Location
}
