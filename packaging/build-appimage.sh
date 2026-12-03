#!/usr/bin/env bash
# Builds a self-contained OmniView AppImage from an already configured and
# built CMake tree. Bundles Qt 5, its xcb and Wayland platform plugins, the
# SQLite driver and the image-format plugins.
#
# The desktop file and icon come from `cmake --install`.
#
# Usage: packaging/build-appimage.sh <build dir> <output file> [tools dir]
# The tools dir holds the linuxdeploy AppImages and defaults to ./appimage-tools;
# missing tools are downloaded there.
set -euo pipefail

build_dir=$(realpath "$1")
output=$(realpath -m "$2")
tools_dir=$(realpath -m "${3:-appimage-tools}")

mkdir -p "$tools_dir" "$(dirname "$output")"
base=https://github.com/linuxdeploy
for tool in linuxdeploy linuxdeploy-plugin-qt linuxdeploy-plugin-appimage; do
    file="$tools_dir/$tool-x86_64.AppImage"
    if [ ! -x "$file" ]; then
        curl -fsSL -o "$file" "$base/$tool/releases/download/continuous/$tool-x86_64.AppImage"
        chmod +x "$file"
    fi
done
export PATH="$tools_dir:$PATH"
# Run the tools without FUSE, which CI runners and containers often lack.
export APPIMAGE_EXTRACT_AND_RUN=1

appdir=$(mktemp -d)/AppDir
trap 'rm -rf "$(dirname "$appdir")"' EXIT
DESTDIR="$appdir" cmake --install "$build_dir" --prefix /usr

export QMAKE=${QMAKE:-$(command -v qmake || command -v qmake-qt5)}
export EXTRA_PLATFORM_PLUGINS="libqwayland-generic.so;libqwayland-egl.so"
export LDAI_OUTPUT="$output"
export LDAI_NO_APPSTREAM=1

linuxdeploy-x86_64.AppImage \
    --appdir "$appdir" \
    --executable "$appdir/usr/bin/omniview-cpp" \
    --desktop-file "$appdir/usr/share/applications/omniview.desktop" \
    --plugin qt \
    --output appimage

echo "Wrote $output"
