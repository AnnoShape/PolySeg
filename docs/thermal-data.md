# Thermal Data

A radiometric frame holds one temperature per pixel. This page is about frames in text files; for
measurements in TIFF or 16-bit PNG files see [Numeric TIFF Images](numeric-tiff.md), in NumPy files
[NumPy Arrays](numpy.md), for camera pictures
[FLIR JPEG Files](#flir-jpeg-files). PolySeg uses a frame in two places: as the image you annotate,
and as the temperature field behind Selection Assistant and temperature statistics.

## Supported Temperature Files

PolySeg is used with frames from different cameras and resolutions, for example:

| Camera export | Size | Layout |
|---------------|------|--------|
| TXT matrix | 320x240 | First line `320 240`, then one row of values per line, space separated, decimal comma (`22,7`) |
| TXT matrix by columns | 320x240 | First line `320 240`, then 320 lines of 240 values: one line per image column |
| ASC export | 640x480 | Header lines (for example a `[Settings]` block), then tab separated values with decimal comma |

The temperature parser used by Selection Assistant and temperature statistics
accepts whitespace, tab, `;` or `,` separators, decimal comma or decimal point, free-text header
lines, an optional `width height` header row and a leading row-index column. It decides per file
whether `,` is a decimal separator or a value separator.

Files that hold one line per image column are recognised by their first line: `320 240` followed by
exactly 320 lines of 240 values. Without the size in the first line such a file is read as written, a
240x320 matrix.

## How Temperature Data Reaches a Project

There are three ways to work with thermal frames today:

1. **Camera image plus matrix.** Put the camera image (for example the palette BMP or PNG) into the
   project with **File > Import Images**, and keep the temperature file with the same base name next
   to it. PolySeg looks for `<image base name>.txt` or `.asc` (upper-case variants too) in:
   1. the image folder (`<project>/images/`),
   2. `<project>/thermal/` and `<project>/temperature/`,
   3. the folder set in *Selection Assistant Settings > Temperature folder* (optional).

   The first file found is used, so a shared temperature folder never replaces the project's own
   matrix.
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
   `labels/<name>.txt` (see [Raw Data Files](settings.md#raw-data-files)).

If no matrix is found, or its size does not match the image, Selection Assistant maps the grey level of an
ordinary image back to a temperature linearly (grey 0..255 -> 10..35 °C by default, configurable).
The status bar shows which source is used. This fallback is used only for grey images (R = G = B in
every sampled pixel, small JPEG noise allowed): in a colour image, such as a camera palette BMP or
an import with a palette, brightness does not follow the temperature and would produce false edges.
For a colour image without a matrix Selection Assistant stays off (no isotherms, snapping or livewire), the
status bar says so once per image, and temperature statistics are not available.

## FLIR JPEG Files

JPEG files saved by FLIR cameras in radiometric mode hold the sensor data and the calibration next to
the picture. With **Project Settings > Import/Export > Show the temperatures of FLIR JPEG files**
PolySeg shows the temperatures instead of the picture; no export to TXT is needed. The value under
the cursor, isotherms, snapping and statistics then work on these numbers, as on
[numeric TIFF](numeric-tiff.md#edge-assist-and-statistics) images, always in °C.

- The image has the size of the sensor and is drawn in grey levels. The palette, the texts, and the
  visible-light outlines the camera draws into the picture are not shown.
- Emissivity, distance, reflected and air temperature, humidity and the external window are the ones
  stored in the file. They cannot be changed in PolySeg.
- The grey range and the isoline step of the project apply; scale, offset, unit and NoData do not.
- The project crop is not applied.
- A JPEG without sensor data, for example one saved again by an image editor, is shown as
  an ordinary picture.

The setting is on in new projects, unless they take over the settings of an open project in which it
is off. It is off in projects made by older versions, because labels drawn on a cropped picture would
not fit the sensor image. Switch it on in a project before you draw labels.

FLIR does not publish the file layout. PolySeg follows the descriptions of
[ExifTool](https://exiftool.org/TagNames/FLIR.html) and the formula of the R package
[Thermimage](https://github.com/gtatters/Thermimage). Compare a few values with your camera software
before you rely on them.

## Colours on the Screen

**View > Colours** draws data files that are opened in place (thermal text frames, numeric TIFF, 16-bit
PNG, NumPy arrays and FLIR JPEG files) in the colours of a [palette](#thermal-palettes) instead of
grey. The choice is remembered for all projects.

- Only the screen changes. The values, edges, Value Wand, statistics, labels, exports and the picture
  AI plugins get are the same as in grey.
- The colours span the grey range of the project, or the automatic range of each file. NoData stays
  red.
- Palettes defined in °C (`absolute`, or with `min_temperature` or `max_temperature`) need values in
  °C: text frames, FLIR files, and other files when the unit in **Project Settings > Import/Export**
  is °C. For other values they cannot be chosen and the image is grey.
- Ordinary pictures, also the ones made by *Import Data as Image*, keep their colours.
- A palette file copied into one of the palette folders appears when the menu is opened, without a
  restart. After you edit the file of the palette in use, choose it again.

A bar under the image shows which colour stands for which value.

### Range of the Colours

**View > Colours > Range...** sets the values between which the colours are spread, for example 15 to
40 °C. The image changes while you type.

- **As in Project Settings** (default), **Automatic, for each image** (1st to 99th percentile), or
  **From ... to** in the unit of the data. Values outside get the first or the last colour.
- It works in grey as well. Palettes with fixed temperatures keep their own range.
- The choice is yours alone: it is kept for this project on this computer, and the picture for AI
  plugins still has the range of the project settings.

### Your Own Palettes

**View > Colours > Edit Palettes...** makes a palette without writing a file. Select one to start
from and press **New**: built-in palettes stay as they are. The image shows every change at once.

- Drag a handle under the gradient to move a colour, double-click the gradient to add one,
  double-click a handle to choose its colour, press `Delete` to remove it. **Reverse** turns the
  palette round.
- **Over the range of the image** spreads the colours over the range described above. **Fixed**
  ties them to temperatures in °C, the same in every image.
- Values outside can get a colour of their own, for example black for a cold background.
- **Import...** reads a palette file, or a picture of a colour bar such as one cut out of a camera
  image. The bar must fill the picture, with the low values at the left or the bottom.
- Save the palette for yourself (all projects) or in the project (everyone who opens it).

**Project Settings > Project > Colours of Data Images** sets a palette for everyone who opens the
project. Another choice in **View > Colours** then lasts until the project is closed. Save a palette
of your own in the project before you set it here, otherwise others see grey.

## Import Data as Image

**File > Import Data as Image** turns numeric matrices (camera TXT exports, `.dat`, `.meta`) into
images to annotate, greyscale or coloured with a [thermal palette](#thermal-palettes).

![Import Data as Image dialog, cow matrix, Iron palette](screenshots/import-dialog.png)

The screenshot shows the Iron palette over 14..38 °C. Select one file or a whole sequence:

1. The file starts with a `width height` line, followed by `height` rows of `width`
   values separated by spaces or tabs. A decimal comma (`36,5`) is accepted. ASC exports
   with a text header are read as well: an ESRI ASCII grid header (`ncols`, `nrows`,
   `xllcorner`, ..., `NODATA_value`) or a `[Settings]` block (any first line starting with
   `[`). These are read with the parser Selection Assistant uses (`;`, tab or `,` separators,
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

For every file PolySeg writes `images/metadata_<name>_<W>x<H>.png` and, unless **Copy the
temperature files into the project** is turned off, copies the source to `thermal/<name>.txt`
(`.asc` for ASC files). `<name>` is the folder prefix of
[Import Path Prefix](settings.md#import-path-prefix), exactly as *Import Images* builds it, followed
by the file name without its last extension: `frame.0001.txt` and `frame.0002.txt` stay separate,
and with a base path set so do `cam1/frame.txt` and `cam2/frame.txt` (`cam1_frame`, `cam2_frame`).
Without a base path the plain `frame` is used; if another file already holds it, the second one gets
the whole folder path (`home_user_cam2_frame`). A name holds the same file when its `thermal/` copy
has the same content (else: when its image has the same pixels; so without a copy, new render
settings count as another file); then the image is skipped (or replaced). When both names hold other
files the import fails for that file, unless Replace is on (the folder path name is replaced). An
image imported before this naming (no prefix, `metadata_frame_<W>x<H>.png`) is treated as the image
of that file: it is skipped (or replaced) under its old name and its temperature copy keeps the old
name too, so importing again never creates a second image. Selection Assistant finds the copy there, also
after the project folder is moved or synced to another machine. With a data crop the copy holds the
cropped matrix, so it matches the image (for a file with a text header it is written as a
`width height` matrix of the parsed values).

- An image that is already in the project is skipped, unless **Replace images already in the
  project** is on (labels are kept: the name contains the size, so they still fit). A skipped
  image whose `thermal/` copy is missing gets the copy (with the data crop of the current
  settings) and is listed with the note "temperature copy added"; the image is not touched.
- With Replace on, the image that is shown is reloaded when the import rewrote it; otherwise
  the first imported image is shown after the import.
- With the copy turned off, an older copy in `thermal/` stays and Selection Assistant keeps using it;
  the summary lists such files under *Notes*.
- A different file already in `thermal/` under the same name is not overwritten (the file
  fails) unless replace is on; two selected files that map to the same name (same folder prefix
  and name) never overwrite each other: the second one fails.
- The project crop is applied to each image; a file whose image the crop does not fit fails.
- Without an open project only one file can be imported; it is shown directly (rendered to
  the temporary folder).

### Thermal Palettes

The *Colours* group of the import dialog (see the screenshot above) chooses how
temperatures become pixels:

- **None (greyscale)** (default): the range minimum is black, the maximum white, values outside
  follow *Out-of-range handling*. The output is the same 8-bit greyscale PNG as before palettes
  existed.
- **A palette**: the output is an RGB PNG. The palette's own `below` / `above` settings replace
  *Out-of-range handling*.
- **Automatic range**: instead of the minimum and maximum typed in, each file uses the 1st and
  99th percentile of its own values (after the data crop), so a few hot or cold pixels do not
  flatten the contrast.

The copy in `thermal/` always holds the raw temperatures, so Selection Assistant and the statistics of a
coloured import use the matrix, not the colours. The last palette chosen is remembered (by name)
for the next import.

The same palettes are offered in **View > Colours**. They are JSON files, one palette per file, read
from these folders in this order; a palette with the same name (case-insensitive) as an earlier one
replaces it:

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
