# РЎР±РѕСЂРєР° NordLabAI.apx РѕРґРЅРѕР№ РєРѕРјР°РЅРґРѕР№.
#   powershell -ExecutionPolicy Bypass -File tools\build.ps1
#   powershell ... -File tools\build.ps1 -Clean     (РїРµСЂРµСЃРѕР·РґР°С‚СЊ РєСЌС€ CMake)
param(
    [switch]$Clean,
    [string]$Config = "Release"
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root

if ($Clean -and (Test-Path build)) {
    Write-Host "removing build/ ..."
    Remove-Item build -Recurse -Force
}

# Static guards: scenario variables + unsafe Tapir commands must not regress.
node (Join-Path $root "tools/check_scenario_vars.js")
if ($LASTEXITCODE -ne 0) { throw "check_scenario_vars.js failed" }
node (Join-Path $root "tools/check_unsafe.js")
if ($LASTEXITCODE -ne 0) { throw "check_unsafe.js failed" }

# Always configure: the Visual Studio generator does not honour CONFIGURE_DEPENDS,
# so a newly added .cpp would otherwise fail to link (LNK2019).
# -T v142 is mandatory: DevKit 27 refuses v143 in GSRoot/Definitions.hpp
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -T v142
if ($LASTEXITCODE -ne 0) { throw "cmake configure failed" }

# Resources carry the menu and the palette pages. CMake's stamp occasionally
# misses a .grc edit, which leaves the old menu in the .apx - force it.
Remove-Item (Join-Path $root 'build/ResourceObjects/AddOnResources.stamp') -ErrorAction SilentlyContinue

cmake --build build --config $Config
if ($LASTEXITCODE -ne 0) { throw "build failed" }

$apx = Join-Path $root "build/$Config/NordLabAI.apx"
if (-not (Test-Path $apx)) { throw "apx not produced: $apx" }

New-Item -ItemType Directory -Path (Join-Path $root "plugins") -Force | Out-Null
$pluginApx = Join-Path $root "plugins/NordLabAI.apx"
try {
    Copy-Item $apx $pluginApx -Force
    # a fallback build from a previous run is no longer needed
    Get-ChildItem (Join-Path $root "plugins") -Filter "NordLabAI-*.apx" | Remove-Item -Force -ErrorAction SilentlyContinue
    Write-Host "copied to plugins\NordLabAI.apx"
} catch {
    # The file can be locked by Archicad or by a preview card in another app.
    $alt = Join-Path $root ("plugins/NordLabAI-{0}.apx" -f (Get-Date -Format "HHmmss"))
    Copy-Item $apx $alt -Force
    Write-Warning "plugins\NordLabAI.apx is locked; wrote $alt instead"
    Write-Warning "Load that file in Add-On Manager, or close the locking app and rebuild."
    $pluginApx = $alt

    # Keep only the newest fallback build so the folder does not fill up.
    Get-ChildItem (Join-Path $root "plugins") -Filter "NordLabAI-*.apx" |
        Sort-Object LastWriteTime -Descending |
        Select-Object -Skip 1 |
        Remove-Item -Force -ErrorAction SilentlyContinue
}

# The command catalog must sit next to the .apx: <plugin folder>\catalog\
$catalog = Join-Path $root "catalog"
if (Test-Path $catalog) {
    $dest = Join-Path $root "plugins/catalog"
    if (Test-Path $dest) { Remove-Item $dest -Recurse -Force -ErrorAction SilentlyContinue }
    Copy-Item $catalog $dest -Recurse -Force
    $n = (Get-ChildItem (Join-Path $dest "commands") -Filter *.json -ErrorAction SilentlyContinue).Count
    Write-Host ("catalog copied: {0} command files" -f $n)

    # Curated recipes live in the repo (catalog/ is generated): ship them with it.
    $recipes = Join-Path $root "tools/recipes.json"
    if (Test-Path $recipes) {
        Copy-Item $recipes (Join-Path $dest "recipes.json") -Force
        Write-Host "recipes copied"
    } else {
        Write-Warning "tools\recipes.json is missing - recipe_find will have nothing to answer"
    }

    $unsafe = Join-Path $root "tools/unsafe_commands.json"
    if (Test-Path $unsafe) {
        Copy-Item $unsafe (Join-Path $dest "unsafe_commands.json") -Force
        Write-Host "unsafe_commands copied"
    } else {
        Write-Warning "tools\unsafe_commands.json is missing - StartTapir falls back to a hardcoded list"
    }
} else {
    Write-Warning "catalog\ is missing - run: python tools\fetch_catalog.py --tag 2.0.0"
}

# Licences travel with the binary: MIT (NordLabAI), Tapir and RapidJSON notices.
$notice = Join-Path $root "THIRD_PARTY_NOTICES.md"
if (Test-Path $notice) {
    Copy-Item $notice (Join-Path $root "plugins/THIRD_PARTY_NOTICES.md") -Force
    Write-Host "licence notices copied"
}
$license = Join-Path $root "LICENSE"
if (Test-Path $license) {
    Copy-Item $license (Join-Path $root "plugins/LICENSE") -Force
}

$size = (Get-Item $apx).Length
Write-Host ""
Write-Host ("OK  {0}  ({1:N0} bytes)" -f $apx, $size) -ForegroundColor Green
Write-Host ""
Write-Host "Load in Archicad: Options > Add-On Manager > Edit List of Available Add-Ons >"
Write-Host ("  Add > {0} > OK, then restart Archicad." -f $pluginApx)

