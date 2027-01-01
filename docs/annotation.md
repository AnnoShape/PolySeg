# Annotating Images

## Manual Annotation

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

The **Images** panel (View > Images) lists the project's images with an icon per state (gray ring:
untouched, orange star: AI detections to review, blue bar: reviewed with no objects, green tick:
annotated, red exclamation mark: cannot be read) and filters by state and by name; clicking an image opens it. `Ctrl+J` goes to an
image by number or file name. A project reopens at the image shown last.

The **Objects** panel (View > Objects) lists the polygons of the shown image with class, number of
points and area in pixels. Click a row to select the polygon, clear its check box to hide it (only
on the screen, until another image is opened; the status bar shows the number), `Del` deletes it.

### Editing and View Tools

- **Vertices**: drag to move, `Ctrl+Click` to insert or delete, `Ctrl+Shift+Click` to move the
  nearest vertex to the cursor.
- **Whole polygon**: `Alt+Drag` inside a polygon moves it, `Alt+Arrows` moves the selected one by
  1 pixel and `Alt+Shift+Arrows` by 10. It stops at the image border. If the window manager uses
  `Alt+Drag` to move windows, use the keys or change that setting of the desktop.
- **Fewer points**: **Edit > Simplify Polygon** (or **Simplify All Polygons**) leaves out points that
  hardly change the outline. The slider sets how far it may move, the preview shows the number of
  points before and after. Points shared with a neighbour stay. One undo step.
- **Shared edges** of touching objects, without gaps or overlaps: turn on **Selection Assistant > Snap to
  Polygons** (`Ctrl+Shift+G`) and points land exactly on the points or edges of other polygons. To
  reuse a whole stretch of a neighbour's outline, place a point on it and `Alt+Click` where the
  common edge ends (`Alt+Shift+Click` takes the longer way round); a dashed line shows the path.
  With **Move Shared Points Together**, dragging a point that several polygons have in common moves
  it in all of them. Hidden polygons are left out.
- **Holes and parts**: draw the hole as a polygon of its own, select the object, choose **Edit > Join
  With Polygon** (`Ctrl+Shift+J`) and click the other polygon. One that lies inside becomes a hole,
  one beside it another part of the same object, for example when something covers its middle. The
  result has the class of the selected polygon. The outlines may touch but not cross. **Split Into
  Polygons** (`Ctrl+Shift+K`) makes a polygon of every part and hole again.
- **Undo/redo** (50 steps) and copy/paste of polygons between images.
- **Sequences**: annotate a few images of a sequence and let **Edit > Interpolate Between Images**
  fill the ones in between, see [below](#sequences).
- **View**: zoom to cursor, fit to window, pan, hide polygons, fill with adjustable opacity,
  outlines only, current class only. Data files can be shown in
  [colours](thermal-data.md#colours-on-the-screen) instead of grey.
- **Class guidelines**: a description and example images per class, shown with `F2` while you
  annotate; they are edited in the [Project tab](settings.md#project-tab).

All keys are listed in [Keyboard Shortcuts](shortcuts.md).

## Sequences

For frames of a moving object, such as a recording of a thermal camera:

1. Annotate the first and the last frame and some in between, where the movement changes. Copying a
   polygon to the next of these frames and adjusting it there gives the best result.
2. Choose **Edit > Interpolate Between Images** and the range of images. Every image of the range with
   a label is a key frame; the dialog tells how many images get polygons.
3. Check the result with **AI Tools > Review > Next Unreviewed** (`Ctrl+U`), correct and approve it.
   **Selection Assistant > Fit All Polygons to Edges** can move the outlines to the thermal edges.

The polygons are written as [detections to review](review.md) (`.meta`), so nothing is approved
without you and saved labels never change. Images follow the order of the image list, which is the
order of the file names: use numbers with leading zeros. An object is followed when it has the same
class and the same number of holes and parts in both key frames; of several, the nearest in place and
size are paired. After adding a key frame, run it again with **Replace polygons that are waiting for
review**.

## Click to Mask

A plugin can outline the object you click, without any training. Set up the
[Segment Anything plugin](example-plugins.md#segment-anything-click-to-mask) in the project first.

1. Choose a class and turn on **Selection Assistant > Click to Mask** (`M`).
2. Click the object, or drag a box around it. A dashed line shows the outline.
3. Is a part missing? Click it. Is there too much? `Shift+Click` it. `Ctrl+Z` takes back the last
   click.
4. `Enter` or a right click makes it a polygon of the class, already selected for corrections or for
   **Fit Selected Polygon to Edges**. `Esc` starts over; pressed again, it leaves Click to Mask.

Images of measurements (temperatures, numeric TIFF) work too: the plugin gets them in the shades of
grey PolySeg shows. Holes are not outlined; see "Holes and parts" above.

## Thermal Annotation

1. Make the temperature files available as described in [Thermal Data](thermal-data.md).
2. Turn on isotherms (`Ctrl+I`) to see the temperature structure and read the temperature under
   the cursor in the status bar.
3. Draw with snapping (`Ctrl+G`) or livewire (`Ctrl+W`) so vertices land on thermal edges, or draw
   roughly and use **Fit Selected Polygon to Edges** (`Ctrl+Shift+F`).
4. Open **View > Temperature Statistics** to check the result per polygon.

## AI-Assisted Annotation

**Single image:**
1. Configure a plugin (**AI Tools > Plugin Wizard** or **File > Project Settings > AI / Model**).
2. Run detection on the current image (`Ctrl+D`).
3. The detected polygons are added to the image and saved like manual ones, without a separate
   approval step. Check them, correct them, or remove them with `Ctrl+Z` or `Del`.

**Many images:** see [Batch Detection and Review](review.md).
