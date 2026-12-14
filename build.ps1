# Build Folder Player for OBS Studio (Windows)
#
# Prerequisites (install once, manually):
#   * CMake 3.28+                  https://cmake.org/download/  (add to PATH)
#     (the portable .zip build works fine, no admin required)
#   * Visual Studio 2022           https://visualstudio.microsoft.com/downloads/
#                                  workload: "Desktop development with C++"
#                                  + a recent Windows SDK
#   * Inno Setup 6.3+ (optional, only to build the installer)
#                                  https://jrsoftware.org/isdl.php
#   (Git is NOT required: OBS sources are downloaded as archives by CMake.)
#
# Usage:
#   powershell -ExecutionPolicy Bypass -File .\build.ps1
#   powershell -ExecutionPolicy Bypass -File .\build.ps1 -Installer
#
# Everything (downloaded OBS sources, build tree, output) stays inside this
# project folder.

param(
    [switch]$Installer
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $MyInvocation.MyCommand.Definition
Set-Location $root

# Locate CMake: prefer PATH, then a portable copy under .\_toolchain
$cmake = $null
$cmd = Get-Command cmake -ErrorAction SilentlyContinue
if ($cmd) { $cmake = $cmd.Source }
if (-not $cmake) {
    $found = Get-ChildItem (Join-Path $root "_toolchain") -Recurse -Filter "cmake.exe" -ErrorAction SilentlyContinue |
             Where-Object { $_.DirectoryName -match '\\bin$' } | Select-Object -First 1
    if ($found) { $cmake = $found.FullName }
}

function Fail([string]$Message) {
    Write-Host ""
    Write-Host "ERROR: $Message" -ForegroundColor Red
    exit 1
}

if (-not $cmake) {
    Fail "cmake not found. Install CMake 3.28+ (and add it to PATH) or place a portable copy under .\_toolchain."
}

Write-Host "== Configuring build (first run downloads OBS sources + deps, several GB) ==" -ForegroundColor Cyan
& $cmake --preset windows-x64
if ($LASTEXITCODE -ne 0) { Fail "CMake configure failed." }

Write-Host "== Building ==" -ForegroundColor Cyan
& $cmake --build --preset windows-x64
if ($LASTEXITCODE -ne 0) { Fail "Build failed." }

# Locate the produced plugin DLL
$dll = Join-Path $root "build_x64\RelWithDebInfo\folder-player.dll"
if (-not (Test-Path $dll)) {
    $found = Get-ChildItem -Path (Join-Path $root "build_x64") -Filter "folder-player.dll" -Recurse -ErrorAction SilentlyContinue |
             Select-Object -First 1
    if ($found) { $dll = $found.FullName }
}
if (-not (Test-Path $dll)) { Fail "folder-player.dll was not found after the build." }

# Stage files for installation
$dist       = Join-Path $root "dist"
$installers = Join-Path $root "installers"
$distPlugin = Join-Path $dist "data\obs-plugins\folder-player"
$distLocale = Join-Path $distPlugin "locale"
$distScripts = Join-Path $dist "scripts"
New-Item -ItemType Directory -Force -Path $distLocale, $distScripts, $installers | Out-Null

Copy-Item $dll (Join-Path $dist "folder-player.dll") -Force
Copy-Item (Join-Path $root "data\manifest.json") $distPlugin -Force
Copy-Item (Join-Path $root "data\locale\en-US.ini") $distLocale -Force
Copy-Item (Join-Path $root "data\locale\ru-RU.ini") $distLocale -Force
Copy-Item (Join-Path $root "scripts\auto_scene_switcher.lua") $distScripts -Force

# Portable per-user package (installs without administrator rights)
# Uses the current OBS plugin layout (OBS 33+):
#   <plugin dir>\folder-player.dll
#   <plugin dir>\data\{manifest.json,locale\*.ini}
$portable         = Join-Path $dist "portable"
if (Test-Path $portable) { Remove-Item -Recurse -Force $portable }
$portablePlugin   = Join-Path $portable "folder-player"
$portableData     = Join-Path $portablePlugin "data"
$portableLocale   = Join-Path $portableData "locale"
$portableScripts  = Join-Path $portablePlugin "scripts"
New-Item -ItemType Directory -Force -Path $portablePlugin, $portableLocale, $portableScripts | Out-Null
Copy-Item $dll (Join-Path $portablePlugin "folder-player.dll") -Force
Copy-Item (Join-Path $root "data\manifest.json") $portableData -Force
Copy-Item (Join-Path $root "data\locale\en-US.ini") $portableLocale -Force
Copy-Item (Join-Path $root "data\locale\ru-RU.ini") $portableLocale -Force
Copy-Item (Join-Path $root "scripts\auto_scene_switcher.lua") $portableScripts -Force
Copy-Item (Join-Path $root "windows\install.ps1") $portable -Force
Copy-Item (Join-Path $root "windows\README-install.txt") $portable -Force

$zip = Join-Path $installers "FolderPlayer-portable-win64.zip"
if (Test-Path $zip) { Remove-Item $zip -Force }
Compress-Archive -Path (Join-Path $portable '*') -DestinationPath $zip -Force
Remove-Item -Recurse -Force $portable
Write-Host "Portable package: $zip" -ForegroundColor Green

Write-Host "== Plugin staged to $dist, installers in $installers ==" -ForegroundColor Green
Write-Host "   Portable (no admin):  installers\FolderPlayer-portable-win64.zip"
Write-Host "   Manual install (OBS 33+, current layout):"
Write-Host "     dist\folder-player.dll                    -> %ProgramData%\obs-studio\plugins\folder-player\"
Write-Host "     dist\data\obs-plugins\folder-player\*     -> %ProgramData%\obs-studio\plugins\folder-player\data\"
Write-Host "     dist\scripts\auto_scene_switcher.lua      -> %APPDATA%\obs-studio\scripts\"

if ($Installer) {
    $iscc = $null
    $cmd = Get-Command iscc -ErrorAction SilentlyContinue
    if ($cmd) { $iscc = $cmd.Source }
    if (-not $iscc) {
        foreach ($p in @(
            "C:\Program Files (x86)\Inno Setup 6\ISCC.exe",
            "C:\Program Files\Inno Setup 6\ISCC.exe",
            (Join-Path $env:LOCALAPPDATA "Programs\Inno Setup 6\ISCC.exe"))) {
            if (Test-Path $p) { $iscc = $p; break }
        }
    }
    if (-not $iscc) { Fail "ISCC.exe (Inno Setup 6.3+) not found. Install Inno Setup or add it to PATH." }

    Write-Host "== Building installer ==" -ForegroundColor Cyan
    & $iscc (Join-Path $root "installer\folder-player.iss")
    if ($LASTEXITCODE -ne 0) { Fail "Installer build failed." }

    Write-Host "== Building suite installer (plugin + OBS launcher) ==" -ForegroundColor Cyan
    & $iscc (Join-Path $root "installer\folder-player-suite.iss")
    if ($LASTEXITCODE -ne 0) { Fail "Suite installer build failed." }

    Write-Host "== Installers created: $installers\FolderPlayer-Setup.exe, $installers\FolderPlayer-Suite-Setup.exe ==" -ForegroundColor Green
}
