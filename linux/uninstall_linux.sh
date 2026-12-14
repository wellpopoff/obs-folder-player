#!/bin/sh
# Remove Folder Player from the current user's OBS Studio configuration.
#
# Usage:
#   sh uninstall.sh
#   sh uninstall.sh --target native
#   sh uninstall.sh --target flatpak
#   sh uninstall.sh --target /path/to/obs-studio
#   sh uninstall.sh --keep-scripts
#
# For Flatpak OBS the config folder is usually:
#   ~/.var/app/com.obsproject.Studio/config/obs-studio

set -eu

TARGET=""
KEEP_SCRIPTS=0

native_root="${XDG_CONFIG_HOME:-$HOME/.config}/obs-studio"
flatpak_root="$HOME/.var/app/com.obsproject.Studio/config/obs-studio"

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
        --keep-scripts)
            KEEP_SCRIPTS=1
            shift
            ;;
        -h|--help)
            sed -n '2,12p' "$0" | sed 's/^# \{0,1\}//'
            exit 0
            ;;
        *)
            echo "ERROR: unknown option: $1" >&2
            exit 2
            ;;
    esac
done

roots=$(mktemp "${TMPDIR:-/tmp}/folder-player-uninstall.XXXXXX")
trap 'rm -f "$roots"' EXIT HUP INT TERM

add_root() {
    [ -n "$1" ] || return 0
    while IFS= read -r existing; do
        [ "$existing" = "$1" ] && return 0
    done < "$roots"
    printf '%s\n' "$1" >> "$roots"
}

if [ -n "$TARGET" ]; then
    case "$TARGET" in
        native) add_root "$native_root" ;;
        flatpak) add_root "$flatpak_root" ;;
        *) add_root "$TARGET" ;;
    esac
else
    [ -d "$native_root" ] && add_root "$native_root"
    [ -d "$flatpak_root" ] && add_root "$flatpak_root"
fi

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
done < "$roots"

if [ "$removed" -eq 0 ]; then
    echo "Nothing to remove."
else
    echo
    echo "Restart OBS Studio to finish uninstalling."
fi
