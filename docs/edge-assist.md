# Selection Assistant

Tools that place polygon edges on thermal edges (dense isotherms). All modes are **off by
default** and are toggled from the **Selection Assistant** menu. Existing annotations are never changed
automatically, and the label format is unchanged: a fitted polygon is still one
`class_id x1 y1 x2 y2 ...` line, only with more vertices.

The temperature source is described in [Thermal
Data](thermal-data.md#how-temperature-data-reaches-a-project). If the project crops imported images,
the crop offset is applied to the matrix.

[Numeric TIFF](numeric-tiff.md) images and [NumPy arrays](numpy.md) use the same tools on the values of
the file, never on grey levels mapped to temperatures. Their isolines have their own step, a [project
setting](settings.md#raw-data-files), the status bar always shows the pixel value under the cursor,
and the statistics are in the unit of the project.

![Isotherms over the legs and hooves of the cow](screenshots/isotherms.png)

Isotherms every 2 °C over the legs and hooves of a cow (zoom 200%), with the hot hooves outlined as
their own class.

## Modes and Commands

| Action | Shortcut | Description |
|---|---|---|
| Show Isotherms | `Ctrl+I` | Lines of constant temperature every *step* °C (default 0.5), every 4th line bold, computed on the Gaussian-smoothed field (sigma 1 px). Opacity is configurable. With isotherms on, the status bar shows the temperature under the cursor. |
| Show Edges | `Ctrl+Shift+I` | Overlay of the [image edge map](#image-edges-show-edges-snap-to-shown-edges) as thin magenta lines, with the isotherm opacity. Works on any image. |
| Snap to Strongest Edge Nearby | `Ctrl+G` (toggle), `Shift` (one click) | When a vertex is added or dragged, it moves to the nearest maximum of the temperature-gradient magnitude within radius R (default 4 px), searched along the contour normal (or in a disk for the first vertex). `Shift` inverts the toggle for that click or drag. A green cross shows where the vertex will land. |
| Follow Edges (Livewire) | `Ctrl+W` | While drawing, the edge from the last vertex to the cursor is a minimum-cost path (A* on the pixel grid, cost `1 / (epsilon + abs(grad T) / ref) + length penalty`) inside a corridor around the straight segment (default 10 px). On click the path is added as extra vertices, simplified with Douglas-Peucker (1 px). The closing edge is traced on `Enter` or right click. One click is one undo step. In a finished, selected polygon `Ctrl+Click` leads the outline through the clicked point in the same way; holding `Ctrl` shows the new line first. The farther the point is from the outline, the longer the stretch that is replaced. |
| Value Wand | `W` (toggle) | Outlines the object you click by its pixel values, see [Value Wand](#value-wand). |
| Fit Selected Polygon to Edges... | `Ctrl+Shift+F` | Re-traces every edge of the selected polygon with livewire, limited to a maximum offset (default 6 px) from the original edge. A before/after preview shows vertex count, offset and area change, with an option to snap the original vertices first. Nothing changes until **Apply**, which is one undo step. |
| Fit All Polygons to Edges... | - | The same for all polygons of the current image. |
| Temperature Statistics... | - | T_min, T_max, T_mean, standard deviation and delta-T against a background ring (gap and width configurable) for every polygon. For images with a temperature file the status bar shows the same values for the polygon under the cursor, or for the selected one, and follows every edit. |
| Selection Assistant Settings... | - | All parameters below. |

![Temperature Statistics of the cow and hooves](screenshots/temperature-statistics.png)

Temperature statistics of the cow and its two hooves, computed from the matrix, not from the
colours: the hooves are warmer than the cow on average and stand out most against their background
ring.

Edges along the image border (an object cut by the frame) and edges with no thermal gradient
along them are kept straight. Because labels are auto-saved, the fit commands write the label
file only after you confirm with **Apply**.

## Value Wand

Picks an object by a threshold on the values, without a model or plugin. Works on temperature files,
numeric TIFF, 16-bit PNG, NumPy arrays, FLIR JPEG and grey images; a colour image without data has no
values to compare.

1. Choose a class and turn on **Selection Assistant > Value Wand** (`W`).
2. Click the object. The outline is that of the connected pixels on the same side of the threshold as
   the clicked pixel, with holes filled. More clicks add more regions. Dragging a box limits
   threshold and outline to the box; without a click in it, the largest region above the threshold is
   taken.
3. `Shift+Wheel` moves the threshold by a fifth of the isoline step (0.1 °C by default) and the
   outline follows. The status bar shows, for example, `Threshold 28.9 °C (Otsu 26.7 + 2.2)`.
4. `Enter` or a right click makes it a polygon, `Ctrl+Z` takes back the last click, `Esc` starts over
   and, pressed again, leaves the mode. Click to Mask and the Value Wand cannot be on together.

Threshold = Otsu + constant. Otsu's method finds the value that separates the image (or the box) best
into two classes, so it follows images that are warmer or colder as a whole. The constant stays when
the image changes; it starts at the project parameter *Constant added to Otsu* and returns to it when
that parameter changes or the program starts again.

Pixels without a value (NoData) belong to no region. If the threshold passes the value of the clicked
pixel, the pixel changes sides and the outline is that of its surroundings: turn the wheel back.
Objects that touch at this threshold are outlined together; raise it or drag a box around one.

## Image Edges (Show Edges, Snap to Shown Edges)

One edge map per image is shared by three toggles: **View > Show Edges** (`Ctrl+Shift+I`,
overlay on the image), **Selection Assistant > Snap to Shown Edges** (`Ctrl+E`, added and dragged vertices move to the
nearest edge pixel within 15 px) and **View > Edge Map Only** (`Ctrl+Shift+E`, the edges white on
black instead of the image). Unlike the thermal tools they also work on colour photos.

- **Canny** (default): Gaussian blur (sigma 1.4 px), Sobel gradient, non-maximum suppression
  and hysteresis between a low and a high threshold, giving one-pixel-wide, connected edges.
  The thresholds are fractions of the strongest gradient of the image; *automatic* takes the
  Otsu threshold of the thinned gradient as high and 0.4 of it as low. With a temperature file
  Canny runs on the temperatures (option, on by default), otherwise on the grey levels.
- **Laplacian of Gaussian** (the detector before Canny): 5x5 Gaussian and LoG kernels with an
  Otsu threshold and thinning, on the grey levels.

While one of the three is on, a slider in the status bar sets how many edges there are: to the left
only the strongest, to the right weak ones too. The image and the target of snapping change at once.
It sets the Canny high threshold and 0.4 of it as the low one, and is stored in the project;
**Auto** returns to the level taken from each image.

The map is computed when a toggle first needs it and kept until the image or an edge parameter
changes, so panning and zooming never recompute it. Snap to Strongest Edge Nearby takes
precedence: while it is active (toggle or `Shift`), Snap to Shown Edges is not applied.

## Parameters

| Parameter | Default | Stored in | Notes |
|---|---|---|---|
| Isotherm step | 0.5 °C | user | not used for numeric TIFF |
| Bold every N-th line | 4 | user | |
| Opacity | 0.6 | user | isotherms and the Show Edges overlay |
| Gaussian sigma | 1.0 px | project | smoothing before isotherms and gradient |
| Grey 0 / 255 maps to | 10 °C / 35 °C | project | fallback without a temperature file |
| Snap radius R | 4 px | project | |
| Livewire epsilon / length penalty | 0.05 / 0.05 | project | gradient is normalized by its 99th percentile |
| Livewire corridor | 10 px | project | while drawing |
| Simplify tolerance | 1 px | project | Douglas-Peucker; larger gives fewer points |
| Fit max offset | 6 px | project | |
| Statistics ring gap / width | 2 px / 5 px | project | background ring for delta-T |
| Scale pixel parameters with image width | on, reference 320 px | project | values apply as given to 320x240 frames and are doubled for 640x480 frames; the dialog shows the effective values |
| Write statistics CSV next to labels | off | project | `labels/<name>.stats.csv` |
| Constant added to Otsu | 0 | project | Value Wand threshold, in the unit of the values |
| Edge algorithm | Canny | project | Canny or Laplacian of Gaussian; Show Edges, Snap to Shown Edges, Edge Map Only |
| Canny sigma | 1.4 px | project | image pixels, not scaled with the image width |
| Canny thresholds | automatic (manual 0.1 / 0.3) | project | low / high, fractions of the strongest gradient |
| Canny on the temperature file | on | project | grey levels without a file |
| Temperature folder | empty | user | machine-specific path |

Parameters that change Fit, snap or statistics results are stored in the project file, so everyone
who opens the project gets the same results. Display options and the temperature folder are stored
per user. "Also save as my defaults" copies the values to your user settings for new projects.
