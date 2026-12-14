# Contributing

Thanks for taking the time to help improve Folder Player!

## Reporting issues

Please include:

- OBS Studio version, Windows/Linux version, and plugin version;
- the OBS log (**Help → Log Files → View Current Log**) — it contains the
  plugin's `[folder-player]` lines (`Settings applied`, `Settings loaded`,
  `Settings saved`, `Switcher: switched to ...`);
- what you did and what happened instead.

## Building

See [BUILD.md](BUILD.md). Build in a local copy of the repository: the first
configure downloads OBS sources and dependencies (1–2 GB) into `.deps/`.

## Pull requests

- `src/folder-player.c` is plain C against libobs; `src/dock.cpp` is C++17/Qt6
  without `Q_OBJECT`/moc (stock widgets and lambdas only).
- Do not change playback state from the UI thread: dock actions publish atomic
  requests that are consumed in `video_tick` on the graphics thread.
- Keep `installer/*.iss` files **UTF-8 with BOM** (Inno Setup needs the BOM for
  the Russian strings in `folder-player-suite.iss`).
- When changing playback logic, run `linux/test_plugin.py` against a running
  OBS (obs-websocket enabled) to check ordering, GIF, random order, fit,
  re-scan and video playback.
