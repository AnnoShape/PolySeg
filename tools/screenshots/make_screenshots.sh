#!/usr/bin/env bash
# Regenerates docs/screenshots/*.png from the cow thermogram in data/ (see README.md here).
#   tools/screenshots/make_screenshots.sh <build dir configured with -DPOLYSEG_BUILD_SCREENSHOTS=ON>
# Needs python3 with numpy and Pillow.
set -euo pipefail

if [ $# -ne 1 ]; then
  echo "usage: $0 <build dir>" >&2
  exit 2
fi
build_dir=$(realpath "$1")
source_dir=$(realpath "$(dirname "$0")/../..")
out_dir="$source_dir/docs/screenshots"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

cmake --build "$build_dir" --target PolySeg_screenshots
python3 "$source_dir/tools/screenshots/thermogram_from_image.py" "$work/data"
QT_QPA_PLATFORM=offscreen "$build_dir/PolySeg_screenshots" "$work/data" "$work/shots"

# 256-colour PNGs: a quarter of the size, no visible difference for these images.
mkdir -p "$out_dir"
python3 - "$work/shots" "$out_dir" <<'PY'
import os
import sys

from PIL import Image

src, dst = sys.argv[1], sys.argv[2]
for name in sorted(os.listdir(src)):
    image = Image.open(os.path.join(src, name)).convert("RGB")
    image = image.quantize(colors=256, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    image.save(os.path.join(dst, name), optimize=True)
    print(f"{name}: {os.path.getsize(os.path.join(dst, name)) // 1024} KiB")
PY
