# Build NordLabAI for several Archicad versions at once.
#
#   powershell -ExecutionPolicy Bypass -File tools\build-all.ps1
#   powershell ... -File tools\build-all.ps1 -Only 27,28
#   powershell ... -File tools\build-all.ps1 -Clean
#
# Each version gets its own CMake build folder (build\ac<ver>) because the cache
# records the API DevKit path. Artifacts land in dist\<ver>\NordLabAI-<ver>.apx;
# tools\build-installer.ps1 packs them with the catalog into an MSI.
param(
    [int[]]$Only = @(27, 28, 29, 30),
    [switch]$Clean,
    [string]$Config = "Release"
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root

$kitRoot = "C:\Program Files\Graphisoft"

function Find-DevKit([int]$version) {
    $patterns = @(
        "API Development Kit $version.*",
        "API*Development*Kit*WIN*$version.*",
        "API Development Kit $version"
    )
    foreach ($pattern in $patterns) {
        $hit = Get-ChildItem $kitRoot -Directory -Filter $pattern -ErrorAction SilentlyContinue |
            Sort-Object Name -Descending | Select-Object -First 1
        if ($hit -and (Test-Path (Join-Path $hit.FullName "Support\Inc\ACAPinc.h"))) {
            return $hit.FullName
        }
    }
    return $null
}

$results = @()

foreach ($version in $Only) {
    $kit = Find-DevKit $version
    if (-not $kit) {
        Write-Warning "Archicad $version : API DevKit not found under '$kitRoot' - skipped"
        $results += [pscustomobject]@{ Version = $version; Status = "no devkit"; Apx = ""; Bytes = 0 }
        continue
    }

    $buildDir = Join-Path $root "build\ac$version"
    if ($Clean -and (Test-Path $buildDir)) {
        Remove-Item $buildDir -Recurse -Force
    }

    Write-Host ""
    Write-Host "=== Archicad $version : $kit" -ForegroundColor Cyan

    & cmake -S . -B $buildDir -G "Visual Studio 17 2022" -A x64 -T v142 "-DAC_API_DEVKIT_DIR=$kit" | Out-Null
    if ($LASTEXITCODE -ne 0) {
        Write-Warning "Archicad $version : cmake configure failed"
        $results += [pscustomobject]@{ Version = $version; Status = "configure failed"; Apx = ""; Bytes = 0 }
        continue
    }

    & cmake --build $buildDir --config $Config | Out-Null
    if ($LASTEXITCODE -ne 0) {
        Write-Warning "Archicad $version : build failed (see the output above)"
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

Write-Host ""
$results | Format-Table -AutoSize | Out-String -Width 140 | Write-Host

$failed = $results | Where-Object { $_.Status -ne "ok" }
if ($failed) {
    Write-Warning ("not built: " + (($failed | ForEach-Object { "AC$($_.Version) ($($_.Status))" }) -join ", "))
    exit 1
}
