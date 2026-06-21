# ===========================================================================
#  watch.ps1 - auto build + upload to COM8 whenever a source file changes.
#  Launch via watch.bat (handles execution policy), or:
#     powershell -ExecutionPolicy Bypass -File watch.ps1
# ===========================================================================
Set-Location $PSScriptRoot

$pio = "pio"
if (-not (Get-Command pio -ErrorAction SilentlyContinue)) {
    $pio = "$env:USERPROFILE\.platformio\penv\Scripts\pio.exe"
}
if (-not (Get-Command $pio -ErrorAction SilentlyContinue) -and -not (Test-Path $pio)) {
    Write-Host "Could not find PlatformIO (pio). Install the VS Code extension or add pio to PATH." -ForegroundColor Red
    exit 1
}

function Deploy {
    Write-Host "`n=== building + uploading to COM8  ($(Get-Date -Format HH:mm:ss)) ===" -ForegroundColor Cyan
    & $pio run -t upload
    if ($LASTEXITCODE -ne 0) {
        Write-Host "*** upload failed - fix and save again ***" -ForegroundColor Red
    } else {
        Write-Host "=== done. waiting for changes... ===" -ForegroundColor Green
    }
}

# Initial flash, then watch src\ for edits.
Deploy

$fsw = New-Object System.IO.FileSystemWatcher
$fsw.Path = (Join-Path $PSScriptRoot 'src')
$fsw.IncludeSubdirectories = $true
$fsw.EnableRaisingEvents = $true

Write-Host "Watching src\  -  save any file to re-flash. Press Ctrl+C to stop." -ForegroundColor Yellow

$last = [DateTime]::MinValue
while ($true) {
    $r = $fsw.WaitForChanged([System.IO.WatcherChangeTypes]::All, 1000)
    if ($r.TimedOut) { continue }
    # debounce: editors fire several events per save
    if (((Get-Date) - $last).TotalSeconds -lt 2) { continue }
    $last = Get-Date
    Start-Sleep -Milliseconds 400
    Deploy
}
