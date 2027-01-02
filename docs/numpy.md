# NumPy Arrays

Two-dimensional arrays saved with `numpy.save()`, for example a depth map, a temperature field or the
result of your own script. PolySeg handles a `.npy` file like a [numeric TIFF](numeric-tiff.md): it is
rendered for display, and the numbers of the file are used for the value under the cursor, polygon
statistics, isolines, edges and snapping.

```python
import numpy as np
depth = np.load("frame.npz")["depth"]           # any array of shape (height, width)
np.save("images/frame_001.npy", depth.astype(np.float32))
```

The labels go to `labels/frame_001.txt`. You can also add files with **File > Import Images**.

## Listing

`npy` is one of the raw data extensions of new projects. In a project made by an older version, and in
a new project that takes over the settings of one, add `npy` to **Project Settings > Import/Export >
Raw Data Files > Extensions**. It is not added by itself, because such a project may keep arrays in
`images/` that are no images, such as masks or features. An array with the name of an image
(`a.npy` next to `a.png`) is never listed.

## Supported Files

| | Supported |
|---|---|
| File format | .npy 1.0, 2.0 and 3.0; one array per file |
| Data types | uint8, uint16, int16, int32, float32, float64; either byte order |
| Shape | (height, width), (height, width, 1) or (1, height, width) |
| Element order | C and Fortran |
| Size | Up to 32767 pixels per side and 33,554,432 pixels (8192 x 4096) |

Everything else is refused: the file is marked red in the image list, and selecting it shows the
reason. This includes other data types (bool, int8, int64, float16, complex, structured), more
dimensions, `.npz` archives, and files that are shorter or longer than their array, such as a file with
several arrays. Convert with `astype()` or save one plane, for example `np.save(path, stack[0])`.

Object arrays contain a Python pickle, which can run code when it is loaded. PolySeg never reads
them, and it does not evaluate the file header.

## Precision

PolySeg calculates with float32, which holds about 7 significant digits. uint8, uint16, int16 and
float32 are exact. int32 numbers above 16,777,216 and float64 numbers are rounded to the nearest
float32, before scale and offset are applied. Subtract a large constant in Python if small differences
matter. float64 numbers outside the float32 range (above about 3.4e38) become NoData.

## Settings

Grey range, scale, offset, unit, NoData value and isoline step are the
[settings of numeric TIFF files](numeric-tiff.md#settings) and apply to both. A `.npy` file has no NoData
value of its own. NaN and infinity are always NoData; any other number, such as -9999, must be entered
in the settings. It is compared with the number in the file before it is rounded.

Selection Assistant, statistics, AI plugins and export work as described for
[numeric TIFF](numeric-tiff.md#edge-assist-and-statistics).
