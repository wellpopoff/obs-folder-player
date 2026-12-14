# Changelog

All notable changes to Folder Player for OBS Studio.

## [1.0.0] — 2026-12-08

First public release.

### Source plugin

- Loops through images and videos in a folder (recursive), with configurable
  image duration, sequential/random order, periodic re-scan and letterboxed
  output canvas.
- Videos always play to the end; animated GIFs are supported.
- Video files are released when they stop playing, so they can be deleted or
  renamed.
- Source settings and playback state changes are applied on the graphics thread
  only (dock requests are queued), so the UI thread no longer touches the
  playlist.

### Dock panel

- Qt dock panel: source picker, folder, image duration, order, rescan interval,
  canvas, Prev / Next / Pause / Rescan-now.
- Built-in day/night scene switcher (no OBS scripting required), stored per
  scene collection.
- Settings persistence: source parameters are saved to the OBS scene
  collection right after a change (debounced `obs_frontend_save`), dock
  settings are written to `plugin_config/folder-player/dock.json` on every
  change and on shutdown. Sources and scenes are referenced by UUID.
- The dock loads the source values on startup and writes each field
  separately, so editing one field never overwrites the others.
- Floating dock geometry is clamped to the visible screen area.

### Windows packaging

- `FolderPlayer-Setup.exe` — plugin installer (OBS 33+ plugin layout).
- `FolderPlayer-portable-win64.zip` — per-user installation without admin
  rights.
- `FolderPlayer-Suite-Setup.exe` — plugin plus `obs-launcher.vbs`, which starts
  OBS without the "did not properly shut down / Run in Safe Mode?" prompt and
  repoints the OBS shortcuts to the launcher.

### Linux

- Native build script (`linux/build_native_gcc.sh`), install/uninstall scripts,
  single-file `.run` installer builder and an obs-websocket test script
  (`linux/test_plugin.py`).
