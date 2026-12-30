param(
    [string]$Config = 'configs\belgrade_small.yaml',
    [switch]$NoVisualization,
    [switch]$Headless,
    [switch]$SkipBuild,
    [int]$Threads = 4
)

$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
$configPath = (Resolve-Path -LiteralPath $Config).Path

$executable = Join-Path $PSScriptRoot 'bin\crowdless.exe'
if (-not $SkipBuild -or -not (Test-Path -LiteralPath $executable)) {
    & "$PSScriptRoot\START_WINDOWS.ps1" -NoVisualization -NoIntersection
    if ($LASTEXITCODE -ne 0) { throw 'Build ili testovi nisu uspeli.' }
}

$arguments = @('belgrade', $configPath, '--root', '.', '--threads', $Threads)
if ($Headless) { $arguments += '--headless' }
& $executable @arguments
if ($LASTEXITCODE -ne 0) { throw 'Scenario je prijavio bezbednosnu gresku.' }

if ($NoVisualization -or $Headless) { exit 0 }
$trajectoryLine = Get-Content -LiteralPath $configPath |
    Where-Object { $_ -match '^\s*trajectories\s*:' } | Select-Object -Last 1
if (-not $trajectoryLine) { throw 'Config nema output.trajectories putanju.' }
$trajectory = ($trajectoryLine -split ':', 2)[1].Trim()

$python = Get-ChildItem -LiteralPath (Join-Path $env:LOCALAPPDATA 'Programs\Python') `
    -Filter python.exe -Recurse -ErrorAction SilentlyContinue |
    Sort-Object FullName -Descending | Select-Object -First 1 -ExpandProperty FullName
if (-not $python) {
    $pythonCommand = Get-Command python -ErrorAction SilentlyContinue
    if ($pythonCommand) { $python = $pythonCommand.Source }
}
if ($python) {
    & $python src\visualize_belgrade.py $trajectory `
        --nodes data\belgrade\nodes.csv --roads data\belgrade\roads.csv --config $configPath
} else {
    Write-Host 'Python nije pronadjen; CSV rezultati su ipak napravljeni.' -ForegroundColor Yellow
}
