#!/bin/sh
# Folder Player for OBS Studio - self-contained Linux installer.
#
# Installs the plugin (source + Qt dock panel) and the optional
# auto_scene_switcher.lua script into the current user's OBS configuration.
# No root privileges are required.
#
# Usage:
#   sh FolderPlayer-Setup-linux-x86_64.run
#   sh FolderPlayer-Setup-linux-x86_64.run --target flatpak
#   sh FolderPlayer-Setup-linux-x86_64.run --target /path/to/obs-studio
#   sh FolderPlayer-Setup-linux-x86_64.run --list
#   sh FolderPlayer-Setup-linux-x86_64.run --uninstall
#   sh FolderPlayer-Setup-linux-x86_64.run --uninstall --keep-scripts
#
# Options:
#   --target native|flatpak|PATH  install into a specific OBS config folder
#   --uninstall                   remove the plugin (and the Lua script)
#   --keep-scripts                keep the Lua script on uninstall
#   --no-scripts                  do not install the Lua script
#   --list                        show detected OBS configuration folders
#   -y, --yes                     do not ask for confirmation
#   -h, --help                    show this help
#
# Without --target the installer uses every detected OBS configuration and
# falls back to the native (~/.config/obs-studio) one.

set -eu

VERSION="1.0.0"
MARKER="__FOLDER_PLAYER_PAYLOAD_BELOW__"
SELF="$0"

TARGET=""
DO_UNINSTALL=0
NO_SCRIPTS=0
KEEP_SCRIPTS=0
ASSUME_YES=0
DO_LIST=0

native_root="${XDG_CONFIG_HOME:-$HOME/.config}/obs-studio"
flatpak_root="$HOME/.var/app/com.obsproject.Studio/config/obs-studio"

usage() {
    awk 'NR == 1 { next } /^#/ { sub(/^# ?/, ""); print; next } { exit }' "$SELF"
}

while [ $# -gt 0 ]; do
    case "$1" in
        --target)
            [ $# -ge 2 ] || { echo "ERROR: --target needs a value" >&2; exit 2; }
            TARGET="$2"
            shift 2
            ;;
        --target=*)
            TARGET="${1#*=}"
            shift
            ;;
        --uninstall)
            DO_UNINSTALL=1
            shift
            ;;
        --keep-scripts)
            KEEP_SCRIPTS=1
            shift
            ;;
        --no-scripts)
            NO_SCRIPTS=1
            shift
            ;;
        --list|--list-targets)
            DO_LIST=1
            shift
            ;;
        -y|--yes)
            ASSUME_YES=1
            shift
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            echo "ERROR: unknown option: $1" >&2
            usage >&2
            exit 2
            ;;
    esac
done

root_list=$(mktemp "${TMPDIR:-/tmp}/folder-player-targets.XXXXXX")
payload_dir=""
cleanup() {
    rm -rf "$root_list"
    if [ -n "$payload_dir" ]; then
        rm -rf "$payload_dir"
    fi
}
trap cleanup EXIT HUP INT TERM

# ---------------------------------------------------------------- targets ---
add_target() {
    [ -n "$1" ] || return 0
    # Avoid duplicates.
    while IFS= read -r existing; do
        [ "$existing" = "$1" ] && return 0
    done < "$root_list"
    printf '%s\n' "$1" >> "$root_list"
}

if [ -n "$TARGET" ]; then
    case "$TARGET" in
        native) add_target "$native_root" ;;
        flatpak) add_target "$flatpak_root" ;;
        *) add_target "$TARGET" ;;
    esac
else
    if [ -d "$native_root" ]; then
        add_target "$native_root"
    fi
    if [ -d "$flatpak_root" ]; then
        add_target "$flatpak_root"
    fi
    if [ ! -s "$root_list" ]; then
        add_target "$native_root"
    fi
fi

if [ "$DO_LIST" -eq 1 ]; then
    native_note=""
    flatpak_note=""
    if [ -d "$native_root" ]; then
        native_note=" (exists)"
    fi
    if [ -d "$flatpak_root" ]; then
        flatpak_note=" (exists)"
    fi
    echo "Detected/possible OBS configuration folders:"
    printf '  native:  %s%s\n' "$native_root" "$native_note"
    printf '  flatpak: %s%s\n' "$flatpak_root" "$flatpak_note"
    echo
    echo "The installer would use:"
    while IFS= read -r root; do
        printf '  %s\n' "$root"
    done < "$root_list"
    exit 0
fi

# --------------------------------------------------------------- uninstall ---
if [ "$DO_UNINSTALL" -eq 1 ]; then
    removed=0
    while IFS= read -r root; do
        dest="$root/plugins/folder-player"
        if [ -d "$dest" ]; then
            rm -rf "$dest"
            echo "Removed: $dest"
            removed=1
        fi
        script="$root/scripts/auto_scene_switcher.lua"
        if [ "$KEEP_SCRIPTS" -eq 0 ] && [ -f "$script" ]; then
            rm -f "$script"
            echo "Removed: $script"
            removed=1
        fi
    done < "$root_list"

    if [ "$removed" -eq 0 ]; then
        echo "Nothing to remove (Folder Player is not installed in the selected folder)."
    else
        echo
        echo "Restart OBS Studio to finish uninstalling."
    fi
    exit 0
fi

# ----------------------------------------------------------------- install ---
if [ "$ASSUME_YES" -eq 0 ]; then
    echo "Folder Player for OBS Studio $VERSION"
    echo "Will install into:"
    while IFS= read -r root; do
        printf '  %s\n' "$root"
    done < "$root_list"
    printf 'Continue? [Y/n] '
    answer=""
    read -r answer || answer=""
    case "$answer" in
        ""|y|Y|yes|YES) ;;
        *) echo "Aborted."; exit 1 ;;
    esac
fi

echo "Extracting..."
payload_dir=$(mktemp -d "${TMPDIR:-/tmp}/folder-player-payload.XXXXXX")
start=$(awk -v m="$MARKER" '$0 == m { print NR + 1; exit }' "$SELF")
if [ -z "$start" ]; then
    echo "ERROR: installer payload not found (file truncated?)." >&2
    exit 1
fi
tail -n +"$start" "$SELF" | tar -xzf - -C "$payload_dir"

src="$payload_dir/folder-player"
if [ ! -f "$src/bin/64bit/folder-player.so" ]; then
    echo "ERROR: payload is incomplete (folder-player.so missing)." >&2
    exit 1
fi

while IFS= read -r root; do
    dest="$root/plugins/folder-player"
    mkdir -p "$dest/bin/64bit" "$dest/data"

    cp "$src/bin/64bit/folder-player.so" "$dest/bin/64bit/folder-player.so"
    cp -R "$src/data/." "$dest/data/"

    echo "Installed plugin: $dest"

    if [ "$NO_SCRIPTS" -eq 0 ] && [ -d "$src/scripts" ]; then
        mkdir -p "$root/scripts"
        for f in "$src"/scripts/*.lua; do
            [ -f "$f" ] || continue
            cp "$f" "$root/scripts/"
            echo "Installed script: $root/scripts/$(basename "$f")"
        done
    fi
done < "$root_list"

echo
echo "Done. Restart OBS Studio, then:"
echo "  * add a source:  Sources -> + -> Folder Player"
echo "  * open the panel: Docks -> Folder Player"
echo "  * optional Lua script: Tools -> Scripts -> + -> auto_scene_switcher.lua"
echo
echo "Uninstall:  sh $SELF --uninstall"

exit 0
