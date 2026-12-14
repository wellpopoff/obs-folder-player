# Folder Player for OBS Studio — Linux

## Ready-made build

Two artifacts are produced:

- `dist/linux/FolderPlayer-Setup-linux-x86_64.run` — a **single-file installer**
  (plugin + dock + Lua script, no root required);
- `dist/linux/folder-player-linux-x86_64.tar.gz` — the same files for manual
  installation (`install.sh`, `uninstall.sh`).

Both contain a prebuilt x86-64 `folder-player.so` (built against the OBS 31.1.1
libobs API; it also loads in newer OBS releases such as 33.x), the day/night Lua
script and the scripts. The plugin includes a Qt dock panel, so OBS must provide
Qt 6 (it always does).

### User install (recommended, no root)

```sh
sh FolderPlayer-Setup-linux-x86_64.run
```

The installer detects the OBS configuration (`~/.config/obs-studio` and the
Flatpak one), can install into a specific target and can uninstall:

```sh
sh FolderPlayer-Setup-linux-x86_64.run --list
sh FolderPlayer-Setup-linux-x86_64.run --target flatpak
sh FolderPlayer-Setup-linux-x86_64.run --uninstall
```

Manual alternative:

```sh
tar -xzf folder-player-linux-x86_64.tar.gz
sh install.sh
sh uninstall.sh
```

This copies the plugin to:

```
~/.config/obs-studio/plugins/folder-player/bin/64bit/folder-player.so
~/.config/obs-studio/plugins/folder-player/data/...
```

Then restart OBS Studio and add the source: **Sources → + → Folder Player**.

The dock is available under **Docks → Folder Player**. It controls the selected
Folder Player source (folder, timing, order, canvas, Prev/Next/Pause/Rescan) and
contains a native day/night scene switcher that works without OBS scripting.

`install.sh` also copies `auto_scene_switcher.lua` to
`~/.config/obs-studio/scripts/` (or `<Flatpak config>/obs-studio/scripts/`).
Note that Debian/Ubuntu's `obs-studio` package ships without OBS scripting, so
the Lua script does not run there — the dock's switcher is used instead.

From a source checkout you can also install the freshly built plugin with:

```sh
sh linux/build_native_gcc.sh
sh linux/install_linux.sh
```

For Flatpak OBS pass the app's plugin directory through `OBS_PLUGIN_DIR`:

```sh
OBS_PLUGIN_DIR="$HOME/.var/app/com.obsproject.Studio/config/obs-studio/plugins/folder-player" \
    sh linux/install_linux.sh
```

### System-wide install

```sh
sudo install -Dm755 folder-player/bin/64bit/folder-player.so \
    /usr/lib/x86_64-linux-gnu/obs-plugins/folder-player.so
sudo mkdir -p /usr/share/obs/obs-plugins/folder-player
sudo cp -R folder-player/data/. /usr/share/obs/obs-plugins/folder-player/
```

(The exact plugin binary directory differs between distributions, e.g.
`/usr/lib/obs-plugins` or `/usr/lib/x86_64-linux-gnu/obs-plugins`. Use the one
that already contains OBS's `.so` files on your system.)

## Building from source

### Native build on Linux (recommended, no OBS dev packages needed)

```sh
sh linux/build_native_gcc.sh
```

It uses OBS headers from `/usr/include/obs` if installed, otherwise from
`.deps/obs-studio-31.1.1`, otherwise it downloads the OBS 31.1.1 source archive
(headers only). The plugin is compiled with the system C compiler and produced
at `dist/linux/folder-player.so` plus a ready-to-install `.tar.gz`.

Because of the Qt dock panel the build now also needs a C++ compiler and Qt 6
development headers:

```sh
sudo apt install build-essential qt6-base-dev libobs-dev
```

The script finds Qt automatically via `pkg-config`, `.deps/qt6` or the
`QT_INCLUDE` / `QT_LIBDIR` environment variables, so a self-contained build is
possible without installing Qt system-wide:

```sh
QT_INCLUDE=/path/to/qt6/include QT_LIBDIR=/path/to/qt6/lib sh linux/build_native_gcc.sh
```

OBS headers pull in `simde`; the script looks for it in `/usr/include`,
`.deps/include/util` and the `obs-deps-*` packages. If it is missing, install
`libsimde-dev` or pass `CFLAGS=-I/path/to/simde`.

Developers can build a variant with an automated UI self-test
(`-DFP_DOCK_SELFTEST`) that clicks the dock buttons and logs the result:

```sh
CXXFLAGS=-DFP_DOCK_SELFTEST sh linux/build_native_gcc.sh
```

### Automated test (running OBS required)

`linux/test_plugin.py` drives a live OBS Studio over obs-websocket: it creates
temporary sources, takes screenshots and checks ordering, GIF animation, random
order, aspect-fit, folder re-scan and video playback/audio.

Requirements: OBS running with **Tools → WebSocket Server Settings** enabled
(port 4455), Python 3 and Pillow (`python3 -m pip install pillow`).

```sh
python3 linux/test_plugin.py                          # images/GIF/re-scan only
python3 linux/test_plugin.py --video sample.mp4       # also test video + audio
python3 linux/test_plugin.py --password secret --port 4455
```

The script removes the sources it created and leaves your scene untouched.

### Native build with CMake (requires libobs-dev)

Install OBS development files (libobs headers) and the usual toolchain, e.g.
on Ubuntu/Debian:

```sh
sudo apt install build-essential cmake ninja-build pkg-config libobs-dev
```

Then:

```sh
cmake --preset ubuntu-x86_64
cmake --build --preset ubuntu-x86_64
```

The result is `build_x86_64/folder-player.so` (and `cmake --install build_x86_64`
installs it to the standard OBS directories).

### Cross-compiling on Windows with Zig

If you do not have a Linux machine, the Windows project can cross-compile the
plugin with Zig:

```powershell
powershell -ExecutionPolicy Bypass -File .\build_linux.ps1
```

This needs Zig 0.13+ (place it in `PATH` or under `_toolchain`), and the OBS
sources already downloaded in `.deps` (run the Windows build once). It produces
`dist/linux/folder-player.so` and the `.tar.gz` archive.

## Behaviour / limitations

- The video that is currently playing is kept open by OBS, so it cannot be
  deleted/renamed until playback moves on. All other files are released.
- Images (including GIF) do not lock their files.
- A folder is re-scanned periodically; new/removed files are picked up
  automatically.
