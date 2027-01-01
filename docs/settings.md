# Application Settings

Open **File > Project Settings** (`Ctrl+,`). The dialog has four tabs: Project, AI / Model,
Import/Export and Shortcuts. Settings are stored in the project file unless noted.

## Project Tab

- **Project name.** Annotations are always polygons; for detection datasets choose the Bounding
  Box export format. An `annotation_type` key from older project files is kept and has no effect.
- **Annotation classes.** Add, edit, remove and reorder classes (the order defines keys `1`-`9`).
  Each class has an id, a name and a color. The id is what label files store.
- **Removing a class** that still has polygons asks whether to reassign them to another class or
  delete them. Ids that no class has are shown as `unknown class <id>` in the status bar and the
  project statistics.
- **Class guidelines.** A description and example images per class (example images are copied to
  `guidelines/` in the project), shown with `F2`.

## Import/Export Settings Tab

### Image Crop

Crop images when they are imported, for example to remove camera timestamps or overlays.

| Setting | Description |
|---------|-------------|
| Enable cropping | Apply the crop to imported images |
| X (left), Y (top) | Top-left corner in pixels |
| Width, Height | Crop size (0 = full width or height) |

The crop is applied when images are added (*Import Images*, *Import Data as Image*). An image the
crop rectangle does not fit is not added; the result message lists it with the reason. (Kept
uncropped, its temperatures would be read with the crop offset, at the wrong pixels.)

### Import Path Prefix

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

### Supported Image Extensions

Default: `jpg, jpeg, png, bmp`. Files in `images/` with one of these extensions are listed (case is
ignored), and **Import Images** offers these files and the [raw data files](#raw-data-files).
Separate entries with commas; a leading `.` or `*.` is removed, invalid entries are dropped and an
empty field restores the defaults. Changing the list rescans the project. Add an extension only for
formats Qt can read on your system, for example `webp` with the Qt Image Formats plugins.
`tif, tiff` here lists 8-bit, palette and RGB(A) TIFF files as pictures; TIFF files with
measurements are always handled as [numeric TIFF](numeric-tiff.md).

### Raw Data Files

Data files in `images/` that are annotated in place, without a PNG copy: temperature matrices (first
line `width height`, then the values, or an ASC export) and [numeric TIFF](numeric-tiff.md) files
(one band, uint16, int16 or float32) and [NumPy arrays](numpy.md) (`.npy`). JPEG files of FLIR
cameras can be shown as the temperatures they contain, and 16-bit greyscale PNG files as the values
they contain.

| Setting | Default | Description |
|---------|---------|-------------|
| Extensions | `txt, tif, tiff`, in new projects also `npy` | Data files listed as images; an empty field turns this off |
| Show the temperatures of FLIR JPEG files | on in new projects | See [FLIR JPEG Files](thermal-data.md#flir-jpeg-files) |
| Show 16-bit greyscale PNG files as measured values | on in new projects | See [16-bit PNG Files](numeric-tiff.md#16-bit-png-files) |
| Automatic grey range | on | Black and white at the 1st and 99th percentile of each file |
| Black at / White at | 10 / 40 | The same range for all files, when the automatic range is off |
| Scale, Offset | 1, 0 | TIFF, 16-bit PNG and NumPy: pixel value = stored value * scale + offset |
| Unit | none | TIFF, 16-bit PNG and NumPy: text shown after every pixel value |
| NoData value | from the file | TIFF, 16-bit PNG and NumPy: stored value of pixels without data |
| Isoline step | automatic | TIFF, 16-bit PNG and NumPy: distance between isolines, in the unit above |

- A data file is not listed when it belongs to an image: `a.txt` next to `a.png` or
  `metadata_a_640x480.png` stays the temperature source of that image.
- Files that cannot be read are marked red in the image list ("Cannot be read") and passed over by
  Next, Previous and the searches. Select one in the list to see the reason. A wrong first line or
  an unsupported TIFF or NumPy file is found when the project is scanned, wrong values when the file is opened.
- The project crop is not applied to raw data files.
- AI plugins get a PNG from `rendered/images/`, made when needed and again after the file or these
  settings changed. Training lists use the same PNGs; `rendered/labels` links to `labels/`.
- In a COCO export `file_name` is the name of the data file.
- Raw files are not listed when `images/` and `labels/` are the same folder, because a label file
  would replace its data file.

### Export Settings

Used by **File > Export Dataset** (see [Dataset Export](import-export.md#dataset-export)).

| Setting | Options | Description |
|---------|---------|-------------|
| Export Format | Segmentation (normalized), Bounding Box (normalized), COCO JSON (pixels), PNG masks (class per pixel) | Default: Segmentation |
| Coordinate Precision | 3-10 | Decimals of the normalized `.txt` formats (default 6); not used by COCO JSON and PNG masks |

These settings do not change the project's own `labels/*.txt`, which always use 6 decimals.

## AI / Model Tab

### Plugin Configuration

| Field | Description | Example |
|-------|-------------|---------|
| Enable AI Plugin | Activate plugin functionality | checked |
| Plugin Name | Display name | `SMP Segmentation` |
| Interpreter | Program that runs the script; replaces the first word of Command (optional) | `venv/bin/python` |
| Command | Program to execute, optionally with fixed arguments | `python3`, `conda run -n env python` |
| Script Path | Plugin script | `plugins/model_plugin.py` |
| Detect Args | Detection arguments | `detect --image {image} --model {model}` |
| Train Args | Training arguments (optional) | `train --data {data_yaml} --epochs {epochs}` |
| Serve Args | Serve mode arguments (optional, see [Serve Mode](plugins.md#serve-mode)) | `serve --weights {model}` |
| Startup Timeout | Serve mode: time until the plugin is ready | `120 s` |
| Image Timeout | Time for one image (serve mode and batch; a one-shot Auto Detect always has 30 s) | `30 s` |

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

### Plugin Settings (Key-Value)

Custom values available as `{key}` in the argument templates:

| Key | Example | Usage |
|-----|---------|-------|
| `model` | `models/best.pt` | `{model}` |
| `confidence` | `0.25` | `{confidence}` |
| `device` | `cuda` | `{device}` |
| `epochs` | `100` | `{epochs}` |

### Dataset Splits (Train/Val/Test)

| Setting | Description | Default |
|---------|-------------|---------|
| Enable splits | Assign images to train/val/test | Disabled |
| Train / Val / Test ratio | Target percentages | 70 / 20 / 10 |
| Random Seed | UUID for deterministic assignment | Generated |

Each image name is hashed (MD5) with the seed, so the assignment is deterministic, and an
assignment never changes once made. The tab shows target and actual ratios, for example
`Target: 70/20/10% | Actual: 71/19/10% (T:142 V:38 Te:20)`. **Reset All Splits** moves the old
`models/` to `models_old_<timestamp>/`, generates a new seed and reassigns all images.

Assignments of images that were deleted or renamed are dropped when the project images are
scanned (on opening the project, adding images) and before training. When `images/` itself is
missing (for example on an unmounted drive) all assignments are kept.

### Model Versions

A list of trained model versions with name, date, image count, path and notes (Add, Edit Notes,
Remove). **Compare Models** is disabled until model comparison runs detections.

## Shortcuts Tab

Change any action's shortcut. The same editor is available under **Help > Customize Shortcuts**.
