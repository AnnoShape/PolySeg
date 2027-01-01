# Label Import and Dataset Export

## Label Import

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
- An object in several parts, and the holes of RLE masks, are kept as
  [one object](label-format.md#holes-and-parts). Overlapping parts become separate polygons. In masks with very many parts each part becomes a
  polygon and holes are filled; the summary says so. Boxes, crowd regions and other LabelMe shapes
  are left out.
- The summary counts what was imported and left out; **Show Details** lists the images and reasons.

## Dataset Export

**File > Export Dataset** finishes the polygon being drawn, saves the open image if needed, asks for
an output directory and exports every image that has a label file, in the format chosen in
Import/Export Settings. Images are not copied, and the project's `labels/` are not modified.

| Format | Output | Content |
|--------|--------|---------|
| Segmentation (normalized) | `<out>/labels/<image>.txt` | `class_id x1 y1 x2 y2 ...` with the chosen precision |
| Bounding Box (normalized) | `<out>/labels/<image>.txt` | `class_id x_center y_center width height` (YOLO detection) |
| COCO JSON (pixels) | `<out>/instances.json` or `<out>/instances_<split>.json` | COCO instance segmentation |
| PNG masks (class per pixel) | `<out>/masks/<image>.png` and `<out>/mask_classes.json` | Semantic segmentation (U-Net and others) |

Rules:
- The project directory is refused as output, as is an output whose `labels/` is a symbolic link or
  resolves to the project's `labels/`, and a directory that holds a `*.polyseg` file.
- If the output holds files of a previous export (`labels/*.txt`, `instances.json`,
  `instances_*.json`, and `masks/*.png` with `mask_classes.json`), PolySeg asks before deleting
  exactly those files.
- Vertices are clamped to the image (masks clip the polygon at the image edge instead). Polygons
  with fewer than 3 vertices are skipped; the Bounding Box and COCO formats also skip polygons with
  zero area or a zero-size box, masks those that cover no pixel. The number of skipped polygons is
  shown.
- Labeled images that cannot be exported are listed with a reason: unreadable image size, empty
  (reviewed, no objects; exported as a mask without objects) or unreadable label file, no exportable polygon, a label file shared with
  another image, and for COCO with splits a missing or unknown split. Label lines that cannot be
  read are left out and listed too.
- Images without a label file are not exported. When nothing can be exported, no file is written.
- With the default precision (6), the segmentation export of labels written by PolySeg is identical
  to the files in `labels/`.

**COCO JSON details:**
- `images`: `id`, `file_name` (relative to `images/`), `width`, `height`. Ids are 1-based
  positions in the image list: unique within one export, not stable across exports.
- `annotations`: one per object, `segmentation` `[[x1, y1, ...]]` with one list per part (holes stay
  [connected](label-format.md#holes-and-parts) to their part, as COCO polygons have none) and `bbox`
  `[x, y, width, height]` in pixels, `area` (shoelace area; too small for self-intersecting
  polygons), `iscrowd: 0`, `category_id` = class id.
- Pixel values are rounded to the resolution of the 6-decimal label file
  (`6 - ceil(log10(size))` decimals, for example 3 for a 640 px wide image), written without
  trailing zeros; `bbox` and `area` use the rounded vertices.
- `categories`: the project classes; ids found in labels but missing from the project are added as
  `class_<id>`. `category_id` may be 0; remap if your pipeline treats 0 as background.
- With splits enabled, one file per split (`instances_train.json`, ...); image ids stay unique
  across the files. Images without an assignment get the split the project would assign them.

**PNG mask details:**
- One 8-bit greyscale PNG per image, in the size of the image, without antialiasing or colour
  table. The masks look almost black in an image viewer because the values are small.
- Pixel value 0 is background. The project classes are 1, 2, ... in the order of the class list;
  class ids found in labels but missing from the project follow as `class_<id>`, in ascending order.
  The values change when the classes are reordered, so keep `mask_classes.json` with the masks: it
  gives `value`, `class_id` and `name` of each. More than 255 classes are refused.
- A pixel belongs to a polygon when its centre is inside. [Holes](label-format.md#holes-and-parts)
  stay background. Where polygons overlap, the later line of the label file wins, as it is drawn on
  top.
- An image reviewed as "no objects" gives a mask of zeros, a negative example. A labeled image whose
  polygons cover no pixel is skipped and listed instead.
- All masks go to one folder, also with splits enabled, like the `.txt` formats; `splits/*.txt` of
  the project lists the images of each split (written before training).
- An output whose `masks/` is a symbolic link or one of the project's folders is refused, and so is
  one with PNG files in `masks/` but no `mask_classes.json`: those are not from an export.

```python
import json
import numpy as np
from PIL import Image

mask = np.array(Image.open("out/masks/image_001.png"))  # uint8, height x width
for c in json.load(open("out/mask_classes.json"))["classes"]:
    print(c["name"], np.count_nonzero(mask == c["value"]), "pixels")
```
