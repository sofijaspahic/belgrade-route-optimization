function Get-SmartBelgradeBuildDirectory {
    param([Parameter(Mandatory = $true)][string]$SourceRoot)

    $resolved = (Resolve-Path -LiteralPath $SourceRoot).Path.ToLowerInvariant()
    $sha = [System.Security.Cryptography.SHA256]::Create()
    try {
        $bytes = [System.Text.Encoding]::UTF8.GetBytes($resolved)
        $hashBytes = $sha.ComputeHash($bytes)
        $hash = -join ($hashBytes | ForEach-Object { $_.ToString('x2') })
    } finally {
        $sha.Dispose()
    }
    $base = Join-Path $env:USERPROFILE 'AppData\Local\SmartBelgradeBuild'
    return Join-Path $base $hash.Substring(0, 12)
}
