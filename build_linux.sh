#!/bin/sh
# Native Linux build of Folder Player (requires OBS development files / libobs
# headers and Qt 6 development files installed on the system).
#
# Ubuntu/Debian example:
#   sudo apt install build-essential cmake ninja-build pkg-config libobs-dev qt6-base-dev
#
# The result includes the Qt dock panel.
#
# Usage:
#   sh build_linux.sh
#   sudo cmake --install build_x86_64   # optional: install to /usr
#   (cd build_x86_64 && cpack)          # optional: build a .deb

set -eu
cd "$(dirname "$0")"

cmake --preset ubuntu-x86_64
cmake --build --preset ubuntu-x86_64

echo
echo "Built: build_x86_64/folder-player.so"
