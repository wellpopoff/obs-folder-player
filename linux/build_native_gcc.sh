#!/bin/sh
# Self-contained native Linux build of Folder Player.
#
# Compiles the source plugin (C), the dock panel (C++/Qt6) and links against
# the OBS frontend API. Headers come from /usr/include/obs, from .deps or are
# downloaded; Qt6 headers are taken from the system (pkg-config), from .deps/qt6
# or from QT_INCLUDE/QT_LIBDIR. No OBS development packages are required if the
# headers are present.
#
# Requires: a C compiler (cc/gcc/clang), a C++ compiler (c++/g++/clang++) and
# Qt6 development headers, plus tar and curl or wget.
#
# Usage:
#   sh linux/build_native_gcc.sh
#   QT_INCLUDE=/path/to/qt6/include QT_LIBDIR=/path/to/qt6/lib sh linux/build_native_gcc.sh
#
# Result:
#   dist/linux/folder-player.so
#   dist/linux/folder-player-linux-x86_64.tar.gz

set -eu

here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/.." && pwd)
cd "$root"

CC=${CC:-cc}
CXX=${CXX:-c++}
command -v "$CC" >/dev/null 2>&1 || {
    echo "ERROR: C compiler '$CC' not found. Install build-essential (gcc) or clang." >&2
    exit 1
}
command -v "$CXX" >/dev/null 2>&1 || {
    echo "ERROR: C++ compiler '$CXX' not found. Install g++ (build-essential) or clang++." >&2
    exit 1
}

# --- Locate OBS headers -----------------------------------------------------
obsdir=""
for d in "${OBS_INCLUDE:-}" /usr/include/obs /usr/local/include/obs; do
    [ -n "$d" ] || continue
    if [ -f "$d/obs.h" ]; then
        obsdir="$d"
        break
    fi
done

if [ -z "$obsdir" ] && [ -f "$root/.deps/obs-studio-31.1.1/libobs/obs.h" ]; then
    obsdir="$root/.deps/obs-studio-31.1.1/libobs"
fi

if [ -z "$obsdir" ]; then
    echo "OBS headers not found; downloading OBS 31.1.1 source (headers only)..."
    mkdir -p "$root/.deps"
    zipp="$root/.deps/obs-studio-31.1.1.zip"
    if [ ! -f "$zipp" ]; then
        if command -v curl >/dev/null 2>&1; then
            curl -L --retry 5 -o "$zipp" "https://github.com/obsproject/obs-studio/archive/refs/tags/31.1.1.zip"
        elif command -v wget >/dev/null 2>&1; then
            wget -O "$zipp" "https://github.com/obsproject/obs-studio/archive/refs/tags/31.1.1.zip"
        else
            echo "ERROR: need curl or wget to download the OBS source archive." >&2
            exit 1
        fi
    fi
    if [ ! -d "$root/.deps/obs-studio-31.1.1" ]; then
        (
            cd "$root/.deps"
            if command -v unzip >/dev/null 2>&1; then
                unzip -q obs-studio-31.1.1.zip
            elif command -v bsdtar >/dev/null 2>&1; then
                bsdtar -xf obs-studio-31.1.1.zip
            elif command -v python3 >/dev/null 2>&1; then
                python3 -m zipfile -e obs-studio-31.1.1.zip .
            else
                echo "ERROR: need unzip, bsdtar or python3 to extract the archive." >&2
                exit 1
            fi
        )
    fi
    obsdir="$root/.deps/obs-studio-31.1.1/libobs"
fi

[ -f "$obsdir/obs.h" ] || {
    echo "ERROR: OBS headers not found. Set OBS_INCLUDE=/path/to/obs/include or install libobs-dev." >&2
    exit 1
}
echo "Using OBS headers: $obsdir"

# --- Locate obs-frontend-api.h (dock panel) --------------------------------
frontend_inc=""
for d in "$obsdir" "$obsdir/../frontend/api" /usr/include/obs /usr/local/include/obs; do
    if [ -f "$d/obs-frontend-api.h" ]; then
        frontend_inc="$d"
        break
    fi
done
if [ -z "$frontend_inc" ]; then
    echo "ERROR: obs-frontend-api.h not found; the dock panel cannot be built." >&2
    echo "       Install libobs-dev or point OBS_INCLUDE at OBS headers." >&2
    exit 1
fi
echo "Using obs-frontend-api.h: $frontend_inc"

# --- Locate simde (required by OBS's SSE intrinsics wrapper) -----------------
simde_inc=""
if [ -d "$obsdir/../simde" ]; then
    simde_inc=$(cd "$obsdir/.." && pwd)
elif [ -d /usr/include/simde ]; then
    simde_inc="/usr/include"
elif [ -d "$root/.deps/include/util/simde" ]; then
    simde_inc="$root/.deps/include/util"
else
    for d in "$root"/.deps/obs-deps-*/include "$root"/.deps/*/include; do
        if [ -d "$d/simde" ]; then
            simde_inc="$d"
            break
        fi
    done
fi

if [ -n "$simde_inc" ]; then
    echo "Using simde headers: $simde_inc"
else
    echo "WARNING: simde headers not found; the build may fail on sse-intrin.h." >&2
    echo "         Install libsimde-dev (Debian/Ubuntu) or set CFLAGS=-I/path/to/simde." >&2
fi

# --- Locate Qt6 (the dock panel) --------------------------------------------
qt_cflags=""
qt_libs=""

if [ -n "${QT_INCLUDE:-}" ] && [ -n "${QT_LIBDIR:-}" ]; then
    qt_inc="$QT_INCLUDE"
    qt_libdir="$QT_LIBDIR"
elif [ -d "$root/.deps/qt6/usr/include/x86_64-linux-gnu/qt6" ]; then
    qt_inc="$root/.deps/qt6/usr/include/x86_64-linux-gnu/qt6"
    qt_libdir="$root/.deps/qt6/usr/lib/x86_64-linux-gnu"
elif command -v pkg-config >/dev/null 2>&1 && pkg-config --exists Qt6Widgets 2>/dev/null; then
    qt_cflags=$(pkg-config --cflags Qt6Widgets)
    qt_libs=$(pkg-config --libs Qt6Widgets)
    echo "Using Qt6 from pkg-config"
elif [ -d /usr/include/x86_64-linux-gnu/qt6 ]; then
    qt_inc="/usr/include/x86_64-linux-gnu/qt6"
    qt_libdir="/usr/lib/x86_64-linux-gnu"
elif [ -d /usr/include/qt6 ]; then
    qt_inc="/usr/include/qt6"
    qt_libdir="/usr/lib"
fi

if [ -z "$qt_inc" ] && [ -z "$qt_libs" ]; then
    echo "ERROR: Qt6 development headers not found." >&2
    echo "       Install qt6-base-dev (Debian/Ubuntu) or set QT_INCLUDE and QT_LIBDIR." >&2
    exit 1
fi
echo "Using Qt6 headers: $qt_inc"
echo "Using Qt6 libraries: $qt_libdir"

# NOTE: libobs / libobs-frontend-api are intentionally NOT linked. Their
# SONAMEs differ between distributions/OBS versions (e.g. libobs.so.0 vs
# libobs.so.31), while OBS itself always loads both libraries globally before
# plugins, so the symbols are resolved at load time. This keeps one .so usable
# across OBS versions and distributions.

# --- Generated files --------------------------------------------------------
bl="$root/build_linux"
mkdir -p "$bl/config"

cat > "$bl/config/obsconfig.h" <<'EOF'
#pragma once
#define OBS_DATA_PATH "../../data"
#define OBS_PLUGIN_PATH "../../lib/obs-plugins/64bit"
#define OBS_PLUGIN_DESTINATION "obs-plugins/64bit"
#define OBS_RELEASE_CANDIDATE 0
#define OBS_BETA 0
#ifndef OBS_INSTALL_PREFIX
#define OBS_INSTALL_PREFIX ""
#endif
EOF

if [ -f "$root/build_x64/plugin-support.c" ]; then
    cp "$root/build_x64/plugin-support.c" "$bl/plugin-support.c"
else
    sed -e 's/@CMAKE_PROJECT_NAME@/folder-player/g' \
        -e 's/@CMAKE_PROJECT_VERSION@/1.0.0/g' \
        "$root/src/plugin-support.c.in" > "$bl/plugin-support.c"
fi

# --- Compile ----------------------------------------------------------------
outdir="$root/dist/linux/folder-player/bin/64bit"
datadir="$root/dist/linux/folder-player/data"
scriptdir="$root/dist/linux/folder-player/scripts"
mkdir -p "$outdir" "$datadir/locale" "$scriptdir"

defs="-DFP_WITH_DOCK"

echo "Compiling folder-player.so (C plugin + C++/Qt6 dock)..."
"$CC" -fPIC -O2 -DNDEBUG $defs \
    ${simde_inc:+-I"$simde_inc"} \
    -I"$obsdir" -I"$frontend_inc" -I"$bl/config" -I"$root/src" ${CFLAGS:-} \
    -c "$root/src/folder-player.c" -o "$bl/folder-player.o"
"$CC" -fPIC -O2 -DNDEBUG $defs \
    ${simde_inc:+-I"$simde_inc"} \
    -I"$obsdir" -I"$frontend_inc" -I"$bl/config" -I"$root/src" ${CFLAGS:-} \
    -c "$bl/plugin-support.c" -o "$bl/plugin-support.o"

set --
if [ -n "$qt_inc" ]; then
    set -- -I"$qt_inc" -I"$qt_inc/QtWidgets" -I"$qt_inc/QtGui" -I"$qt_inc/QtCore"
fi
if [ -n "$qt_cflags" ]; then
    set -- "$@" $qt_cflags
fi
"$CXX" -fPIC -std=c++17 -O2 -DNDEBUG $defs \
    ${simde_inc:+-I"$simde_inc"} \
    -I"$obsdir" -I"$frontend_inc" -I"$bl/config" -I"$root/src" "$@" ${CXXFLAGS:-} \
    -c "$root/src/dock.cpp" -o "$bl/dock.o"

set --
if [ -n "$qt_libs" ]; then
    set -- $qt_libs
else
    # Link the versioned runtime libraries directly: the Qt "dev" package only
    # ships unversioned symlinks, which may point to libraries outside the
    # extracted header tree.
    for lib in Qt6Widgets Qt6Gui Qt6Core; do
        found=""
        for d in "$qt_libdir" /usr/lib/x86_64-linux-gnu /usr/lib /usr/local/lib /lib/x86_64-linux-gnu; do
            [ -n "$d" ] || continue
            if [ -e "$d/lib$lib.so.6" ]; then
                found="$d/lib$lib.so.6"
                break
            fi
            if [ -e "$d/lib$lib.so" ]; then
                target=$(readlink -f "$d/lib$lib.so" 2>/dev/null || true)
                if [ -n "$target" ] && [ -e "$target" ]; then
                    found="$d/lib$lib.so"
                    break
                fi
            fi
        done
        if [ -z "$found" ]; then
            echo "ERROR: lib$lib.so.6 not found; install the Qt6 runtime libraries." >&2
            exit 1
        fi
        set -- "$@" "$found"
    done
fi
"$CXX" -shared -o "$outdir/folder-player.so" \
    "$bl/folder-player.o" "$bl/plugin-support.o" "$bl/dock.o" \
    "$@" ${LDFLAGS:-}

cp "$outdir/folder-player.so" "$root/dist/linux/folder-player.so"
cp "$root/data/manifest.json" "$datadir/"
cp "$root/data/locale/en-US.ini" "$datadir/locale/"
cp "$root/data/locale/ru-RU.ini" "$datadir/locale/"
for f in "$root"/scripts/*.lua; do
    [ -f "$f" ] || continue
    cp "$f" "$scriptdir/"
done
cp "$root/linux/install_linux.sh" "$root/dist/linux/install.sh"
cp "$root/linux/uninstall_linux.sh" "$root/dist/linux/uninstall.sh"
cp "$root/linux/installer/README-install.txt" "$root/dist/linux/README-install.txt"
cp "$root/linux/installer/README-install.txt" "$root/dist/README-install.txt"

# --- Package ----------------------------------------------------------------
(
    cd "$root/dist/linux"
    tar -czf folder-player-linux-x86_64.tar.gz \
        folder-player install.sh uninstall.sh README-install.txt
)

# --- Self-contained installer (single .run file) ----------------------------
run="$root/dist/linux/FolderPlayer-Setup-linux-x86_64.run"
payload="$root/dist/linux/.folder-player-payload.tar.gz"
rm -f "$payload"
(
    cd "$root/dist/linux"
    tar -czf "$payload" folder-player
)
{
    cat "$root/linux/installer/installer.sh"
    echo "__FOLDER_PLAYER_PAYLOAD_BELOW__"
    cat "$payload"
} > "$run"
chmod +x "$run"
rm -f "$payload"

echo
echo "Built:     $outdir/folder-player.so"
echo "Archive:   $root/dist/linux/folder-player-linux-x86_64.tar.gz"
echo "Installer: $run"
echo
echo "Install (repo):     sh linux/install_linux.sh"
echo "From archive:       tar -xzf dist/linux/folder-player-linux-x86_64.tar.gz && sh install.sh"
echo "From single file:   sh dist/linux/FolderPlayer-Setup-linux-x86_64.run"
