# Register NordLabAI in every installed Archicad, or remove it on uninstall.
#
# Called by the MSI custom action (deferred, impersonated: it writes HKCU of the
# installing user, which is where Archicad keeps the Add-On Manager list).
#
#   powershell -File Register-AddOn.ps1 -Mode install   -Root "C:\Program Files\NordLabAI"
#   powershell -File Register-AddOn.ps1 -Mode uninstall -Root "C:\Program Files\NordLabAI"
param(
    [ValidateSet("install", "uninstall")]
    [string]$Mode = "install",
    [string]$Root = "",
    [string]$Graphisoft = "C:\Program Files\Graphisoft",
    [string]$Versions = ""
)

$ErrorActionPreference = "SilentlyContinue"

# The MSI custom action points at <install>\scripts\Register-AddOn.ps1, so the root is
# the parent of the script folder. -Root stays for manual runs and tests.
if (-not $Root) {
    $Root = Split-Path -Parent $PSScriptRoot
}

$packages = @{
    27 = "NordLabAI-27.apx"
    28 = "NordLabAI-28.apx"
    29 = "NordLabAI-29.apx"
    30 = "NordLabAI-30.apx"
}

function Normalize-Path([string]$path) {
    return ($path -replace '\\', '/')
}

function Get-IncludeKey([string]$version) {
    $base = "HKCU:\Software\Graphisoft\Archicad"
    if (-not (Test-Path $base)) { return @() }
    $keys = @()
    foreach ($key in Get-ChildItem $base) {
        # RC keys belong to an old release-candidate installation. Registering the same
        # APX there made Archicad load it twice and show the menu twice.
        if ($key.PSChildName -match "^Archicad $version\." -and $key.PSChildName -cnotmatch '\bRC') {
            $keys += (Join-Path $key.PSPath "Add-On Manager\Include")
        }
    }
    return $keys
}

function Get-AllIncludeKey([string]$version) {
    $base = "HKCU:\Software\Graphisoft\Archicad"
    if (-not (Test-Path $base)) { return @() }
    $keys = @()
    foreach ($key in Get-ChildItem $base) {
        if ($key.PSChildName -match "^Archicad $version\.") {
            $keys += (Join-Path $key.PSPath "Add-On Manager\Include")
        }
    }
    return $keys
}

function Add-Include([string]$includeKey, [string]$apx) {
    if (-not (Test-Path $includeKey)) {
        New-Item -Path $includeKey -Force | Out-Null
    }
    $props = Get-ItemProperty -Path $includeKey
    $count = 0
    if ($props -and $props.'Include Number') { $count = [int]$props.'Include Number' }

    # Already registered from the same folder? Keep a single entry.
    for ($i = 1; $i -le $count; $i++) {
        $name = "#$i."
        if ($props.$name -and ((Normalize-Path $props.$name) -like ("*" + (Normalize-Path $apx)))) {
            return
        }
    }

    $valueName = "#" + ($count + 1) + "."
    New-ItemProperty -Path $includeKey -Name $valueName -Value ("lan.flat:///" + (Normalize-Path $apx)) -PropertyType String -Force | Out-Null
    New-ItemProperty -Path $includeKey -Name "Include Number" -Value ([string]($count + 1)) -PropertyType String -Force | Out-Null
}

function Remove-Include([string]$includeKey, [string]$rootPrefix) {
    if (-not (Test-Path $includeKey)) { return }
    $props = Get-ItemProperty -Path $includeKey
    if (-not $props) { return }
    $count = 0
    if ($props.'Include Number') { $count = [int]$props.'Include Number' }

    $kept = @()
    for ($i = 1; $i -le $count; $i++) {
        $name = "#$i."
        $value = $props.$name
        if (-not $value) { continue }
        if ((Normalize-Path $value) -like ("*" + (Normalize-Path $rootPrefix) + "*")) { continue }
        $kept += $value
    }

    Remove-ItemProperty -Path $includeKey -Name "Include Number" -Force
    for ($i = 1; $i -le $count; $i++) { Remove-ItemProperty -Path $includeKey -Name "#$i." -Force }
    for ($i = 0; $i -lt $kept.Count; $i++) {
        New-ItemProperty -Path $includeKey -Name ("#" + ($i + 1) + ".") -Value $kept[$i] -PropertyType String -Force | Out-Null
    }
    if ($kept.Count -gt 0) {
        New-ItemProperty -Path $includeKey -Name "Include Number" -Value ([string]$kept.Count) -PropertyType String -Force | Out-Null
    }
}

# Archicad 28 does not read the Include list at all while its "Add-On Manager" key has
# no add-ons location ("Use Default Location" / "Default Location" / "Actual Path").
# Archicad writes those values only after the user changes something in the Add-On
# Manager, so on a fresh Archicad 28 the add-on stayed invisible although it was
# registered. Write Archicad's own defaults when they are missing; a location the
# user chose is left alone.
function Set-AddOnLocation([string]$managerKey, [string]$addonsFolder) {
    if (-not (Test-Path $managerKey)) {
        New-Item -Path $managerKey -Force | Out-Null
    }
    $props = Get-ItemProperty -Path $managerKey
    if ($null -eq $props.'Default Location') {
        New-ItemProperty -Path $managerKey -Name "Default Location" -Value "%DEFAULT%" -PropertyType String -Force | Out-Null
    }
    if ($null -eq $props.'Actual Path' -and $addonsFolder) {
        New-ItemProperty -Path $managerKey -Name "Actual Path" -Value $addonsFolder -PropertyType String -Force | Out-Null
    }
    if ($null -eq $props.'Use Default Location') {
        New-ItemProperty -Path $managerKey -Name "Use Default Location" -Value 1 -PropertyType DWord -Force | Out-Null
    }
}

# Language code of an installed Archicad ("INT", "RUS", "GER"...), from its uninstall
# entry ("Archicad 28 R1 INT"). Used to name the HKCU key of an Archicad that has never
# been started, the same way Archicad names it ("Archicad 28.0.0 INT R1").
function Get-ArchicadLanguage([int]$version) {
    $roots = @("HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall",
               "HKLM:\SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall")
    foreach ($root in $roots) {
        if (-not (Test-Path $root)) { continue }
        foreach ($entry in Get-ChildItem $root) {
            $name = [string]$entry.GetValue("DisplayName")
            if ($name -match "^Archicad $version\b.*\b([A-Z]{3})\s*$") { return $Matches[1] }
        }
    }
    return $null
}

# Archicad remembers add-ons the user switched off in the Add-On Manager. If our path
# sits in that list, a fresh registration would stay disabled until the user ticks it
# again - so drop our entries from the Disable list as well.
function Clear-Disable([int]$version, [string]$pathPrefix) {
    $base = "HKCU:\Software\Graphisoft\Archicad"
    if (-not (Test-Path $base)) { return }
    foreach ($key in Get-ChildItem $base) {
        if ($key.PSChildName -notmatch "^Archicad $version\.") { continue }
        $disableKey = Join-Path $key.PSPath "Add-On Manager\Disable"
        if (-not (Test-Path $disableKey)) { continue }
        $props = Get-ItemProperty -Path $disableKey
        $count = 0
        if ($props.'Disable Number') { $count = [int]$props.'Disable Number' }
        if ($count -le 0) { continue }

        $kept = @()
        $removed = $false
        for ($i = 1; $i -le $count; $i++) {
            $value = $props."#$i."
            if (-not $value) { continue }
            if ((Normalize-Path $value) -like ("*" + (Normalize-Path $pathPrefix) + "*")) {
                $removed = $true
                continue
            }
            $kept += $value
        }
        if (-not $removed) { continue }

        Remove-ItemProperty -Path $disableKey -Name "Disable Number" -Force
        for ($i = 1; $i -le $count; $i++) { Remove-ItemProperty -Path $disableKey -Name "#$i." -Force }
        for ($i = 0; $i -lt $kept.Count; $i++) {
            New-ItemProperty -Path $disableKey -Name ("#" + ($i + 1) + ".") -Value $kept[$i] -PropertyType String -Force | Out-Null
        }
        if ($kept.Count -gt 0) {
            New-ItemProperty -Path $disableKey -Name "Disable Number" -Value ([string]$kept.Count) -PropertyType String -Force | Out-Null
        }
    }
}

# The add-ons folder is localized ("Add-Ons" in English builds, a translated name in
# others, e.g. the Russian build), so fall back to the folder holding the most .apx files.
function Get-AddOnsFolder([string]$archicadFolder) {
    $english = Join-Path $archicadFolder "Add-Ons"
    if (Test-Path $english) { return $english }
    $best = $null; $bestCount = 0
    foreach ($dir in Get-ChildItem $archicadFolder -Directory) {
        $count = @(Get-ChildItem $dir.FullName -Recurse -Filter *.apx -File).Count
        if ($count -gt $bestCount) { $best = $dir.FullName; $bestCount = $count }
    }
    return $best
}

$installs = @()
foreach ($folder in Get-ChildItem $Graphisoft -Directory -Filter "Archicad *") {
    if (-not (Test-Path (Join-Path $folder.FullName "Archicad.exe"))) { continue }
    $number = 0
    if (-not [int]::TryParse(($folder.Name -replace '^Archicad\s+', ''), [ref]$number)) { continue }
    if (-not $packages.ContainsKey($number)) { continue }
    $installs += [pscustomobject]@{
        Version = $number
        Folder  = $folder.FullName
        Package = (Join-Path (Join-Path $Root "apx") $packages[$number])
    }
}

# The launcher passes the versions the user ticked; empty means every found version.
# An unresolved MSI property arrives as "[NORDLABAI_VERSIONS]" - treat it as empty too.
$selected = @()
if ($Versions -and -not ($Versions -match '^\[')) {
    $selected = @($Versions.Split(",") | ForEach-Object { $_.Trim() } | Where-Object { $_ -match '^\d+$' })
}

if ($Mode -eq "install") {
    foreach ($install in $installs) {
        if ($selected.Count -gt 0 -and -not ($selected -contains ([string]$install.Version))) { continue }
        if (-not (Test-Path $install.Package)) { continue }
        $addons = Get-AddOnsFolder $install.Folder
        $keys = Get-IncludeKey $install.Version
        if ($keys.Count -eq 0) {
            # Archicad has never been started for this user: create its key the way
            # Archicad names it, so the add-on is registered the same way as always.
            $language = Get-ArchicadLanguage $install.Version
            if ($language) {
                $keys = @("HKCU:\Software\Graphisoft\Archicad\Archicad $($install.Version).0.0 $language R1\Add-On Manager\Include")
            }
        }
        if ($keys.Count -eq 0) {
            # No key and no language to name one: drop the add-on into Archicad's own
            # Add-Ons folder instead, where Archicad finds it on start.
            if ($addons -and (Test-Path $addons)) {
                Copy-Item $install.Package (Join-Path $addons "NordLabAI.apx") -Force
            }
        } else {
            foreach ($key in $keys) {
                Add-Include $key $install.Package
                Set-AddOnLocation (Split-Path -Parent $key) $addons
            }
        }
        Clear-Disable $install.Version $install.Package
    }

    # Older installers also registered the APX under "Archicad NN... RC..." keys, which
    # made Archicad load it twice (two menus). Drop those entries.
    $prefix = Normalize-Path (Join-Path $Root "apx")
    for ($version = 27; $version -le 30; $version++) {
        foreach ($key in Get-AllIncludeKey $version) {
            if ((Split-Path -Leaf (Split-Path -Parent (Split-Path -Parent $key))) -cmatch '\bRC') { Remove-Include $key $prefix }
        }
    }
} else {
    $prefix = Normalize-Path (Join-Path $Root "apx")
    for ($version = 27; $version -le 30; $version++) {
        foreach ($key in Get-IncludeKey $version) { Remove-Include $key $prefix }
        Clear-Disable $version $prefix
    }
    foreach ($install in $installs) {
        $addons = Get-AddOnsFolder $install.Folder
        if (-not $addons) { continue }
        $copy = Join-Path $addons "NordLabAI.apx"
        if (Test-Path $copy) { Remove-Item $copy -Force }
    }
}

exit 0
