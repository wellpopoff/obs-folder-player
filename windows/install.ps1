# Folder Player for OBS Studio - per-user installer for Windows.
#
# Installs the plugin into the current third-party plugin layout used by
# OBS Studio 33+ (see https://obsproject.com/kb/legacy-plugin-developer-info):
#
#   <plugins root>\folder-player\folder-player.dll
#   <plugins root>\folder-player\data\...
#
# The default plugins root is %APPDATA%\obs-studio\plugins. Because OBS only
# scans a custom user folder when OBS_PLUGINS_PATH is set, this script sets
# that environment variable (per user) when it is not defined yet.
#
#   %APPDATA%\obs-studio\scripts\auto_scene_switcher.lua
#
# No administrator rights are needed.
#
# Usage (from the unzipped portable package):
#   powershell -ExecutionPolicy Bypass -File .\install.ps1
#   powershell -ExecutionPolicy Bypass -File .\install.ps1 -Uninstall
#   powershell -ExecutionPolicy Bypass -File .\install.ps1 -PluginsRoot "D:\obs-plugins"
#   powershell -ExecutionPolicy Bypass -File .\install.ps1 -NoScripts
#
# For a system-wide install use FolderPlayer-Setup.exe instead (installs to
# C:\ProgramData\obs-studio\plugins\folder-player).

param(
    [string]$PluginsRoot = "",
    [string]$ObsConfigDir = "",
    [string]$SourceDir = "",
    [switch]$Uninstall,
    [switch]$NoScripts
)

$ErrorActionPreference = 'Stop'

$defaultPluginsRoot = Join-Path $env:APPDATA 'obs-studio\plugins'

if (-not $PluginsRoot) {
    if ($ObsConfigDir) {
        $PluginsRoot = Join-Path $ObsConfigDir 'plugins'
    } elseif ($env:OBS_PLUGINS_PATH) {
        $PluginsRoot = $env:OBS_PLUGINS_PATH
    } else {
        $PluginsRoot = $defaultPluginsRoot
    }
}

if (-not $SourceDir) {
    $SourceDir = Join-Path $PSScriptRoot 'folder-player'
}

$pluginDir = Join-Path $PluginsRoot 'folder-player'
$scriptsDir = if ($ObsConfigDir) { Join-Path $ObsConfigDir 'scripts' } else { Join-Path $env:APPDATA 'obs-studio\scripts' }
$scriptPath = Join-Path $scriptsDir 'auto_scene_switcher.lua'

if ($Uninstall) {
    if (Test-Path $pluginDir) {
        Remove-Item -Recurse -Force $pluginDir
        Write-Host "Removed: $pluginDir"
    } else {
        Write-Host "Not installed: $pluginDir"
    }
    if (Test-Path $scriptPath) {
        Remove-Item -Force $scriptPath
        Write-Host "Removed: $scriptPath"
    }
    if ($env:OBS_PLUGINS_PATH -eq $defaultPluginsRoot) {
        [Environment]::SetEnvironmentVariable('OBS_PLUGINS_PATH', $null, 'User')
        Write-Host "Removed user environment variable OBS_PLUGINS_PATH"
    }
    Write-Host ""
    Write-Host "Restart OBS Studio to finish uninstalling."
    exit 0
}

$dll = Join-Path $SourceDir 'folder-player.dll'
if (-not (Test-Path $dll)) {
    Write-Host "ERROR: $dll not found." -ForegroundColor Red
    Write-Host "Unpack the portable package and run install.ps1 from its root,"
    Write-Host "or pass -SourceDir <path to the 'folder-player' folder>."
    exit 1
}

New-Item -ItemType Directory -Force -Path $pluginDir | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $pluginDir 'data') | Out-Null

Copy-Item $dll (Join-Path $pluginDir 'folder-player.dll') -Force

$dataDir = Join-Path $SourceDir 'data'
if (Test-Path $dataDir) {
    Copy-Item (Join-Path $dataDir '*') (Join-Path $pluginDir 'data') -Recurse -Force
}

Write-Host "Installed plugin: $pluginDir"

# OBS scans the user plugin folder only when OBS_PLUGINS_PATH is set.
$currentRoot = [Environment]::GetEnvironmentVariable('OBS_PLUGINS_PATH', 'User')
if (-not $currentRoot) {
    [Environment]::SetEnvironmentVariable('OBS_PLUGINS_PATH', $defaultPluginsRoot, 'User')
    Write-Host "Set user environment variable OBS_PLUGINS_PATH=$defaultPluginsRoot"
    Write-Host "  (log out/in or restart Explorer if OBS does not see the plugin)"
} elseif ($currentRoot -ne $PluginsRoot) {
    Write-Host "Note: OBS_PLUGINS_PATH is already set to '$currentRoot'; installed into '$PluginsRoot'." -ForegroundColor Yellow
    Write-Host "      OBS will only load plugins from OBS_PLUGINS_PATH."
}

if (-not $NoScripts) {
    $scriptsSource = Join-Path $SourceDir 'scripts'
    if (Test-Path $scriptsSource) {
        New-Item -ItemType Directory -Force -Path $scriptsDir | Out-Null
        Copy-Item (Join-Path $scriptsSource '*.lua') $scriptsDir -Force
        Write-Host "Installed script: $scriptPath"
    }
}

Write-Host ""
Write-Host "Done. Restart OBS Studio, then:"
Write-Host "  * add a source:  Sources -> + -> Folder Player"
Write-Host "  * open the panel: Docks -> Folder Player"
Write-Host "  * optional Lua script: Tools -> Scripts -> + -> auto_scene_switcher.lua"
Write-Host ""
Write-Host "Uninstall:  powershell -ExecutionPolicy Bypass -File .\install.ps1 -Uninstall"
