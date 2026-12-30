# README Screenshots

The images in `docs/screenshots/` are rendered by the real application from synthetic data, so
they contain no personal or measured data and can be regenerated after UI changes.

| File | Content |
|------|---------|
| `make_thermogram.py` | Generates two 640x480 temperature matrices in °C (`hand_and_mug`, `legs`) from smooth analytic shapes with a fixed random seed, the example polygons traced from the shapes and `classes.txt` |
| `screenshots.cpp` | `PolySeg_screenshots`: creates a project in a temporary folder, imports the matrices with File > Import Data as Image (Iron and Body palettes), adds the labels and saves window grabs (isotherms every 1 °C) |
| `make_screenshots.sh` | Runs both and writes 256-colour PNGs to `docs/screenshots/` |

## Regenerating

Needs Python 3 with numpy and Pillow, and a build configured with the screenshot target (it is
off by default and not built in CI):

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DPOLYSEG_BUILD_SCREENSHOTS=ON \
  -DCMAKE_PREFIX_PATH=~/Qt/6.8.3/gcc_64
tools/screenshots/make_screenshots.sh build
```

The program runs on the `offscreen` Qt platform, so no display is needed. It points
`XDG_CONFIG_HOME` and the QSettings path at a temporary folder: your PolySeg settings, recent
projects and palettes are neither read nor changed. Window decorations are not part of the grabs;
modal dialogs are drawn centred over the dimmed main window.

The output is deterministic for a given build and font set. Check the images before committing
them; a missing font shows as empty boxes (the program asks for DejaVu Sans).
