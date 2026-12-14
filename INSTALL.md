# Installing Folder Player

**English** | [Русский](INSTALL.ru.md)

The plugin adds a **Folder Player** source and a dock panel to OBS Studio, plus
an optional `auto_scene_switcher.lua` script. It works on Windows x64 and
Linux x86_64.

Prebuilt files for Windows are attached to the
[Releases](../../releases) page (or produced by `build.ps1` in `installers\`):

| File | Description |
|------|-------------|
| `FolderPlayer-Suite-Setup.exe` | Plugin **and** the OBS launcher that removes the "Run in Safe Mode" prompt (recommended) |
| `FolderPlayer-Setup.exe` | Plugin only |
| `FolderPlayer-portable-win64.zip` | Per-user installation without administrator rights |

## Option 1 — Windows "suite" installer (recommended, needs administrator rights)

Installs the same plugin as Option 2 and, in addition, a small launcher that
removes the OBS dialog
*"OBS Studio did not properly shut down. Run in Safe Mode?"*.

1. Run `FolderPlayer-Suite-Setup.exe`. In the component page you can deselect
   the plugin, the Lua script or the launcher if you do not need them.
2. Windows SmartScreen may warn because the installer is unsigned. Click
   **More info → Run anyway**.
3. The installer has no directory page. It always installs into the current
   third-party plugin location used by OBS Studio 33+:

   ```
   C:\ProgramData\obs-studio\plugins\folder-player\folder-player.dll
   C:\ProgramData\obs-studio\plugins\folder-player\data\{manifest.json,locale\*.ini}
   %APPDATA%\obs-studio\scripts\auto_scene_switcher.lua
   ```

   Old copies in `Program Files\obs-studio\obs-plugins\64bit` are removed
   automatically (OBS 34+ does not load plugins from there anymore).
4. The launcher is installed to `C:\ProgramData\OBSLauncher\obs-launcher.vbs`.
   The existing **OBS Studio** shortcuts (public desktop and Start menu) are
   repointed to it with the same icon and name. Start OBS through the
   shortcut — running `obs64.exe` directly bypasses the launcher. Uninstalling
   restores the shortcuts.
5. Finish, then start (or restart) OBS Studio.

An uninstaller is added to *Apps & features* (it removes the Lua script and
the launcher too).

### How the launcher works

OBS creates a sentinel file `%APPDATA%\obs-studio\.sentinel\run_<uuid>` at
start and removes it on a clean exit. After a crash or a forced kill the file
stays behind, and OBS offers *Safe Mode* on the next start. The launcher
removes leftover sentinel files and starts OBS normally, so the prompt does not
appear. Crash logs (`%APPDATA%\obs-studio\crashes`) and the "OBS has crashed!"
message box are not affected. The launcher finds OBS via the registry
(`HKLM\SOFTWARE\OBS Studio`) or the usual install directories, so it works
regardless of where OBS is installed.

## Option 2 — Windows installer (plugin only, needs administrator rights)

1. Run `FolderPlayer-Setup.exe` (SmartScreen: **More info → Run anyway**).
2. It installs into the same location as Option 1 (step 3 above), without the
   launcher and without touching the OBS shortcuts.
3. Finish, then start (or restart) OBS Studio.

## Option 3 — Windows portable ZIP (no administrator rights)

1. Unpack `FolderPlayer-portable-win64.zip`.
2. In PowerShell, in the unpacked folder:

   ```powershell
   powershell -ExecutionPolicy Bypass -File .\install.ps1
   ```

   It installs into the per-user plugin folder:

   ```
   %APPDATA%\obs-studio\plugins\folder-player\folder-player.dll
   %APPDATA%\obs-studio\plugins\folder-player\data\...
   %APPDATA%\obs-studio\scripts\auto_scene_switcher.lua
   ```

   Because OBS only scans a user plugin folder when `OBS_PLUGINS_PATH` is set,
   `install.ps1` sets that user environment variable when it is not defined
   yet. Log out/in (or restart Explorer) if OBS does not see the plugin right
   away. If the plugin is already installed system-wide in
   `C:\ProgramData\obs-studio\plugins\folder-player`, use the installer (or
   remove that copy) instead of installing a second copy.

3. Restart OBS Studio. Uninstall with `.\install.ps1 -Uninstall`.

## Option 4 — Linux (build from source)

There are no prebuilt Linux binaries: build the plugin locally and install it
without root. See [linux/README.md](linux/README.md) for details.

```sh
sh linux/build_native_gcc.sh      # builds dist/linux/folder-player.so + scripts
sh linux/install_linux.sh         # copies into ~/.config/obs-studio/plugins/folder-player
```

For Flatpak OBS pass the app's plugin directory through `OBS_PLUGIN_DIR`.

## Option 5 — Manual copy (Windows, OBS 33+)

If you built the plugin yourself, copy from the build output (`dist\`) into the
current plugin location:

```
dist\folder-player.dll                  ->  C:\ProgramData\obs-studio\plugins\folder-player\
dist\data\obs-plugins\folder-player\*   ->  C:\ProgramData\obs-studio\plugins\folder-player\data\
dist\scripts\auto_scene_switcher.lua    ->  %APPDATA%\obs-studio\scripts\
```

`C:\ProgramData` belongs to the administrators group: copying there needs an
elevated shell (or use the portable ZIP from Option 3). Do not copy the DLL to
`Program Files\obs-studio\obs-plugins\64bit` — OBS 34+ ignores that folder, and
a stale copy there can shadow the new plugin.

Then restart OBS Studio.

## Using the source

1. In OBS, in the **Sources** panel click `+`.
2. Choose **Folder Player**.
3. In the source properties:
   - **Folder** — the folder with images/videos (subfolders included).
   - **Image display duration (seconds)** — how long each image is shown.
   - **Playback order** — *Sequential* or *Random*.
   - **Rescan folder every (seconds)** — how often to look for new/removed files.
   - **Output width / height** — the canvas the content is fitted into
     (default 1920×1080).
4. Click **OK**. The playlist starts immediately and loops forever.

## Dock panel

After installing the plugin, OBS gets a new dock: **Docks → Folder Player**
(Russian UI: **Панели → Folder Player**). It controls the selected Folder Player
source without opening its properties:

- source selector and a *Refresh* button;
- folder (with a *Browse…* dialog), image duration, order, rescan interval and
  canvas size — changes are applied immediately;
- **◀ Prev / Next ▶ / Pause / Rescan now**;
- **Day/night scene switcher**: enable it, choose the day and night scenes and
  the start times, then **Apply now**. The switcher runs natively and works
  even in OBS builds without Lua scripting (e.g. Ubuntu's package).

## Settings are remembered

- Source settings (folder, duration, order, rescan interval, canvas) are stored
  inside the OBS scene collection. The dock asks OBS to save the collection a
  few seconds after a change, so they survive crashes and scene collection
  switches — not only a clean exit.
- Dock settings (selected source, day/night scenes and times, dock position and
  visibility) are stored in
  `%APPDATA%\obs-studio\plugin_config\folder-player\dock.json` and written
  immediately on every change, on every project save, and on shutdown.
- Sources and scenes are referenced by UUID, so renaming them does not reset
  the dock.
- The day/night switcher settings are stored **per scene collection**.
- The log (`Help → Log Files → View Current Log`) shows
  `Settings loaded: …` / `Settings saved: …` lines, which makes it easy to
  verify what was restored.

## Optional Lua script

`auto_scene_switcher.lua` (installed to `%APPDATA%\obs-studio\scripts`) does the
same day/night switching with OBS's scripting API. Use it if you prefer scripts;
do not enable both switchers at once.

1. **Tools → Scripts → +**, choose `auto_scene_switcher.lua`.
2. Set the day/night scenes and times.

> Ubuntu's `obs-studio` package ships without the scripting plugin, so the Lua
> script does not run there — use the dock's switcher instead.

## Behavior notes

- A video always plays to its end; the next item starts only afterwards.
- For a video whose file is deleted while playing, playback moves on at the
  next rescan.
- Images and videos are scaled to fit the output canvas with preserved aspect
  ratio (letterboxed).
- Animated GIF files are played as animations.
- Changing the folder, order or rescan interval takes effect on the next tick.
