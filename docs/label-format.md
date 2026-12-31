# Label Format

Label files in `labels/<image base name>.txt`, one polygon per line:

```
class_id x1 y1 x2 y2 x3 y3 ...
```

Coordinates are normalized to `[0.0, 1.0]` and written with 6 decimals. `class_id` is the id of
the project class. This is the YOLO segmentation format.

**Coordinate convention (pixel edges, continuous):** pixel `(i, j)` covers the square
`[i, i+1) x [j, j+1)`, so its centre is `(i+0.5, j+0.5)`. An image of width `w` and height `h`
spans `x` in `[0, w]` and `y` in `[0, h]`; normalized coordinates are `x / w` and `y / h`.

| Image position | Normalized |
|----------------|------------|
| left / top image edge (`x = 0`) | `0.0` |
| centre of the first pixel (`x = 0.5`) | `0.5 / w` |
| centre of the last pixel (`x = w - 0.5`) | `1 - 0.5 / w` |
| right / bottom image edge (`x = w`) | `1.0` |

Coordinates are not rounded to whole pixels. Loading a label file written by PolySeg and saving it
again reproduces it exactly. Files with other precision (hand-written files, older `.meta` files)
are rewritten with 6 decimals on the next save.

**Example:**
```
0 0.123456 0.234567 0.345678 0.456789 0.234567 0.567890
1 0.500000 0.300000 0.550000 0.280000 0.600000 0.320000
```

## Holes and Parts

An object with holes or with several parts is also one line. Its outlines are connected by bridges: a
bridge goes from a vertex of one outline to a vertex of the next one and returns the same way, so its
two ends are repeated exactly. A square `a b c d` with the hole `h i j` is written as

```
a b h i j h b c d
```

A bridge has no width, so programs that fill the line as one polygon get the right area: the hole
stays empty and nothing is added between parts. Some draw the bridge as a thin line, for example
when they rasterize it into a mask. Tools that merge the parts of COCO objects for YOLO training use
the same method. PolySeg finds the outlines again when it reads the line and shows them without the
bridges.

## Unreadable Lines

**Lines PolySeg cannot read** (for example YOLO bounding-box lines, an invalid class id or
non-numeric coordinates) are reported in the log and the status bar. Before the first rewrite of
such a file it is copied to `labels/<name>.txt.bak` (`.bak.1`, `.bak.2`, ... if a backup already
exists). Opening and leaving the image without edits writes nothing.
