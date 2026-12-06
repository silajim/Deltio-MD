#!/usr/bin/env bash
set -euo pipefail

if [[ $# != 2 ]]; then
    echo "Usage: bash packaging/appimage.sh <release-build-directory> <output-directory>" >&2
    exit 2
fi

source_dir=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
build_dir=$(cd "$1" && pwd)
mkdir -p "$2"
output_dir=$(cd "$2" && pwd)
deploy_tool=$(command -v "linuxdeploy-$(uname -m).AppImage")
work_dir=$(mktemp -d)
trap 'rm -rf -- "$work_dir"' EXIT

app_dir="$work_dir/AppDir"
cmake --install "$build_dir" --prefix "$app_dir/usr" --config Release

export APPIMAGE_EXTRACT_AND_RUN=1
export QML_SOURCES_PATHS="$source_dir/src/app/qml"
export QMAKE="${QMAKE:-$(command -v qmake6 || command -v qmake)}"
qt_libs=$("$QMAKE" -query QT_INSTALL_LIBS)
export LD_LIBRARY_PATH="$qt_libs${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export EXTRA_PLATFORM_PLUGINS="libqoffscreen.so${EXTRA_PLATFORM_PLUGINS:+;$EXTRA_PLATFORM_PLUGINS}"
cd "$output_dir"
"$deploy_tool" --appdir "$app_dir" --executable "$app_dir/usr/bin/deltio-md" \
    --desktop-file "$source_dir/packaging/org.mdedit.mdedit.desktop" \
    --icon-file "$source_dir/packaging/org.mdedit.mdedit.svg" \
    --plugin qt --output appimage
