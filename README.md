# PolySeg - AI-Powered Polygon Segmentation Tool

**Smart Polygon Annotation with Universal AI Plugin Support**

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](https://opensource.org/licenses/MIT)
[![coverage](https://gitlab.com/lustachowicz/PolySeg/badges/master/coverage.svg)](https://gitlab.com/lustachowicz/PolySeg/-/commits/master)
[![pipeline](https://gitlab.com/lustachowicz/PolySeg/badges/master/pipeline.svg)](https://gitlab.com/lustachowicz/PolySeg/-/pipelines?ref=master)

A secure offline desktop application for creating polygon annotations for computer vision training datasets. Features a **universal AI plugin system** that integrates with any AI detection framework.

---

## Table of Contents

1. [Overview](#overview)
2. [Key Features](#key-features)
3. [Requirements](#requirements)
4. [Building from Source](#building-from-source)
5. [Running the Application](#running-the-application)
6. [Application Settings](#application-settings)
7. [AI Plugin System](#ai-plugin-system)
8. [Batch Detection Workflow](#batch-detection-workflow)
9. [Available Plugins](#available-plugins)
10. [Usage Guide](#usage-guide)
11. [Edge Assist (Thermal Images)](#edge-assist-thermal-images)
12. [Keyboard Shortcuts](#keyboard-shortcuts)
13. [Annotation Format](#annotation-format)
14. [Troubleshooting](#troubleshooting)
15. [License](#license)
16. [Contributing](#contributing)

---

## Overview

PolySeg is designed for ML engineers, data scientists, and researchers who need to create high-quality polygon annotations for training computer vision models. The application combines efficient manual annotation tools with AI-assisted automation.

### What PolySeg Does

- **Manual Annotation**: Draw precise polygon masks around objects in images
- **AI-Assisted Annotation**: Use any AI model to auto-detect objects, then review and refine
- **Dataset Management**: Organize images with train/val/test splits
- **Quality Control**: Two-tier review system ensures only verified annotations enter training

### Who It's For

- Machine Learning Engineers building object detection/segmentation models
- Data Scientists preparing training datasets
- Research teams needing annotated ground truth data
- Anyone creating polygon-based annotations for computer vision

---

## Key Features

- **Interactive polygon drawing** - Point-and-click with drag-and-drop editing
- **Universal AI Plugin System** - Integrate ANY AI detection framework or custom model
- **Cloud Storage Integration** - One-click project creation in OneDrive, Google Drive, Dropbox, etc.
- **Train/Val/Test Split Management** - Automatic split assignment with model version tracking
- **Undo/Redo System** - Full history with Ctrl+Z/Ctrl+Y support (50 levels)
- **Copy/Paste Polygons** - Copy annotations between images with Ctrl+C/Ctrl+V
- **Class Navigation** - Quick switching with Tab/Shift+Tab and number keys 1-9
- **Customizable Shortcuts** - Edit any keyboard shortcut to match your workflow
- **Multi-polygon & classes** - Unlimited polygons per image with color-coded classes
- **Project management** - Organized `.polyseg` projects with auto-save
- **Zoom & navigation** - Zoom controls + keyboard shortcuts for image navigation
- **Dataset export** - Normalized polygons, normalized bounding boxes (YOLO) or COCO JSON (split-aware) via **File → Export Dataset**
- **Selection & editing** - Click to select, drag points, delete polygons
- **Image formats** - JPG, PNG, BMP by default; the list of extensions is set per project

---

## Requirements

### System Requirements

| Component | Requirement |
|-----------|-------------|
| Operating System | Linux, Windows, macOS |
| RAM | 4 GB minimum, 8 GB recommended |
| Disk Space | 100 MB for application + space for images |
| Display | 1280x720 minimum resolution |

### Build Requirements

- **Compiler**: C++17 compatible (GCC, Clang, MSVC)
- **Build System**: CMake 3.20+ (requires Qt 6.8+)
- **Optional**: clang-format and clang-tidy (for development)

### AI Plugin Requirements (Optional)

To use AI-assisted annotation, you need:

- **Python**: 3.8 or later
- **AI Framework**: PyTorch, TensorFlow, ONNX Runtime, or other
- **Environment**: Native Python, virtualenv, conda, or Docker

---

## Building from Source

### Build Instructions

```bash
# Clone the repository
git clone https://gitlab.com/lustachowicz/PolySeg.git
cd PolySeg
```

#### CMake Build

**Note:** PolySeg requires Qt 6.8+ LTS. System packages are often older versions.

```bash
# Create and enter build directory
mkdir build && cd build

# Generate build files (Qt 6.8+ required)
cmake .. -DCMAKE_BUILD_TYPE=Release

# If Qt6 is not found, specify your Qt installation path:
# cmake .. -DCMAKE_PREFIX_PATH=~/Qt/6.8.3/gcc_64 -DCMAKE_BUILD_TYPE=Release

# Build the application
make -j$(nproc)

# Run the application
./PolySeg

# Run unit tests (optional)
ctest
```

**Qt6 Installation:**

If you don't have Qt 6.8+, download from [qt.io](https://www.qt.io/download):

1. Download Qt Online Installer
2. Install Qt 6.8.3 LTS with Desktop gcc 64-bit
3. Use the path in CMake: `~/Qt/6.8.3/gcc_64`


### Development Tools

Format code using clang-format:
```bash
clang-format -i src/*.cpp src/*.h
```

Run static analysis with clang-tidy:
```bash
clang-tidy src/*.cpp -- -I/path/to/qt/include
```

### Testing

The project includes unit tests using Google Test framework:

```bash
# Build and run tests (CMake only)
cd build
make PolySeg_tests
./PolySeg_tests

# Or run via CTest
ctest --verbose
```

Tests are located in the `tests/` directory and cover:
- Core functionality validation
- Qt integration testing
- Polygon calculation algorithms
- Coordinate normalization

---

## Running the Application

### First Launch

1. Run `./PolySeg` (Linux/macOS) or `PolySeg.exe` (Windows)
2. Create a new project: **File → New Project**
3. Choose project location and name
4. Copy images to the `images/` folder within your project

### Project Structure

A PolySeg project has the following structure:

```
MyProject/
├── MyProject.polyseg    # Project configuration (JSON)
├── images/              # Source images (JPG, PNG, BMP by default)
├── labels/              # Annotation files
│   ├── image_001.txt    # Approved annotations (for training)
│   └── image_002.meta   # Pending AI detections (for review)
├── splits/              # Train/val/test lists (if enabled)
│   ├── train.txt
│   ├── val.txt
│   └── test.txt
└── models/              # Trained model files
```

---

## Application Settings

Access settings via **Tools → Project Settings**. Settings are organized into four tabs.

### Project Settings Tab

#### Basic Settings

| Setting | Description |
|---------|-------------|
| **Project Name** | Display name for your project |

Annotations are always polygons. For detection datasets choose the Bounding Box export format
in [Export Settings](#export-settings). Project files may contain an `annotation_type` key from
older versions; it is kept unchanged and has no effect.

#### Auto-Save Settings

| Setting | Description | Default |
|---------|-------------|---------|
| **Enable auto-save** | Automatically save annotations while working | Enabled |
| **Auto-save interval** | Seconds between saves (10-300) | 30 seconds |

#### Annotation Classes

Define object classes with unique colors:
- Add/Edit/Remove classes
- Reorder with up/down arrows (affects keyboard shortcuts 1-9)
- First 9 classes accessible via number keys

#### Custom Folder Paths

| Folder | Default | Description |
|--------|---------|-------------|
| **Images Folder** | `images/` | Source images location |
| **Labels Folder** | `labels/` | Annotation output location |

---

### Import/Export Settings Tab

#### Image Crop Configuration

Automatically crop images during loading to remove unwanted areas.

| Setting | Description |
|---------|-------------|
| **Enable cropping** | Apply crop to all loaded images |
| **X (left)** | Left edge position in pixels |
| **Y (top)** | Top edge position in pixels |
| **Width** | Crop width (0 = full width) |
| **Height** | Crop height (0 = full height) |

**Use cases**: Remove camera timestamps, UI overlays, or watermarks.

#### Import Path Configuration

Generate meaningful filename prefixes based on source directory structure.

**Settings:**
- **Base Path to Strip**: Root directory to remove from file paths
- **Folders to Skip**: List of folder names to exclude from prefix

**Example:**
```
Source: /data/Projects/BMP/RawData/Location_A/photo.jpg
Base Path: /data/Projects
Skip Folders: BMP, RawData
Result: Location_A_photo.jpg
```

**More Examples:**

| Use Case | Base Path | Skip Folders | Result Pattern |
|----------|-----------|--------------|----------------|
| Simple | `/home/user/Images` | (none) | `subfolder_image.jpg` |
| Medical | `/mnt/Medical_Scans` | `Raw_Data` | `Patient_001_CT_slice.jpg` |
| Multi-Camera | `/recordings/2024` | `raw_footage` | `Camera_Front_frame.jpg` |
| Time-Series | `/timelapse/Project` | `backup` | `2024_Q1_January_site.jpg` |

#### Supported Image Extensions

Default: `jpg, jpeg, png, bmp`

Files in `images/` with one of these extensions are listed (case is ignored: `scan.PNG`
matches `png`), and **Add Images** offers only these files. Separate entries with commas;
a leading `.` or `*.` is removed, invalid entries are dropped and an empty field restores the
defaults. Changing the list rescans the project images. Add an extension only for formats Qt
can read on your system, e.g. `tif, tiff` or `webp` with the Qt Image Formats plugins.
Saved in the project file (`image_extensions`) when it differs from the defaults.

#### Export Settings

Used by **File → Export Dataset** (see [Dataset Export](#dataset-export)). Saved in the project file.

| Setting | Options | Description |
|---------|---------|-------------|
| **Export Format** | Segmentation (normalized), Bounding Box (normalized), COCO JSON (pixels) | Output format (default: Segmentation) |
| **Coordinate Precision** | 3-10 | Decimal places of the normalized `.txt` formats (default: 6); not used by COCO JSON. Older values below 3 load as 3 |

The settings do not change the project's own `labels/*.txt`, which always use the native
format with 6 decimals.

---

### AI/Model Settings Tab

#### AI Plugin Configuration

| Field | Description | Example |
|-------|-------------|---------|
| **Enable AI Plugin** | Activate plugin functionality | Checked |
| **Plugin Name** | Display name | "AI Plugin Segmentation" |
| **Interpreter** | Program that runs the script, replaces the first word of Command (optional) | `venv/bin/python` |
| **Command** | Program to execute, optionally followed by fixed arguments | `python3`, `python3 -u`, `conda run -n env python` |
| **Script Path** | Path to plugin script | `./plugins/model_plugin.py` |
| **Detect Args** | Detection arguments | `detect --image {image} --model {model}` |
| **Train Args** | Training arguments (optional) | `train --data {project} --epochs {epochs}` |
| **Serve Args** | Serve mode arguments (optional, see [Serve mode](#serve-mode)) | `serve --weights {model}` |
| **Startup Timeout** | Serve mode: time until the plugin is ready (model load) | `120 s` |
| **Image Timeout** | Time for one image (serve mode and batch detection) | `30 s` |

Plugins are started directly, without a shell (no `bash -c`), on Linux, macOS and Windows alike:

- Command and the Detect/Train Args are split into words first (double quotes group words), then
  `{variables}` are substituted inside each word. A file name with spaces, quotes, `;`, `$()` or
  backslashes always reaches the plugin as one argument and is never interpreted.
- The plugin receives: `[words of Command after the first] [Script Path] [Detect/Train Args]`.
- When **Interpreter** is set, it replaces the program (first word) of Command. It is one path and
  may contain spaces. Relative paths (Interpreter, Script Path, a program with a directory) start at
  the project directory, which is also the plugin's working directory. A bare name such as
  `python3` (Interpreter or program) is looked up in `PATH`.
- An unquoted Command that names an existing file, such as `/opt/my tools/python3`, is used as one
  path. An unbalanced double quote in Command or in the args is reported as an error.

**Plugin trust:** the plugin command comes from the project file, and projects are shared, so
PolySeg never runs a plugin you have not approved. Before Detect, Batch Detect or Train it computes
a SHA-256 over Command, Interpreter (as found in `PATH`, through every symlink; its content and
`pyvenv.cfg` when it lies inside the project), the Detect and Train args templates, the Plugin
Settings, the script and the code files (`.py`, `.so`, `.sh`, ..., executables) in the script's
folder. Packages installed in a virtual environment (site-packages) and model or data files are not
verified. When that
fingerprint is new for the project, or differs from the one you approved, a dialog shows the full
command lines (settings substituted) and the script path: **Run and trust** stores the fingerprint, **Deny** runs nothing.
Approved fingerprints are kept per user in PolySeg's settings (`plugin_trust` group), never in the
project. Batch Detect checks again before each image and stops if the script changed and you deny.

**Running as root:** on Linux and macOS PolySeg refuses to start as root, because plugins would
run with full system rights. CI containers that can only run as root may set
`POLYSEG_ALLOW_ROOT=1`.

**Upgrading older projects:** the former **Env Setup** field (a shell snippet run before the plugin)
is gone. `source X/bin/activate` or `. X/bin/activate` is converted to the interpreter
`X/bin/python` when the project is opened. Any other Env Setup value is ignored: PolySeg logs a
warning, shows a notice in the plugin settings, and runs the plugin with the plain command. The
old value is removed when an interpreter is set and the settings are saved. Put the
environment's interpreter into **Interpreter**, or a launcher such as `conda run -n env python` into
**Command**.

#### Plugin Settings (Key-Value)

Custom settings available as `{key}` variables:

| Key | Example Value | Usage |
|-----|---------------|-------|
| `model` | `./models/best.pt` | `{model}` in args |
| `confidence` | `0.25` | `{confidence}` in args |
| `device` | `cuda` | `{device}` in args |
| `epochs` | `100` | `{epochs}` in args |

#### Dataset Splits (Train/Val/Test)

Automatic splitting of images for proper ML workflows.

| Setting | Description | Default |
|---------|-------------|---------|
| **Enable splits** | Activate split assignment | Disabled |
| **Train ratio** | Training data percentage | 70% |
| **Val ratio** | Validation data percentage | 20% |
| **Test ratio** | Test data percentage | 10% |
| **Random Seed** | UUID for deterministic assignment | Auto-generated |

**How It Works:**
1. Each image filename is hashed (MD5) with the seed
2. Hash determines split assignment (deterministic)
3. New images are assigned to maintain target ratios
4. Existing assignments never change (immutable)

**Live Statistics Display:**
```
Target: 70/20/10% | Actual: 71/19/10% (T:142 V:38 Te:20)
```

**Reset Splits:**
- Archives old models to `models_old_TIMESTAMP/`
- Generates new random seed
- Reassigns all images

#### Model Versions

Track trained model versions with metadata:

| Column | Description |
|--------|-------------|
| **Name** | Model identifier (e.g., "v1.0_baseline") |
| **Date** | Training completion date |
| **Images Count** | Number of training images |
| **Path** | Model file location |
| **Notes** | Hyperparameters, metrics, etc. |

**Actions**: Add Model, Edit Notes, Compare Models, Remove Entry

---

### Shortcuts Settings Tab

Configure keyboard shortcuts for all actions. Default shortcuts can be customized to match your workflow.

---

## AI Plugin System

### Architecture Overview

PolySeg uses a **universal plugin architecture** that works with ANY AI framework:

```
PolySeg (C++/Qt) ←→ subprocess ←→ Plugin (Python/other)
                     JSON
```

**Key Features:**
- **Framework agnostic**: Works with PyTorch, TensorFlow, ONNX, etc.
- **Zero dependencies**: PolySeg does NOT link to AI libraries
- **Simple protocol**: JSON-based stdin/stdout communication
- **Flexible deployment**: Native Python, Docker, virtualenv, conda
- **Sandboxed execution**: Run plugins in Docker containers for complete isolation

### Plugin Configuration Examples

#### Native Python

```
Command: python3
Script Path: ./plugins/model_plugin.py
Detect Args: detect --image {image} --model {model} --conf {confidence}
```

#### Virtual Environment

```
Interpreter: venv/bin/python
Script Path: ./plugins/model_plugin.py
Detect Args: detect --image {image} --model {model}
```

#### Conda Environment

```
Command: conda run -n myenv python
Script Path: ./plugins/model_plugin.py
Detect Args: detect --image {image}
```

#### Docker Container

```
Command: docker exec -i ai_container python
Script Path: ./plugins/model_plugin.py
Detect Args: detect --image {image} --model {model}
```

Script Path must exist on the host (it is checked before the plugin runs) and is passed as an
absolute path, so mount the project directory into the container at the same path.

### Communication Format

#### Input (Command Line)

```bash
python3 ./plugins/model_plugin.py detect \
  --image /path/to/image.jpg \
  --model ./models/model.pt \
  --confidence 0.25
```

#### Output (JSON to stdout)

**Success:**
```json
{
  "status": "success",
  "detections": [
    {
      "class": "person",
      "confidence": 0.89,
      "points": [
        [0.1, 0.2],
        [0.15, 0.18],
        [0.2, 0.22]
      ]
    }
  ]
}
```

**Class of a detection:**
- `class` (name) is matched first against the project class names.
- Without a name match, an optional numeric `class_id` is the project class id, the same id
  that label files and exported datasets use (not the position of the class in the class
  list). Interactive detection only; batch detection matches by name.
- A detection whose name and id match no class creates a new project class.

**Coordinates are normalized (0.0 - 1.0):**
- `x = pixel_x / image_width`
- `y = pixel_y / image_height`

Positions use the pixel-edge convention described in [Annotation Format](#annotation-format)
(the right image edge is `1.0`, the centre of pixel `i` is `(i + 0.5) / image_width`). Values are
used as floats; PolySeg does not round them to whole pixels. Values outside `[0, 1]` are clamped
to the image edge, non-finite points are dropped, and a detection with a coordinate beyond
`2^20` pixels is skipped as a whole, as is a detection that has no area after clamping (for
example one lying fully outside the image) or fewer than 3 valid points. Interactive and batch
detection apply the same rules; batch detection writes the `.meta` file with 6 decimals.

JSON has no `NaN` or `Infinity`: output containing them is not valid JSON and is rejected
as a whole by Qt's JSON parser. Interactive detection then reports that the plugin did not
return valid JSON, and batch detection skips the image.

**Error:**
```json
{
  "status": "error",
  "message": "Model not found: model.pt"
}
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

### Serve mode

In one-shot mode PolySeg starts the plugin once per image, so the model is loaded again for every
image. In serve mode the plugin starts once, loads its model and then answers one request after
another. The one-shot mode stays available for plugins without serve mode.

**Configuration** (plugin section of the project file):
- `serve_args`: arguments for serve mode, with the same `{placeholders}` as `detect_args` except
  `{image}` (for example `serve --model {model} --conf {confidence}`). Empty: the plugin has no
  serve mode, and batch and auto-detect run `detect_args` once per image.
- `startup_timeout_s` (default 120): time from the start until the `ready` line (model load).
- `image_timeout_s` (default 30): time for one image until its result (also the per-image
  timeout of a one-shot batch).

Changing the plugin configuration or its settings restarts the serve process before the next
request. `serve_args` is part of what the user approves when trusting the plugin.

**Transport (protocol version 1):** UTF-8, one JSON object per line ("JSON lines"), each line
terminated by `\n`.
- stdin: requests from PolySeg.
- stdout: protocol lines only. A stdout line that is not a JSON object is ignored and logged as a
  warning, so a library that prints to stdout does not break the session; plugins should still
  log to stderr. A stdout line longer than 16 MiB is a protocol error: the plugin is killed.
- stderr: free-text logs, shown in the plugin log and never parsed. The last lines are part of
  the error message when the session fails.
- Requests are sequential: PolySeg sends the next request only after the result of the previous
  one. The `id` is echoed, so a late answer (for example after a timeout restart) is detected and
  ignored.
- A message of unknown `type` and unknown fields are ignored (forward compatibility).

**Messages:**

1. Plugin, once, after the model is loaded (`classes` is optional):
   ```json
   {"type": "ready", "protocol": 1, "name": "smp", "classes": ["person"]}
   ```
   A `protocol` other than `1` is refused: the session fails with the plugin's protocol number.
2. PolySeg, one request per image. `image` is an absolute path (non-ASCII characters allowed);
   `width` and `height` are the image size as PolySeg sees it (informative):
   ```json
   {"type": "detect", "id": "7", "image": "/abs/path/img.png", "width": 640, "height": 480}
   ```
3. Plugin, the result for that request. Each detection is exactly as in the one-shot output
   (`class`, optional `class_id`, `confidence`, normalized `points`), with the same clamp and drop
   rules:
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

The example plugins (`examples/plugins/smp_plugin.py`, `detectron2_plugin.py`) implement serve
mode with the `serve` subcommand, for example Serve Args
`serve --architecture Unet --encoder resnet34 --weights {model}` (SMP) or
`serve --model {model} --conf {confidence}` (Detectron2).

With Serve Args set, Batch Detect and Auto-Detect use the serve process; it stays loaded between
runs and is stopped when the plugin settings no longer use serve mode (Serve Args cleared or the
plugin disabled), when another project is opened and when the main window is closed. Batch
detection runs in the background in both modes: a non-modal progress window shows the current
image, has a Cancel button and shows the summary at the end. Images approved while the batch runs
are skipped. Disabling the plugin or switching between serve and one-shot mode during a batch stops
it before the next image.

**Settings** such as the model path and the confidence are fixed when the plugin starts (through
the `{placeholders}` of its serve arguments); requests carry only `id`, `image`, `width` and
`height`.

**PolySeg behaviour:**
- No `ready` line within the startup timeout, or the plugin exits before it: serve mode fails and
  the error is shown with the end of the plugin's stderr. There is no silent fallback to one-shot.
- No result within the per-image timeout, or the plugin dies: the image is marked as failed and
  the plugin is killed. A batch goes on with the next image and starts the plugin again; three
  failed images in a row stop the batch. A plugin that exits right after a result is started again
  for the next image without marking it failed.
- Stopping (also on cancel): PolySeg sends `shutdown`, closes stdin, waits 2 s (so a GPU plugin can
  free its memory) and then kills the plugin. A request still running is abandoned.

### Variable Substitution

PolySeg automatically substitutes variables in `{braces}`:

| Variable | Description | Example |
|----------|-------------|---------|
| `{image}` | Current image path | `/path/to/project/images/photo.jpg` |
| `{project}` | Project directory | `/path/to/project` |
| `{splits}` | Splits directory | `/path/to/project/splits` |
| `{train_count}` | Training images count | `142` |
| `{val_count}` | Validation images count | `45` |
| `{test_count}` | Test images count | `21` |
| `{key}` | Any custom setting | Value from Plugin Settings |

### Deployment Quick Reference

| Environment | Interpreter | Command | Script Path |
|-------------|-------------|---------|-------------|
| Native Python | | `python3` | `./plugins/script.py` |
| Virtual env | `venv/bin/python` | | `./plugins/script.py` |
| Conda | | `conda run -n env_name python` | `./plugins/script.py` |
| Poetry | | `poetry run python` | `./plugins/script.py` |
| Pipenv | | `pipenv run python` | `./plugins/script.py` |

---

## Batch Detection Workflow

Process hundreds of images automatically with AI, then review and approve.

### The .meta File System

PolySeg uses a two-tier system to ensure data quality:

```
AI Detection → .meta (pending review) → .txt (approved for training)
```

| File | Status | Used for Training | Editable |
|------|--------|-------------------|----------|
| `.txt` | Approved | Yes | Yes |
| `.meta` | Pending | No | Yes (before approve) |
| (none) | Not annotated | No | Yes (manual) |

### Quick Start

**Step 1: Setup (One Time)**

```
Tools → Configure Plugin
```

Configure your AI plugin (see AI Plugin System section).

**Step 2: Run Batch Detection**

```
Tools → Batch Detect All (Ctrl+Shift+D)
```

- AI processes every image in `project/images/`
- Results saved to `.meta` files
- Images auto-assigned to train/val/test splits (if enabled)
- Skips images with existing `.txt` (already approved)

**Step 3: Review Detections**

```
Tools → Review → Next Unreviewed (Ctrl+U)
```

**Review Loop:**

1. **Load**: Image with AI detections loads automatically
2. **Inspect**: Check polygon accuracy and class labels
3. **Edit**: Drag points, delete incorrect polygons, add missing ones
4. **Decide**:
   - **Approve** (Ctrl+Enter): Saves to `.txt`, ready for training
   - **Reject** (Ctrl+Backspace): Deletes `.meta`, clears canvas
5. **Repeat**: Continue until "All images reviewed!"

### Time Savings Example

**500 images to annotate:**

| Method | Time per Image | Total Time |
|--------|---------------|------------|
| Manual annotation | 2-5 minutes | 16-40 hours |
| Batch + Review | 20-30 seconds | 2.5-4 hours |

**Time saved: 80-90%**

### Best Practices

**DO:**
- Review in batches (50-100 images per session)
- Edit detections before approving
- Use high confidence (0.7+) for first pass
- Approve quickly when detections are good

**DON'T:**
- Blindly approve all detections
- Use `.meta` files for training
- Skip the review process

---

## Available Plugins

### Plugin Comparison

| Plugin | License | Speed | Accuracy | Best For |
|--------|---------|-------|----------|----------|
| **Detectron2** | Apache 2.0 | Slow | Very High | Research, highest accuracy |
| **SMP** | MIT | Medium | High | Flexible experimentation |

### Detectron2 Plugin

**License:** Apache 2.0

**Installation:**

Create a virtual environment in your project's `plugin/` directory:

```bash
# Navigate to your project's plugin directory
cd /path/to/your/project/plugin

# Create virtual environment
python3 -m venv detectron2_venv

# Activate the environment
source detectron2_venv/bin/activate

# Install dependencies from requirements file
# IMPORTANT: Use --no-build-isolation to prevent detectron2 from creating its own venv
pip install -r /path/to/PolySeg/examples/plugins/requirements/detectron2.txt --no-build-isolation

# Deactivate when done
deactivate
```

**Copy the plugin script:**
```bash
cp /path/to/PolySeg/examples/plugins/detectron2_plugin.py /path/to/your/project/plugin/
```

**Configuration in PolySeg:**
```
Enable AI Plugin: ✓
Plugin Name: Detectron2 Mask R-CNN
Interpreter: plugin/detectron2_venv/bin/python
Command: python3
Script Path: plugin/detectron2_plugin.py
Detect Args: detect --image {image} --config {config} --model {model} --conf {confidence}

Settings:
  config: COCO-InstanceSegmentation/mask_rcnn_R_50_FPN_3x.yaml
  model: models/my_model/model_final.pth
  confidence: 0.5
```

**Available Models:**
- `mask_rcnn_R_50_FPN_3x` - ResNet-50 backbone
- `mask_rcnn_R_101_FPN_3x` - ResNet-101 (more accurate)
- `pointrend_rcnn_R_50_FPN_3x_coco` - Better boundary quality
- `cascade_mask_rcnn_R_50_FPN_3x` - Highest accuracy

### SMP Plugin (Segmentation Models PyTorch)

**License:** MIT

**Installation:**

Create a virtual environment in your project's `plugin/` directory:

```bash
# Navigate to your project's plugin directory
cd /path/to/your/project/plugin

# Create virtual environment
python3 -m venv smp_venv

# Activate the environment
source smp_venv/bin/activate

# Install dependencies from requirements file
pip install -r /path/to/PolySeg/examples/plugins/requirements/smp.txt

# Deactivate when done
deactivate
```

**Copy the plugin script:**
```bash
cp /path/to/PolySeg/examples/plugins/smp_plugin.py /path/to/your/project/plugin/
```

**Configuration in PolySeg:**
```
Enable AI Plugin: ✓
Plugin Name: SMP Segmentation
Interpreter: plugin/smp_venv/bin/python
Command: python3
Script Path: plugin/smp_plugin.py
Detect Args: detect --image {image} --architecture {architecture} --encoder {encoder} --weights {model} --conf {confidence} --classes {classes}
Train Args: train --dataset {project}/data.yaml --output {model} --architecture {architecture} --encoder {encoder} --epochs {epochs} --batch-size {batch_size} --lr {lr} --img-size {img_size} --classes {classes}

Settings:
  architecture: Unet
  encoder: resnet34
  model: models/best.pt
  confidence: 0.5
  classes: 1
  epochs: 50
  batch_size: 4
  lr: 0.0001
  img_size: 512
```

**Architectures:** Unet, UnetPlusPlus, MAnet, Linknet, FPN, PSPNet, DeepLabV3, DeepLabV3Plus, PAN

**Encoders:** resnet18, resnet34, resnet50, resnet101, efficientnet-b0 to b7, mobilenet_v2, timm-mobilenetv3_large_100

### Thermal Leg Segmentation Plugins (PracaMagisterska)

Classical (non-ML) segmentation of the lower limb on medical thermograms, from the thesis
repository `thermographic_image_processing`. Each method is its own C++ program; PolySeg runs it
like any other plugin. No thesis code lives in this repository, only the example configurations in
`examples/plugins/thermal/`.

Both methods need the temperature matrix of the image (M1 also reads the pixels of the camera palette
image). The plugin finds it the way [Edge Assist](#temperature-source) does: `<image base name>.txt`
in the image folder, `<project>/thermal/` or `<project>/temperature/` (and `<name>.txt` for
`metadata_<name>_<W>x<H>.png` images); M1 also looks in `<image folder>/../TXT/`. An image without a
matrix (for example an augmented copy) gets an error result and batch detection goes on with the
next image. Each image gives at most one detection, class `leg` (`class_id` 0), confidence 1, with
unquantized coordinates.

#### M2: adaptive threshold (thermo_detect)

The final thesis method: the Batch Processing pipeline (Otsu threshold of the frame temperatures
+ 2.2 C, Laplacian edge band, anatomy analysis, adaptive thigh slope, popliteal fossa and thigh
wedge corrections). `thermo_detect` runs exactly that code without a GUI; its polygons equal the
Polygon export of the Batch Processing application.

**Build** (thesis repository, Qt 6, CMake 3.16+):
```bash
cd thermographic_image_processing
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target thermo_detect -j$(nproc)
# check: prints {"detections": [...], "status": "success"}
./build/apps/PolySegPlugin/thermo_detect detect /path/to/images/frame.bmp
```

**Configure** (Project Settings > Plugin, or the `plugin` section of the `.polyseg` file, see
`examples/plugins/thermal/m2_thermo_detect.plugin.json`):

| Field | Value |
|-------|-------|
| Command | `/path/to/thermographic_image_processing/build/apps/PolySegPlugin/thermo_detect` |
| Script Path | `/path/to/thermographic_image_processing/apps/PolySegPlugin/m2_config.json` |
| Detect Args | `detect --image {image}` |
| Serve Args | `serve` |

PolySeg passes Script Path as the first argument: `thermo_detect` reads it as its method
configuration (the JSON file of the Batch Processing application), and the plugin trust
fingerprint covers it, so a changed parameter asks for approval again. Serve mode keeps one
process for a whole batch (about 10 ms per 320x240 frame). Optional arguments:
`--temperature-dir <dir>` (searched before the folders above, e.g. as a `{temperature_dir}`
setting) and `--class <name>` (default `leg`). Logs go to stderr and appear in the plugin log.

#### M1: fixed threshold (thermo_detect_m1)

The baseline method of the engineering thesis (`MainWindow::CalculateROI` of the Batch Processing
GUI): blue channel 200-255 of the camera palette image (about 28.6 C), temperature mask, Laplacian
and anatomy analysis, with the GUI defaults. It lives in the earlier version of the repository
(`thermographic_image_processing`, branch `feature/polyseg-plugin-m1`), not in the one that holds
M2. `thermo_detect_m1` runs that code without a GUI; its ROI masks equal the masks saved by the GUI.
The image must be the original camera palette image (the 320x240 camera A BMP): M1 reads its
colours, so a `.txt` path or a grayscale image imported from the matrix does not work. Frames
without edges give no detection.

**Build** (earlier thesis repository, Qt 6, CMake 3.16+):
```bash
cd thermographic_image_processing
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target thermo_detect_m1 -j$(nproc)
# check: prints {"detections": [...], "status": "success"}
./build/apps/PolySegPlugin/thermo_detect_m1 detect /path/to/Images/frame.bmp
```

**Configure** (see `examples/plugins/thermal/m1_thermo_detect.plugin.json`):

| Field | Value |
|-------|-------|
| Command | `/path/to/thermographic_image_processing/build/apps/PolySegPlugin/thermo_detect_m1` |
| Script Path | `/path/to/thermographic_image_processing/apps/PolySegPlugin/m1_config.json` |
| Detect Args | `detect --image {image}` |
| Serve Args | `serve` |

Script Path holds the M1 parameters (`processingParameters`: thresholds, Laplacian kernel,
temperature scale, frame size) and is covered by the plugin trust fingerprint like for M2. The
optional arguments `--temperature-dir <dir>` and `--class <name>` work as for M2.

### Creating Custom Plugins

Any plugin must:

1. **Accept command-line arguments** for image path, model, etc.
2. **Output JSON to stdout** with detections
3. **Use normalized coordinates** (0.0 - 1.0)
4. **Handle errors gracefully**

**Minimal Example:**
```python
#!/usr/bin/env python3
import json
import sys

def detect(image_path):
    # Your AI detection logic here
    detections = [
        {
            "class": "person",
            "confidence": 0.89,
            "points": [[0.1, 0.2], [0.15, 0.18], [0.2, 0.22]]
        }
    ]

    print(json.dumps({
        "status": "success",
        "detections": detections
    }))

if __name__ == "__main__":
    if len(sys.argv) < 2:
        print(json.dumps({"status": "error", "message": "No image provided"}))
        sys.exit(1)
    detect(sys.argv[1])
```

**Supported Environments:**
- Native Python, Docker, virtualenv, conda
- Bash scripts, Node.js, compiled binaries
- Any executable that outputs JSON

---

## Usage Guide

### Manual Annotation

1. **Create Project**: File → New Project
2. **Add Images**: Copy images to `YourProject/images/`
3. **Select Class**: Choose from dropdown or create new (Ctrl+M)
4. **Draw Polygon**: Click to add points around object
5. **Edit Points**: Drag to adjust, Ctrl+Click to insert/delete
6. **Finish**: Press `Enter` or double-click
7. **Navigate**: Ctrl+Right/Left for next/previous image
8. **Save**: Auto-saves on navigation, or Ctrl+S

### AI-Assisted Annotation

**Single Image:**
1. Configure Plugin (Tools → Configure Plugin) - one-time setup
2. Load any image
3. Run detection (Ctrl+D or Tools → Auto Detect)
4. Review and edit AI-generated polygons
5. Save (auto or Ctrl+S)

**Batch Processing:**
1. Configure Plugin - one-time setup
2. Run batch detection (Ctrl+Shift+D)
3. Review loop: Ctrl+U → Edit → Ctrl+Enter (approve) or Ctrl+Backspace (reject)
4. Repeat until all reviewed
5. Train model on approved `.txt` files only

---

## Edge Assist (Thermal Images)

Tools that help place polygon edges exactly on thermal edges (dense isotherms).
All modes are **off by default** and are toggled from the **Edge Assist** menu.
Existing annotations are never changed automatically, and the label format is
unchanged: a fitted polygon is still one `class_id x1 y1 x2 y2 ...` line, only
with more vertices. Old label files open and save exactly as before.

### Temperature source

For each image PolySeg looks for a temperature matrix with the same base name
(`<image>.txt`, `<image>.asc`, upper-case variants too) in:

1. the folder set in *Edge Assist Settings > Temperature folder* (optional),
2. the image folder (`<project>/images/`),
3. `<project>/thermal/` and `<project>/temperature/`.

For images created with *Import Data as Image* (`metadata_<name>_<W>x<H>.png`)
the original `<name>` is tried as well. The parser accepts whitespace, tab, `;`
or `,` separators, decimal comma, free-text header lines (e.g. `[Settings]`
blocks of ASC exports), an optional `width height` header row and a leading
row-index column. If the project crops imported images, the crop offset is
applied to the matrix. If no matrix is found (or its size does not match), the
grey level is mapped back linearly: grey 0..255 -> 10..35 C (configurable).
The status bar shows which source is used.

### Modes and commands

| Action | Shortcut | Description |
|---|---|---|
| Show Isotherms | `Ctrl+I` | Lines of constant temperature every *step* C (default 0.5 C), every 4th line bold, computed on the Gaussian-smoothed field (sigma 1 px). Opacity is configurable. With isotherms on, the status bar shows the temperature under the cursor. |
| Snap Vertices to Thermal Edge | `Ctrl+G` (toggle), `Shift` (one click) | When a vertex is added or dragged, it moves to the nearest maximum of the temperature-gradient magnitude within radius R (default 4 px). The search runs along the contour normal (direction perpendicular to the previous edge or to the neighbouring vertices), or in a disk for the first vertex. Holding `Shift` inverts the toggle for that click/drag. A green cross shows where the vertex will land. |
| Livewire Edges | `Ctrl+W` | While drawing, the edge from the last vertex to the cursor is a minimum-cost path (A* on the pixel grid, cost `1 / (epsilon + abs(grad T) / ref) + length penalty`) inside a corridor around the straight segment (default 10 px). On click the path is added as extra vertices, simplified with Douglas-Peucker (0.5 px). The closing edge is traced on Enter / right click. A whole click is one undo step. |
| Fit Selected Polygon to Edges... | `Ctrl+Shift+F` | Re-traces every edge of the selected polygon with livewire between its two vertices, limited to max offset (default 6 px) from the original edge. Opens a before/after preview with statistics (vertex count, offset, area change) and an option to snap the original vertices first. Nothing changes until **Apply**; Apply is one undo step (`Ctrl+Z`). |
| Fit All Polygons to Edges... | - | Same for all polygons of the current image. |
| Edge Assist Settings... | - | All parameters below. |

Edges along the image border (an object cut by the frame) and edges with no thermal
gradient along them are kept straight.

Note: PolySeg auto-saves labels when annotations change. The fit command
therefore writes the label file only after you confirm with Apply in the preview.

### Parameters (Edge Assist Settings)

| Parameter | Default | Notes |
|---|---|---|
| Isotherm step | 0.5 C | |
| Bold every N-th line | 4 | |
| Opacity | 0.6 | |
| Gaussian sigma | 1.0 px | smoothing before isotherms / gradient |
| Grey 0 / 255 maps to | 10 C / 35 C | fallback without TXT/ASC |
| Snap radius R | 4 px | |
| Livewire epsilon / length penalty | 0.05 / 0.05 | gradient is normalised by its 99th percentile |
| Livewire corridor | 10 px | while drawing |
| Simplify tolerance | 0.5 px | Douglas-Peucker |
| Fit max offset | 6 px | |
| Scale pixel parameters with image width | on, reference 320 px | values apply as given to 320x240 images and are doubled for 640x480 images; the dialog shows the effective values |

Settings are stored per user (QSettings, group `EdgeAssist`), not in the project.

---

## Keyboard Shortcuts

### Navigation

| Shortcut | Action |
|----------|--------|
| `Right` | Next image |
| `Left` | Previous image |
| `Home` | First image |
| `End` | Last image |

### Annotation

| Shortcut | Action |
|----------|--------|
| `Enter` | Finish polygon |
| `Esc` | Cancel / Deselect |
| `Del` | Delete selected |
| `Ctrl+Z` | Undo |
| `Ctrl+Y` | Redo |
| `Ctrl+C` | Copy selected polygon |
| `Ctrl+V` | Paste polygon |

### Edge Assist

| Shortcut | Action |
|----------|--------|
| `Ctrl+I` | Show/hide isotherms |
| `Ctrl+G` | Snap vertices to thermal edge (toggle) |
| `Shift+Click` / `Shift+Drag` | Snap this vertex (inverts the toggle) |
| `Ctrl+W` | Livewire edges (toggle) |
| `Ctrl+Shift+F` | Fit selected polygon to edges (preview) |

### Classes

| Shortcut | Action |
|----------|--------|
| `Tab` | Next class |
| `Shift+Tab` | Previous class |
| `1-9` | Quick select class |
| `Ctrl+M` | Manage classes |

### AI Plugin

| Shortcut | Action |
|----------|--------|
| `Ctrl+D` | AI auto-detect (single image) |
| `Ctrl+Shift+D` | Batch detect all images |
| `Ctrl+U` | Next unreviewed image |
| `Ctrl+Enter` | Approve & save annotations |
| `Ctrl+Backspace` | Reject & clear AI detections |

### Project

| Shortcut | Action |
|----------|--------|
| `Ctrl+N` | New project |
| `Ctrl+S` | Save annotations |

---

## Annotation Format

Exported `.txt` files (in `labels/` folder):

```
class_id x1 y1 x2 y2 x3 y3 ...
```

All coordinates normalized to `[0.0, 1.0]` range, written with 6 decimals.

**Coordinate convention (pixel edges, continuous):** pixel `(i, j)` covers the square
`[i, i+1) x [j, j+1)`, so its top-left corner is `(i, j)` and its centre is `(i+0.5, j+0.5)`.
An image of width `w` and height `h` spans `x` in `[0, w]` and `y` in `[0, h]`, and
normalized coordinates are `x / w` and `y / h`:

| Image position | Normalized |
|----------------|------------|
| left / top image edge (`x = 0`) | `0.0` |
| centre of the first pixel (`x = 0.5`) | `0.5 / w` |
| centre of the last pixel (`x = w - 0.5`) | `1 - 0.5 / w` |
| right / bottom image edge (`x = w`) | `1.0` |

Coordinates are not rounded to whole pixels: a click at zoom > 1 and plugin results keep their
sub-pixel position. Loading a label file written by PolySeg (6 decimals, including earlier
versions) and saving it again reproduces it exactly. Files with other precision, such as
hand-written files or batch `.meta` files from older versions (written in shortest form, e.g.
`0.1`), are rewritten with 6 decimals on the next save.

**Example:**
```
0 0.123456 0.234567 0.345678 0.456789 0.234567 0.567890
1 0.500000 0.300000 0.550000 0.280000 0.600000 0.320000
```

`class_id` is the id of the project class. Values are written with 6 decimals.

### Dataset Export

**File → Export Dataset** finishes the polygon being drawn, saves the open image if it has
unsaved changes, asks for an output directory and exports every image that has a label file,
in the format chosen in Import/Export Settings. Images are not copied. Apart from saving the
open image, the project's `labels/` are never modified.

- The project directory is refused as output, as is an output whose `labels/` is a symbolic
  link or resolves to the project's `labels/`. A directory that holds any `*.polyseg` file
  (another PolySeg project) is refused too.
- If the output directory holds files of a previous export (`labels/*.txt`, `instances.json`,
  `instances_*.json`), PolySeg asks before deleting exactly those files; other files are never
  touched. Answering No cancels the export.
- Vertices are clamped to the image (`0..width`, `0..height`), as in the editor.
- Polygons with fewer than 3 vertices are skipped; the Bounding Box and COCO formats also skip
  polygons with zero area or a zero-width/height box. The number of skipped polygons is shown.
- Labeled images that cannot be exported are skipped and listed with a reason: image size
  cannot be read, empty or unreadable label file, no exportable polygon, a label file shared
  with another image (`a.png` and `a.jpg` both use `labels/a.txt`; the first one wins), and for
  COCO with splits: no split assignment or a split other than `train`/`val`/`test`.
- Images without a label file are not exported. This includes images reviewed as empty, which
  have no label file today (see PS-002).
- When nothing can be exported, the export fails and writes no file.

| Format | Output | Content |
|--------|--------|---------|
| Segmentation (normalized) | `<out>/labels/<image>.txt` | `class_id x1 y1 x2 y2 ...` as above, with the chosen precision |
| Bounding Box (normalized) | `<out>/labels/<image>.txt` | `class_id x_center y_center width height` (YOLO detection) |
| COCO JSON (pixels) | `<out>/instances.json`, or `<out>/instances_<split>.json` | COCO instance segmentation |

With the default precision (6) the segmentation export of labels written by PolySeg is
identical to the files in `labels/`. Labels from other tools are rounded to integer pixels
first, as the editor does when it opens them.

**COCO JSON:**
- `images`: `id`, `file_name` (relative to the project's `images/`), `width`, `height`
- `annotations`: one per polygon, `segmentation` `[[x1, y1, ...]]` and `bbox` `[x, y, width, height]`
  in pixels, `area`, `iscrowd: 0`, `category_id` = class id
- Pixel values are rounded to the resolution of the 6-decimal label file
  (`6 - ceil(log10(size))` decimals, e.g. 3 for a 640 or 1000 px wide image) and written without trailing zeros or exponent;
  whole-pixel positions are written as integers. `bbox` and `area` are computed from the
  rounded vertices
- `area` is the shoelace polygon area: exact for simple polygons, too small for
  self-intersecting ones
- `categories`: the project classes (`id` = class id, `name`); class ids found in labels but
  missing from the project are added as `class_<id>`. `category_id` equals the class id and may
  be 0; some pipelines treat category 0 as background, so remap if yours does
- Image `id`s are 1-based positions in the project's image list: unique within one export, but
  not stable across exports when images are added or removed
- Split-aware: when dataset splits are enabled, one file per split that has exported images
  (`instances_train.json`, `instances_val.json`, `instances_test.json`); image ids stay unique
  across the files. Images without an assignment get the split the project would assign them.

---

## Troubleshooting

### Settings Not Saving

**Check:**
- File permissions on `.polyseg` file
- Disk space available
- Project file not read-only

**Solution:** Close and reopen project

### AI Plugin Not Working

**Check:**
- Plugin enabled checkbox is checked
- Command path is correct (`python3` vs `python`)
- Script path is valid (relative to project dir)
- Plugin settings contain required values

**Debug:** Run plugin command manually in terminal:
```bash
python3 ./plugins/model_plugin.py detect --image test.jpg --model model.pt --conf 0.25
```

### No Detections from AI

**Check:**
- Confidence threshold not too high (try 0.15)
- Model matches your object classes
- Image loading correctly

### Split Statistics Showing 0/0/0

**Cause:** No images in project yet

**Solution:** Copy images to `images/` folder, then reopen settings

### Batch Detect Skips All Images

**Cause:** All images already have `.txt` files

**Solution:** Delete `.txt` files to re-detect

### CUDA Out of Memory

**Solutions:**
- Reduce batch size: `--batch 8` or `--batch 4`
- Use smaller model
- Use CPU: `--device cpu`

### Docker Container Issues

**Check:**
- Volume mounts are correct
- Container is running (`docker ps`)
- GPU access with `--gpus all`

---

## License

**PolySeg Application Code:** MIT License - see [LICENSE](LICENSE) for details

**Third-Party Components:** See [THIRD-PARTY-LICENSES.md](THIRD-PARTY-LICENSES.md) and [NOTICE](NOTICE) for Qt Framework and other dependencies

### Plugin Licensing

PolySeg does NOT impose licensing on plugins. Your plugins can use any license you choose.

**Note:** Some AI frameworks have restrictive licenses:
- AGPL-3.0 (YOLOv11): Keep plugin code separate from PolySeg core
- GPL-3.0: May require separate repositories

MIT and Apache 2.0 licensed plugins can be freely integrated.

---

## Dependencies

This application is built with:

- **Qt Framework** - LGPL v3 License ([https://www.qt.io/](https://www.qt.io/))
  - Qt is dynamically linked, allowing users to replace libraries under LGPL v3 terms

---

## Contributing

Contributions are welcome! Please feel free to submit a Pull Request.

**Areas for contribution:**
- New plugin implementations
- Documentation improvements
- Bug fixes
- Feature requests

---

## Support

- Report bugs or request features via [GitLab Issues](https://gitlab.com/lustachowicz/PolySeg/-/issues)
- Star the repository if this tool helps you

---

## Author

**Lukasz Stachowicz**

Perfect for creating training datasets for computer vision models requiring polygon-based ground truth annotations.
