# Build the NordLabAI installers.
#
#   powershell -ExecutionPolicy Bypass -File tools\build-installer.ps1
#   powershell ... -File tools\build-installer.ps1 -Version 1.0.1
#
# Produces, in installer\out:
#
#   NordLabAI-1.0.0-ru.msi     Russian wizard and Russian docs
#   NordLabAI-1.0.0-en.msi     English wizard and English docs
#   NordLabAI-Setup-1.0.0.exe  launcher: detects the Archicad language and runs
#                              the matching MSI (English when nothing matches)
#
# The launcher is the file users should run; the MSIs stay available for silent
# deployment (msiexec /i ... /qn) and for administrators who pick the language.
#
# Artwork (banner, dialog bitmap, icon) is committed in installer\branding; rebuild it
# with tools\make-installer-art.ps1 only when the mark changes.
param(
    [string]$Version = "1.0.0"
)

$ErrorActionPreference = "Stop"
# PowerShell variables are case-insensitive: keep the version away from loop variables.
$buildVersion = $Version
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root

$installer = Join-Path $root "installer"
$payload = Join-Path $installer "payload"
$outDir = Join-Path $installer "out"
$branding = Join-Path $installer "branding"
$docsEn = Join-Path $installer "docs-en"

foreach ($required in @("banner.bmp", "dialog.bmp", "nordlab.ico")) {
    if (-not (Test-Path (Join-Path $branding $required))) {
        throw "missing installer\branding\$required - run tools\make-installer-art.ps1"
    }
}
if (-not (Test-Path (Join-Path $docsEn "help.html")) -or -not (Test-Path (Join-Path $docsEn "README.md"))) {
    throw "missing installer\docs-en\help.html or README.md - the English docs are required for the English package"
}

New-Item -ItemType Directory -Path $outDir -Force | Out-Null

# Drop artefacts from the old single-package naming (NordLabAI-<version>.msi).
foreach ($stale in @("NordLabAI-$buildVersion.msi", "NordLabAI-$buildVersion.wixpdb")) {
    $path = Join-Path $outDir $stale
    if (Test-Path $path) { Remove-Item $path -Force }
}

function New-Payload([string]$language) {
    if (Test-Path $payload) { Remove-Item $payload -Recurse -Force }
    New-Item -ItemType Directory -Path (Join-Path $payload "apx") -Force | Out-Null
    New-Item -ItemType Directory -Path (Join-Path $payload "docs") -Force | Out-Null
    New-Item -ItemType Directory -Path (Join-Path $payload "scripts") -Force | Out-Null

    foreach ($acVersion in 27, 28, 29, 30) {
        $apx = Join-Path $root "dist\$acVersion\NordLabAI-$acVersion.apx"
        if (-not (Test-Path $apx)) {
            throw "missing $apx - run tools\build-all.ps1 first"
        }
        Copy-Item $apx (Join-Path $payload "apx") -Force
    }

    # The plugin looks for <apx folder>\catalog, so the catalogue travels with them.
    $catalog = Join-Path $root "catalog"
    if (-not (Test-Path $catalog)) {
        throw "catalog\ is missing - run: python tools\fetch_catalog.py --tag 2.0.0"
    }
    Copy-Item $catalog (Join-Path $payload "apx\catalog") -Recurse -Force

    Copy-Item (Join-Path $root "LICENSE") (Join-Path $payload "docs") -Force
    Copy-Item (Join-Path $root "THIRD_PARTY_NOTICES.md") (Join-Path $payload "docs") -Force
    Copy-Item (Join-Path $installer "Register-AddOn.ps1") (Join-Path $payload "scripts") -Force
    Copy-Item (Join-Path $installer "license.rtf") $payload -Force

    # Documentation follows the wizard language. The Russian set is the repository
    # documentation itself; the English set is translated in installer\docs-en.
    if ($language -eq "ru") {
        Copy-Item (Join-Path $root "README.md") (Join-Path $payload "docs") -Force
        Copy-Item (Join-Path $root "docs\knowledge.md") (Join-Path $payload "docs") -Force
        Copy-Item (Join-Path $root "RFIX\help.html") (Join-Path $payload "docs") -Force
    } else {
        Copy-Item (Join-Path $docsEn "README.md") (Join-Path $payload "docs") -Force
        Copy-Item (Join-Path $docsEn "help.html") (Join-Path $payload "docs") -Force
    }

    Write-Host ("payload {0}: {1} files" -f $language, (Get-ChildItem $payload -Recurse -File).Count)
}

function New-Msi([string]$language, [string]$culture) {
    $msi = Join-Path $outDir ("NordLabAI-{0}-{1}.msi" -f $buildVersion, $language)
    if (Test-Path $msi) { Remove-Item $msi -Force }
    $wixArgs = @(
        "build",
        (Join-Path $installer "NordLabAI.wxs"),
        "-ext", "WixToolset.UI.wixext",
        "-arch", "x64",
        "-culture", $culture,
        "-d", ("Payload={0}" -f $payload),
        "-d", ("Version={0}" -f $buildVersion),
        "-d", ("Branding={0}" -f $branding),
        "-o", $msi
    )
    Write-Host ("wix build ({0}, {1}) ..." -f $language, $culture)
    # Out-Host keeps wix output out of the function's return value.
    & wix @wixArgs | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "wix build failed for $language" }
    Write-Host ("  {0}  ({1:N0} bytes)" -f (Split-Path -Leaf $msi), (Get-Item $msi).Length)
    return $msi
}

function Find-Csc {
    $candidates = Get-ChildItem (Join-Path $env:WINDIR "Microsoft.NET\Framework64") -Directory -ErrorAction SilentlyContinue |
        Sort-Object Name -Descending |
        ForEach-Object { Join-Path $_.FullName "csc.exe" } |
        Where-Object { Test-Path $_ }
    return ($candidates | Select-Object -First 1)
}

# --- packages ---------------------------------------------------------------

New-Payload "ru"
$msiRu = New-Msi "ru" "ru-RU"

New-Payload "en"
$msiEn = New-Msi "en" "en-US"

# --- launcher ---------------------------------------------------------------

$csc = Find-Csc
if (-not $csc) { throw "csc.exe not found - the setup launcher needs the .NET Framework compiler" }

$exe = Join-Path $outDir ("NordLabAI-Setup-{0}.exe" -f $buildVersion)
if (Test-Path $exe) { Remove-Item $exe -Force }

$versionSource = Join-Path $env:TEMP ("NordLabAI-SetupVersion-" + [guid]::NewGuid().ToString("N") + ".cs")
$numeric = if ($buildVersion -match '^\d+\.\d+\.\d+') { $buildVersion + ".0" } else { "1.0.0.0" }
@"
using System.Reflection;
[assembly: AssemblyTitle("NordLabAI Setup")]
[assembly: AssemblyDescription("NordLabAI installer")]
[assembly: AssemblyCompany("NordLab")]
[assembly: AssemblyProduct("NordLabAI")]
[assembly: AssemblyVersion("$numeric")]
[assembly: AssemblyFileVersion("$numeric")]
"@ | Set-Content -Path $versionSource -Encoding UTF8

Write-Host "csc: launcher ..."
$iconPath = Join-Path $branding "nordlab.ico"
$manifestPath = Join-Path $installer "Setup.manifest"
$setupSource = Join-Path $installer "Setup.cs"
& $csc /nologo /target:winexe /codepage:65001 "/out:$exe" "/win32icon:$iconPath" "/win32manifest:$manifestPath" `
    "/resource:$msiRu,NordLabAI-ru.msi" "/resource:$msiEn,NordLabAI-en.msi" `
    $versionSource $setupSource
$cscExit = $LASTEXITCODE
Remove-Item $versionSource -Force -ErrorAction SilentlyContinue
if ($cscExit -ne 0) { throw "csc failed to build the setup launcher" }
Write-Host ("  {0}  ({1:N0} bytes)" -f (Split-Path -Leaf $exe), (Get-Item $exe).Length)

# --- result -----------------------------------------------------------------

Write-Host ""
Write-Host "OK" -ForegroundColor Green
Get-ChildItem $outDir -Filter "NordLabAI-*" | Sort-Object Name | ForEach-Object {
    Write-Host ("  {0,-28} {1,12:N0} bytes" -f $_.Name, $_.Length)
}
Write-Host ""
Write-Host "Run:      NordLabAI-Setup-$buildVersion.exe            (picks the language)"
Write-Host "Silent:   NordLabAI-Setup-$buildVersion.exe /quiet"
Write-Host "Direct:   msiexec /i `"NordLabAI-$buildVersion-ru.msi`"   (or -en)"
Write-Host "Uninstall: msiexec /x `"NordLabAI-$buildVersion-ru.msi`"  (or the -en package)"
