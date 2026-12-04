# Install everything needed to build NordLabAI for Archicad 27-30 on Windows.
#
#   Right-click PowerShell > Run as administrator, then:
#   powershell -ExecutionPolicy Bypass -File tools\setup-build-env.ps1
#   powershell ... -File tools\setup-build-env.ps1 -Installer      (also WiX, for the MSI)
#   powershell ... -File tools\setup-build-env.ps1 -CheckOnly      (report, install nothing)
#
# Safe to run again: whatever is already there is kept. What it sets up:
#   - Visual Studio 2022 C++ build tools with BOTH toolsets: v142 (DevKit 27/28 refuse
#     v143) and v143 (DevKit 29/30 refuse v142), plus a Windows SDK
#   - CMake, Python 3 (resource compiler, tools), Node.js LTS (checks, MCP), Git
#   - API DevKits 27-30 from github.com/GRAPHISOFT/archicad-api-devkit, unpacked to
#     C:\Program Files\Graphisoft\API Development Kit <release>  (where build-all.ps1
#     looks). A version that already has a DevKit there is left alone.
#   - with -Installer: .NET SDK and the WiX tool (tools\build-installer.ps1)
param(
    [switch]$Installer,
    [switch]$CheckOnly
)

$ErrorActionPreference = "Stop"
$ProgressPreference = "SilentlyContinue"   # Invoke-WebRequest is very slow with the progress bar

$kitRoot = "C:\Program Files\Graphisoft"
# The same releases Tapir 2.1.0 builds against (vendor/tapir: archicad-addon/devkits.json).
$devkits = [ordered]@{ 27 = "27.3001"; 28 = "28.3001"; 29 = "29.3000"; 30 = "30.3000" }

$vsComponents = @(
    "Microsoft.VisualStudio.Workload.VCTools",
    "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",     # v143
    "Microsoft.VisualStudio.Component.VC.v142.x86.x64",      # v142 (MSVC 14.29)
    "Microsoft.VisualStudio.Component.Windows11SDK.22621"
)

$report = New-Object System.Collections.Generic.List[object]
function Note([string]$what, [string]$state) {
    $report.Add([pscustomobject]@{ Item = $what; State = $state })
    $color = if ($state -like "missing*" -or $state -like "FAILED*") { "Yellow" } else { "Green" }
    Write-Host ("{0,-28} {1}" -f $what, $state) -ForegroundColor $color
}

function Test-Admin {
    $id = [Security.Principal.WindowsIdentity]::GetCurrent()
    return (New-Object Security.Principal.WindowsPrincipal $id).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
}

function Refresh-Path {
    $machine = [Environment]::GetEnvironmentVariable("Path", "Machine")
    $user = [Environment]::GetEnvironmentVariable("Path", "User")
    $env:Path = "$machine;$user"
}

function Have([string]$exe) { return [bool](Get-Command $exe -ErrorAction SilentlyContinue) }

function Winget-Install([string]$id, [string[]]$extra = @()) {
    if (-not (Have "winget")) { throw "winget is missing: install 'App Installer' from the Microsoft Store, then run this again" }
    Write-Host "winget install $id ..." -ForegroundColor Cyan
    & winget install --id $id --exact --silent --accept-package-agreements --accept-source-agreements @extra
    # 0 = installed; -1978335189 = already installed / no newer version
    if ($LASTEXITCODE -ne 0 -and $LASTEXITCODE -ne -1978335189) { throw "winget install $id failed ($LASTEXITCODE)" }
    Refresh-Path
}

if (-not $CheckOnly -and -not (Test-Admin)) {
    throw "Run this from an elevated PowerShell (Run as administrator): Visual Studio and the DevKit folder need it."
}

# --- Visual Studio 2022 C++ build tools, v142 + v143 ---------------------------
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
function Find-VS {
    if (-not (Test-Path $vswhere)) { return $null }
    $path = & $vswhere -version "[17.0,18.0)" -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
    return $path
}
function Has-V142([string]$vs) {
    return [bool](Get-ChildItem (Join-Path $vs "VC\Tools\MSVC") -Directory -Filter "14.29.*" -ErrorAction SilentlyContinue)
}

$vs = Find-VS
if ($vs -and (Has-V142 $vs)) {
    Note "Visual Studio 2022 C++" "ok ($vs, v142 + v143)"
} elseif ($CheckOnly) {
    Note "Visual Studio 2022 C++" ($(if ($vs) { "missing v142 toolset ($vs)" } else { "missing" }))
} elseif ($vs) {
    # Installed, but without the v142 toolset: add the components to that installation.
    $installer = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vs_installer.exe"
    $adds = $vsComponents | ForEach-Object { @("--add", $_) }
    Write-Host "adding the v142 toolset to $vs ..." -ForegroundColor Cyan
    $p = Start-Process $installer -ArgumentList (@("modify", "--installPath", "`"$vs`"") + $adds + @("--quiet", "--norestart", "--wait")) -Wait -PassThru
    if ($p.ExitCode -notin 0, 3010) { throw "Visual Studio Installer modify failed ($($p.ExitCode))" }
    Note "Visual Studio 2022 C++" ("added v142" + $(if ($p.ExitCode -eq 3010) { ", restart Windows" } else { "" }))
} else {
    $adds = ($vsComponents | ForEach-Object { "--add $_" }) -join " "
    Winget-Install "Microsoft.VisualStudio.2022.BuildTools" @("--override", "--quiet --wait --norestart --nocache $adds")
    $vs = Find-VS
    if ($vs -and (Has-V142 $vs)) { Note "Visual Studio 2022 C++" "installed ($vs)" }
    else { Note "Visual Studio 2022 C++" "FAILED - open Visual Studio Installer and add 'MSVC v142 - VS 2019 C++ x64/x86 build tools'" }
}

# --- command line tools ------------------------------------------------------
$tools = @(
    @{ Name = "CMake";   Exe = "cmake";  Id = "Kitware.CMake" },
    @{ Name = "Python 3"; Exe = "python"; Id = "Python.Python.3.12" },
    @{ Name = "Node.js"; Exe = "node";   Id = "OpenJS.NodeJS.LTS" },
    @{ Name = "Git";     Exe = "git";    Id = "Git.Git" }
)
if ($Installer) { $tools += @{ Name = ".NET SDK"; Exe = "dotnet"; Id = "Microsoft.DotNet.SDK.8" } }

foreach ($t in $tools) {
    # "python" can be the Microsoft Store stub that only opens the Store.
    $real = (Have $t.Exe) -and -not ($t.Exe -eq "python" -and ((Get-Command python).Source -like "*WindowsApps*"))
    if ($real) { Note $t.Name ("ok (" + (Get-Command $t.Exe).Source + ")"); continue }
    if ($CheckOnly) { Note $t.Name "missing"; continue }
    try {
        Winget-Install $t.Id
        Note $t.Name "installed"
    } catch {
        Note $t.Name ("FAILED - " + $_.Exception.Message)
    }
}

if ($Installer) {
    if (Have "wix") { Note "WiX" "ok" }
    elseif ($CheckOnly) { Note "WiX" "missing" }
    elseif (Have "dotnet") {
        & dotnet tool install --global wix
        $env:Path += ";$env:USERPROFILE\.dotnet\tools"
        & wix extension add -g WixToolset.UI.wixext
        Note "WiX" $(if (Have "wix") { "installed" } else { "FAILED" })
    } else { Note "WiX" "FAILED - .NET SDK missing" }
}

# --- API DevKits 27-30 ---------------------------------------------------------
function Find-DevKit([int]$version) {
    $hit = Get-ChildItem $kitRoot -Directory -Filter "API*Development*Kit*$version.*" -ErrorAction SilentlyContinue |
        Where-Object { Test-Path (Join-Path $_.FullName "Support\Inc\ACAPinc.h") } |
        Sort-Object Name -Descending | Select-Object -First 1
    return $hit
}

foreach ($version in $devkits.Keys) {
    $have = Find-DevKit $version
    if ($have) { Note "API DevKit $version" ("ok (" + $have.Name + ")"); continue }
    if ($CheckOnly) { Note "API DevKit $version" "missing"; continue }

    $release = $devkits[$version]
    $url = "https://github.com/GRAPHISOFT/archicad-api-devkit/releases/download/$release/API.Development.Kit.WIN.$release.zip"
    $dest = Join-Path $kitRoot "API Development Kit $release"
    $zip = Join-Path $env:TEMP "API.Development.Kit.WIN.$release.zip"
    try {
        Write-Host "downloading DevKit $release ..." -ForegroundColor Cyan
        Invoke-WebRequest -Uri $url -OutFile $zip -UseBasicParsing
        New-Item -ItemType Directory -Path $dest -Force | Out-Null
        Expand-Archive -Path $zip -DestinationPath $dest -Force
        Remove-Item $zip -Force
        # Some archives hold one top folder: move its content up so Support\Inc is at the root.
        if (-not (Test-Path (Join-Path $dest "Support\Inc\ACAPinc.h"))) {
            $inner = Get-ChildItem $dest -Directory | Where-Object { Test-Path (Join-Path $_.FullName "Support\Inc\ACAPinc.h") } | Select-Object -First 1
            if ($inner) {
                Get-ChildItem $inner.FullName -Force | Move-Item -Destination $dest -Force
                Remove-Item $inner.FullName -Recurse -Force
            }
        }
        if (Test-Path (Join-Path $dest "Support\Inc\ACAPinc.h")) { Note "API DevKit $version" "installed ($release)" }
        else { Note "API DevKit $version" "FAILED - no Support\Inc\ACAPinc.h in $dest" }
    } catch {
        Note "API DevKit $version" ("FAILED - " + $_.Exception.Message)
    }
}

# DevKit 30.3000 has no CompileResources.py; CMakeLists.txt and build-all.ps1 take another kit's.
$rc = Get-ChildItem $kitRoot -Directory -ErrorAction SilentlyContinue |
    ForEach-Object { Join-Path $_.FullName "Support\Tools\CompileResources.py" } | Where-Object { Test-Path $_ }
Note "Resource compiler" $(if ($rc) { "ok" } else { "missing - no DevKit has Support\Tools\CompileResources.py" })

# --- summary -------------------------------------------------------------------
Write-Host ""
$bad = $report | Where-Object { $_.State -like "missing*" -or $_.State -like "FAILED*" }
if ($bad) {
    Write-Host "Not ready:" -ForegroundColor Yellow
    $bad | ForEach-Object { Write-Host ("  {0}: {1}" -f $_.Item, $_.State) -ForegroundColor Yellow }
    exit 1
}
Write-Host "Ready. Open a NEW PowerShell window (so PATH is fresh), then in the repository:" -ForegroundColor Green
Write-Host "  python tools\fetch_catalog.py --tag 2.1.0"
Write-Host "  powershell -ExecutionPolicy Bypass -File tools\build-all.ps1      # dist\27..30\NordLabAI-<ver>.apx"
