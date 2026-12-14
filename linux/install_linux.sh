#!/bin/sh
# Install Folder Player into the current user's OBS Studio plugins directory.
#
# Usage:
#   sh install.sh
#   OBS_PLUGIN_DIR=/path/to/obs-studio/plugins/folder-player sh install.sh
#
# Flatpak OBS usually uses:
#   ~/.var/app/com.obsproject.Studio/config/obs-studio/plugins/folder-player

set -eu

here=$(cd "$(dirname "$0")" && pwd)

# Support both layouts:
#   * extracted archive: <dir>/install.sh + <dir>/folder-player/bin/64bit/...
#   * project checkout:  linux/install_linux.sh + dist/linux/folder-player/bin/64bit/...
if [ ! -f "$here/folder-player/bin/64bit/folder-player.so" ] &&
   [ -f "$here/../dist/linux/folder-player/bin/64bit/folder-player.so" ]; then
    here=$(cd "$here/../dist/linux" && pwd)
fi

if [ ! -f "$here/folder-player/bin/64bit/folder-player.so" ]; then
    echo "ERROR: folder-player.so not found. Build it first:" >&2
    echo "  sh linux/build_native_gcc.sh" >&2
    exit 1
fi

if [ -n "${OBS_PLUGIN_DIR:-}" ]; then
    dest="$OBS_PLUGIN_DIR"
else
    dest="${XDG_CONFIG_HOME:-$HOME/.config}/obs-studio/plugins/folder-player"
fi

mkdir -p "$dest/bin/64bit" "$dest/data"
cp "$here/folder-player/bin/64bit/folder-player.so" "$dest/bin/64bit/"
cp -R "$here/folder-player/data/." "$dest/data/"

# OBS scripting folder: <obs config>/scripts (same tree as the plugin dir).
scripts_dir=""
if obsconf=$(cd "$dest/../.." 2>/dev/null && pwd); then
    scripts_dir="$obsconf/scripts"
fi
if [ -n "$scripts_dir" ] && ls "$here"/folder-player/scripts/*.lua >/dev/null 2>&1; then
    mkdir -p "$scripts_dir"
    cp "$here"/folder-player/scripts/*.lua "$scripts_dir/"
    echo "Scripts installed to: $scripts_dir"
fi

echo "Folder Player installed to: $dest"
echo "Restart OBS Studio to load the plugin."
echo "Then add a source:  Sources -> + -> Folder Player"
