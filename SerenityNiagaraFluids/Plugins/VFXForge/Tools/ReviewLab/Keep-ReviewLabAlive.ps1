param(
    [Parameter(Mandatory=$true)][string]$EntryPoint,
    [Parameter(Mandatory=$true)][string]$NodePath,
    [int]$Port = 4319
)
$ErrorActionPreference = 'Stop'
if ($Port -lt 1024 -or $Port -gt 65535) { throw 'Invalid port' }
$EntryPoint = (Resolve-Path -LiteralPath $EntryPoint).Path
$NodePath = (Resolve-Path -LiteralPath $NodePath).Path
$logPath = Join-Path (Split-Path -Parent $EntryPoint) 'review-lab-background.log'
$mutex = New-Object System.Threading.Mutex($false, "Local\VFXReviewLab_$Port")
if (-not $mutex.WaitOne(0)) { $mutex.Dispose(); exit 0 }
try {
    while ($true) {
        # Never terminate another listener or start a competing workspace writer.
        $listener = Get-NetTCPConnection -State Listen -LocalPort $Port -ErrorAction SilentlyContinue
        if (-not $listener) {
            "$(Get-Date -Format o) Starting Review Lab on $Port" | Out-File -LiteralPath $logPath -Append -Encoding utf8
            try { & $NodePath $EntryPoint 2>&1 | Out-File -LiteralPath $logPath -Append -Encoding utf8 }
            catch { $_ | Out-File -LiteralPath $logPath -Append -Encoding utf8 }
            "$(Get-Date -Format o) Server exited; retrying in 5 seconds" | Out-File -LiteralPath $logPath -Append -Encoding utf8
        }
        Start-Sleep -Seconds 5
    }
} finally {
    $mutex.ReleaseMutex()
    $mutex.Dispose()
}
