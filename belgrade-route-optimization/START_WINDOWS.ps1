param([switch]$NoVisualization, [switch]$NoIntersection)

$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot

$cmakeCommand = Get-Command cmake -ErrorAction SilentlyContinue
$cmake = if ($cmakeCommand) { $cmakeCommand.Source } else { Join-Path $env:ProgramFiles 'CMake\bin\cmake.exe' }
if (-not (Test-Path -LiteralPath $cmake)) { throw 'CMake nije pronadjen.' }

$vsRoot = Join-Path $env:ProgramFiles 'Microsoft Visual Studio'
$ninja = Get-ChildItem -LiteralPath $vsRoot -Recurse -Filter ninja.exe -ErrorAction SilentlyContinue |
    Select-Object -First 1 -ExpandProperty FullName
$devShell = Get-ChildItem -LiteralPath $vsRoot -Recurse -Filter Launch-VsDevShell.ps1 -ErrorAction SilentlyContinue |
    Select-Object -First 1 -ExpandProperty FullName
if (-not $ninja -or -not $devShell) { throw 'Visual Studio C++ alati i Ninja nisu pronadjeni.' }

& $devShell -Arch amd64 -SkipAutomaticLocation
$env:PATH = (Split-Path -Parent $ninja) + ';' + (Split-Path -Parent $cmake) + ';' + $env:PATH

. "$PSScriptRoot\BUILD_PATH.ps1"
$buildDirectory = Get-SmartBelgradeBuildDirectory -SourceRoot $PSScriptRoot
New-Item -ItemType Directory -Path $buildDirectory -Force | Out-Null
Write-Host "Kratak CMake build direktorijum: $buildDirectory" -ForegroundColor Cyan
& $cmake -S . -B $buildDirectory -G Ninja -DWITH_VIEWER=OFF -DCMAKE_BUILD_TYPE=Release `
    -DCMAKE_TRY_COMPILE_CONFIGURATION=Release `
    '-DCMAKE_CXX_FLAGS_DEBUG=/Z7 /Od /RTC1' `
    '-DCMAKE_C_FLAGS_DEBUG=/Z7 /Od /RTC1'
if ($LASTEXITCODE -ne 0) { throw 'CMake konfiguracija nije uspela.' }
& $cmake --build $buildDirectory
if ($LASTEXITCODE -ne 0) { throw 'Build nije uspeo.' }

$ctest = Join-Path (Split-Path -Parent $cmake) 'ctest.exe'
& $ctest --test-dir $buildDirectory --output-on-failure
if ($LASTEXITCODE -ne 0) { throw 'Testovi nisu prosli.' }

$runtimeDirectory = Join-Path $PSScriptRoot 'bin'
New-Item -ItemType Directory -Path $runtimeDirectory -Force | Out-Null
Copy-Item -LiteralPath (Join-Path $buildDirectory 'crowdless.exe') `
    -Destination (Join-Path $runtimeDirectory 'crowdless.exe') -Force
foreach ($validationBinary in @('crowdless_tests.exe', 'intersection_tests.exe', 'route_probe.exe')) {
    Copy-Item -LiteralPath (Join-Path $buildDirectory $validationBinary) `
        -Destination (Join-Path $runtimeDirectory $validationBinary) -Force
}

if (-not $NoIntersection) {
    & "$runtimeDirectory\crowdless.exe" intersection configs\palata_nauke_intersection.yaml --root .
    if ($LASTEXITCODE -ne 0) { throw 'Simulacija raskrsnice nije zavrsena bezbedno.' }
}

if (-not $NoVisualization) {
    $python = Get-Command py -ErrorAction SilentlyContinue
    if (-not $python) { $python = Get-Command python -ErrorAction SilentlyContinue }
    if ($python) {
        & $python.Source -m pip install -r requirements.txt
        if ($LASTEXITCODE -eq 0) {
            & $python.Source src\visualize_intersection.py results\outputs\palata_nauke_intersection\trajectories.csv
        }
    } else {
        Write-Host 'Python nije pronadjen; CSV rezultat je ipak napravljen.' -ForegroundColor Yellow
    }
}
