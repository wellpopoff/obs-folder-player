# Building Folder Player

This project uses the official [OBS Plugin Template](https://github.com/obsproject/obs-plugintemplate)
CMake setup. The build downloads the OBS Studio sources and pre-built
dependencies into `.deps/` next to the sources and builds the plugin against
libobs.

The plugin consists of two parts:

- `src/folder-player.c` — the source (C, libobs only);
- `src/dock.cpp` — the dock panel and day/night scene switcher (C++/Qt6,
  `obs-frontend-api`).

The CMake presets enable `ENABLE_QT` and `ENABLE_FRONTEND_API`, so Qt6 is taken
from the pre-built OBS dependencies automatically. No `moc` step is needed: the
dock is built from stock Qt widgets and lambda connections only.

> Note: the build targets **OBS Studio 31.1.1** (the version pinned in
> `buildspec.json` and verified by the OBS Plugin Template). OBS keeps plugin
> ABI stable across versions, so the resulting plugin loads in newer OBS
> releases (including 33.x). If you need to target another OBS version, edit
> the `obs-studio` / `prebuilt` / `qt6` versions **and their SHA-256 hashes**
> in `buildspec.json`.

## Prerequisites (install manually, one time)

| Tool | Version | Notes |
|------|---------|-------|
| CMake | 3.28–3.30 (tested with 3.30.5) | https://cmake.org/download/ — enable "Add to PATH" |
| Visual Studio 2022 | 17.x | https://visualstudio.microsoft.com/downloads/ — workload **Desktop development with C++** |
| Windows SDK | 10.0.20348 or newer (tested 10.0.26100) | installed via the Visual Studio Installer |
| Inno Setup | 6.3 or newer | optional, only for the installers: https://jrsoftware.org/isdl.php |

Git is **not** required: the OBS sources are downloaded as archives by CMake.

## Where to build

`.deps/` (OBS sources, obs-deps, Qt6 — 1–2 GB) is created inside the project
folder (`cmake/windows/buildspec.cmake`). If the project lives in a synced or
slow folder, build in a local copy first:

```powershell
robocopy "<project>" "$env:TEMP\folder-player-build" /E /XD .deps build_x64 build_linux dist installers
cd "$env:TEMP\folder-player-build"
```

## Build

Open PowerShell in the project folder:

```powershell
powershell -ExecutionPolicy Bypass -File .\build.ps1
```

or manually:

```powershell
cmake --preset windows-x64
cmake --build --preset windows-x64
```

The first configure downloads the OBS sources and dependencies (several GB)
and builds `obs-frontend-api`; this takes a while. Everything stays inside the
project folder.

### Output

- Plugin binary: `build_x64\RelWithDebInfo\folder-player.dll`
- `build.ps1` also stages an install-ready copy in `dist\`:
  - `dist\folder-player.dll`
  - `dist\data\obs-plugins\folder-player\{manifest.json, locale\*.ini}`
  - `dist\scripts\auto_scene_switcher.lua`
- Ready-to-use packages are written to `installers\`:
  - `installers\FolderPlayer-portable-win64.zip`
  - `installers\FolderPlayer-Setup.exe` (with `-Installer`)
  - `installers\FolderPlayer-Suite-Setup.exe` (with `-Installer`)

## Build the installers

With Inno Setup 6.3+ installed:

```powershell
powershell -ExecutionPolicy Bypass -File .\build.ps1 -Installer
```

`build.ps1` finds `ISCC.exe` in `PATH`, `C:\Program Files (x86)\Inno Setup 6`,
`C:\Program Files\Inno Setup 6` or `%LOCALAPPDATA%\Programs\Inno Setup 6`.
You can also run the compiler by hand:

```powershell
& "C:\Program Files (x86)\Inno Setup 6\ISCC.exe" installer\folder-player.iss
& "C:\Program Files (x86)\Inno Setup 6\ISCC.exe" installer\folder-player-suite.iss
```

- `installer\folder-player.iss` — plugin-only installer, output
  `installers\FolderPlayer-Setup.exe`;
- `installer\folder-player-suite.iss` — plugin + OBS launcher, output
  `installers\FolderPlayer-Suite-Setup.exe`. Uses the same `AppId`, so it
  upgrades/replaces the plugin-only installer in *Apps & features*.

Both `.iss` files are **UTF-8 with BOM**: Inno Setup needs the BOM to read the
Russian strings in the suite installer correctly.

## Continuous integration

`.github/workflows/build.yml` builds the plugin and both installers on
`windows-latest` (pins CMake 3.30.5, installs Inno Setup if missing), uploads
the artifacts, and publishes a GitHub Release when a `v*` tag is pushed.

## Linux

See [linux/README.md](linux/README.md):

```sh
sh linux/build_native_gcc.sh     # native build with gcc/g++ + Qt6 headers
sh build_linux.sh                # CMake preset ubuntu-x86_64 (needs libobs-dev)
```

`linux/test_plugin.py` drives a running OBS over obs-websocket and checks
ordering, GIF animation, random order, aspect-fit, re-scan and video playback.

## Troubleshooting

- **"OBS requires Windows 10 SDK version 10.0.20348.0 or more recent"** —
  install a recent Windows 10/11 SDK via the Visual Studio Installer.
- **`cmake` / `iscc` not found** — install the tool and reopen the terminal so
  `PATH` is refreshed.
- **Download hash mismatch** — the OBS source or dependency version in
  `buildspec.json` does not match its hash. Restore the original versions or
  update both together.
- **CMake generation errors** usually mean a source file listed in
  `CMakeLists.txt` does not exist; verify `src/folder-player.c` is present.
- **Dock fields show defaults after restart** — check the OBS log for
  `Dock fields loaded`; if it is missing, the dock could not read the source
  settings (see `Settings applied`).
