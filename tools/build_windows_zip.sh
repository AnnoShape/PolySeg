#!/usr/bin/env bash
# Builds PolySeg-<version>-win64.zip from a Release tree that was
# cross-compiled with cmake/mingw-w64-x86_64.cmake (used by the CI job
# release-windows; DEVELOPMENT.md, "Windows package").
#   tools/build_windows_zip.sh <build dir> <Qt win64_mingw prefix> <output dir>
# The zip holds one folder that runs from any place: PolySeg.exe, the Qt
# libraries and plugins, the compiler runtime, licenses, example plugins and
# palettes.
set -euo pipefail

if [ $# -ne 3 ]; then
  echo "usage: $0 <build dir> <Qt win64_mingw prefix> <output dir>" >&2
  exit 2
fi
build_dir=$(realpath "$1")
qt_prefix=$(realpath "$2")
mkdir -p "$3"
output_dir=$(realpath "$3")
source_dir=$(realpath "$(dirname "$0")/..")
triplet=x86_64-w64-mingw32

version=$(sed -n 's/^#define POLYSEG_VERSION "\(.*\)"$/\1/p' "$build_dir/generated/polyseg_version.h")
if [ -z "$version" ]; then
  echo "cannot read POLYSEG_VERSION from $build_dir/generated/polyseg_version.h" >&2
  exit 1
fi

name="PolySeg-$version-win64"
stage="$build_dir/windows-package"
app="$stage/$name"
rm -rf "$stage"
mkdir -p "$app"
cmake --install "$build_dir" --prefix "$app" --strip

# Qt plugins, in the folders next to the executable where Qt looks for them.
# Every image format is taken; qtiff.dll comes from the module qtimageformats.
qt_plugins=(
  platforms/qwindows.dll
  platforms/qoffscreen.dll
  styles/qmodernwindowsstyle.dll
  tls/qschannelbackend.dll
)
for plugin in "$qt_prefix"/plugins/imageformats/*.dll; do
  qt_plugins+=("imageformats/$(basename "$plugin")")
done
for plugin in "${qt_plugins[@]}"; do
  install -D -m 644 "$qt_prefix/plugins/$plugin" "$app/$plugin"
done
for required in imageformats/qtiff.dll imageformats/qjpeg.dll; do
  if [ ! -f "$app/$required" ]; then
    echo "$required is missing in $qt_prefix (Qt module qtimageformats installed?)" >&2
    exit 1
  fi
done

# The runtime of the compiler that built PolySeg.exe goes first: it is at least
# as new as the one Qt was built with (Qt ships its own copies in bin/).
runtime_dir=$(dirname "$("$triplet-g++-posix" -print-file-name=libstdc++-6.dll)")
python3 -I "$source_dir/tools/collect_dlls.py" "$app" \
  --from "$runtime_dir" --from "/usr/$triplet/lib" --from "$qt_prefix/bin"
# Ubuntu ships these with debug symbols (libstdc++ is 26 MB with, 2 MB without).
"$triplet-strip" --strip-unneeded "$app"/lib*.dll
# A second pass without sources proves that the folder is complete.
python3 -I "$source_dir/tools/collect_dlls.py" "$app"

# License texts of what the zip adds to the application.
licenses="$app/doc/licenses"
qt_version=$(basename "$(dirname "$qt_prefix")")
install -m 644 /usr/share/common-licenses/LGPL-3 "$licenses/Qt-LGPL-3.0.txt"
install -m 644 /usr/share/common-licenses/GPL-3 "$licenses/Qt-GPL-3.0.txt"
# Copyrights of the third-party code inside the Qt libraries (libtiff, ...).
for module in qtbase qtimageformats; do
  install -m 644 "$qt_prefix/sbom/$module-$qt_version.spdx" "$licenses/Qt-$module.spdx"
done
# GCC runtime (GPL-3.0 with the GCC Runtime Library Exception) and winpthreads.
install -m 644 /usr/share/doc/gcc-mingw-w64-base/copyright "$licenses/GCC-runtime-copyright.txt"
install -m 644 /usr/share/doc/mingw-w64-x86-64-dev/copyright "$licenses/mingw-w64-copyright.txt"
cat > "$licenses/Qt-NOTICE.txt" <<NOTICE
This folder contains the Qt ${qt_version} libraries (Qt6*.dll) and plugins
(imageformats, platforms, styles, tls), dynamically linked and used under the
GNU Lesser General Public License v3 (Qt-LGPL-3.0.txt, Qt-GPL-3.0.txt).
Copyright (C) The Qt Company Ltd. and other contributors.
Source code: https://download.qt.io/official_releases/qt/
You may replace the DLL files with compatible builds of Qt.

libstdc++-6.dll and libgcc_s_seh-1.dll belong to GCC (GPL-3.0 with the GCC
Runtime Library Exception, GCC-runtime-copyright.txt); libwinpthread-1.dll
belongs to mingw-w64 (mingw-w64-copyright.txt).
NOTICE

expected=(
  PolySeg.exe Qt6Core.dll Qt6Gui.dll Qt6Widgets.dll Qt6Network.dll
  libstdc++-6.dll libgcc_s_seh-1.dll libwinpthread-1.dll
  doc/LICENSE doc/NOTICE doc/THIRD-PARTY-LICENSES.md
  doc/licenses/spdlog-LICENSE.txt doc/licenses/fmt-LICENSE.txt
  examples/plugins/smp_plugin.py examples/plugins/detectron2_plugin.py
  examples/plugins/requirements/smp.txt palettes/iron.json
)
for file in "${expected[@]}"; do
  if [ ! -f "$app/$file" ]; then
    echo "missing in the package: $file" >&2
    exit 1
  fi
done

rm -f "$output_dir/$name.zip"
(cd "$stage" && zip -q -r -X "$output_dir/$name.zip" "$name")
ls -l "$output_dir/$name.zip"
