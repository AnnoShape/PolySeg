# PolySeg

**Offline polygon annotation for images, including images whose pixels are measurements, such as
temperature matrices and numeric TIFF.**

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)
[![pipeline](https://gitlab.com/lustachowicz/PolySeg/badges/master/pipeline.svg)](https://gitlab.com/lustachowicz/PolySeg/-/pipelines?ref=master)
[![coverage](https://gitlab.com/lustachowicz/PolySeg/badges/master/coverage.svg)](https://gitlab.com/lustachowicz/PolySeg/-/commits/master)

PolySeg is a free desktop editor for instance segmentation masks, written in C++ and Qt. It opens
ordinary PNG, JPG and BMP images, and it also reads the numbers behind an image: load a temperature
matrix or a one-band TIFF and PolySeg draws isolines, places polygon edges on edges of the measured
values and reports statistics in their unit for every polygon. Everything runs on your computer; a
project is a plain folder of images and text files.

![PolySeg main window, thermal image of a cow with the animal and its hooves outlined](docs/screenshots/main-window.png)

## Download

- **Linux (x86_64):** get the AppImage from the
  [Releases page](https://gitlab.com/lustachowicz/PolySeg/-/releases), then make it executable and
  start it. One file, no installation. Ubuntu 22.04 and 24.04 are supported; details, checksum and
  desktop menu entry: [Installing PolySeg](docs/installation.md).
- **Windows 10/11 (64-bit):** get the `win64` zip from the same page, unpack it to a folder of your
  choice and start `PolySeg.exe`. The program is not signed, so Windows may show a warning:
  [Windows](docs/installation.md#windows).
- **From source:** if the Releases page has no entry yet, or for your own build, see
  [Building from Source](docs/building.md).

## Why PolySeg

- **It works on the measured values, not only on the picture.** Isotherms, edge snapping and
  statistics are computed from the numbers of the file, so they do not depend on the colour palette
  or on the contrast of the picture.
- **It is offline.** No server, no account, no telemetry. PolySeg uses the network only when you ask
  the plugin wizard to download Python packages or model weights.
- **It has no lock-in.** Labels are text files with one polygon per line, settings are JSON. Any
  script, sync tool or git can work with the project folder.
- **AI is optional and replaceable.** A detector is a separate program that talks JSON over
  stdin/stdout, in any language and with any framework. Results of a batch run are proposals until a
  person approves them.

It is meant for people who build segmentation datasets from measured images, for example in medical
thermography, industrial inspection or remote sensing, and for anyone who needs a local polygon
annotation tool that can be scripted.

## Features

**Annotation**
- Polygons with several objects and classes per image, undo/redo, copy and paste between images
- Labels saved after every change; image list with the review state of each image
- Class guidelines: a description and example images per class, shown while you annotate
- Zoom, pan, fill and outline views; [shortcuts](docs/shortcuts.md) that can be changed

**Measurement images** ([thermal data](docs/thermal-data.md), [numeric TIFF](docs/numeric-tiff.md),
[Selection Assistant](docs/edge-assist.md))
- Temperature matrices from TXT and ASC exports, annotated directly, imported as images with a
  palette, or used together with the camera image
- One-band uint16, int16 and float32 TIFF files, such as NDVI, surface temperature or 16-bit sensor
  data, with scale, offset, unit and NoData
- 16-bit greyscale PNG files, for example from thermal and depth cameras, in the same way
- [NumPy arrays](docs/numpy.md) (`.npy`) with the same settings
- FLIR JPEG files, shown as the temperatures they contain
- Isotherms and isolines, snapping to edges of the measured values, livewire tracing, fitting
  existing polygons to edges
- Minimum, maximum, mean, standard deviation and difference to the background per polygon, live in
  the status bar and as CSV
- Edge map (Canny or Laplacian of Gaussian) as overlay and snap target, also for ordinary photos

**Datasets** ([import and export](docs/import-export.md))
- Import of polygons from COCO JSON, YOLO segmentation and LabelMe
- Export as normalized polygons, normalized bounding boxes, COCO JSON or PNG masks
- Reproducible train/val/test splits

**AI plugins** ([plugin system](docs/plugins.md))
- Detection on one image, or in the background on the whole project with a review step
- Training started from the editor
- Click to Mask: click an object and the Segment Anything plugin outlines it
- Example plugins for Detectron2, Segmentation Models PyTorch and Segment Anything
- A plugin command from a shared project runs only after you have approved it

![Recording: isotherms are switched on, a hoof is outlined with livewire and snapping in seven clicks, the status bar shows its temperatures](docs/screenshots/trace-hoof.gif)

Seven clicks around a hoof, with isotherms, livewire and snapping on: the outline follows the
temperature edge, and the status bar shows the temperatures inside the finished polygon.

## Quick Start

1. **File > New Project** creates the project folder; add your classes in
   **File > Project Settings**.
2. **File > Import Images** copies images into it. Numeric TIFF and temperature TXT files are
   imported the same way; **File > Import Data as Image** renders temperature matrices with a
   palette instead.
3. Click around an object and press `Enter`. `Ctrl+Click` inserts or deletes a vertex, dragging
   moves it, `1`-`9` choose the class of the next polygon.
4. With temperature data, press `Ctrl+I` for isotherms and `Ctrl+W` for livewire: the outline then
   follows the temperature edge between your clicks.
5. Go on with `Right`. Labels are saved to `labels/<image name>.txt`; **File > Export Dataset**
   writes other formats.

One polygon is one line, with coordinates divided by the image width and height
([label format](docs/label-format.md)):

```
class_id x1 y1 x2 y2 x3 y3 ...
```

## Documentation

The [manual](docs/README.md) covers every feature. Frequently used pages:
[projects](docs/projects.md), [annotation](docs/annotation.md),
[thermal data](docs/thermal-data.md), [numeric TIFF](docs/numeric-tiff.md),
[Selection Assistant](docs/edge-assist.md), [AI plugins](docs/plugins.md), [settings](docs/settings.md),
[troubleshooting](docs/troubleshooting.md).

## Known Limitations

- Linux on x86_64 is the only tested and supported platform.
- A label line holds one outline: holes are not stored, and an object in several parts becomes
  several polygons.
- Images reviewed as "no objects" are used for training but are left out of a dataset export,
  except as PNG masks.
- Measured values are read from text files (TXT, ASC), one-band TIFF files, 16-bit greyscale PNG files,
  NumPy arrays and FLIR JPEG files. For radiometric files of other cameras, export the matrix with the
  camera software first.
- **Model Versions > Compare Models** is disabled: the comparison does not run detections yet.

## Contributing

Bug reports and feature requests are welcome in the
[GitLab issues](https://gitlab.com/lustachowicz/PolySeg/-/work_items), and so are merge requests with
fixes, plugins or documentation. [DEVELOPMENT.md](DEVELOPMENT.md) describes the build, code style,
tests and commit conventions.

## Add-ons

PolySeg is complete on its own. Two separate commercial products, both in development, work with
its project folders: AnnoCeller (encrypted backup and sync) and AnnoVault (on-premises team
server). See [Add-ons](docs/add-ons.md).

## AI-Assisted Development

PolySeg is written with the help of AI coding assistants. The author decides scope, architecture,
data formats and every trade-off. Each change is reviewed before it is merged, by the author or in
a separate review pass, and has to pass the tests, the coverage thresholds and the other CI checks.

## License

PolySeg is released under the [MIT License](LICENSE). It links dynamically to Qt (LGPL v3) and
includes spdlog and {fmt} (MIT); see [THIRD-PARTY-LICENSES.md](THIRD-PARTY-LICENSES.md) and
[NOTICE](NOTICE). Plugins run as separate programs and keep their own licenses.

The screenshots show a public-domain thermal photo of a cow with foot-and-mouth disease (USDA
Agricultural Research Service, photo: Craig Packer, via [Wikimedia
Commons](https://commons.wikimedia.org/wiki/File:Infrared_image_of_a_cow_with_with_foot-and-mouth_disease.jpg)).
Its temperatures were reconstructed from the colours for illustration and are not measurements;
[tools/screenshots](tools/screenshots/README.md) describes how.

**Author:** Lukasz Stachowicz
