# Changelog

User-visible changes of each release. Versions follow [Semantic Versioning](https://semver.org).
The section of a version is also the text of its release page.

## Unreleased

- Move a whole polygon with `Alt+Drag` or `Alt+Arrows` (10 pixels with `Shift`).
- Objects panel: the polygons of the shown image with class, points and area; select, hide or
  delete them from the list.
- Shared edges: points snap to other polygons, `Alt+Click` follows the outline of a neighbour, and
  points common to several polygons can be moved together.
- Objects with holes and with several parts: Edit > Join With Polygon and Split Into Polygons. They
  stay one line of the label file. COCO import and export keep them.
- Click to Mask (Selection Assistant, `M`): click an object or drag a box around it and the plugin outlines it.
  Needs a plugin that answers clicks; the new Segment Anything example runs on the CPU.
- FLIR JPEG files are shown as the temperatures they contain, in °C. On in new projects; in others see
  Project Settings > Import/Export.
- Class guideline window: a click into it no longer takes the keyboard from the canvas, example images
  follow its width and are sharp on HiDPI screens. Tooltips name the shortcut that is set.
- Edit > Interpolate Between Images: in a sequence, the images between annotated ones get the polygons
  in between, as detections to review.
- 16-bit greyscale PNG files can be shown as the values they contain, with scale, offset, unit and
  NoData like numeric TIFF files. On in new projects; in others see Project Settings > Import/Export.
- NumPy arrays (`.npy`, two-dimensional) are annotated like numeric TIFF files. Listed in new projects;
  in others add `npy` to Project Settings > Import/Export > Raw Data Files > Extensions.
- File > Export Dataset can write PNG masks for semantic segmentation (U-Net and others): one 8-bit
  image per image, with the class as pixel value. Images reviewed as "no objects" give empty masks.
- Value Wand (Selection Assistant, `W`): click an object to outline it by its pixel values, without a plugin.
  The threshold is that of Otsu's method plus a constant that `Shift+Wheel` changes.
- Thermal TXT files with one line per image column (`320 240`, then 320 lines of 240 values) are read.
  They were refused before.
- Images panel: round icons with a sign per state replace the coloured squares, also in the state filter.
- With Livewire on, `Ctrl+Click` leads the outline of the selected polygon through the clicked point
  along the image edges, and shows the line while `Ctrl` is held.
- The livewire line is thicker and has a dark band, so that it stands out from the image.
- Menus: View holds only what is shown, the new Go menu moves between images, and Selection Assistant
  (before: Edge Assist) holds the tools that place an outline. Clearer names: Follow Edges (Livewire),
  Snap to Strongest Edge Nearby, Snap to Shown Edges. Shortcuts are unchanged.
- Edge level: while edges are shown or snapped to, a slider in the status bar sets how many there are,
  from only the strongest to weak ones, with **Auto** to go back.
- Edit > Simplify Polygon and Simplify All Polygons: fewer points, with a slider and a preview.
  Livewire adds fewer points: the default tolerance is 1 pixel (was 0.5). Projects with a stored
  value keep it.
- View > Colours: data files (thermal frames, numeric TIFF, 16-bit PNG, NumPy, FLIR JPEG) can be shown
  in Rainbow, Iron, Body or your own palettes instead of grey. Only the screen changes.
- View > Colours > Range spreads the colours over values you set, such as 15 to 40 °C, and a bar under
  the image shows the scale.
- View > Colours > Edit Palettes: make a palette by dragging colours, or import one from a file or a
  picture of a colour bar. A project can have its own palette (Project Settings).

## 1.0.0

First release: an offline tool for polygon annotation of ordinary images and of images whose pixels
are measurements.

**Annotation**

- Polygons with several classes per image, sub-pixel coordinates, undo/redo, copy and paste, zoom
  to the cursor; the class of a drawn polygon can be changed.
- Labels are saved after each change as normalized text (`class_id x1 y1 ...`). Edits by other
  programs are detected, and lines PolySeg cannot read are backed up before a file is rewritten.
- Projects with class guidelines and example images, an image list, train/val/test splits and
  statistics. A project folder can be moved to another place or computer.

**Measurement images**

- Temperature matrices (TXT, CSV, ASC) are annotated in place or imported as images with a colour
  palette; the temperatures inside a polygon are shown while you edit it.
- One-band TIFF images with uint16, int16 or float32 values, such as NDVI or surface temperature,
  with scale, offset, unit and NoData.
- Edge Assist: isotherms, snapping to edges of the values, livewire drawing, fitting a polygon to the
  edges, temperature statistics as CSV. Show Edges (Canny) also works on ordinary images.

**Import and export**

- Import of COCO, YOLO segmentation and LabelMe labels; export as YOLO polygons, YOLO boxes or
  COCO JSON.

**AI plugins**

- Any program can propose polygons, once per image or as a running process. Batch detection works
  in the background, and a person approves or rejects each result.
- PolySeg asks before it runs the plugin command of a project for the first time.
- Example plugins for SMP and Detectron2 with a setup wizard; training can be started from PolySeg.

**Packages**

- Linux: AppImage for x86_64 (Ubuntu 22.04 or newer). Windows: zip for 64-bit Windows 10 and 11
  that runs without installation. The Windows package was tested only under Wine, not on Windows
  itself; please report what does not work.
