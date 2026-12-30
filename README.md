# PolySeg

**Offline polygon annotation for radiometric thermal data, with pluggable AI detection and training**

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](https://opensource.org/licenses/MIT)
[![coverage](https://gitlab.com/lustachowicz/PolySeg/badges/master/coverage.svg)](https://gitlab.com/lustachowicz/PolySeg/-/commits/master)
[![pipeline](https://gitlab.com/lustachowicz/PolySeg/badges/master/pipeline.svg)](https://gitlab.com/lustachowicz/PolySeg/-/pipelines?ref=master)

PolySeg is a free (MIT) desktop editor for instance segmentation masks. It is built first for
radiometric thermal data: frames whose pixels are temperatures in °C, from different cameras and
resolutions. You draw and refine polygons, with tools that place the edges on real temperature
edges. The result is a normalized YOLO-seg label file per image. Ordinary PNG/JPG images work too.

PolySeg runs on-premises and fully offline. A project is a plain folder on your disk. PolySeg has
no cloud, account or sync features, and it does not depend on any other product.

![PolySeg main window, thermal image of a cow, hooves outlined](docs/screenshots/main-window.png)

---

## Table of Contents

1. [Overview](#overview)
2. [Thermal Data](#thermal-data)
3. [Key Features](#key-features)
4. [Status and Known Limitations](#status-and-known-limitations)
5. [Requirements](#requirements)
6. [Installing](#installing)
7. [Building from Source](#building-from-source)
8. [Projects](#projects)
9. [Usage Guide](#usage-guide)
10. [Edge Assist (Thermal Images)](#edge-assist-thermal-images)
11. [Application Settings](#application-settings)
12. [AI Plugin System](#ai-plugin-system)
13. [Batch Detection and Review](#batch-detection-and-review)
14. [Training](#training)
15. [Available Plugins](#available-plugins)
16. [Keyboard Shortcuts](#keyboard-shortcuts)
17. [Annotation Format](#annotation-format)
18. [Troubleshooting](#troubleshooting)
19. [Extensions: AnnoCeller and AnnoVault (commercial)](#extensions-annoceller-and-annovault-commercial)
20. [License](#license)
21. [Contributing and Support](#contributing-and-support)
22. [AI-Assisted Development](#ai-assisted-development)

---

## Overview

### What PolySeg Does

- **Manual annotation**: draw polygon masks, several objects and classes per image, with undo/redo.
- **Thermal-aware editing**: isotherms, snapping to temperature edges, livewire tracing and
  polygon fitting, all computed from the °C matrix of the frame.
- **Temperature statistics**: T_min, T_max, T_mean, standard deviation and delta-T against a
  background ring, per polygon.
- **AI-assisted annotation**: any detector runs as an external plugin. Its results are stored
  as pending proposals that a person reviews and approves before they count as labels.
- **Training from the editor**: PolySeg writes the split lists and `data.yaml` and starts the
  training command of the plugin.
- **Dataset export**: normalized polygons (YOLO-seg), normalized bounding boxes (YOLO detection)
  or COCO JSON.
- **Label import**: polygons from COCO JSON, YOLO segmentation and LabelMe datasets.

### Who It Is For

- Teams who build segmentation datasets from thermal cameras, for example in medical thermography
  or industrial inspection, and who need masks that follow real temperature edges.
- ML engineers and researchers who need a local, scriptable annotation tool that keeps its data in
  plain files and runs on machines without network access.
- Anyone who annotates ordinary images with polygons and wants pluggable AI pre-annotation.

### Design Principles

- **Local and offline.** PolySeg reads and writes only the project folder (plus per-user settings).
  It needs no server and no network connection.
- **Plain files.** Labels are text files with one polygon per line. Project settings are JSON.
  Any tool can read them, and any file sync or backup tool can copy the project folder.
- **No lock-in for AI.** PolySeg does not link to any AI framework. Plugins are separate programs
  that talk JSON over stdin/stdout.

### Screenshots

The screenshots show a real thermal photo of a cow with foot-and-mouth disease, whose hooves are
inflamed. The photo has no temperature scale, so its colours were converted back to an approximate
temperature matrix in °C for illustration; the values are not measurements. The screenshots are
rendered by the application itself and can be regenerated with the tools in
[tools/screenshots/](tools/screenshots/README.md).

Thermal image: cow with foot-and-mouth disease, USDA Agricultural Research Service (photo: Craig
Packer), public domain, via
[Wikimedia Commons](https://commons.wikimedia.org/wiki/File:Infrared_image_of_a_cow_with_with_foot-and-mouth_disease.jpg);
temperatures reconstructed from the colours for illustration.

**Import Data as Image** with the Iron palette over 14..38 °C: the temperature matrix of the cow
becomes the image to annotate ([Import Data as Image](#import-data-as-image)).

![Import Data as Image dialog, cow matrix, Iron palette](docs/screenshots/import-dialog.png)

**Temperature statistics** of the cow and its two hooves, computed from the matrix, not from the
colours: the hooves are warmer than the cow on average and stand out most against their background
ring ([Edge Assist](#edge-assist-thermal-images)).

![Temperature Statistics of the cow and hooves](docs/screenshots/temperature-statistics.png)

**Isotherms** every 2 °C over the legs and hooves of the cow (zoom 200%), with the hot hooves
outlined as their own class.

![Isotherms over the legs and hooves of the cow](docs/screenshots/isotherms.png)

---

## Thermal Data

Thermal data is the primary input of PolySeg. A radiometric frame holds one temperature per pixel.
PolySeg uses it in two places: as the image you annotate, and as the temperature field behind
Edge Assist, temperature statistics and the thermal detection plugins.

### Supported Temperature Files

PolySeg is used with frames from different cameras and resolutions, for example:

| Camera export | Size | Layout |
|---------------|------|--------|
| TXT matrix | 320x240 | First line `320 240`, then one row of values per line, space separated, decimal comma (`22,7`) |
| ASC export | 640x480 | Header lines (for example a `[Settings]` block), then tab separated values with decimal comma |

The temperature parser used by Edge Assist, temperature statistics and the thermal plugins
accepts whitespace, tab, `;` or `,` separators, decimal comma or decimal point, free-text header
lines, an optional `width height` header row and a leading row-index column. It decides per file
whether `,` is a decimal separator or a value separator.

### How Temperature Data Reaches a Project

There are three ways to work with thermal frames today:

1. **Camera image plus matrix.** Put the camera image (for example the palette BMP or PNG) into
   the project with **File > Import Images**, and keep the temperature file with the same base
   name next to it. PolySeg looks for `<image base name>.txt` or `.asc` (upper-case variants too) in:
   1. the folder set in *Edge Assist Settings > Temperature folder* (optional),
   2. the image folder (`<project>/images/`),
   3. `<project>/thermal/` and `<project>/temperature/`.
2. **Render the matrix as an image.** **File > Import Data as Image** converts one or many
   temperature files into grayscale or palette-coloured PNGs
   (`images/metadata_<name>_<W>x<H>.png`) with a configurable value range, out-of-range
   handling and optional crop, and copies each source to
   `<project>/thermal/` (see [Import Data as Image](#import-data-as-image)). For such images the
   original `<name>` is looked up in the folders above, so the matrix stays the source of the
   temperatures.
3. **Annotate the matrix directly.** Put the TXT files into `images/` (**File > Import Images** or
   by hand). Each one is listed as an image, rendered in memory in grey levels when it is shown, and
   is its own temperature source; no PNG is added to `images/` and the labels go to
   `labels/<name>.txt` (see [Raw Data Files](#raw-data-files)).

If no matrix is found, or its size does not match the image, Edge Assist maps the grey level back
to a temperature linearly (grey 0..255 -> 10..35 °C by default, configurable). The status bar
shows which source is used. This fallback is used only for grey images (R = G = B in every
sampled pixel, small JPEG noise allowed): in a colour image, such as a camera palette BMP or an
import with a palette, brightness does not follow the temperature and would produce false edges.
For a colour image without a matrix Edge Assist stays off (no isotherms, snapping or livewire),
the status bar says so once per image, and temperature statistics are not available.

### Import Data as Image

**File > Import Data as Image** turns numeric matrices (camera TXT exports, `.dat`, `.meta`) into
images to annotate, greyscale or coloured with a [thermal palette](#thermal-palettes). Select one
file or a whole sequence:

1. The file starts with a `width height` line, followed by `height` rows of `width`
   values separated by spaces or tabs. A decimal comma (`36,5`) is accepted. ASC exports
   with a text header are read as well: an ESRI ASCII grid header (`ncols`, `nrows`,
   `xllcorner`, ..., `NODATA_value`) or a `[Settings]` block (any first line starting with
   `[`). These are read with the parser Edge Assist uses (`;`, tab or `,` separators,
   decimal comma), so the image and the temperatures agree; NODATA cells (`-9999` or below
   `-1e30`) take the value of the nearest valid cell. Other first lines are not accepted.
2. One settings dialog (temperature range mapped to black..white, out-of-range handling, colour
   palette, automatic range, optional data crop) is shown for the first file. With **Use these
   settings for all files** (default) it applies to the whole selection; turned off, the dialog
   opens for every file, starting from the previous file's settings (the crop only when it fits
   that file), and Cancel there stops the import.
3. A progress dialog shows the current file; **Cancel** stops before the next file.
4. One summary lists how many files were imported, skipped and failed, with the reason for each
   file under *Show Details*.

For every file PolySeg writes `images/metadata_<name>_<W>x<H>.png` and, unless
**Copy the temperature files into the project** is turned off, copies the source to
`thermal/<name>.txt` (`.asc` for ASC files). `<name>` is the folder prefix of
[Import Path Prefix](#import-path-prefix), exactly as *Import Images* builds it,
followed by the file name without its last extension: `frame.0001.txt` and `frame.0002.txt`
stay separate, and with a base path set so do `cam1/frame.txt` and `cam2/frame.txt`
(`cam1_frame`, `cam2_frame`). Without a base path the plain `frame` is used; if another file
already holds it, the second one gets the whole folder path (`home_user_cam2_frame`). A name
holds the same file when its `thermal/` copy has the same content (else: when its image has the
same pixels; so without a copy, new render settings count as another file); then the image is
skipped (or replaced). When both names hold other files the import fails for that file, unless
Replace is on (the folder path name is replaced).
An image imported before this naming (no prefix, `metadata_frame_<W>x<H>.png`) is treated as
the image of that file: it is skipped (or replaced) under its old name and its temperature
copy keeps the old name too, so importing again never creates a second image. Edge Assist and
the thermal plugins find the copy there, also after the project folder is moved or synced to another machine. With a data crop the copy
holds the cropped matrix, so it matches the image (for a file with a text header it is written
as a `width height` matrix of the parsed values).

- An image that is already in the project is skipped, unless **Replace images already in the
  project** is on (labels are kept: the name contains the size, so they still fit). A skipped
  image whose `thermal/` copy is missing gets the copy (with the data crop of the current
  settings) and is listed with the note "temperature copy added"; the image is not touched.
- With Replace on, the image that is shown is reloaded when the import rewrote it; otherwise
  the first imported image is shown after the import.
- With the copy turned off, an older copy in `thermal/` stays and Edge Assist keeps using it;
  the summary lists such files under *Notes*.
- A different file already in `thermal/` under the same name is not overwritten (the file
  fails) unless replace is on; two selected files that map to the same name (same folder prefix
  and name) never overwrite each other: the second one fails.
- The project crop is applied to each image; a file whose image the crop does not fit fails.
- Without an open project only one file can be imported; it is shown directly (rendered to
  the temporary folder).

#### Thermal Palettes

The *Colours* group of the import dialog (see the [screenshot](#screenshots)) chooses how
temperatures become pixels:

- **None (greyscale)** (default): the range minimum is black, the maximum white, values outside
  follow *Out-of-range handling*. The output is the same 8-bit greyscale PNG as before palettes
  existed.
- **A palette**: the output is an RGB PNG. The palette's own `below` / `above` settings replace
  *Out-of-range handling*.
- **Automatic range**: instead of the minimum and maximum typed in, each file uses the 1st and
  99th percentile of its own values (after the data crop), so a few hot or cold pixels do not
  flatten the contrast.

The copy in `thermal/` always holds the raw temperatures, so Edge Assist and the statistics of a
coloured import use the matrix, not the colours. The last palette chosen is remembered (by name)
for the next import.

Palettes are JSON files, one palette per file, read from these folders in this order; a palette
with the same name (case-insensitive) as an earlier one replaces it:

1. built-in: `iron.json`, `rainbow.json` and `body.json`, compiled into PolySeg; `cmake
   --install` also copies them to `share/PolySeg/palettes/` as templates;
2. your own: `~/.config/PolySeg/palettes/` (the configuration folder of the platform);
3. the project: `<project>/palettes/` (shared with everyone who opens the project).

**Open Folder** in the dialog opens the project's folder (your own without a project) and
**Reload** reads the files again. A file with an error is skipped; the dialog lists it in red
with the file and the field, for example `body.json: stops[2].color: expected a colour
"#RRGGBB"`, and the log repeats it.

Example (the built-in `body.json`): skin temperatures 28..38 °C in colour, colder background
black, warmer white.

```json
{
  "name": "Body",
  "description": "Skin temperatures 28 to 38 C; colder cells (background) are black, warmer white.",
  "mode": "absolute",
  "stops": [
    {"temperature": 28.0, "color": "#200040"},
    {"temperature": 30.0, "color": "#4000A0"},
    {"temperature": 32.0, "color": "#C00080"},
    {"temperature": 34.0, "color": "#FF4000"},
    {"temperature": 36.0, "color": "#FFC000"},
    {"temperature": 38.0, "color": "#FFFFC0"}
  ],
  "min_temperature": 28.0,
  "below": {"color": "#000000"},
  "above": {"color": "#FFFFFF"},
  "nodata": "#000000"
}
```

| Key | Required | Meaning |
|---|---|---|
| `name` | yes | Name shown in the dialog (with its origin: built-in, user, project) |
| `mode` | yes | `relative`: stops have a `position` from 0 (range minimum) to 1 (range maximum) of the import's data range. `absolute`: stops have a `temperature` in °C and the data range is not used |
| `stops` | yes | At least 2 `{"position" or "temperature": number, "color": "#RRGGBB"}`, strictly increasing; colours are interpolated linearly in RGB |
| `below` | no | Colour of values under the first stop: `"clamp"` (default, the first stop's colour) or `{"color": "#RRGGBB"}` |
| `above` | no | The same for values over the last stop |
| `min_temperature` | no | Values below this temperature (°C) get the `below` colour, also in relative mode: masks a cold background |
| `max_temperature` | no | Values above this temperature (°C) get the `above` colour |
| `nodata` | no | Colour of cells that are not finite numbers (`nan`, `inf`); default black |
| `description` | no | Free text shown in the dialog |

Unknown keys are errors, so a typo (`"bellow"`) is reported instead of ignored.

---

## Key Features

- **Polygon editing**: click to add vertices, drag to move, `Ctrl+Click` to insert or delete a
  vertex, `Ctrl+Shift+Click` to move the nearest vertex to the cursor.
- **Multiple objects and classes** per image, color-coded; quick class switching with `Tab`,
  `Shift+Tab` and number keys `1`-`9`; `Ctrl+1`-`Ctrl+9` moves the selected polygon to a class.
- **Class guidelines**: a description and example images per class, shown with `F2` while you
  annotate.
- **Undo/redo** (50 steps) and copy/paste of polygons between images.
- **Auto-save**: labels are written atomically after each change; there is no separate save
  interval.
- **Review workflow**: AI proposals live in `.meta` files until a person approves them into
  `.txt` labels; an image can be approved as "reviewed, empty" (empty label file).
- **Edge Assist** for thermal frames: isotherms, snap to thermal edge, livewire, fit polygon to
  edges with preview, temperature statistics with optional CSV next to the labels.
- **Show Edges / Snap to Edges** for any image: an edge map (Canny, or Laplacian of Gaussian),
  computed on the temperatures of a thermal frame or on the grey levels, shown as an overlay
  and used as a snap target.
- **View tools**: zoom to cursor, fit to window, pan, hide polygons, fill with adjustable
  opacity, outlines only, current class only.
- **Universal AI plugins**: one-shot or persistent serve mode, background batch detection with
  cancel, per-project plugin trust (the command is approved before it runs).
- **Train/val/test splits**: deterministic assignment per image, live statistics, model version
  list.
- **Dataset export**: YOLO-seg polygons, YOLO bounding boxes or COCO JSON (split-aware).
- **Label import**: COCO JSON (polygons and RLE masks), YOLO segmentation and LabelMe, with a
  class mapping dialog (see [Label Import](#label-import)).
- **Customizable shortcuts**.

---

## Status and Known Limitations

PolySeg is in active development. The open work is tracked on the project's task board; the main
user-visible gaps are:

| Area | Current behaviour | Planned |
|------|-------------------|---------|
| Model Versions > Compare Models | Disabled; model comparison does not run detections yet | Yes |
| Platforms | Linux (Ubuntu) is the supported platform | Windows and macOS are proposals, not planned |

Recently fixed: Import Data as Image reads ASC exports with header lines (ESRI grid or a
`[Settings]` block) and can colour the image with a [thermal palette](#thermal-palettes). The class
of a drawn polygon can be changed (`Ctrl+1`-`Ctrl+9`, `Shift+C`). **Reject
& Clear** applies only to AI detections under review and always asks first; label lines that PolySeg
cannot read are reported and the file is backed up to `<name>.txt.bak` before it is rewritten.
Help > Keyboard Shortcuts is generated from the menus and shows the keys you changed. The "Auto-Save
Settings" and "Custom Folder Paths" groups, which had no effect, were removed from Project Settings:
labels are saved after every change, and the folders are always `images/` and `labels/`. A project
folder copied or moved to another path keeps working: model and plugin paths inside it are stored
relative to the project, and files that are missing are listed once when the project opens. Label
and project files changed by other tools are detected before PolySeg overwrites them, and
**File > Refresh Project** (`F5`) reloads the project from disk. **File > Remove Image from
Project** moves the shown image with its label, `.meta` and statistics files to
`.trash/<timestamp>/` in the project folder. Removing a class that still has polygons asks whether
to reassign them to another class or delete them; ids that no class has are shown as
`unknown class <id>` in the status bar and the project statistics.

---

## Requirements

### System

| Component | Requirement |
|-----------|-------------|
| Operating system | Linux, tested on Ubuntu 24.04 (x86_64) |
| RAM | 4 GB minimum, 8 GB recommended |
| Disk | About 100 MB for the application, plus your data |
| Display | 1280x720 or more |

Other platforms may build from source but are not supported or tested.

### AppImage

The [AppImage](#appimage-ubuntu-and-other-x86_64-linux) brings its own Qt, so nothing has to be
built or installed. The computer needs:

| Component | Requirement |
|-----------|-------------|
| Processor | 64-bit x86 (`x86_64`, also called amd64); ARM computers are not supported |
| Distribution | Ubuntu 22.04 LTS or 24.04 LTS (supported). The AppImage is built on Ubuntu 22.04, so other distributions with glibc 2.35 or newer (`ldd --version` prints it) usually work but are not tested |
| Desktop | An X11 or Wayland session. Graphics driver (OpenGL/EGL), fontconfig and the core X11 libraries come from the system, as for every AppImage; a desktop installation has them |
| FUSE | `fusermount3` or `fusermount`, used to mount the AppImage; Ubuntu desktops have it. `libfuse2` is not needed. Without FUSE (containers, some minimal systems) start it with `--appimage-extract-and-run` |
| User | A normal user account: PolySeg refuses to run as root (see [Running as root](#running-as-root)) |
| RAM, disk, display | As in [System](#system) above |
| Python | Not needed for annotation, import, Edge Assist or export; only for [AI plugins](#ai-plugins-optional) |

### Build

- C++17 compiler (GCC or Clang)
- CMake 3.20 or later
- Qt 6.8 or later (Core, Gui, Widgets, Network, Concurrent)
- Git (googletest is a submodule; spdlog is downloaded by CMake at configure time, so the first
  configure needs network access unless you follow [Offline Build](#offline-build))

### AI Plugins (optional)

- Python 3.8 or later, or any other runtime your plugin needs
- An AI framework of your choice (PyTorch, TensorFlow, ONNX Runtime, ...)
- Native Python, virtualenv, conda or Docker

## Installing

### AppImage (Ubuntu and other x86_64 Linux)

An AppImage is a single file that contains PolySeg and the Qt libraries it needs. It is not
installed with a package manager: you download it, make it executable and start it. Check the
[AppImage requirements](#appimage) first.

#### 1. Download

Each release tag `vX.Y.Z` produces `PolySeg-X.Y.Z-x86_64.AppImage` and a checksum file
`PolySeg-X.Y.Z-x86_64.AppImage.sha256`. They are the artifacts of the `release-appimage` job of the
tag's pipeline on GitLab:

1. Open [gitlab.com/lustachowicz/PolySeg](https://gitlab.com/lustachowicz/PolySeg), then
   **Build > Pipelines**, and filter by the tag (for example `v1.0.0`).
2. Open the pipeline, then the `release-appimage` job, and click **Download** under *Job
   artifacts*. The archive `PolySeg-vX.Y.Z-x86_64.zip` holds both files in a `release/` folder.
3. Unpack it, for example into `~/Downloads`:

   ```bash
   cd ~/Downloads
   unzip PolySeg-vX.Y.Z-x86_64.zip
   cd release
   ```

If the project has no release tag yet, there is no AppImage to download: [build from
source](#building-from-source) instead.

#### 2. Verify and start

```bash
sha256sum -c PolySeg-X.Y.Z-x86_64.AppImage.sha256   # must print "OK"
chmod +x PolySeg-X.Y.Z-x86_64.AppImage              # allow it to run
./PolySeg-X.Y.Z-x86_64.AppImage --version           # prints "PolySeg X.Y.Z"
./PolySeg-X.Y.Z-x86_64.AppImage                     # starts the application
```

Do not run a file whose checksum fails: download it again. Instead of `chmod`, a file manager
works too (right click > *Properties* > *Permissions* > *Allow executing file as program*); after
that a double click starts PolySeg.

#### 3. Add it to the application menu (optional)

The AppImage runs from any folder. To start it from the desktop menu like an installed
application, give it a fixed place and a desktop entry:

```bash
mkdir -p ~/Applications ~/.local/share/applications ~/.local/share/icons/hicolor/256x256/apps
mv PolySeg-X.Y.Z-x86_64.AppImage ~/Applications/PolySeg.AppImage

# The icon, from inside the AppImage (unpacked into a temporary folder)
tmp=$(mktemp -d)
(cd "$tmp" && ~/Applications/PolySeg.AppImage --appimage-extract 'usr/share/icons/*' > /dev/null)
cp "$tmp/squashfs-root/usr/share/icons/hicolor/256x256/apps/polyseg.png" \
  ~/.local/share/icons/hicolor/256x256/apps/
rm -rf "$tmp"

cat > ~/.local/share/applications/polyseg.desktop <<DESKTOP
[Desktop Entry]
Type=Application
Name=PolySeg
Comment=Offline polygon annotation for instance segmentation datasets
Exec=$HOME/Applications/PolySeg.AppImage
Icon=$HOME/.local/share/icons/hicolor/256x256/apps/polyseg.png
Terminal=false
Categories=Graphics;2DGraphics;ImageProcessing;
StartupWMClass=PolySeg
DESKTOP
```

PolySeg appears in the menu after the next login, or at once on most desktops. Renaming the file
to `PolySeg.AppImage` keeps the entry valid across updates. To start it from a terminal as
`polyseg`, link it into a folder on your `PATH`:
`ln -s ~/Applications/PolySeg.AppImage ~/.local/bin/polyseg`.

[AppImageLauncher](https://github.com/TheAssassin/AppImageLauncher), if you use it, does the same
when you open the AppImage for the first time.

#### 4. Update

Download the new version, verify it and replace the old file (keep the name
`~/Applications/PolySeg.AppImage` if you created the desktop entry above):

```bash
chmod +x PolySeg-X.Y.Z-x86_64.AppImage
mv PolySeg-X.Y.Z-x86_64.AppImage ~/Applications/PolySeg.AppImage
```

Projects and settings are not stored in the AppImage, so they stay as they are.

#### 5. Uninstall

```bash
rm -f ~/Applications/PolySeg.AppImage ~/.local/bin/polyseg
rm -f ~/.local/share/applications/polyseg.desktop
rm -f ~/.local/share/icons/hicolor/256x256/apps/polyseg.png
```

Your settings (recent projects, shortcuts, view and Edge Assist display options, trusted plugin
commands) are in `~/.config/PolySeg/PolySeg.conf`, your own palettes in
`~/.config/PolySeg/palettes/`; delete `~/.config/PolySeg` to remove them too. Projects are plain
folders wherever you created them; uninstalling never touches them, and a Python environment
created by the plugin wizard lives in its project (`.venv`).

#### Troubleshooting the AppImage

- **Nothing happens on double click.** Start it from a terminal (`./PolySeg-X.Y.Z-x86_64.AppImage`):
  PolySeg writes its log there. Check that the file is executable (`chmod +x`).
- **Error about FUSE, `fusermount` or `libfuse`.** Install FUSE (`sudo apt install fuse3`), or start
  it without mounting: `./PolySeg-X.Y.Z-x86_64.AppImage --appimage-extract-and-run`.
- **`Could not load the Qt platform plugin "xcb"` (or "wayland").** Choose the other display
  protocol: `QT_QPA_PLATFORM=xcb ./PolySeg-X.Y.Z-x86_64.AppImage` (X11, also under XWayland) or
  `QT_QPA_PLATFORM=wayland ...`. `QT_DEBUG_PLUGINS=1` in front of the command prints which system
  library is missing; install it with `apt`.
- **`version 'GLIBC_2.35' not found`.** The distribution is older than Ubuntu 22.04; use a newer
  one or [build from source](#building-from-source).
- **"PolySeg must not be run as root".** Start it as your normal user, not with `sudo`.
- **AI plugin does not start.** Plugins run with the Python of your system or project, not from the
  AppImage; see [AI plugin does not run](#ai-plugin-does-not-run). The example plugins are inside
  the AppImage under `usr/share/PolySeg/examples/plugins` (`--appimage-extract` unpacks them).

Qt is included as shared libraries under the LGPL v3: the license texts and a notice are in
`usr/share/doc/PolySeg/licenses` inside the AppImage, and the libraries can be replaced after
`--appimage-extract` (see [THIRD-PARTY-LICENSES.md](THIRD-PARTY-LICENSES.md)).

### Installing a source build

After [building from source](#building-from-source), `cmake --install` copies the application
to a prefix in the standard layout:

```bash
cmake --install build --prefix ~/.local     # or: sudo cmake --install build (prefix /usr/local)
```

| Installed to | Content |
|--------------|---------|
| `bin/PolySeg` | the application |
| `share/applications/polyseg.desktop` | desktop entry |
| `share/icons/hicolor/{scalable,256x256}/apps/` | application icon |
| `share/doc/PolySeg/` | LICENSE, NOTICE, THIRD-PARTY-LICENSES.md, README.md, `licenses/` (spdlog, {fmt}) |
| `share/PolySeg/examples/plugins/` | example plugins, `requirements/`, `thermal/` configurations |

The installed binary uses the Qt it was built against (it is not bundled); `PolySeg --version`
prints the version.

---

## Building from Source

### Ubuntu Packages

These are the packages the CI job (`.gitlab-ci.yml`, Ubuntu 24.04) installs, without the
CI-only tools:

```bash
sudo apt-get install build-essential cmake git ca-certificates python3 python3-venv \
  libgl1-mesa-dev libopengl-dev libegl1 libxkbcommon-dev \
  libfontconfig1 libfreetype6 libglib2.0-0 libdbus-1-3
```

`libgl1-mesa-dev` and `libopengl-dev` provide the OpenGL development libraries (`libGL.so`,
`libOpenGL.so`) that Qt Gui/Widgets link against; without them the application does not link.
Optional: `lcov` for the coverage report, `libspdlog-dev` for an offline build (see below).

Qt 6.8+ is usually newer than the distribution packages. Install it with the
[Qt Online Installer](https://www.qt.io/download) (Qt 6.8.3 LTS, Desktop gcc 64-bit) or with
`aqtinstall`.

### Build

```bash
git clone --recursive https://gitlab.com/lustachowicz/PolySeg.git
cd PolySeg
# If you cloned without --recursive:
git submodule update --init external/googletest

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH=~/Qt/6.8.3/gcc_64
cmake --build build -j$(nproc)

./build/PolySeg
```

### Build Options

| Option | Default | Effect |
|--------|---------|--------|
| `POLYSEG_BUILD_TESTS` | `ON` | Build the unit tests. `OFF` builds only the application and does not need the googletest submodule. |
| `POLYSEG_USE_SYSTEM_SPDLOG` | `OFF` | `ON`: use an installed spdlog (1.9+, `find_package(spdlog CONFIG)`) when one is found. Otherwise the pinned spdlog v1.15.3 is downloaded with FetchContent. |
| `ENABLE_COVERAGE` | `OFF` | Instrument the build and add the `coverage` target (needs tests and `lcov`). |
| `POLYSEG_BUILD_SCREENSHOTS` | `OFF` | Build `PolySeg_screenshots`, which renders the README screenshots ([tools/screenshots/](tools/screenshots/README.md)). |

### Offline Build

Configuring downloads spdlog from GitHub by default. On a machine without network access, either:

- install spdlog (`sudo apt-get install libspdlog-dev`) and configure with
  `-DPOLYSEG_USE_SYSTEM_SPDLOG=ON`, or
- copy an spdlog v1.15.3 source tree to the machine and point CMake at it:

```bash
git clone --branch v1.15.3 --depth 1 https://github.com/gabime/spdlog.git   # on a connected machine
cmake -S . -B build -DFETCHCONTENT_SOURCE_DIR_SPDLOG=/path/to/spdlog
```

For googletest, clone with `--recursive` while online, or configure with
`-DPOLYSEG_BUILD_TESTS=OFF`. Release packages are built with the downloaded spdlog v1.15.3, whose
license files `cmake --install` copies; an installed spdlog is covered by its distribution package.

### Tests

The tests need the googletest submodule (see Build above); configuring with tests on and
the submodule missing stops with an error that names the fix.

```bash
cd build
ctest --output-on-failure
```

The suites (GoogleTest) cover the label store and parser, dataset export and import, segcore geometry,
edgefit (temperature files, isotherms, livewire, statistics), the polygon canvas, the plugin
manager and serve protocol, project configuration, settings tabs and dialogs.

Code style (`tools/check_format.sh` checks the formatting of changed lines, as CI does), static
analysis, the coverage ratchet and commit conventions are described in
[DEVELOPMENT.md](DEVELOPMENT.md).

### Running as root

On Linux PolySeg refuses to start as root, because plugins would run with full system rights.
CI containers that can only run as root may set `POLYSEG_ALLOW_ROOT=1`.

---

## Projects

### Creating and Opening

- **File > New Project** (`Ctrl+N`) creates a new folder `<name>/` with `<name>.polyseg`,
  `images/`, `labels/` and `models/`.
- **File > Open Project** (`Ctrl+Shift+O`) opens a `.polyseg` file. The project file must be named
  after its folder (`MyProject/MyProject.polyseg`).
- **File > Import Images** (`Ctrl+Shift+A`) copies images into `images/` (optionally with a crop
  and a filename prefix, see [Import/Export Settings](#importexport-settings-tab)). You can also
  copy files into `images/` yourself.

### Project Structure

```
MyProject/
├── MyProject.polyseg            # Project configuration (JSON)
├── images/                      # Images (jpg, jpeg, png, bmp by default) and raw thermal TXT files
├── labels/
│   ├── image_001.txt            # Approved labels (used for training and export)
│   ├── image_002.meta           # Pending AI detections (review required)
│   └── image_001.stats.csv      # Optional temperature statistics per polygon
├── thermal/                     # Optional: temperature matrices (<image base name>.txt/.asc), copied by Import Data as Image
├── guidelines/                  # Example images of class guidelines
├── splits/                      # train.txt, val.txt, test.txt (when splits are enabled)
├── rendered/                    # PNGs of raw data files made for AI plugins; can be deleted
├── data.yaml                    # Written before training
└── models/                      # Trained model files
```

`thermal/` (or `temperature/`) and `guidelines/` exist only if you use them. Images with the same
base name (`a.png` and `a.jpg`) share one label file; avoid such names.

**File > Open Project** takes the project folder; its project file may have any name, so a
renamed or copied folder (`MyProject_v2/MyProject.polyseg`) still opens. When a folder holds
several `*.polyseg` files, PolySeg asks which one to open. **File > Open Project File** opens a
`.polyseg` file directly. If a project cannot be loaded, the message names the file and the reason
(for invalid JSON: line, column and offset).

Keys of the project file that this version does not know (written by a newer PolySeg or another
tool) are kept when the project is saved. A project whose `version` has a newer major number
opens only after a warning, and its version is written back unchanged.

The project folder is plain files, so other programs (sync or backup tools, git, scripts) may
change it while PolySeg is open. Before PolySeg writes the label file of the shown image or the
project file, it checks that the file on disk is still the one it loaded or last wrote. If not, it
asks: for a label file **Reload from Disk** or **Keep Mine**, for the project file **Overwrite** or
**Cancel**. The version that is not kept is copied next to the file as `<file>.bak` (or `.bak.1`,
`.bak.2`, ...); nothing is overwritten silently. **File > Refresh Project** (F5, configurable)
saves pending edits of the shown image, then re-reads the project file, rescans `images/` and
reloads the shown image's labels; an image removed on disk leaves the list.

---

## Usage Guide

### Manual Annotation

1. Create or open a project and add images.
2. Select a class (`Tab`, `Shift+Tab`, `1`-`9`). Classes are edited in **File > Project Settings**.
3. Click to add vertices around the object; press `Enter` (or right click) to finish the polygon.
4. Adjust: drag vertices, `Ctrl+Click` to insert or delete, `Del` to delete the selected polygon.
5. Move between images with `Left`/`Right`, `Home`/`End`, or `Ctrl+L` / `Ctrl+Shift+L` for the
   next/previous image without a label file.

Labels are saved automatically after each change; `Ctrl+S` saves explicitly.

To fix the class of a drawn polygon, click it to select it, then press `Ctrl+1`-`Ctrl+9` to move it
to that class (which also becomes the class for drawing), or `Shift+C` (**Edit > Change Class of
Selected**) to move it to the current class. Plain `1`-`9` and `Tab` only choose the class of the
next polygon, also while a polygon is selected. The change is one undo step and is auto-saved.

The **Images** panel (View > Images) lists the project's images with a color marker per state
(gray untouched, orange AI detections to review, blue reviewed with no objects, green annotated)
and filters by state and by name; clicking an image opens it. `Ctrl+J` goes to an image by number
or file name. A project reopens at the image shown last.

### Thermal Annotation

1. Make the temperature files available as described in [Thermal Data](#thermal-data).
2. Turn on isotherms (`Ctrl+I`) to see the temperature structure and read the temperature under
   the cursor in the status bar.
3. Draw with snapping (`Ctrl+G`) or livewire (`Ctrl+W`) so vertices land on thermal edges, or draw
   roughly and use **Fit Selected Polygon to Edges** (`Ctrl+Shift+F`).
4. Open **Edge Assist > Temperature Statistics** to check the result per polygon.

### AI-Assisted Annotation

**Single image:**
1. Configure a plugin (**AI Tools > Plugin Wizard** or **File > Project Settings > AI / Model**).
2. Run detection on the current image (`Ctrl+D`).
3. Review and edit the proposed polygons; they are saved like manual ones.

**Many images:** see [Batch Detection and Review](#batch-detection-and-review).

---

## Edge Assist (Thermal Images)

Tools that place polygon edges exactly on thermal edges (dense isotherms). All modes are **off by
default** and are toggled from the **Edge Assist** menu. Existing annotations are never changed
automatically, and the label format is unchanged: a fitted polygon is still one
`class_id x1 y1 x2 y2 ...` line, only with more vertices.

The temperature source is described in [Thermal Data](#how-temperature-data-reaches-a-project).
If the project crops imported images, the crop offset is applied to the matrix.
[Screenshots](#screenshots) shows isotherms and the temperature statistics.

### Modes and Commands

| Action | Shortcut | Description |
|---|---|---|
| Show Isotherms | `Ctrl+I` | Lines of constant temperature every *step* °C (default 0.5), every 4th line bold, computed on the Gaussian-smoothed field (sigma 1 px). Opacity is configurable. With isotherms on, the status bar shows the temperature under the cursor. |
| Show Edges | `Ctrl+Shift+I` | Overlay of the [image edge map](#image-edges-show-edges-snap-to-edges) as thin magenta lines, with the isotherm opacity. Works on any image. |
| Snap Vertices to Thermal Edge | `Ctrl+G` (toggle), `Shift` (one click) | When a vertex is added or dragged, it moves to the nearest maximum of the temperature-gradient magnitude within radius R (default 4 px), searched along the contour normal (or in a disk for the first vertex). `Shift` inverts the toggle for that click or drag. A green cross shows where the vertex will land. |
| Livewire Edges | `Ctrl+W` | While drawing, the edge from the last vertex to the cursor is a minimum-cost path (A* on the pixel grid, cost `1 / (epsilon + abs(grad T) / ref) + length penalty`) inside a corridor around the straight segment (default 10 px). On click the path is added as extra vertices, simplified with Douglas-Peucker (0.5 px). The closing edge is traced on `Enter` or right click. One click is one undo step. |
| Fit Selected Polygon to Edges... | `Ctrl+Shift+F` | Re-traces every edge of the selected polygon with livewire, limited to a maximum offset (default 6 px) from the original edge. A before/after preview shows vertex count, offset and area change, with an option to snap the original vertices first. Nothing changes until **Apply**, which is one undo step. |
| Fit All Polygons to Edges... | - | The same for all polygons of the current image. |
| Temperature Statistics... | - | T_min, T_max, T_mean, standard deviation and delta-T against a background ring (gap and width configurable) for every polygon. For images with a temperature file the status bar shows the same values for the polygon under the cursor, or for the selected one, and follows every edit. |
| Edge Assist Settings... | - | All parameters below. |

Edges along the image border (an object cut by the frame) and edges with no thermal gradient
along them are kept straight. Because labels are auto-saved, the fit commands write the label
file only after you confirm with **Apply**.

### Image Edges (Show Edges, Snap to Edges)

One edge map per image is shared by three toggles: **Edge Assist > Show Edges** (`Ctrl+Shift+I`,
overlay on the image), **View > Snap to Edges** (`Ctrl+E`, added and dragged vertices move to the
nearest edge pixel within 15 px) and **View > Edge Map Only** (`Ctrl+Shift+E`, the edges white on
black instead of the image). Unlike the thermal tools they also work on colour photos.

- **Canny** (default): Gaussian blur (sigma 1.4 px), Sobel gradient, non-maximum suppression
  and hysteresis between a low and a high threshold, giving one-pixel-wide, connected edges.
  The thresholds are fractions of the strongest gradient of the image; *automatic* takes the
  Otsu threshold of the thinned gradient as high and 0.4 of it as low. With a temperature file
  Canny runs on the temperatures (option, on by default), otherwise on the grey levels.
- **Laplacian of Gaussian** (the detector before Canny): 5x5 Gaussian and LoG kernels with an
  Otsu threshold and thinning, on the grey levels.

The map is computed when a toggle first needs it and kept until the image or an edge parameter
changes, so panning and zooming never recompute it. Snap Vertices to Thermal Edge takes
precedence: while it is active (toggle or `Shift`), Snap to Edges is not applied.

### Parameters

| Parameter | Default | Stored in | Notes |
|---|---|---|---|
| Isotherm step | 0.5 °C | user | |
| Bold every N-th line | 4 | user | |
| Opacity | 0.6 | user | isotherms and the Show Edges overlay |
| Gaussian sigma | 1.0 px | project | smoothing before isotherms and gradient |
| Grey 0 / 255 maps to | 10 °C / 35 °C | project | fallback without a temperature file |
| Snap radius R | 4 px | project | |
| Livewire epsilon / length penalty | 0.05 / 0.05 | project | gradient is normalized by its 99th percentile |
| Livewire corridor | 10 px | project | while drawing |
| Simplify tolerance | 0.5 px | project | Douglas-Peucker |
| Fit max offset | 6 px | project | |
| Statistics ring gap / width | 2 px / 5 px | project | background ring for delta-T |
| Scale pixel parameters with image width | on, reference 320 px | project | values apply as given to 320x240 frames and are doubled for 640x480 frames; the dialog shows the effective values |
| Write statistics CSV next to labels | off | project | `labels/<name>.stats.csv` |
| Edge algorithm | Canny | project | Canny or Laplacian of Gaussian; Show Edges, Snap to Edges, Edge Map Only |
| Canny sigma | 1.4 px | project | image pixels, not scaled with the image width |
| Canny thresholds | automatic (manual 0.1 / 0.3) | project | low / high, fractions of the strongest gradient |
| Canny on the temperature file | on | project | grey levels without a file |
| Temperature folder | empty | user | machine-specific path |

Parameters that change Fit, snap or statistics results are stored in the project file, so everyone who
opens the project gets the same results. Display options and the temperature folder are stored per
user. "Also save as my defaults" copies the values to your user settings for new projects.

---

## Application Settings

Open **File > Project Settings** (`Ctrl+,`). The dialog has four tabs: Project, AI / Model,
Import/Export and Shortcuts. Settings are stored in the project file unless noted.

### Project Tab

- **Project name.** Annotations are always polygons; for detection datasets choose the Bounding
  Box export format. An `annotation_type` key from older project files is kept and has no effect.
- **Annotation classes.** Add, edit, remove and reorder classes (the order defines keys `1`-`9`).
  Each class has an id, a name and a color. The id is what label files store.
- **Class guidelines.** A description and example images per class (example images are copied to
  `guidelines/` in the project), shown with `F2`.

### Import/Export Settings Tab

#### Image Crop

Crop images when they are imported, for example to remove camera timestamps or overlays.

| Setting | Description |
|---------|-------------|
| Enable cropping | Apply the crop to imported images |
| X (left), Y (top) | Top-left corner in pixels |
| Width, Height | Crop size (0 = full width or height) |

The crop is applied when images are added (*Import Images*, *Import Data as Image*). An image the
crop rectangle does not fit is not added; the result message lists it with the reason. (Kept
uncropped, its temperatures would be read with the crop offset, at the wrong pixels.)

#### Import Path Prefix

Builds a filename prefix from the source folder structure, so images from different folders do not
collide.

- **Base Path to Strip**: root directory removed from the source path. The prefix is used only
  when it is set. With an empty base path (the default) a file keeps its own name; when the
  project already has a *different* file of that name (another content), the file gets the
  whole folder path as prefix instead (`home_user_cam2_photo.jpg`). A name that already holds
  the same image means the file is in the project: it is skipped. When both names hold other
  files, the file is not added and the result message says why. (Images added before with
  the whole folder path prefix are recognised the same way.)
- **Folders to Skip**: folder names left out of the prefix

```
Source:       /data/Projects/BMP/RawData/Location_A/photo.jpg
Base Path:    /data/Projects
Skip Folders: BMP, RawData
Result:       Location_A_photo.jpg
```

#### Supported Image Extensions

Default: `jpg, jpeg, png, bmp`. Files in `images/` with one of these extensions are listed (case
is ignored), and **Import Images** offers only these files. Separate entries with commas; a leading
`.` or `*.` is removed, invalid entries are dropped and an empty field restores the defaults.
Changing the list rescans the project. Add an extension only for formats Qt can read on your system,
for example `tif, tiff` or `webp` with the Qt Image Formats plugins.

#### Raw Data Files

Data files in `images/` (first line `width height`, then the values, or an ASC export) that are
annotated in place, without a PNG copy.

| Setting | Default | Description |
|---------|---------|-------------|
| Extensions | `txt` | Data files listed as images; an empty field turns this off |
| Automatic grey range | on | Black and white at the 1st and 99th percentile of each file |
| Black at / White at | 10 / 40 | The same range for all files, when the automatic range is off |

- A data file is not listed when it belongs to an image: `a.txt` next to `a.png` or
  `metadata_a_640x480.png` stays the temperature source of that image.
- Files that cannot be read are marked red in the image list ("Cannot be read") and passed over by
  Next, Previous and the searches. Select one in the list to see the reason. A wrong first line is
  found when the project is scanned, wrong values when the file is opened.
- The project crop is not applied to raw data files.
- AI plugins get a PNG from `rendered/images/`, made when needed and again after the file or the
  range changed. Training lists use the same PNGs; `rendered/labels` links to `labels/`.
- In a COCO export `file_name` is the name of the data file.
- Raw files are not listed when `images/` and `labels/` are the same folder, because a label file
  would replace its data file.

#### Export Settings

Used by **File > Export Dataset** (see [Dataset Export](#dataset-export)).

| Setting | Options | Description |
|---------|---------|-------------|
| Export Format | Segmentation (normalized), Bounding Box (normalized), COCO JSON (pixels) | Default: Segmentation |
| Coordinate Precision | 3-10 | Decimals of the normalized `.txt` formats (default 6); not used by COCO JSON |

These settings do not change the project's own `labels/*.txt`, which always use 6 decimals.

### AI / Model Tab

#### Plugin Configuration

| Field | Description | Example |
|-------|-------------|---------|
| Enable AI Plugin | Activate plugin functionality | checked |
| Plugin Name | Display name | `SMP Segmentation` |
| Interpreter | Program that runs the script; replaces the first word of Command (optional) | `venv/bin/python` |
| Command | Program to execute, optionally with fixed arguments | `python3`, `conda run -n env python` |
| Script Path | Plugin script | `plugins/model_plugin.py` |
| Detect Args | Detection arguments | `detect --image {image} --model {model}` |
| Train Args | Training arguments (optional) | `train --data {project}/data.yaml --epochs {epochs}` |
| Serve Args | Serve mode arguments (optional, see [Serve Mode](#serve-mode)) | `serve --weights {model}` |
| Startup Timeout | Serve mode: time until the plugin is ready | `120 s` |
| Image Timeout | Time for one image (serve mode and batch) | `30 s` |

How the command is built:

- Plugins are started directly, without a shell. Command and the Detect/Train Args are split into
  words first (double quotes group words), then `{variables}` are substituted inside each word. A
  file name with spaces, quotes, `;`, `$()` or backslashes always reaches the plugin as one
  argument and is never interpreted.
- The plugin receives `[words of Command after the first] [Script Path] [Detect/Train Args]`.
- **Interpreter** replaces the program (first word) of Command; it is one path and may contain
  spaces. Relative paths (Interpreter, Script Path, a program with a directory) start at the
  project directory, which is also the plugin's working directory. A bare name such as `python3`
  is looked up in `PATH`.
- An unquoted Command that names an existing file, such as `/opt/my tools/python3`, is used as one
  path. An unbalanced double quote is reported as an error.

**Plugin trust.** The plugin command comes from the project file, and projects are shared, so
PolySeg never runs a plugin you have not approved. Before Detect, Batch Detect or Train it computes
a SHA-256 over Command, Interpreter (resolved through `PATH` and symlinks; its content and
`pyvenv.cfg` when it lies inside the project), the Detect/Train/Serve argument templates, the Plugin
Settings, the script and the code files (`.py`, `.so`, `.sh`, executables, ...) in the script's
folder. Packages in a virtual environment (site-packages) and model or data files are not verified.
When the fingerprint is new or changed, a dialog shows the full command lines and the script path:
**Run and trust** stores the fingerprint, **Deny** runs nothing. Approved fingerprints are kept per
user (`plugin_trust` group of PolySeg's settings), never in the project. Batch Detect checks again
before each image.

**Older projects.** The former **Env Setup** field (a shell snippet) is gone.
`source X/bin/activate` or `. X/bin/activate` is converted to the interpreter `X/bin/python` when
the project is opened. Any other Env Setup value is ignored with a warning and a notice in the
plugin settings. Put the environment's interpreter into **Interpreter**, or a launcher such as
`conda run -n env python` into **Command**.

#### Plugin Settings (Key-Value)

Custom values available as `{key}` in the argument templates:

| Key | Example | Usage |
|-----|---------|-------|
| `model` | `models/best.pt` | `{model}` |
| `confidence` | `0.25` | `{confidence}` |
| `device` | `cuda` | `{device}` |
| `epochs` | `100` | `{epochs}` |

#### Dataset Splits (Train/Val/Test)

| Setting | Description | Default |
|---------|-------------|---------|
| Enable splits | Assign images to train/val/test | Disabled |
| Train / Val / Test ratio | Target percentages | 70 / 20 / 10 |
| Random Seed | UUID for deterministic assignment | Generated |

Each image name is hashed (MD5) with the seed, so the assignment is deterministic, and an
assignment never changes once made. The tab shows target and actual ratios, for example
`Target: 70/20/10% | Actual: 71/19/10% (T:142 V:38 Te:20)`. **Reset Splits** moves the old
`models/` to `models_old_<timestamp>/`, generates a new seed and reassigns all images.

Assignments of images that were deleted or renamed are dropped when the project images are
scanned (on opening the project, adding images) and before training. When `images/` itself is
missing (for example on an unmounted drive) all assignments are kept.

#### Model Versions

A list of trained model versions with name, date, image count, path and notes (Add, Edit Notes,
Remove). **Compare Models** is disabled until model comparison runs detections.

### Shortcuts Tab

Change any action's shortcut. The same editor is available under **Help > Customize Shortcuts**.

---

## AI Plugin System

### Architecture

```
PolySeg (C++/Qt)  <-- subprocess, JSON over stdin/stdout -->  Plugin (Python or any executable)
```

- **Framework agnostic**: PyTorch, TensorFlow, ONNX, classical C++ algorithms.
- **No AI dependencies in PolySeg**: it does not link to any AI library.
- **Flexible deployment**: native Python, virtualenv, conda, Docker, compiled binaries.

### Deployment Examples

| Environment | Interpreter | Command | Script Path |
|-------------|-------------|---------|-------------|
| Native Python | | `python3` | `plugins/script.py` |
| Virtual env | `venv/bin/python` | | `plugins/script.py` |
| Conda | | `conda run -n env_name python` | `plugins/script.py` |
| Poetry | | `poetry run python` | `plugins/script.py` |
| Pipenv | | `pipenv run python` | `plugins/script.py` |
| Docker | | `docker exec -i ai_container python` | `plugins/script.py` |

For Docker, Script Path must exist on the host (it is checked before the plugin runs) and is passed
as an absolute path, so mount the project directory into the container at the same path.

### One-Shot Mode

PolySeg starts the plugin once per image:

```bash
python3 plugins/model_plugin.py detect --image /path/to/image.png --model models/model.pt --conf 0.25
```

The plugin prints one JSON object to stdout.

**Success:**
```json
{
  "status": "success",
  "detections": [
    {
      "class": "person",
      "confidence": 0.89,
      "points": [[0.1, 0.2], [0.15, 0.18], [0.2, 0.22]]
    }
  ]
}
```

**Error:**
```json
{"status": "error", "message": "Model not found: model.pt"}
```
`{"success": false, "error": "..."}` is accepted as the same error reply. The plugin's message is
shown as the error, also when the plugin exits with a non-zero code; without an error reply a
non-zero exit code or a crash is the error.

**Channels:** PolySeg reads stdout and stderr separately and parses stdout only. Logs, progress
and library warnings belong on stderr: it is written to the PolySeg log, and its last 20 lines
(at most 2000 characters) are added to the error message when detection fails.
If stdout is not a single JSON object, PolySeg takes the first complete JSON object on it that
has a `detections`, `success` or `status` field; text before and after it, braces in log lines
included, is ignored.

**Class of a detection** (same rule for auto-detect and batch detect):
- A non-empty `class` (name) is the class: the project class with exactly that name, or a new
  class with that name. `class_id` is then ignored, so a named detection is never relabelled.
- Without a name, an optional `class_id` is the project class id (the id used in label files,
  not the position in the class list). It is a non-negative whole number, given as a JSON number
  (`1`) or a string of digits (`"1"`); any other value counts as no id. An unknown id gives the
  class `Class_<id>`, no id at all the class `Unnamed` (created once).

**Coordinates** are normalized to `[0, 1]` (`x = pixel_x / image_width`) with the pixel-edge
convention of the [Annotation Format](#annotation-format). Values are kept as floats. Values
outside `[0, 1]` are clamped, non-finite points are dropped, and a detection is skipped when a
coordinate lies beyond `2^20` pixels, when it has no area after clamping or when fewer than 3 valid
points remain. Output containing `NaN` or `Infinity` is not valid JSON and is rejected as a whole.

### Serve Mode

In serve mode the plugin starts once, loads its model and answers one request after another. The
one-shot mode stays available for plugins without serve mode.

**Configuration** (plugin section of the project file):
- `serve_args`: arguments for serve mode, with the same `{placeholders}` as `detect_args` except
  `{image}`. Empty: the plugin has no serve mode.
- `startup_timeout_s` (default 120): time from start until the `ready` line.
- `image_timeout_s` (default 30): time for one image (also the per-image timeout of a one-shot
  batch).

Changing the plugin configuration or settings restarts the serve process before the next request.
`serve_args` is part of the trusted fingerprint.

**Transport (protocol version 1):** UTF-8, one JSON object per line, each terminated by `\n`.
- stdin: requests from PolySeg.
- stdout: protocol lines only. A line that is not a JSON object is ignored and logged; a line
  longer than 16 MiB is a protocol error and the plugin is killed.
- stderr: free-text logs, shown in the plugin log; the last lines are included in error messages.
- Requests are sequential. The `id` is echoed, so a late answer (for example after a timeout
  restart) is detected and ignored.
- Unknown message types and unknown fields are ignored.

**Messages:**

1. Plugin, once, after the model is loaded (`classes` is optional):
   ```json
   {"type": "ready", "protocol": 1, "name": "smp", "classes": ["person"]}
   ```
   A `protocol` other than `1` is refused.
2. PolySeg, one request per image (`image` is an absolute path; `width` and `height` are
   informative):
   ```json
   {"type": "detect", "id": "7", "image": "/abs/path/img.png", "width": 640, "height": 480}
   ```
3. Plugin, the result. Detections are as in the one-shot output:
   ```json
   {"type": "result", "id": "7", "status": "success", "detections": [...]}
   ```
   An error for one image does not end the session:
   ```json
   {"type": "result", "id": "7", "status": "error", "message": "cannot read image"}
   ```
4. PolySeg, when it no longer needs the plugin:
   ```json
   {"type": "shutdown"}
   ```
   The plugin exits with code 0. It must also exit when stdin reaches end of file.

Settings such as the model path and confidence are fixed when the plugin starts (through the
placeholders of its serve arguments); requests carry only `id`, `image`, `width` and `height`.

**PolySeg behaviour:**
- No `ready` line within the startup timeout, or the plugin exits before it: serve mode fails and
  the error is shown with the end of the plugin's stderr. There is no silent fallback to one-shot.
- No result within the image timeout, or the plugin dies: the image is marked as failed and the
  plugin is killed. A batch continues with the next image and restarts the plugin; three failed
  images in a row stop the batch.
- Stopping (also on cancel): PolySeg sends `shutdown`, closes stdin, waits 2 s (so a GPU plugin
  can free its memory) and then kills the plugin.
- The serve process is stopped when serve mode is no longer configured, when another project is
  opened and when the main window is closed.

### Variable Substitution

| Variable | Description | Example |
|----------|-------------|---------|
| `{image}` | Current image path | `/path/to/project/images/photo.png` |
| `{project}` | Project directory | `/path/to/project` |
| `{splits}` | Splits directory | `/path/to/project/splits` |
| `{train_count}`, `{val_count}`, `{test_count}` | Images per split | `142` |
| `{key}` | Any Plugin Setting | value from Plugin Settings |

### Writing a Plugin

A plugin must accept its arguments on the command line, print one JSON object to stdout (serve
mode: JSON lines), use normalized coordinates and report errors as `status: error`. Minimal
one-shot example:

```python
#!/usr/bin/env python3
import json
import sys

def detect(image_path):
    detections = [
        {"class": "person", "confidence": 0.89,
         "points": [[0.1, 0.2], [0.15, 0.18], [0.2, 0.22]]}
    ]
    print(json.dumps({"status": "success", "detections": detections}))

if __name__ == "__main__":
    if len(sys.argv) < 2:
        print(json.dumps({"status": "error", "message": "No image provided"}))
        sys.exit(1)
    detect(sys.argv[1])
```

Any executable works: Python, shell scripts, Node.js or compiled programs.

---

## Batch Detection and Review

### Pending and Approved Labels

```
AI detection -> .meta (pending review) -> .txt (approved)
```

| File | Status | Used for training and export | Editable |
|------|--------|------------------------------|----------|
| `.txt` | Approved | Yes | Yes |
| `.txt` (empty) | Reviewed, no objects | Yes (negative example) | Yes |
| `.meta` | Pending | No | Yes, before approval |
| (none) | Not annotated | No | Yes |

### Workflow

1. Configure the plugin once (**AI Tools > Plugin Wizard** or the AI / Model tab).
2. **AI Tools > Batch Detect All** (`Ctrl+Shift+D`). Every image without an approved label is
   processed in the background; a non-modal progress window shows the current image and has a
   Cancel button. Results are written to `.meta` files; an image where the plugin now finds
   nothing loses its old `.meta` (a failed run keeps it). Images are assigned to splits if splits
   are enabled.
3. **AI Tools > Next Unreviewed** (`Ctrl+U`) opens the next image with pending detections.
4. Check and edit the polygons, then decide:
   - **Approve & Save** (`Ctrl+Enter`): writes the `.txt` label (an empty one if no polygon is
     left) and removes the `.meta`.
   - **Reject & Clear** (`Ctrl+Backspace`): after a confirmation, removes the pending detections
     and the `.meta`, then moves on to the next image (this cannot be undone). It is enabled only
     for images with detections under review; other polygons are removed with `Del` and restored
     with `Ctrl+Z`.
5. Repeat until all images are reviewed. Train only on approved `.txt` files.

Images approved while a batch runs are skipped. Disabling the plugin, or switching between serve
and one-shot mode, stops the batch before the next image.

Review tips: work in sessions of 50-100 images, use a high confidence threshold for the first pass,
and edit detections before approving rather than after.

---

## Training

**AI Tools > Train Model** runs the plugin's Train Args:

1. Writes the split lists to `splits/` (see Training Dataset Files below).
2. Removes stale `*.cache` files in the project folder.
3. Writes `data.yaml` (project path, split files, class ids and names, number of classes).
4. Starts the training command with the variables above, for example
   `train --dataset {project}/data.yaml --output {model} --epochs {epochs}`.

Register the resulting model in **AI / Model > Model Versions** to keep track of what was trained
on which data.

### Training Dataset Files (data.yaml)

Train Model (re)writes these files before the plugin starts; Train Args usually pass
`{data_yaml}` (or `{project}/data.yaml`):

- **Refresh:** `images/` and the label files are scanned again, so images labeled or deleted since
  the project was opened are taken into account. The current image is saved first.
- **`splits/train.txt`, `val.txt`, `test.txt`:** one absolute image path per line, only images that
  exist and have a label file (`labels/<name>.txt`). With splits enabled each image goes to its
  assigned split. With splits disabled all labeled images go to `train.txt` and `val.txt`/`test.txt`
  are empty. `{train_count}`, `{val_count}` and `{test_count}` are the numbers of lines written.
- **`data.yaml`:** the project `path`, the split files, `names` and `nc`. Names and the path
  are double-quoted YAML strings, so any class name (`:`, `#`, quotes, leading `-`, non-ASCII) is
  read back unchanged. YOLO-style trainers stop on an empty validation set, so when `val.txt` is
  empty (for example with splits disabled) `val:` points at `splits/train.txt`; when `test.txt` is
  empty the `test:` entry is left out.
- **Class ids:** label files keep the project's class ids, which have gaps after a class was removed
  (ids are never reused). `nc` is the highest class id + 1, and `names` has an entry for every id
  from 0 to `nc - 1`; an id without a class is named `_unused_<id>`:

```yaml
names:
  0: "leg"
  1: "_unused_1"
  2: "foot"

nc: 3
```

---

## Available Plugins

| Plugin | License | Type | Best for |
|--------|---------|------|----------|
| Detectron2 (`examples/plugins/detectron2_plugin.py`) | Apache 2.0 | Mask R-CNN family | Highest accuracy, research |
| SMP (`examples/plugins/smp_plugin.py`) | MIT | Segmentation Models PyTorch | Flexible experiments, in-app training |

The Plugin Wizard has built-in setups for SMP and Detectron2. The manual configurations below
work independently of the wizard.

### Detectron2

```bash
cd /path/to/your/project
mkdir -p plugin && cd plugin
python3 -m venv detectron2_venv
source detectron2_venv/bin/activate
# --no-build-isolation keeps detectron2 from creating its own build environment
pip install -r /path/to/PolySeg/examples/plugins/requirements/detectron2.txt --no-build-isolation
deactivate
cp /path/to/PolySeg/examples/plugins/detectron2_plugin.py .
```

```
Interpreter: plugin/detectron2_venv/bin/python
Script Path: plugin/detectron2_plugin.py
Detect Args: detect --image {image} --config {config} --model {model} --conf {confidence} --num-classes {classes}
Train Args:  train --data {data_yaml} --output {train_output} --config {config} --max-iter {max_iter} --batch-size {batch_size} --lr {lr} --num-workers {num_workers}
Serve Args:  serve --config {config} --model {model} --conf {confidence} --num-classes {classes}

Settings:
  config:       COCO-InstanceSegmentation/mask_rcnn_R_50_FPN_3x.yaml
  model:        models/detectron2/model_final.pth
  confidence:   0.5
  classes:      1
  train_output: models/detectron2
  max_iter:     1000
  batch_size:   2
  lr:           0.00025
  num_workers:  2
```

Training uses the train split only: PolySeg writes `data.yaml` and `splits/*.txt` before it starts
Train Args, and the plugin reads the image list of `train` and the class names and count (`nc`)
from them, with the labels from `labels/`. The model is `{train_output}/model_final.pth`; register
that path when PolySeg asks. `classes` is the highest class id + 1 (the number of project classes
unless a class was deleted); training refuses a different `--num-classes`. Detection with the
COCO-pretrained model: leave `model` empty and drop `--num-classes {classes}` from Detect Args.
That model returns COCO class ids, which PolySeg reads as project class ids (COCO 0 `person`
becomes project class 0, whatever its name), so for your own classes train or fine-tune on the
project first and keep `--num-classes {classes}` in Detect Args and Serve Args.

Model configurations include `mask_rcnn_R_50_FPN_3x`, `mask_rcnn_R_101_FPN_3x`,
`pointrend_rcnn_R_50_FPN_3x_coco` and `cascade_mask_rcnn_R_50_FPN_3x`.

### SMP (Segmentation Models PyTorch)

```bash
cd /path/to/your/project
mkdir -p plugin && cd plugin
python3 -m venv smp_venv
source smp_venv/bin/activate
pip install -r /path/to/PolySeg/examples/plugins/requirements/smp.txt
deactivate
cp /path/to/PolySeg/examples/plugins/smp_plugin.py .
```

```
Interpreter: plugin/smp_venv/bin/python
Script Path: plugin/smp_plugin.py
Detect Args: detect --image {image} --architecture {architecture} --encoder {encoder} --weights {model} --conf {confidence} --classes {classes} --img-size {img_size}
Train Args:  train --dataset {data_yaml} --output {train_output} --architecture {architecture} --encoder {encoder} --epochs {epochs} --batch-size {batch_size} --lr {lr} --img-size {img_size} --classes {classes} --num-workers {num_workers}
Serve Args:  serve --architecture {architecture} --encoder {encoder} --weights {model} --conf {confidence} --classes {classes} --img-size {img_size}

Settings:
  architecture: Unet
  encoder:      resnet34
  model:        models/smp/best.pt
  train_output: models/smp/best.pt
  confidence:   0.5
  classes:      1
  epochs:       50
  batch_size:   4
  lr:           0.0001
  img_size:     512
  num_workers:  2
```

The model has one output channel per class id and finds each class independently, so overlapping
polygons of different classes are allowed. `classes` is the highest class id + 1 (the number of
project classes unless a class was deleted); training refuses another value. Detection resizes
images to `img_size` (a multiple of 32), which must be the size the model was trained with.
Training reads `data.yaml`, the `train`/`val` split files and `labels/`; it saves the best
validation model to `train_output` and the last epoch next to it as `last.pt`. Use
`num_workers: 0` in containers with a small `/dev/shm` (Docker default 64 MB).

Architectures: Unet, UnetPlusPlus, MAnet, Linknet, FPN, PSPNet, DeepLabV3, DeepLabV3Plus, PAN.
Encoders: resnet18/34/50/101, efficientnet-b0 to b7, mobilenet_v2, timm-mobilenetv3_large_100 and
others supported by SMP.

---

## Keyboard Shortcuts

Defaults; all can be changed in the Shortcuts tab. **Help > Keyboard Shortcuts** (`F1`) lists
the keys currently set on the menu actions, plus the canvas keys and mouse gestures.

| Area | Shortcut | Action |
|------|----------|--------|
| Project | `Ctrl+N` | New project |
| | `Ctrl+Shift+O` | Open project |
| | `F5` | Refresh project from disk |
| | `Ctrl+Shift+A` | Import images |
| | `Ctrl+S` | Save |
| | `Ctrl+,` | Project settings |
| | `Ctrl+Q` | Exit |
| Drawing | `Click` | Add vertex |
| | `Enter` / right click | Finish polygon |
| | `Esc` | Cancel drawing / deselect |
| | `Del` | Delete selected polygon |
| | `Ctrl+Click` | Insert or delete vertex |
| | `Ctrl+Shift+Click` | Move the nearest vertex here |
| Edit | `Ctrl+Z` / `Ctrl+Y` | Undo / redo |
| | `Ctrl+C` / `Ctrl+V` | Copy / paste polygon |
| Navigation | `Right` / `Left` | Next / previous image |
| | `Home` / `End` | First / last image |
| | `Ctrl+L` / `Ctrl+Shift+L` | Next / previous image without a label file |
| | `Ctrl+J` | Go to image by number or file name |
| View | `Ctrl+Wheel` | Zoom to cursor |
| | `Ctrl+=` / `Ctrl+-` / `Ctrl+0` | Zoom in / out / reset |
| | `F` | Fit to window |
| | `Space+Drag` / middle drag | Pan |
| | `H` | Hide or show all polygons |
| | `Shift+F` | Fill polygons |
| | `O` | Outlines only |
| | `C` | Current class only |
| | `Ctrl+E` / `Ctrl+Shift+E` | Snap to image edges / show edge map only |
| Classes | `Tab` / `Shift+Tab` | Next / previous class (canvas focused) |
| | `1`-`9` | Select class (for the next polygon; never changes the selected one) |
| | `Ctrl+1`-`Ctrl+9` | Select class and move the selected polygon to it |
| | `Shift+C` | Move the selected polygon to the current class |
| | `F2` | Class guideline |
| AI | `Ctrl+D` | Auto-detect current image |
| | `Ctrl+Shift+D` | Batch detect all |
| | `Ctrl+U` | Next unreviewed |
| | `Ctrl+Enter` | Approve & save |
| | `Ctrl+Backspace` | Reject & clear |
| Edge Assist | `Ctrl+I` | Isotherms |
| | `Ctrl+Shift+I` | Show edges (overlay of the edge map) |
| | `Ctrl+G` | Snap to thermal edge (toggle) |
| | `Shift+Click` / `Shift+Drag` | Snap this vertex (inverts the toggle) |
| | `Ctrl+W` | Livewire (toggle) |
| | `Ctrl+Shift+F` | Fit selected polygon to edges |
| Help | `F1` | Keyboard shortcuts |

---

## Annotation Format

Label files in `labels/<image base name>.txt`, one polygon per line:

```
class_id x1 y1 x2 y2 x3 y3 ...
```

Coordinates are normalized to `[0.0, 1.0]` and written with 6 decimals. `class_id` is the id of
the project class. This is the YOLO segmentation format.

**Coordinate convention (pixel edges, continuous):** pixel `(i, j)` covers the square
`[i, i+1) x [j, j+1)`, so its centre is `(i+0.5, j+0.5)`. An image of width `w` and height `h`
spans `x` in `[0, w]` and `y` in `[0, h]`; normalized coordinates are `x / w` and `y / h`.

| Image position | Normalized |
|----------------|------------|
| left / top image edge (`x = 0`) | `0.0` |
| centre of the first pixel (`x = 0.5`) | `0.5 / w` |
| centre of the last pixel (`x = w - 0.5`) | `1 - 0.5 / w` |
| right / bottom image edge (`x = w`) | `1.0` |

Coordinates are not rounded to whole pixels. Loading a label file written by PolySeg and saving it
again reproduces it exactly. Files with other precision (hand-written files, older `.meta` files)
are rewritten with 6 decimals on the next save.

**Example:**
```
0 0.123456 0.234567 0.345678 0.456789 0.234567 0.567890
1 0.500000 0.300000 0.550000 0.280000 0.600000 0.320000
```

**Lines PolySeg cannot read** (for example YOLO bounding-box lines, an invalid class id or
non-numeric coordinates) are reported in the log and the status bar. Before the first rewrite of
such a file it is copied to `labels/<name>.txt.bak` (`.bak.1`, `.bak.2`, ... if a backup already
exists). Opening and leaving the image without edits writes nothing.

### Dataset Export

**File > Export Dataset** finishes the polygon being drawn, saves the open image if needed, asks for
an output directory and exports every image that has a label file, in the format chosen in
Import/Export Settings. Images are not copied, and the project's `labels/` are not modified.

| Format | Output | Content |
|--------|--------|---------|
| Segmentation (normalized) | `<out>/labels/<image>.txt` | `class_id x1 y1 x2 y2 ...` with the chosen precision |
| Bounding Box (normalized) | `<out>/labels/<image>.txt` | `class_id x_center y_center width height` (YOLO detection) |
| COCO JSON (pixels) | `<out>/instances.json` or `<out>/instances_<split>.json` | COCO instance segmentation |

Rules:
- The project directory is refused as output, as is an output whose `labels/` is a symbolic link or
  resolves to the project's `labels/`, and a directory that holds a `*.polyseg` file.
- If the output holds files of a previous export (`labels/*.txt`, `instances.json`,
  `instances_*.json`), PolySeg asks before deleting exactly those files.
- Vertices are clamped to the image. Polygons with fewer than 3 vertices are skipped; the Bounding
  Box and COCO formats also skip polygons with zero area or a zero-size box. The number of skipped
  polygons is shown.
- Labeled images that cannot be exported are listed with a reason: unreadable image size, empty or
  unreadable label file, unreadable label lines, no exportable polygon, a label file shared with
  another image, and for COCO with splits a missing or unknown split.
- Images without a label file are not exported. When nothing can be exported, no file is written.
- With the default precision (6), the segmentation export of labels written by PolySeg is identical
  to the files in `labels/`.

**COCO JSON details:**
- `images`: `id`, `file_name` (relative to `images/`), `width`, `height`. Ids are 1-based
  positions in the image list: unique within one export, not stable across exports.
- `annotations`: one per polygon, `segmentation` `[[x1, y1, ...]]` and `bbox` `[x, y, width, height]`
  in pixels, `area` (shoelace area; too small for self-intersecting polygons), `iscrowd: 0`,
  `category_id` = class id.
- Pixel values are rounded to the resolution of the 6-decimal label file
  (`6 - ceil(log10(size))` decimals, for example 3 for a 640 px wide image), written without
  trailing zeros; `bbox` and `area` use the rounded vertices.
- `categories`: the project classes; ids found in labels but missing from the project are added as
  `class_<id>`. `category_id` may be 0; remap if your pipeline treats 0 as background.
- With splits enabled, one file per split (`instances_train.json`, ...); image ids stay unique
  across the files. Images without an assignment get the split the project would assign them.

### Label Import

**File > Import Labels** adds the labels of an existing dataset to images that are already in the
project (add them first with **File > Import Images**). Images are not copied and splits are not
imported.

| Source | What to choose | What is read |
|--------|----------------|--------------|
| COCO JSON | The annotation file | Polygons; RLE masks (compressed or not) are traced along the pixel edges and simplified (0.75 px) |
| YOLO Segmentation | The label folder (with subfolders), then `data.yaml` or `classes.txt` | Polygon lines; without a class file the classes are named `class_<id>` |
| LabelMe | One or more JSON files | Polygons and rectangles |

- **Images** are matched by file name without its folder (upper and lower case are treated as equal
  when there is no exact match), then by the name without extension. A name that fits several
  project images is reported as not found.
- **Classes**: a dialog maps each dataset class to a project class, a new class or "do not import".
  Classes with the same name are matched automatically. New classes are saved in the project before
  any label file is written.
- **Existing labels** are left unchanged unless you choose to replace them; the old file is then
  copied to `labels/<name>.txt.bak`.
- **Imported labels count as reviewed.** An image without annotations in the dataset gets an empty
  label file ("reviewed, no objects"). An image whose annotations could not be imported gets none.
- An object in several parts becomes one polygon per part, and holes are filled, because a label
  line holds one outline. Boxes, crowd regions and other LabelMe shapes are left out.
- The summary counts what was imported and left out; **Show Details** lists the images and reasons.

---

## Troubleshooting

### Settings or labels are not saved

Check the permissions of the `.polyseg` file and the `labels/` folder and the free disk space.
Failed saves are reported in the status bar and the log.

### AI plugin does not run

- **Enable AI Plugin** is checked and the trust dialog was answered with **Run and trust**.
- Command or Interpreter exists (`python3` vs `python`, venv path relative to the project).
- Script Path exists (relative to the project directory).
- All `{keys}` used in the arguments exist in Plugin Settings.

Run the command by hand from the project directory:
```bash
plugin/smp_venv/bin/python plugin/smp_plugin.py detect --image images/test.png --weights models/best.pt --conf 0.25
```

### No detections

Lower the confidence threshold (for example 0.15), and check that the model was trained for your
classes and image type.

### Split statistics show 0/0/0

The project has no images yet, or splits are disabled. Add images and reopen the settings.

### Batch Detect skips all images

Every image already has an approved `.txt` label (an empty `.txt` also counts as reviewed).

### Edge Assist uses the grey-level fallback

The temperature file was not found or its size differs from the image. Check the base name and the
folders listed in [Thermal Data](#how-temperature-data-reaches-a-project); the status bar names the
source in use.

### GPU memory or Docker problems

These come from the plugin, not from PolySeg: reduce the plugin's batch size or image size, use a
smaller model or `device: cpu`; for Docker check the volume mounts (same path as on the host),
that the container runs (`docker ps`) and GPU access (`--gpus all`).

---

## Extensions: AnnoCeller and AnnoVault (commercial)

PolySeg is complete on its own. Two separate, paid products build around a PolySeg project folder.
They are not part of this repository, and PolySeg has no code that depends on them.

| | AnnoCeller | AnnoVault |
|---|---|---|
| What it is | Desktop sync client for project folders | Team server for annotation data |
| Status | In development; core sync redesign in progress | Phase 2, in development |
| Needs a server | No | It is the server |

**AnnoCeller** keeps a byte-exact, encrypted copy of a PolySeg project folder on Amazon S3, an
S3-compatible store (MinIO, Ceph) or a local disk/NAS. It adds snapshots and restore, named label
sets (for example `ground_truth` and a second annotation pass for repeatability checks), two-way
sync with conflict detection, an upload-only mode, short per-image work leases to reduce collisions
between people, and an IoU/Dice quality report between label sets. Encryption is always on
(client-side, plus server-side where the storage offers it).

**AnnoVault** is an on-premises team server that AnnoCeller can use as one more storage target. It
adds users and roles and central serving of data; validation workflows and audit come later.

**Getting the add-ons.** Contact the author through the GitLab project
[gitlab.com/lustachowicz/PolySeg](https://gitlab.com/lustachowicz/PolySeg): open a
[new issue](https://gitlab.com/lustachowicz/PolySeg/-/issues/new) and tick **This issue is
confidential**, so only you and the maintainers can read it. Linux (Ubuntu) is the supported
platform for both add-ons.

---

## License

**PolySeg:** MIT License, see [LICENSE](LICENSE).

**Third-party components:** see [THIRD-PARTY-LICENSES.md](THIRD-PARTY-LICENSES.md) and
[NOTICE](NOTICE); `cmake --install` places the license texts in `share/doc/PolySeg/licenses/`.

- **Qt Framework** (Core, GUI, Widgets, Network, Concurrent): LGPL v3, linked dynamically so that
  the Qt libraries can be replaced ([qt.io](https://www.qt.io/)).
- **spdlog** v1.15.3: MIT, fetched at configure time (CMake FetchContent) and linked statically
  ([github.com/gabime/spdlog](https://github.com/gabime/spdlog)).
- **{fmt}** 11.2.0: MIT, the copy bundled with spdlog, linked statically as part of spdlog
  ([github.com/fmtlib/fmt](https://github.com/fmtlib/fmt)).

**Plugins:** PolySeg does not impose a license on plugins; they run as separate processes. Some AI
frameworks have restrictive licenses (for example AGPL-3.0 for YOLOv11, or GPL-3.0); keep such
plugin code separate from PolySeg. MIT and Apache 2.0 plugins can be integrated freely.

AnnoCeller and AnnoVault are separate commercial products and are not covered by the MIT license
of PolySeg.

---

## Contributing and Support

Contributions are welcome: new plugins, bug fixes and documentation. Read
[DEVELOPMENT.md](DEVELOPMENT.md) and open a merge request on GitLab.

Report bugs and request features through
[GitLab Issues](https://gitlab.com/lustachowicz/PolySeg/-/issues).

### Cutting a Release

The version has a single source, `project(PolySeg VERSION X.Y.Z)` in `CMakeLists.txt`; the About
dialog and `PolySeg --version` read it from the generated `polyseg_version.h` (builds from a git
checkout append the short commit hash).

1. Bump `VERSION` in `CMakeLists.txt` (semantic versioning) in a merge request and merge it.
2. Tag the merge commit on `master` with the same version and push the tag:

   ```bash
   git checkout master && git pull
   git tag -a vX.Y.Z -m "PolySeg X.Y.Z"
   git push origin vX.Y.Z
   ```

3. The tag pipeline runs all test jobs and then `release-appimage`, which fails when the tag does
   not match the CMake version. Its artifacts (`PolySeg-X.Y.Z-x86_64.AppImage` and `.sha256`)
   never expire; link them from the release notes.

---

## AI-Assisted Development

PolySeg is written with the help of AI coding assistants. Different models and tools were used
over the life of the project.

The author decides what PolySeg does and how it is built: scope, architecture, data formats,
user workflow and every trade-off. The assistants work from those decisions, task by task. Each
change is reviewed before it is merged, by the author or by a separate review pass, and must pass
the unit and offscreen UI tests, the formatting check, the coverage thresholds and the CI
pipeline. Known gaps are listed in [Status and Known Limitations](#status-and-known-limitations)
rather than hidden.

---

**Author:** Lukasz Stachowicz
