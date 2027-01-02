# PolySeg Documentation

User manual of PolySeg. For a first look, start with the [project README](../README.md).

## Getting Started

| Page | Content |
|------|---------|
| [Installing PolySeg](installation.md) | Requirements, AppImage: download, verify, menu entry, update, uninstall |
| [Building from Source](building.md) | Packages, CMake options, offline build, tests, `cmake --install` |
| [Projects](projects.md) | Creating and opening, folder structure, changes made by other programs |
| [Annotating Images](annotation.md) | Drawing and editing polygons, classes, moving between images |
| [Keyboard Shortcuts](shortcuts.md) | All default keys and mouse gestures |

## Images with Measured Values

| Page | Content |
|------|---------|
| [Thermal Data](thermal-data.md) | Temperature matrices (TXT, ASC): supported files, matching them to images, Import Data as Image, FLIR JPEG, palettes |
| [Numeric TIFF Images](numeric-tiff.md) | One-band uint16, int16 and float32 TIFF, 16-bit greyscale PNG: supported files, scale, offset, unit, NoData |
| [NumPy Arrays](numpy.md) | Two-dimensional .npy arrays: supported data types and shapes, precision, listing |
| [Selection Assistant](edge-assist.md) | Isotherms and isolines, snapping, livewire, fitting polygons to edges, temperature statistics, edge maps |

## Labels and Datasets

| Page | Content |
|------|---------|
| [Label Format](label-format.md) | The label files, coordinate convention, holes and parts, unreadable lines |
| [Label Import and Dataset Export](import-export.md) | COCO JSON, YOLO segmentation and LabelMe import; polygon, bounding box, COCO and PNG mask export |

## AI Plugins

| Page | Content |
|------|---------|
| [AI Plugin System](plugins.md) | Protocol (one-shot and serve mode), deployment, writing a plugin, licensing |
| [Example Plugins](example-plugins.md) | Setup of the Detectron2, SMP and Segment Anything plugins |
| [Batch Detection and Review](review.md) | Detection on a whole project, approving and rejecting proposals |
| [Training](training.md) | Starting a training run, split files, `data.yaml` |

## Reference

| Page | Content |
|------|---------|
| [Application Settings](settings.md) | Every setting of the project settings dialog |
| [Troubleshooting](troubleshooting.md) | Common problems and their causes |
| [Add-ons](add-ons.md) | AnnoCeller and AnnoVault, separate commercial products |
| [Development Guide](../DEVELOPMENT.md) | Code style, tests, CI, releases |
