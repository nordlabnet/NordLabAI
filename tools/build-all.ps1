# Build NordLabAI for several Archicad versions at once.
#
#   powershell -ExecutionPolicy Bypass -File tools\build-all.ps1
#   powershell ... -File tools\build-all.ps1 -Only 27,28
#   powershell ... -File tools\build-all.ps1 -Clean
#
# Each version gets its own CMake build folder (build\ac<ver>) because the cache
# records the API DevKit path. Artifacts land in dist\<ver>\NordLabAI-<ver>.apx.
#
# Toolset: DevKit 27/28 require v142, DevKit 29/30 refuse it and need v143.
param(
    [string[]]$Only = @("27", "28", "29", "30"),
    [switch]$Clean,
    [string]$Config = "Release"
)

$versions = $Only | ForEach-Object { $_ -split "," } | Where-Object { $_ } | ForEach-Object { [int]$_ }

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root

$kitRoot = "C:\Program Files\Graphisoft"

# Any folder whose name says DevKit and the version: "API Development Kit 28.4001",
# "API DevKit29.3001", "API Development Kit WIN 30.3000"... The highest release wins.
function Find-DevKit([int]$version) {
    $hit = Get-ChildItem $kitRoot -Directory -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -match '(DevKit|Development\s*Kit)' -and $_.Name -match "(?<!\d)$version\.\d{4}" } |
        Where-Object { Test-Path (Join-Path $_.FullName "Support\Inc\ACAPinc.h") } |
        Sort-Object Name -Descending | Select-Object -First 1
    if ($hit) { return $hit.FullName }
    return $null
}

# DevKit 30.3000 ships without the resource compiler; the one from another kit
# works because the DevKit path is passed as an argument.
function Find-ResourceCompiler([string]$kit) {
    $own = Join-Path $kit "Support\Tools\CompileResources.py"
    if (Test-Path $own) { return $own }
    $candidates = Get-ChildItem $kitRoot -Directory -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -like "API*" } |
        ForEach-Object { Join-Path $_.FullName "Support\Tools\CompileResources.py" } |
        Where-Object { Test-Path $_ } |
        Sort-Object -Descending
    return ($candidates | Select-Object -First 1)
}

$results = @()

foreach ($version in $versions) {
    $kit = Find-DevKit $version
    if (-not $kit) {
        Write-Warning "Archicad $version : API DevKit not found - skipped"
        $results += [pscustomobject]@{ Version = $version; Status = "no devkit"; Apx = ""; Bytes = 0 }
        continue
    }

    $toolset = if ($version -le 28) { "v142" } else { "v143" }
    $buildDir = Join-Path $root "build\ac$version"

    # A cache made with another toolset cannot be reused.
    $cache = Join-Path $buildDir "CMakeCache.txt"
    if (Test-Path $cache) {
        $match = Select-String -Path $cache -Pattern '^CMAKE_GENERATOR_TOOLSET:[A-Z]+=(.*)$' -ErrorAction SilentlyContinue |
            Select-Object -First 1
        $cachedToolset = if ($match) { $match.Matches.Groups[1].Value } else { "" }
        if ($Clean -or ($cachedToolset -and $cachedToolset -ne $toolset)) {
            Remove-Item $buildDir -Recurse -Force
        }
    }

    Write-Host ""
    Write-Host "=== Archicad $version : $kit (toolset $toolset)" -ForegroundColor Cyan

    $configure = @("-S", ".", "-B", $buildDir, "-G", "Visual Studio 17 2022", "-A", "x64", "-T", $toolset,
                   "-DAC_API_DEVKIT_DIR=$kit")
    $resourceCompiler = Find-ResourceCompiler $kit
    if ($resourceCompiler) {
        $configure += "-DAC_RESOURCE_COMPILER=$resourceCompiler"
    }

    & cmake @configure | Out-Null
    if ($LASTEXITCODE -ne 0) {
        Write-Warning "Archicad $version : cmake configure failed"
        $results += [pscustomobject]@{ Version = $version; Status = "configure failed"; Apx = ""; Bytes = 0 }
        continue
    }

    # Force the resource compile: a stale stamp leaves the old menu inside
    # the .apx even though the sources changed.
    Remove-Item (Join-Path $buildDir "ResourceObjects/AddOnResources.stamp") -ErrorAction SilentlyContinue

    & cmake --build $buildDir --config $Config | Out-Null
    if ($LASTEXITCODE -ne 0) {
        Write-Warning "Archicad $version : build failed (rerun the cmake --build command to see the errors)"
        $results += [pscustomobject]@{ Version = $version; Status = "build failed"; Apx = ""; Bytes = 0 }
        continue
    }

    $apx = Join-Path $buildDir "$Config\NordLabAI.apx"
    if (-not (Test-Path $apx)) {
        Write-Warning "Archicad $version : $apx was not produced"
        $results += [pscustomobject]@{ Version = $version; Status = "no apx"; Apx = ""; Bytes = 0 }
        continue
    }

    $distDir = Join-Path $root "dist\$version"
    New-Item -ItemType Directory -Path $distDir -Force | Out-Null
    $target = Join-Path $distDir ("NordLabAI-{0}.apx" -f $version)
    Copy-Item $apx $target -Force

    $bytes = (Get-Item $target).Length
    Write-Host ("Archicad {0}: {1} ({2:N0} bytes)" -f $version, $target, $bytes) -ForegroundColor Green
    $results += [pscustomobject]@{ Version = $version; Status = "ok"; Apx = $target; Bytes = $bytes }
}

# Claude Desktop extension (Settings -> "Claude by subscription" opens dist\NordLabAI.mcpb,
# one folder above dist\<version>\NordLabAI-<version>.apx).
if (Test-Path (Join-Path $root "catalog\index.json")) {
    & python (Join-Path $root "tools\pack_mcpb.py") --out (Join-Path $root "dist\NordLabAI.mcpb")
    if ($LASTEXITCODE -ne 0) { Write-Warning "NordLabAI.mcpb was not packed" }
} else {
    Write-Warning "catalog\ is missing, NordLabAI.mcpb not packed: python tools\fetch_catalog.py --tag 2.1.0"
}

Write-Host ""
$results | Format-Table -AutoSize | Out-String -Width 140 | Write-Host

$failed = $results | Where-Object { $_.Status -ne "ok" }
if ($failed) {
    Write-Warning ("not built: " + (($failed | ForEach-Object { "AC$($_.Version) ($($_.Status))" }) -join ", "))
    exit 1
}
