#!/usr/bin/env bash
# Builds PolySeg-<version>-x86_64.AppImage from a configured and built
# Release tree (used by the CI release job; DEVELOPMENT.md,
# "Cutting a release").
#   tools/build_appimage.sh <build dir> <Qt prefix> <output dir>
# Downloads pinned linuxdeploy tools into $LINUXDEPLOY_DIR (default
# <build dir>/linuxdeploy) unless they are already there.
set -euo pipefail

if [ $# -ne 3 ]; then
  echo "usage: $0 <build dir> <Qt prefix> <output dir>" >&2
  exit 2
fi
build_dir=$(realpath "$1")
qt_prefix=$(realpath "$2")
mkdir -p "$3"
output_dir=$(realpath "$3")
source_dir=$(realpath "$(dirname "$0")/..")

# Pinned releases; update the tag and checksum together.
LINUXDEPLOY_URL=https://github.com/linuxdeploy/linuxdeploy/releases/download/1-alpha-20251107-1/linuxdeploy-x86_64.AppImage
LINUXDEPLOY_SHA256=c20cd71e3a4e3b80c3483cef793cda3f4e990aca14014d23c544ca3ce1270b4d
PLUGIN_QT_URL=https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/1-alpha-20250213-1/linuxdeploy-plugin-qt-x86_64.AppImage
PLUGIN_QT_SHA256=15106be885c1c48a021198e7e1e9a48ce9d02a86dd0a1848f00bdbf3c1c92724

tools_dir=${LINUXDEPLOY_DIR:-$build_dir/linuxdeploy}
mkdir -p "$tools_dir"

fetch() {
  local url=$1 sha256=$2 file
  file="$tools_dir/$(basename "$url")"
  if [ ! -f "$file" ] || ! echo "$sha256  $file" | sha256sum --check --status; then
    curl -fsSL --retry 3 -o "$file.part" "$url"
    echo "$sha256  $file.part" | sha256sum --check --quiet
    mv "$file.part" "$file"
  fi
  chmod +x "$file"
}
fetch "$LINUXDEPLOY_URL" "$LINUXDEPLOY_SHA256"
fetch "$PLUGIN_QT_URL" "$PLUGIN_QT_SHA256"

version=$(sed -n 's/^#define POLYSEG_VERSION "\(.*\)"$/\1/p' "$build_dir/generated/polyseg_version.h")
if [ -z "$version" ]; then
  echo "cannot read POLYSEG_VERSION from $build_dir/generated/polyseg_version.h" >&2
  exit 1
fi

appdir="$build_dir/AppDir"
rm -rf "$appdir"
DESTDIR="$appdir" cmake --install "$build_dir" --prefix /usr

# Qt is LGPL-3.0 (with GPL-3.0 parts): ship the license texts and a notice
# with the bundled, dynamically linked Qt libraries.
licenses="$appdir/usr/share/doc/PolySeg/licenses"
for text in LGPL-3 GPL-3; do
  if [ ! -f "/usr/share/common-licenses/$text" ]; then
    echo "missing /usr/share/common-licenses/$text (package base-files)" >&2
    exit 1
  fi
done
cp /usr/share/common-licenses/LGPL-3 "$licenses/Qt-LGPL-3.0.txt"
cp /usr/share/common-licenses/GPL-3 "$licenses/Qt-GPL-3.0.txt"
qt_version=$(basename "$(dirname "$qt_prefix")")
cat > "$licenses/Qt-NOTICE.txt" <<NOTICE
This AppImage contains the Qt ${qt_version} libraries and plugins in usr/lib
and usr/plugins, dynamically linked and used under the GNU Lesser General
Public License v3 (Qt-LGPL-3.0.txt, Qt-GPL-3.0.txt).
Copyright (C) The Qt Company Ltd. and other contributors.
Source code: https://download.qt.io/official_releases/qt/
You may replace them with compatible builds: run the AppImage with
--appimage-extract, swap the libraries in squashfs-root/usr/lib and
start squashfs-root/AppRun.
NOTICE

export PATH="$tools_dir:$PATH"
export QMAKE="$qt_prefix/bin/qmake"
export LD_LIBRARY_PATH="$qt_prefix/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
# xcb is deployed by default; add offscreen (headless runs, CI smoke test)
# and Wayland when the Qt build has it. The "waylandcompositor" module
# deploys the wayland-shell/decoration/graphics plugins the Wayland
# client platform needs (no compositor library is bundled).
platform_plugins="libqoffscreen.so"
if [ -f "$qt_prefix/plugins/platforms/libqwayland-egl.so" ]; then
  platform_plugins="$platform_plugins;libqwayland-egl.so;libqwayland-generic.so"
  export EXTRA_QT_MODULES="waylandcompositor"
fi
export EXTRA_PLATFORM_PLUGINS="$platform_plugins"
export LINUXDEPLOY_OUTPUT_VERSION="$version"
# Containers have no FUSE: run the tool AppImages extracted.
export APPIMAGE_EXTRACT_AND_RUN=1

cd "$output_dir"
linuxdeploy-x86_64.AppImage \
  --appdir "$appdir" \
  --executable "$appdir/usr/bin/PolySeg" \
  --desktop-file "$appdir/usr/share/applications/polyseg.desktop" \
  --icon-file "$appdir/usr/share/icons/hicolor/256x256/apps/polyseg.png" \
  --plugin qt \
  --output appimage

# TIFF images need the plugin of the Qt Image Formats module.
if [ ! -f "$appdir/usr/plugins/imageformats/libqtiff.so" ]; then
  echo "libqtiff.so is not in the AppImage: install the Qt module qtimageformats" >&2
  exit 1
fi

ls -l "$output_dir/PolySeg-$version-x86_64.AppImage"
