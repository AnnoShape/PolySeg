# Projects

## Creating and Opening

- **File > New Project** (`Ctrl+N`) creates a new folder `<name>/` with `<name>.polyseg`,
  `images/`, `labels/` and `models/`. Classes and settings (plugin, crop, export, split ratios, Edge
  Assist) are taken over from the project that is open; images, split assignments and model versions
  are not.
- **File > Open Project** (`Ctrl+O`) opens a project folder. Every project has its own window.
- **File > Import Images** (`Ctrl+Shift+A`) copies images into `images/` (optionally with a crop and
  a filename prefix, see [Import/Export Settings](settings.md#importexport-settings-tab)). You can
  also copy files into `images/` yourself.

## Project Structure

```
MyProject/
├── MyProject.polyseg            # Project configuration (JSON)
├── images/                      # Images (jpg, jpeg, png, bmp by default) and raw data files (TXT, TIFF, NPY)
├── labels/
│   ├── image_001.txt            # Approved labels (used for training and export)
│   ├── image_002.meta           # Pending AI detections (review required)
│   └── image_001.stats.csv      # Optional temperature statistics per polygon
├── thermal/                     # Optional: temperature matrices (<image base name>.txt/.asc)
├── guidelines/                  # Example images of class guidelines
├── splits/                      # train.txt, val.txt, test.txt, written before training
├── rendered/                    # PNGs of raw data files made for AI plugins; can be deleted
├── data.yaml                    # Written before training
├── tmp/                         # Logs of the last training runs
├── .trash/                      # Images removed from the project, with their labels
└── models/                      # Trained model files
```

Only `images/`, `labels/` and `models/` are created with the project; the other folders appear when
they are used. The [example plugins](example-plugins.md) add `plugin/` and `.venv/`. Images with the
same base name (`a.png` and `a.jpg`) share one label file; avoid such names.

The project file may have any name, so a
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

## Moving and Copying a Project

A project folder copied or moved to another path keeps working: model and plugin paths inside it
are stored relative to the project, and files that are missing are listed once when the project
opens.

## Removing an Image

**File > Remove Image from Project** moves the shown image with its label, `.meta` and statistics
files to `.trash/<timestamp>/` in the project folder.
