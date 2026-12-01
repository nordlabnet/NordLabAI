<#
    Build the installer artwork from the NordLab mark.

    The mark itself is the inline SVG from the palette header (RFIX/app.html); the
    copy for humans lives in installer\branding\nordlab-mark.svg.

    Outputs (committed, so a plain `tools\build-installer.ps1` needs no browser):
      installer\branding\banner.bmp    493 x 58    WixUIBannerBmp
      installer\branding\dialog.bmp    493 x 312   WixUIDialogBmp
      installer\branding\nordlab.ico   16..256      ARP / setup icon

    Requires Microsoft Edge (headless rendering) and Python with Pillow. Run it only
    when the mark or the layout changes:

      powershell -ExecutionPolicy Bypass -File tools\make-installer-art.ps1
#>
param(
    [string]$OutDir = (Join-Path $PSScriptRoot "..\installer\branding")
)

$ErrorActionPreference = "Stop"
$OutDir = [System.IO.Path]::GetFullPath($OutDir)
New-Item -ItemType Directory -Path $OutDir -Force | Out-Null

$edgeCandidates = @(
    "C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe",
    "C:\Program Files\Microsoft\Edge\Application\msedge.exe"
)
$edge = $edgeCandidates | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $edge) { throw "Microsoft Edge not found - it is used to rasterise the SVG mark" }

$python = (Get-Command python -ErrorAction SilentlyContinue).Source
if (-not $python) { throw "python not found - Pillow is used to write BMP/ICO" }

# The four paths of the mark (user units, viewBox 198.76 194.8 157.6 157.6).
$paths = @(
    "M 244.2 316.08 L 315 287.76 L 314.28 284.88 L 313.8 281.88 L 313.56 279 L 313.56 276 L 313.8 270.12 L 314.4 264.12 L 315.12 258.12 L 315.6 252.12 L 315.72 249.24 L 315.6 246.24 L 315.48 243.24 L 315 240.24 L 244.2 268.56 L 243.6 266.04 L 243 263.64 L 242.16 261.36 L 241.2 259.08 L 240.12 257.04 L 238.92 255 L 237.6 253.08 L 236.28 251.16 L 233.28 247.8 L 230.16 244.68 L 226.92 242.04 L 223.56 239.64 L 220.32 237.48 L 217.32 235.8 L 211.92 233.16 L 208.08 231.6 L 206.76 231.12 L 277.56 202.8 L 279 203.28 L 282.72 204.72 L 288.12 207.48 L 291.24 209.16 L 294.48 211.32 L 297.72 213.72 L 300.96 216.36 L 304.2 219.48 L 307.08 222.84 L 308.4 224.76 L 309.72 226.68 L 310.92 228.72 L 312 230.76 L 312.96 233.04 L 313.8 235.32 L 314.52 237.72 L 315 240.24",
    "M 277.56 344.4 L 348.36 316.08 L 344.04 314.76 L 339.48 312.84 L 336.84 311.64 L 334.08 310.08 L 331.2 308.28 L 328.44 306.36 L 325.56 303.96 L 322.92 301.44 L 320.52 298.44 L 318.24 295.2 L 317.28 293.52 L 316.44 291.6 L 315.72 289.68 L 315 287.76",
    "M 244.2 268.56 L 244.68 271.56 L 244.8 274.56 L 244.92 277.56 L 244.8 280.56 L 244.32 286.44 L 243.6 292.44 L 243 298.44 L 242.64 304.32 L 242.76 307.32 L 243 310.2 L 243.48 313.2 L 244.2 316.08 L 244.8 318.12 L 245.64 320.04 L 246.48 321.84 L 247.44 323.52 L 249.6 326.76 L 252.12 329.76 L 254.76 332.28 L 257.52 334.68 L 260.4 336.72 L 263.28 338.4 L 266.04 339.96 L 268.68 341.16 L 273.24 343.08 L 277.56 344.4",
    "M 242.16 216.96 L 243.48 217.44 L 247.32 218.88 L 252.72 221.64 L 255.84 223.32 L 259.08 225.48 L 262.32 227.88 L 265.56 230.52 L 268.68 233.64 L 271.68 237 L 273 238.92 L 274.32 240.84 L 275.52 242.88 L 276.6 244.92 L 277.56 247.2 L 278.4 249.48 L 279.12 251.88 L 279.6 254.4 L 280.08 257.4 L 280.2 260.4 L 280.32 263.4 L 280.2 266.28 L 279.72 272.28 L 279 278.28 L 278.4 284.28 L 278.16 290.16 L 278.16 293.16 L 278.4 296.04 L 278.88 299.04 L 279.6 301.92 L 280.32 303.96 L 281.04 305.76 L 281.88 307.68 L 282.84 309.36 L 285.12 312.6 L 287.52 315.6 L 290.16 318.12 L 292.92 320.52 L 295.8 322.44 L 298.68 324.24 L 301.44 325.8 L 304.08 327 L 308.64 328.92 L 312.96 330.24"
)

# A 1.5 px line at a 132 px mark keeps the hairline character of the palette logo;
# smaller renders get a proportionally thicker line so the mark stays readable.
function Get-MarkSvg([int]$Size, [double]$StrokePx, [string]$Color) {
    $sw = [math]::Round($StrokePx * 157.6 / $Size, 3)
    $body = ($paths | ForEach-Object { "<path d='{0}'/>" -f $_ }) -join ""
    return "<svg xmlns='http://www.w3.org/2000/svg' viewBox='198.76 194.8 157.6 157.6' width='$Size' height='$Size'><g fill='none' stroke='$Color' stroke-width='$sw' stroke-linecap='round' stroke-linejoin='round'>$body</g></svg>"
}

function Invoke-Shot([string]$HtmlPath, [int]$Width, [int]$Height, [string]$PngPath) {
    if (Test-Path $PngPath) { Remove-Item $PngPath -Force }
    $profile = Join-Path $env:TEMP ("nordlab-art-" + [guid]::NewGuid().ToString("N"))
    $arguments = @(
        "--headless", "--disable-gpu", "--hide-scrollbars", "--no-first-run",
        "--disable-extensions", "--default-background-color=00000000",
        "--user-data-dir=$profile",
        "--window-size=$Width,$Height",
        "--screenshot=$PngPath",
        ("file:///" + ($HtmlPath -replace '\\', '/'))
    )
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = $edge
    $psi.Arguments = ($arguments | ForEach-Object { if ($_ -match '\s') { '"{0}"' -f $_ } else { $_ } }) -join " "
    $psi.UseShellExecute = $false
    $psi.CreateNoWindow = $true
    $process = [System.Diagnostics.Process]::Start($psi)
    if (-not $process.WaitForExit(30000)) {
        try { $process.Kill() } catch { }
        throw "Edge timed out rendering $HtmlPath"
    }
    $deadline = (Get-Date).AddSeconds(10)
    while (-not (Test-Path $PngPath) -and (Get-Date) -lt $deadline) { Start-Sleep -Milliseconds 200 }
    Remove-Item $profile -Recurse -Force -ErrorAction SilentlyContinue
    if (-not (Test-Path $PngPath)) { throw "Edge produced no screenshot for $HtmlPath" }
}

$work = Join-Path $env:TEMP ("nordlab-art-" + [guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Path $work -Force | Out-Null
try {
    # WiX draws the page title over the left part of the banner, so the brand sits on
    # the right; the dialog bitmap is a full-page background and keeps its brand inside
    # the left 170 px column (the page text starts at x=135 of 370).
    $bannerHtml = @"
<html><body style="margin:0;width:493px;height:58px;background:#ffffff;font-family:'Segoe UI',Arial,sans-serif">
<div style="position:relative;height:58px;border-bottom:1px solid #c9c5bf">
  <div style="position:absolute;right:14px;top:15px;display:flex;align-items:center">
    $(Get-MarkSvg 26 1.8 "#00a0d1")
    <div style="margin-left:7px;font-size:13px;font-weight:600;color:#2f2f2f;letter-spacing:.2px">NordLab<span style="color:#00a0d1">AI</span></div>
  </div>
</div></body></html>
"@
    $dialogHtml = @"
<html><body style="margin:0;width:493px;height:312px;background:#ffffff;font-family:'Segoe UI',Arial,sans-serif;overflow:hidden">
<div style="position:absolute;left:0;top:0;width:170px;height:312px;background:#f7f6f4;border-right:1px solid #c9c5bf"></div>
<div style="position:absolute;left:30px;top:58px">$(Get-MarkSvg 110 1.4 "#00a0d1")</div>
<div style="position:absolute;left:30px;top:182px;font-size:17px;font-weight:600;color:#2f2f2f;letter-spacing:.2px">NordLab<span style="color:#00a0d1">AI</span></div>
<div style="position:absolute;left:30px;top:207px;font-size:8.5px;color:#8a8680;letter-spacing:.5px">ARCHICAD 27&#8211;30</div>
<div style="position:absolute;left:0;bottom:0;width:170px;height:6px;background:#00a0d1"></div>
</body></html>
"@
    $iconHtml = @"
<html><body style="margin:0;width:256px;height:256px;background:transparent">
<div style="width:256px;height:256px;background:#00a0d1;border-radius:44px;display:flex;align-items:center;justify-content:center">
  $(Get-MarkSvg 176 4 "#ffffff")
</div></body></html>
"@

    Set-Content -Path (Join-Path $work "banner.html") -Value $bannerHtml -Encoding UTF8
    Set-Content -Path (Join-Path $work "dialog.html") -Value $dialogHtml -Encoding UTF8
    Set-Content -Path (Join-Path $work "icon.html") -Value $iconHtml -Encoding UTF8

    # Edge refuses very short windows, so the banner is shot on a taller canvas and cropped.
    Invoke-Shot (Join-Path $work "banner.html") 493 200 (Join-Path $work "banner_raw.png")
    Invoke-Shot (Join-Path $work "dialog.html") 493 312 (Join-Path $work "dialog.png")
    Invoke-Shot (Join-Path $work "icon.html") 256 256 (Join-Path $work "icon.png")

    $convert = @"
import sys
from PIL import Image

work, out = sys.argv[1], sys.argv[2]

banner = Image.open(work + r"\banner_raw.png").convert("RGB").crop((0, 0, 493, 58))
banner.save(out + r"\banner.bmp")
dialog = Image.open(work + r"\dialog.png").convert("RGB")
dialog.save(out + r"\dialog.bmp")
icon = Image.open(work + r"\icon.png").convert("RGBA")
icon.save(out + r"\nordlab.ico", sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])
print("banner", banner.size, "dialog", dialog.size, "icon", icon.size)
"@
    $convertPath = Join-Path $work "convert.py"
    Set-Content -Path $convertPath -Value $convert -Encoding UTF8
    & $python $convertPath $work $OutDir
    if ($LASTEXITCODE -ne 0) { throw "Pillow conversion failed" }
}
finally {
    Remove-Item $work -Recurse -Force -ErrorAction SilentlyContinue
}

Get-ChildItem $OutDir | Select-Object Length, Name | Format-Table -AutoSize
