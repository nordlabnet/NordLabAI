# Build the NordLabAI MSI.
#
#   powershell -ExecutionPolicy Bypass -File tools\build-installer.ps1
#   powershell ... -File tools\build-installer.ps1 -Version 1.0.1
#
# It assembles installer\payload from dist\<ver> (the 27-30 builds), the shipped
# catalog, docs and the registration script, then runs the WiX toolset.
param(
    [string]$Version = "1.0.0"
)

$ErrorActionPreference = "Stop"
# PowerShell variables are case-insensitive: keep the version away from the loop variable.
$buildVersion = $Version
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root

$payload = Join-Path $root "installer\payload"
$outDir = Join-Path $root "installer\out"

Write-Host "payload: $payload"
if (Test-Path $payload) { Remove-Item $payload -Recurse -Force }
New-Item -ItemType Directory -Path (Join-Path $payload "apx") -Force | Out-Null
New-Item -ItemType Directory -Path (Join-Path $payload "docs") -Force | Out-Null
New-Item -ItemType Directory -Path (Join-Path $payload "scripts") -Force | Out-Null
New-Item -ItemType Directory -Path $outDir -Force | Out-Null

foreach ($acVersion in 27, 28, 29, 30) {
    $apx = Join-Path $root "dist\$acVersion\NordLabAI-$acVersion.apx"
    if (-not (Test-Path $apx)) {
        throw "missing $apx - run tools\build-all.ps1 first"
    }
    Copy-Item $apx (Join-Path $payload "apx") -Force
}
Write-Host "apx: 4 files"

# The plugin looks for <apx folder>\catalog, so the catalogue travels with them.
$catalog = Join-Path $root "catalog"
if (-not (Test-Path $catalog)) {
    throw "catalog\ is missing - run: python tools\fetch_catalog.py --tag 2.0.0"
}
Copy-Item $catalog (Join-Path $payload "apx\catalog") -Recurse -Force
Write-Host ("catalog: {0} files" -f (Get-ChildItem (Join-Path $payload "apx\catalog\commands") -Filter *.json).Count)

Copy-Item (Join-Path $root "LICENSE") (Join-Path $payload "docs") -Force
Copy-Item (Join-Path $root "THIRD_PARTY_NOTICES.md") (Join-Path $payload "docs") -Force
Copy-Item (Join-Path $root "README.md") (Join-Path $payload "docs") -Force
if (Test-Path (Join-Path $root "docs\knowledge.md")) {
    Copy-Item (Join-Path $root "docs\knowledge.md") (Join-Path $payload "docs") -Force
}
if (Test-Path (Join-Path $root "RFIX\help.html")) {
    Copy-Item (Join-Path $root "RFIX\help.html") (Join-Path $payload "docs") -Force
}
Copy-Item (Join-Path $root "installer\Register-AddOn.ps1") (Join-Path $payload "scripts") -Force
Copy-Item (Join-Path $root "installer\license.rtf") $payload -Force

$msi = Join-Path $outDir ("NordLabAI-{0}.msi" -f $buildVersion)
if (Test-Path $msi) { Remove-Item $msi -Force }

$wixArgs = @(
    "build",
    (Join-Path $root "installer\NordLabAI.wxs"),
    "-ext", "WixToolset.UI.wixext",
    "-arch", "x64",
    "-d", ("Payload={0}" -f $payload),
    "-d", ("Version={0}" -f $buildVersion),
    "-o", $msi
)

Write-Host "wix build ..."
& wix @wixArgs
if ($LASTEXITCODE -ne 0) { throw "wix build failed" }

$size = (Get-Item $msi).Length
Write-Host ""
Write-Host ("OK  {0}  ({1:N0} bytes)" -f $msi, $size) -ForegroundColor Green
Write-Host ""
Write-Host "Install:  msiexec /i `"$msi`"        (needs administrator)"
Write-Host "Silent:   msiexec /i `"$msi`" /qn"
Write-Host "Uninstall: msiexec /x `"$msi`""
