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
#     Installers are downloaded from the vendors' own sites (no winget needed: Windows
#     Server and some Windows editions do not have it).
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
# Windows PowerShell 5 may default to TLS 1.0, which GitHub and python.org refuse.
[Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12

$kitRoot = "C:\Program Files\Graphisoft"
# The same releases Tapir 2.1.0 builds against (vendor/tapir: archicad-addon/devkits.json).
# String keys: an [ordered] table indexed with an int reads the N-th entry, not the key.
$devkits = [ordered]@{ "27" = "27.3001"; "28" = "28.3001"; "29" = "29.3000"; "30" = "30.3000" }

$vsComponents = @(
    "Microsoft.VisualStudio.Workload.VCTools",
    "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",     # v143
    "Microsoft.VisualStudio.Component.VC.14.29.16.11.x86.x64", # v142: "MSVC v142 - VS 2019 C++ x64/x86 build tools (v14.29-16.11)"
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

function Download([string]$url, [string]$name) {
    $file = Join-Path $env:TEMP $name
    Write-Host "downloading $url ..." -ForegroundColor Cyan
    Invoke-WebRequest -Uri $url -OutFile $file -UseBasicParsing
    return $file
}

# Runs an installer and waits; 3010 = done, restart needed.
function Run-Installer([string]$file, [string[]]$arguments) {
    if ($file -like "*.msi") {
        $p = Start-Process msiexec.exe -ArgumentList (@("/i", "`"$file`"") + $arguments) -Wait -PassThru
    } else {
        $p = Start-Process $file -ArgumentList $arguments -Wait -PassThru
    }
    if ($p.ExitCode -notin 0, 3010) { throw "$([IO.Path]::GetFileName($file)) exited with $($p.ExitCode)" }
    Remove-Item $file -Force -ErrorAction SilentlyContinue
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
    $p = Start-Process $installer -ArgumentList (@("modify", "--installPath", "`"$vs`"") + $adds + @("--quiet", "--norestart")) -Wait -PassThru  # modify has no --wait (exit 87)
    if ($p.ExitCode -notin 0, 3010) { throw "Visual Studio Installer modify failed ($($p.ExitCode))" }
    Note "Visual Studio 2022 C++" ("added v142" + $(if ($p.ExitCode -eq 3010) { ", restart Windows" } else { "" }))
} else {
    $adds = $vsComponents | ForEach-Object { @("--add", $_) }
    $vsSetup = Download "https://aka.ms/vs/17/release/vs_BuildTools.exe" "vs_BuildTools.exe"
    Write-Host "installing Visual Studio 2022 Build Tools (several GB, 10-30 minutes) ..." -ForegroundColor Cyan
    Run-Installer $vsSetup (@("--quiet", "--wait", "--norestart", "--nocache") + $adds)
    $vs = Find-VS
    if ($vs -and (Has-V142 $vs)) { Note "Visual Studio 2022 C++" "installed ($vs)" }
    else { Note "Visual Studio 2022 C++" "FAILED - open Visual Studio Installer and add 'MSVC v142 - VS 2019 C++ x64/x86 build tools'" }
}

# --- command line tools ------------------------------------------------------
$tools = @(
    @{ Name = "CMake"; Exe = "cmake"; Url = "https://github.com/Kitware/CMake/releases/download/v3.31.6/cmake-3.31.6-windows-x86_64.msi";
       File = "cmake.msi"; Args = @("/qn", "/norestart", "ADD_CMAKE_TO_PATH=System") },
    @{ Name = "Python 3"; Exe = "python"; Url = "https://www.python.org/ftp/python/3.12.10/python-3.12.10-amd64.exe";
       File = "python-setup.exe"; Args = @("/quiet", "InstallAllUsers=1", "PrependPath=1", "Include_launcher=1", "Include_test=0") },
    @{ Name = "Node.js"; Exe = "node"; Url = "https://nodejs.org/dist/v22.12.0/node-v22.12.0-x64.msi";
       File = "node.msi"; Args = @("/qn", "/norestart") },
    @{ Name = "Git"; Exe = "git"; Url = "https://github.com/git-for-windows/git/releases/download/v2.47.1.windows.1/Git-2.47.1-64-bit.exe";
       File = "git-setup.exe"; Args = @("/VERYSILENT", "/NORESTART", "/SUPPRESSMSGBOXES") }
)

foreach ($t in $tools) {
    # "python" can be the Microsoft Store stub that only opens the Store.
    $real = (Have $t.Exe) -and -not ($t.Exe -eq "python" -and ((Get-Command python).Source -like "*WindowsApps*"))
    if ($real) { Note $t.Name ("ok (" + (Get-Command $t.Exe).Source + ")"); continue }
    if ($CheckOnly) { Note $t.Name "missing"; continue }
    try {
        Run-Installer (Download $t.Url $t.File) $t.Args
        Note $t.Name $(if (Have $t.Exe) { "installed" } else { "installed - open a new window to use it" })
    } catch {
        Note $t.Name ("FAILED - " + $_.Exception.Message)
    }
}

if ($Installer) {
    if (Have "dotnet") { Note ".NET SDK" "ok" }
    elseif ($CheckOnly) { Note ".NET SDK" "missing" }
    else {
        try {
            $script = Download "https://dot.net/v1/dotnet-install.ps1" "dotnet-install.ps1"
            & powershell -ExecutionPolicy Bypass -File $script -Channel 8.0 -InstallDir "C:\Program Files\dotnet"
            $machinePath = [Environment]::GetEnvironmentVariable("Path", "Machine")
            if ($machinePath -notlike "*C:\Program Files\dotnet*") {
                [Environment]::SetEnvironmentVariable("Path", "$machinePath;C:\Program Files\dotnet", "Machine")
            }
            Refresh-Path
            Note ".NET SDK" $(if (Have "dotnet") { "installed" } else { "FAILED" })
        } catch { Note ".NET SDK" ("FAILED - " + $_.Exception.Message) }
    }
}

if ($Installer) {
    $env:Path += ";$env:USERPROFILE\.dotnet\tools"
    # cmd /c: Windows PowerShell 5 with ErrorActionPreference Stop throws on a native command's stderr.
    $wixVersion = if (Have "wix") { [string](cmd /c "wix --version 2>nul" | Select-Object -First 1) } else { "" }
    if ($wixVersion -like "5.*") { Note "WiX" "ok ($wixVersion)" }
    elseif ($CheckOnly) { Note "WiX" "missing" }
    elseif (Have "dotnet") {
        # WiX 5: from v6/v7 WiX asks commercial users to accept its Open Source Maintenance Fee
        # EULA (error WIX7015). tools/build-installer.ps1 builds with 5.x.
        cmd /c "dotnet tool uninstall --global wix >nul 2>&1"
        & dotnet tool install --global wix --version 5.0.2
        & wix extension add -g WixToolset.UI.wixext/5.0.2
        $userPath = [Environment]::GetEnvironmentVariable("Path", "User")
        if ($userPath -notlike "*\.dotnet\tools*") {
            [Environment]::SetEnvironmentVariable("Path", "$userPath;$env:USERPROFILE\.dotnet\tools", "User")
        }
        Note "WiX" $(if (Have "wix") { "installed (5.0.2)" } else { "FAILED" })
    } else { Note "WiX" "FAILED - .NET SDK missing" }
}

# --- API DevKits 27-30 ---------------------------------------------------------
# Any folder under C:\Program Files\Graphisoft whose name says DevKit and a version:
# "API Development Kit 28.4001", "API DevKit29.3001", "API Development Kit WIN 30.3000"...
function Find-DevKit([string]$version) {
    $hit = Get-ChildItem $kitRoot -Directory -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -match '(DevKit|Development\s*Kit)' -and $_.Name -match "(?<!\d)$version\.\d{4}" } |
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
