# Folder Player for OBS Studio

**English** | [Русский](README.ru.md)

A native OBS Studio source plugin that plays the contents of a folder in a loop.
The folder may contain both images and video files.

Tested with OBS Studio 33.0.3 on Windows 11 (built against the OBS 31.1.1
headers; loads in OBS 31.1+). Linux x86_64 is supported as well.

## Features

- Plays images and videos from a folder in a loop; subfolders are scanned
  recursively.
- Video files always play to the end before the next item starts.
- Images are shown for a configurable number of seconds (default: 10).
- Playback order: **sequential** (sorted by path) or **random**.
- The folder is re-scanned periodically. New files are added and deleted files
  are removed automatically; the currently playing file is not interrupted if
  it still exists.
- Supported images: `jpg jpeg png gif bmp webp tiff tif`
- Supported videos: `mp4 mov mkv avi webm m4v`
- Content is scaled to fit a configurable output canvas (letterboxed, aspect
  ratio preserved). Animated GIFs are played.
- **Dock panel** (Qt): pick the source, choose the folder, image duration,
  order, rescan interval and canvas, plus Prev / Next / Pause / Rescan-now
  buttons.
- **Settings are remembered**: source parameters live in the OBS scene
  collection and are saved right after a change from the dock; the dock stores
  the selected source and the day/night switcher settings in
  `plugin_config/folder-player/dock.json` (per scene collection, linked by
  UUID, so renaming a source or a scene does not reset anything).
- **Built-in day/night scene switcher** in the same dock: enable it, pick the
  day/night scenes and start times. It works natively (no OBS scripting
  required) and is independent of the optional Lua script below.
- Optional `scripts/auto_scene_switcher.lua` for OBS builds with Lua scripting
  (Windows, Flatpak); it does the same thing as the dock's switcher.

## Installation

### Windows x64

Download the files from the [Releases](../../releases) page:

| File | What it is |
|------|------------|
| `FolderPlayer-Suite-Setup.exe` | **Recommended.** Plugin + a small launcher that removes the OBS *"OBS Studio did not properly shut down / Run in Safe Mode?"* prompt after an unclean shutdown. |
| `FolderPlayer-Setup.exe` | Plugin only. |
| `FolderPlayer-portable-win64.zip` | Per-user installation without administrator rights. |

Run the installer and restart OBS Studio. See [INSTALL.md](INSTALL.md) for
details, silent/uninstall options and manual installation.

> The suite installer repoints the existing **OBS Studio** shortcuts (public
> desktop and Start menu) to the launcher. Start OBS through the shortcut;
> uninstalling restores the shortcuts.

### Linux x86_64

See [linux/README.md](linux/README.md): native build with
`sh linux/build_native_gcc.sh`, installation and packaging instructions.

## Usage

1. In OBS: **Sources → + → Folder Player**.
2. Select the folder.
3. Adjust image duration, playback order and rescan interval.
4. (Optional) set the output width/height to match your video canvas.
5. Open the dock: **Docks → Folder Player**. The dock repeats the settings and
   adds Prev / Next / Pause / Rescan-now and the day/night scene switcher.

The source properties dialog and the dock edit the same source settings; the
changes are saved with the scene collection.

### Day/night scene switcher

In the dock, enable **Day/night scene switcher**, choose the day and night
scenes and their start times, and press **Apply now** (or wait for the timer).
The scene is switched automatically when the current time crosses a boundary.
The switcher settings are stored per scene collection.

Alternatively, add `scripts/auto_scene_switcher.lua` via
**Tools → Scripts → +**. Do not enable both switchers at the same time.

## Building from source

See [BUILD.md](BUILD.md).

```powershell
powershell -ExecutionPolicy Bypass -File .\build.ps1             # plugin + portable ZIP
powershell -ExecutionPolicy Bypass -File .\build.ps1 -Installer  # + the two installers (Inno Setup)
```

## Project layout

```
src/                  plugin source (C) and the dock panel (C++/Qt6)
data/                 manifest and locales (en-US, ru-RU)
scripts/              optional auto_scene_switcher.lua
cmake/, CMakeLists.txt, CMakePresets.json, buildspec.json
                      build system (OBS Plugin Template based)
build.ps1             Windows build, portable ZIP, Inno Setup installers
installer/            Inno Setup scripts (plugin-only and suite installer)
windows/              portable install script and the OBS launcher
linux/                Linux build script, installers, tests, notes
```

## AI-assisted development

**Some of the code, documentation, and build scripts were written with the
help of artificial intelligence** — the OpenCode assistant and large language
models — under the direction, review, and editing of the project author. AI
tools were used for drafting code, texts, build instructions, debugging, and
release materials. The author is responsible for the final code, architectural
decisions, licensing, and distribution; AI is not credited as, or considered to
be, an author or copyright holder.

## License

GNU General Public License v2.0 or later — see [LICENSE](LICENSE).
