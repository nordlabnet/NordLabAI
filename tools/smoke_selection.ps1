# Live AC27 smoke: READ-ONLY find (no selection — API selection FATAL with ArchiFrame).
#   powershell -ExecutionPolicy Bypass -File tools\smoke_selection.ps1
param(
    [int]$WatchSeconds = 30,
    [int]$Limit = 5,
    [int]$Port = 19723
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$tapirTest = Split-Path -Parent $root
$watchScript = Join-Path $tapirTest "_analysis\watch_archicad.ps1"
$log = Join-Path $tapirTest "_analysis\smoke_selection.log"
$bugDir = "C:\Users\count\Graphisoft\BugReporting-27"
$toolsDir = Join-Path $root "tools"

function Write-Log([string]$msg) {
    $line = "{0} {1}" -f (Get-Date -Format "HH:mm:ss"), $msg
    $line | Tee-Object -FilePath $log -Append
}

"" | Set-Content -Path $log -Encoding UTF8
Write-Log "smoke_selection start READ-ONLY (limit=$Limit, watch=${WatchSeconds}s)"

function Test-Tapir {
    try {
        $c = New-Object System.Net.Sockets.TcpClient
        $c.Connect("127.0.0.1", $Port)
        $ok = $c.Connected
        $c.Close()
        return $ok
    } catch { return $false }
}

if (-not (Get-Process -Name Archicad -ErrorAction SilentlyContinue)) {
    Write-Log "FAIL: Archicad is not running"
    exit 1
}
if (-not (Test-Tapir)) {
    Write-Log "FAIL: Tapir not on 127.0.0.1:$Port"
    exit 1
}

$seenBefore = @(Get-ChildItem $bugDir -Filter "Archicad-*-FATAL.RPT" -File -ErrorAction SilentlyContinue |
    Select-Object -ExpandProperty Name)

$watcher = $null
if (Test-Path $watchScript) {
    $watcher = Start-Process -FilePath "powershell.exe" -PassThru -WindowStyle Hidden -ArgumentList @(
        "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", $watchScript, "-Seconds", "$WatchSeconds"
    )
    Write-Log "watcher pid=$($watcher.Id)"
}

$pyFile = Join-Path $env:TEMP "nordlab_smoke_selection.py"
@"
import json, sys, time
sys.path.insert(0, r"$toolsDir")
import tapir_client as t

def step(label, command, params=None):
    print(label, flush=True)
    r = t.run(command, params or {})
    print("  ok", json.dumps(r, ensure_ascii=False)[:160], flush=True)
    return r

found = step("1 GetElementsByCriteria", "GetElementsByCriteria", {
    "types": ["Window"],
    "filters": ["OnActualFloor"],
    "limit": $Limit,
})
els = found.get("elements") or []
print("  elements:", len(els), flush=True)
print("SMOKE_OK: read-only find (no DeselectAll/ChangeSelection/Redraw)", flush=True)
time.sleep(2)
"@ | Set-Content -Path $pyFile -Encoding UTF8

try {
    Write-Log "running read-only smoke…"
    & python $pyFile 2>&1 | Tee-Object -FilePath $log -Append
    if ($LASTEXITCODE -ne 0) {
        Write-Log "FAIL: python exited $LASTEXITCODE"
        if ($watcher -and -not $watcher.HasExited) { Stop-Process -Id $watcher.Id -Force -ErrorAction SilentlyContinue }
        exit 1
    }
} catch {
    Write-Log "FAIL: $($_.Exception.Message)"
    if ($watcher -and -not $watcher.HasExited) { Stop-Process -Id $watcher.Id -Force -ErrorAction SilentlyContinue }
    exit 1
}

$deadline = (Get-Date).AddSeconds([Math]::Max(10, [Math]::Min($WatchSeconds, 45)))
$crashed = $false
while ((Get-Date) -lt $deadline) {
    if (-not (Get-Process -Name Archicad -ErrorAction SilentlyContinue)) {
        Write-Log "FAIL: Archicad disappeared"; $crashed = $true; break
    }
    $newRpt = @(Get-ChildItem $bugDir -Filter "Archicad-*-FATAL.RPT" -File -ErrorAction SilentlyContinue |
        Where-Object { $seenBefore -notcontains $_.Name })
    if ($newRpt.Count -gt 0) {
        Write-Log "FAIL: new FATAL $($newRpt[0].Name)"
        $crashed = $true; break
    }
    Start-Sleep -Seconds 2
}

if ($watcher -and -not $watcher.HasExited) { Stop-Process -Id $watcher.Id -Force -ErrorAction SilentlyContinue }
if ($crashed) { exit 1 }
Write-Log "PASS: no new FATAL after read-only smoke"
exit 0
