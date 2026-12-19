param([int]$Port = 4318, [string]$DataDirectory = '', [string]$ErrorPath = '')
$ErrorActionPreference = 'Stop'
if ($Port -lt 1024 -or $Port -gt 65535) { throw 'Port must be in 1024..65535.' }
Push-Location -LiteralPath $PSScriptRoot
try {
    $node = Get-Command node -CommandType Application -ErrorAction Stop | Select-Object -First 1
    $env:REVIEW_LAB_PORT = [string]$Port
    if ($DataDirectory) { $env:REVIEW_LAB_DATA_DIR = [IO.Path]::GetFullPath($DataDirectory) }
    if ($ErrorPath) {
        New-Item -ItemType Directory -Path (Split-Path -Parent $ErrorPath) -Force | Out-Null
        & $node.Source (Join-Path $PSScriptRoot 'server.mjs') *> $ErrorPath
    } else { & $node.Source (Join-Path $PSScriptRoot 'server.mjs') }
    if ($LASTEXITCODE -ne 0) { throw "Review Lab Node.js exited with code $LASTEXITCODE. Check the selected port and data directory." }
} catch {
    if ($ErrorPath) {
        New-Item -ItemType Directory -Path (Split-Path -Parent $ErrorPath) -Force | Out-Null
        $_.Exception.Message | Add-Content -LiteralPath $ErrorPath -Encoding utf8
    }
    throw
} finally {
    Pop-Location
}
