#!/usr/bin/env bash
# Checks that "cmake --install" put every file users and packagers rely on
# into the given prefix (docs/building.md).
#   tools/check_install.sh <install prefix>
set -euo pipefail

if [ $# -ne 1 ]; then
  echo "usage: $0 <install prefix>" >&2
  exit 2
fi
prefix=$1

expected=(
  bin/PolySeg
  share/applications/polyseg.desktop
  share/metainfo/io.gitlab.lustachowicz.PolySeg.metainfo.xml
  share/icons/hicolor/scalable/apps/polyseg.svg
  share/icons/hicolor/256x256/apps/polyseg.png
  share/doc/PolySeg/LICENSE
  share/doc/PolySeg/NOTICE
  share/doc/PolySeg/THIRD-PARTY-LICENSES.md
  share/doc/PolySeg/README.md
  share/doc/PolySeg/docs/README.md
  share/doc/PolySeg/licenses/spdlog-LICENSE.txt
  share/doc/PolySeg/licenses/fmt-LICENSE.txt
  share/PolySeg/examples/plugins/detectron2_plugin.py
  share/PolySeg/examples/plugins/smp_plugin.py
  share/PolySeg/examples/plugins/requirements/detectron2.txt
  share/PolySeg/examples/plugins/requirements/smp.txt
  share/PolySeg/palettes/iron.json
  share/PolySeg/palettes/rainbow.json
  share/PolySeg/palettes/body.json
)

missing=0
for file in "${expected[@]}"; do
  if [ ! -f "$prefix/$file" ]; then
    echo "missing: $prefix/$file" >&2
    missing=1
  fi
done

if [ ! -x "$prefix/bin/PolySeg" ]; then
  echo "not executable: $prefix/bin/PolySeg" >&2
  missing=1
fi

if [ "$missing" -ne 0 ]; then
  exit 1
fi

if command -v desktop-file-validate > /dev/null; then
  desktop-file-validate "$prefix/share/applications/polyseg.desktop"
else
  echo "desktop-file-validate not installed: .desktop validation skipped"
fi

if command -v appstreamcli > /dev/null; then
  # --no-net: the screenshot addresses are not opened, so a network problem
  # cannot fail the check.
  appstreamcli validate --no-net \
    "$prefix/share/metainfo/io.gitlab.lustachowicz.PolySeg.metainfo.xml"
else
  echo "appstreamcli not installed: AppStream validation skipped"
fi

echo "install check passed: ${#expected[@]} files in $prefix"
