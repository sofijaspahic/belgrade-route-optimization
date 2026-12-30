# Za razvoj: gradi program, pokrece testove i jednu konfiguraciju iz configs/hpc.
param([string]$Name = 'provera')

$ErrorActionPreference = 'Stop'
$project = $PSScriptRoot
$clion = Join-Path $env:LOCALAPPDATA 'Programs/CLion/bin'
$env:Path = "$clion/mingw/bin;$clion/ninja/win/x64;$env:Path"
Push-Location $project
try {
    cmake -S . -B build-mc -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++ -DWITH_VIEWER=OFF
    if ($LASTEXITCODE -ne 0) { throw 'CMake configuration failed' }
    cmake --build build-mc --parallel 4
    if ($LASTEXITCODE -ne 0) { throw 'Build failed' }
    ctest --test-dir build-mc --output-on-failure
    if ($LASTEXITCODE -ne 0) { throw 'Tests failed' }
    & (Join-Path $project 'POKRENI_OGLED.ps1') -Name $Name -Program (Join-Path $project 'build-mc/main_hpc.exe')
} finally {
    Pop-Location
}
