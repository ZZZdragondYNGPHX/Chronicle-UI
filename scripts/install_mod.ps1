[CmdletBinding(DefaultParameterSetName = 'Status')]
param(
    [Parameter(ParameterSetName = 'Status')][switch]$Status,
    [Parameter(Mandatory = $true, ParameterSetName = 'Install')][switch]$Install,
    [Parameter(Mandatory = $true, ParameterSetName = 'Uninstall')][switch]$Uninstall,
    [string]$GameDir = "${env:ProgramFiles(x86)}\Steam\steamapps\common\Dwarf Fortress",
    [string]$DFHackDir = "${env:ProgramFiles(x86)}\Steam\steamapps\common\Dwarf Fortress",
    [string]$BuildDir
)
$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
if (-not $BuildDir) {
    if (Test-Path -LiteralPath (Join-Path $PSScriptRoot 'SHA256SUMS') -PathType Leaf) { $BuildDir = $PSScriptRoot }
    else { $BuildDir = Join-Path $Root 'build-win' }
}
$Plugin = Join-Path $DFHackDir 'hack/plugins/chronicle-ui.plug.dll'
$Shim = Join-Path $DFHackDir 'hack/dfhooks_chronicle_ui.dll'
$Loader = Join-Path $GameDir 'dfhooks_chronicle_ui.ini'
$Glossary = Join-Path $GameDir 'data/chronicle-ui/i18n/zh_CN_glossary.json'
$AssetsDir = Join-Path $GameDir 'data/chronicle-ui/assets'
$Assets = @(
    'ui_atlas.png', 'ui_atlas.json',
    'buildings_atlas.png', 'buildings_atlas.json',
    'portraits_atlas.png', 'portraits_atlas.json',
    'items_zones_atlas.png', 'items_zones_atlas.json',
    'title_hero.png'
)
$LegacyShim = Join-Path $GameDir 'dfhooks_chronicle_ui.dll'

function Remove-EmptyDirectory([string]$Path) {
    if ((Test-Path -LiteralPath $Path -PathType Container) -and
        -not (Get-ChildItem -LiteralPath $Path -Force | Select-Object -First 1)) {
        [System.IO.Directory]::Delete($Path)
    }
}
function Remove-LegacyFiles {
    foreach ($File in @(
        (Join-Path $DFHackDir 'hack/plugins/modern-ui.plug.dll'),
        (Join-Path $DFHackDir 'hack/dfhooks_modern_ui.dll'),
        (Join-Path $GameDir 'dfhooks_modern_ui.dll'),
        (Join-Path $GameDir 'dfhooks_modern_ui.ini'),
        (Join-Path $GameDir 'data/modern-ui/i18n/zh_CN_glossary.json')
    )) {
        if (Test-Path -LiteralPath $File -PathType Leaf) { Remove-Item -LiteralPath $File -Force }
    }
    foreach ($Asset in $Assets) {
        $File = Join-Path $GameDir "data/modern-ui/assets/$Asset"
        if (Test-Path -LiteralPath $File -PathType Leaf) { Remove-Item -LiteralPath $File -Force }
    }
    Remove-EmptyDirectory (Join-Path $GameDir 'data/modern-ui/assets')
    Remove-EmptyDirectory (Join-Path $GameDir 'data/modern-ui/i18n')
    Remove-EmptyDirectory (Join-Path $GameDir 'data/modern-ui')
}
function Find-Artifact([string]$Flat, [string]$Packaged) {
    foreach ($Relative in @($Flat, "Release/$Flat", "RelWithDebInfo/$Flat", $Packaged)) {
        $Path = Join-Path $BuildDir $Relative
        if (Test-Path -LiteralPath $Path -PathType Leaf) { return $Path }
    }
    $Candidates = @(Get-ChildItem -LiteralPath $BuildDir -Directory | ForEach-Object {
        $Path = Join-Path $_.FullName $Flat
        if (Test-Path -LiteralPath $Path -PathType Leaf) { $Path }
    })
    if ($Candidates.Count -eq 1) { return $Candidates[0] }
    throw "Missing or ambiguous install artifact: $Flat under $BuildDir"
}

if ($Install) {
    if (-not (Test-Path -LiteralPath $GameDir -PathType Container) -or
        -not (Test-Path -LiteralPath (Join-Path $DFHackDir 'hack/plugins') -PathType Container)) {
        throw 'Game root or DFHack plugin directory does not exist.'
    }
    $SourcePlugin = Find-Artifact 'chronicle-ui.plug.dll' 'hack/plugins/chronicle-ui.plug.dll'
    $SourceShim = Find-Artifact 'dfhooks_chronicle_ui.dll' 'hack/dfhooks_chronicle_ui.dll'
    $SourceGlossary = Join-Path $Root 'data/i18n/zh_CN_glossary.json'
    if (-not (Test-Path -LiteralPath $SourceGlossary -PathType Leaf)) {
        $SourceGlossary = Join-Path $PSScriptRoot 'data/chronicle-ui/i18n/zh_CN_glossary.json'
    }
    foreach ($Artifact in @($SourceGlossary, (Join-Path $BuildDir 'dfhooks_chronicle_ui.ini'))) {
        if (-not (Test-Path -LiteralPath $Artifact -PathType Leaf)) { throw "Missing install artifact: $Artifact" }
    }
    # Uri.MakeRelativeUri works in Windows PowerShell 5.1 as well as PowerShell 7.
    $GamePath = [System.IO.Path]::GetFullPath($GameDir).TrimEnd('\', '/') + [System.IO.Path]::DirectorySeparatorChar
    $ShimPath = [System.IO.Path]::GetFullPath($Shim)
    $GameUri = [System.Uri]::new($GamePath)
    $ShimUri = [System.Uri]::new($ShimPath)
    $Relative = [System.Uri]::UnescapeDataString($GameUri.MakeRelativeUri($ShimUri).ToString()).Replace('\', '/')
    if ([System.Uri]::IsWellFormedUriString($Relative, [System.UriKind]::Absolute) -or $Relative -match '^[A-Za-z]:') {
        throw 'GameDir and DFHackDir must be on the same drive for a relative loader path.'
    }
    Remove-LegacyFiles
    Copy-Item -LiteralPath $SourcePlugin -Destination $Plugin -Force
    Copy-Item -LiteralPath $SourceShim -Destination $Shim -Force
    [System.IO.File]::WriteAllText($Loader, $Relative + "`n", [System.Text.UTF8Encoding]::new($false))
    if (Test-Path -LiteralPath $LegacyShim -PathType Leaf) { Remove-Item -LiteralPath $LegacyShim -Force }
    [System.IO.Directory]::CreateDirectory((Split-Path -Parent $Glossary)) | Out-Null
    Copy-Item -LiteralPath $SourceGlossary -Destination $Glossary -Force
    foreach ($Asset in $Assets) {
        $SourceAsset = Join-Path $Root "data/assets/$Asset"
        if (-not (Test-Path -LiteralPath $SourceAsset -PathType Leaf)) {
            $SourceAsset = Join-Path $PSScriptRoot "data/chronicle-ui/assets/$Asset"
        }
        if (Test-Path -LiteralPath $SourceAsset -PathType Leaf) {
            [System.IO.Directory]::CreateDirectory($AssetsDir) | Out-Null
            Copy-Item -LiteralPath $SourceAsset -Destination (Join-Path $AssetsDir $Asset) -Force
        }
    }
    Write-Output 'Installed. Restart the game to load the event shim.'
} elseif ($Uninstall) {
    Remove-LegacyFiles
    foreach ($File in @($Plugin, $Shim, $Loader, $Glossary, $LegacyShim)) {
        if (Test-Path -LiteralPath $File -PathType Leaf) { Remove-Item -LiteralPath $File -Force }
    }
    foreach ($Asset in $Assets) {
        $File = Join-Path $AssetsDir $Asset
        if (Test-Path -LiteralPath $File -PathType Leaf) { Remove-Item -LiteralPath $File -Force }
    }
    Remove-EmptyDirectory $AssetsDir
    Remove-EmptyDirectory (Join-Path $GameDir 'data/chronicle-ui/i18n')
    Remove-EmptyDirectory (Join-Path $GameDir 'data/chronicle-ui')
    Write-Output 'Removed plugin and shim. User configuration retained. Restart the game.'
} else {
    foreach ($File in @($Plugin, $Shim, $Loader, $Glossary)) {
        if (Test-Path -LiteralPath $File -PathType Leaf) { Write-Output "installed $File" }
        else { Write-Output "missing   $File" }
    }
}
