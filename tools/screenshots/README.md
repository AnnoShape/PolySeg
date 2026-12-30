# Documentation Screenshots

The images in `docs/screenshots/` are rendered by the real application from a public-domain
thermal photo of a cow (see [data/SOURCE.md](data/SOURCE.md)), so they contain no personal data
and can be regenerated after UI changes.

| File | Content |
|------|---------|
| `data/cow_infrared.jpg` | The source photo (464x640, false colours, public domain); credit and licence in [data/SOURCE.md](data/SOURCE.md) |
| `thermogram_from_image.py` | Checks the photo's SHA-256 and converts its colours back to an approximate 464x640 temperature matrix in °C (`cow.txt`); traces the example polygons (`cow`, two `hoof`) from temperature thresholds and writes `classes.txt` |
| `screenshots.cpp` | `PolySeg_screenshots`: creates a project in a temporary folder, imports the matrix with File > Import Data as Image (Iron palette, 14..38 °C), adds the labels and saves window grabs (isotherms every 2 °C) |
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

`docs/screenshots/trace-hoof.gif` is not made by these tools. It was recorded once from the same
project, with mouse events sent to the real canvas and the mouse pointer drawn into the frames,
because an offscreen window has none.
