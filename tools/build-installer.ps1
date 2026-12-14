# Build the NordLabAI installers.
#
#   powershell -ExecutionPolicy Bypass -File tools\build-installer.ps1
#   powershell ... -File tools\build-installer.ps1 -Version 2.0.1
#
# Produces, in installer\out:
#
#   NordLabAI-2.0.0-ru.msi     Russian wizard and Russian docs
#   NordLabAI-2.0.0-en.msi     English wizard and English docs
#   NordLabAI-2.0.0-de.msi     German wizard and German docs
#   NordLabAI-2.0.0-es.msi     Spanish wizard and Spanish docs
#   NordLabAI-Setup-2.0.0.exe  launcher: finds the Archicad language, shows what it
#                              found and runs the matching MSI (English fallback)
#
# The launcher is the file users should run; the MSIs stay available for silent
# deployment (msiexec /i ... /qn) and for administrators who pick the language.
#
# Artwork (banner, dialog bitmap, icon) is committed in installer\branding; rebuild it
# with tools\make-installer-art.ps1 only when the mark changes.
param(
    [string]$Version = "2.0.0"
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

# Code is the package suffix and the launcher's language order; Culture is the WiX
# culture that localizes the wizard.
$languages = @(
    @{ Code = "ru"; Culture = "ru-RU" },
    @{ Code = "en"; Culture = "en-US" },
    @{ Code = "de"; Culture = "de-DE" },
    @{ Code = "es"; Culture = "es-ES" }
)

foreach ($required in @("banner.bmp", "dialog.bmp", "nordlab.ico")) {
    if (-not (Test-Path (Join-Path $branding $required))) {
        throw "missing installer\branding\$required - run tools\make-installer-art.ps1"
    }
}

# Documentation follows the wizard language: Russian lives in the repository itself,
# the other languages in installer\docs-<lang> (README) and RFIX (help page).
function Get-Docs([string]$language) {
    $readme = if ($language -eq "ru") {
        Join-Path $root "README.md"
    } else {
        Join-Path $installer ("docs-{0}\README.md" -f $language)
    }
    $help = if ($language -eq "ru") {
        Join-Path $root "RFIX\help.html"
    } else {
        Join-Path $root ("RFIX\help.{0}.html" -f $language)
    }
    if (-not (Test-Path $readme)) { throw "missing documentation for '$language': $readme" }
    if (-not (Test-Path $help)) { throw "missing help page for '$language': $help" }
    return @{ Readme = $readme; Help = $help }
}

foreach ($language in $languages) { $null = Get-Docs $language.Code }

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
        throw "catalog\ is missing - run: python tools\fetch_catalog.py --tag 2.1.0"
    }
    Copy-Item $catalog (Join-Path $payload "apx\catalog") -Recurse -Force

    # catalog/ is generated; the curated recipes and the unsafe-command list live in
    # tools/ and must sit next to it, otherwise recipe_find and the safety list are empty.
    Copy-Item (Join-Path $root "tools\recipes.json") (Join-Path $payload "apx\catalog") -Force
    Copy-Item (Join-Path $root "tools\unsafe_commands.json") (Join-Path $payload "apx\catalog") -Force

    # Claude Desktop extension, opened by Settings -> "Claude by subscription".
    & python (Join-Path $root "tools\pack_mcpb.py") --out (Join-Path $payload "apx\NordLabAI.mcpb")
    if ($LASTEXITCODE -ne 0) { throw "tools\pack_mcpb.py failed" }

    # The same server for other MCP programs (Cursor, VS Code, LM Studio...): Settings
    # shows a ready config for <install>\mcp\server\index.js. node.exe is not shipped:
    # the user's own Node runs it (docs\ai-setup.md).
    New-Item -ItemType Directory -Path (Join-Path $payload "mcp\server") -Force | Out-Null
    Copy-Item (Join-Path $root "mcp\server\*.js") (Join-Path $payload "mcp\server") -Force

    # Translator review sheet, not part of the shipped catalogue.
    $review = Join-Path $payload "apx\catalog\labels.review.tsv"
    if (Test-Path $review) { Remove-Item $review -Force }

    Copy-Item (Join-Path $root "LICENSE") (Join-Path $payload "docs") -Force
    Copy-Item (Join-Path $root "THIRD_PARTY_NOTICES.md") (Join-Path $payload "docs") -Force
    # Instructions an AI assistant follows to connect NordLab to the user's program.
    Copy-Item (Join-Path $root "docs\ai-setup.md") (Join-Path $payload "docs") -Force
    Copy-Item (Join-Path $root "docs\ai-setup.ru.md") (Join-Path $payload "docs") -Force
    Copy-Item (Join-Path $installer "Register-AddOn.ps1") (Join-Path $payload "scripts") -Force
    Copy-Item (Join-Path $installer "license.rtf") $payload -Force

    $docs = Get-Docs $language
    Copy-Item $docs.Readme (Join-Path $payload "docs\README.md") -Force
    Copy-Item $docs.Help (Join-Path $payload "docs\help.html") -Force
    if ($language -eq "ru") {
        Copy-Item (Join-Path $root "docs\knowledge.md") (Join-Path $payload "docs") -Force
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
        "-d", ("ActiveSetupVersion={0}" -f ($buildVersion -replace '\.', ',')),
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

$msiPaths = @{}
foreach ($language in $languages) {
    New-Payload $language.Code
    $msiPaths[$language.Code] = New-Msi $language.Code $language.Culture
}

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

$resourceArgs = @()
foreach ($language in $languages) {
    $resourceArgs += "/resource:{0},NordLabAI-{1}.msi" -f $msiPaths[$language.Code], $language.Code
}

Write-Host "csc: launcher ..."
$iconPath = Join-Path $branding "nordlab.ico"
$manifestPath = Join-Path $installer "Setup.manifest"
$setupSource = Join-Path $installer "Setup.cs"
& $csc /nologo /target:winexe /codepage:65001 "/out:$exe" "/win32icon:$iconPath" "/win32manifest:$manifestPath" `
    /r:System.Windows.Forms.dll /r:System.Drawing.dll `
    @resourceArgs $versionSource $setupSource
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
Write-Host "Direct:   msiexec /i `"NordLabAI-$buildVersion-ru.msi`"   (also -en, -de, -es)"
Write-Host "Uninstall: msiexec /x `"NordLabAI-$buildVersion-ru.msi`"  (or the installed language)"
