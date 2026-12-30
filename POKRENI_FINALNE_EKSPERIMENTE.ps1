param(
    [ValidateSet('smoke','minimal','standard','extended')][string]$Mode='smoke',
    [ValidateSet('all','A','B','C','D','E','F','G','H','I','J','K')][string]$Experiment='all',
    [switch]$Plan,
    [string]$Resume,
    [string]$OutputDir
)
$ErrorActionPreference='Stop'
Push-Location -LiteralPath $PSScriptRoot
$priorPath=$env:Path
try {
    if ($Resume -and $OutputDir) { throw 'Use either -Resume or -OutputDir' }
    $clion=Join-Path $env:USERPROFILE 'AppData/Local/Programs/CLion/bin'
    $env:Path="$clion/mingw/bin;$clion/ninja/win/x64;$priorPath"
    $python=Join-Path $env:USERPROFILE 'AppData/Local/Programs/Python/Python314/python.exe'
    $pre=@()
    if (!(Test-Path $python)) {
        if (Get-Command py -ErrorAction SilentlyContinue) { $python='py'; $pre=@('-3') }
        else { $python='python' }
    }
    if ($Experiment -ne 'all') { $Experiment=$Experiment.ToUpperInvariant() }
    else { $Experiment='all' }
    $options=@('tools/final_campaign.py','--mode',$Mode.ToLowerInvariant(),'--experiment',$Experiment)
    if ($Resume) { $options+=@('--resume',$Resume) }
    if ($OutputDir) { $options+=@('--output',$OutputDir) }
    if ($Plan) { $options+='--plan' }
    else {
        & $python @pre -c 'import matplotlib'
        if ($LASTEXITCODE) {throw 'Install requirements.txt for plots'}
        cmake -S . -B build-integration -G Ninja -DCMAKE_BUILD_TYPE=Release -DWITH_VIEWER=OFF
        if ($LASTEXITCODE) {throw 'CMake failed'}
        cmake --build build-integration --parallel 4
        if ($LASTEXITCODE) {throw 'Build failed'}
        ctest --test-dir build-integration --output-on-failure
        if ($LASTEXITCODE) {throw 'Regression failed'}
    }
    & $python @pre @options
    if ($LASTEXITCODE) {throw 'Campaign incomplete. Check events.jsonl and run.log.'}
} finally {
    $env:Path=$priorPath
    Pop-Location
}
