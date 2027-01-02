# Numeric TIFF Images

TIFF files with one band whose pixels are measurements, such as a vegetation index, surface
temperature, raw sensor counts or microscopy intensities. PolySeg renders them for display and uses
the numbers of the file for everything else: the value under the cursor, polygon statistics,
isolines, edges and snapping.

Put the files into `images/` with **File > Import Images** or by hand. No PNG copy is added to
`images/`. They are listed by default. If a project changed its raw data settings before PolySeg
supported TIFF, add `tif, tiff` to **Project Settings > Import/Export > Raw Data Files >
Extensions**.

## Supported Files

| | Supported |
|---|---|
| Sample types | uint16, int16, float32 |
| Bands | 1 |
| Layout | Strips, or tiles not larger than the image; either byte order; BigTIFF |
| Compression | None, LZW, Deflate, PackBits |
| Size | Up to 32767 pixels per side; uint16 and int16 up to 33,554,432 pixels (8192 x 4096), float32 up to 16,777,216 pixels (4096 x 4096) |
| Pages | Only the first one is read |

Files with other sample types (float64, int32, uint32), two bands or more than four bands of
measurements, inverted grey levels (MinIsWhite) or ZSTD, LZMA or LERC compression are refused: they
are marked red in the image list, and selecting one shows the reason. Georeferencing is ignored.
8-bit, palette and RGB(A) TIFF files are ordinary pictures; they are listed when `tif, tiff` is in
the image extensions (**Project Settings > Import/Export**).

## 16-bit PNG Files

Thermal and depth datasets often store measurements as greyscale PNG files with 16 bits per pixel.
With **Project Settings > Import/Export > Show 16-bit greyscale PNG files as measured values**
PolySeg treats them like uint16 TIFF files: the settings below and the rest of this page apply to
them too. Example: a depth image in millimetres with 0 for missing pixels needs scale `0.001`, unit
`m` and NoData `0`.

- The bit depth and the colour type in the file decide, not its name. 8-bit, palette, RGB(A) and
  grey PNG files with an alpha channel stay ordinary pictures.
- Values are read exactly as stored. Gamma and colour profiles in the file are ignored; the grey
  level a file declares transparent (`tRNS`, written by GDAL for NoData) is its NoData value.
- The size limit is that of uint16 TIFF files.
- A PNG with a temperature file of the same name in `images/`, `thermal/` or `temperature/` stays a
  picture, and the temperatures come from that file
  (see [Thermal Data](thermal-data.md#how-temperature-data-reaches-a-project)). The folder set in
  *Selection Assistant Settings > Temperature folder* does not count, because it is not part of the project.

The setting is on in new projects, unless they take over the settings of an open project in which it
is off. It is off in projects made by older versions. Switching it changes only what is shown: the
image list, the image size and the labels stay the same.

## Settings

These settings are stored in the project and apply to all its numeric TIFF files, 16-bit PNG files and
[NumPy arrays](numpy.md):

| Setting | Default | Description |
|---------|---------|-------------|
| Automatic grey range | on | Black and white at the 1st and 99th percentile of the valid pixels of each file |
| Black at / White at | 10 / 40 | The same range for all files, in the unit below, when the automatic range is off |
| Scale, Offset | 1, 0 | Pixel value = stored value * scale + offset |
| Unit | none | Free text of up to 32 characters, shown after every pixel value |
| NoData value | from the file | Stored value (before scale and offset) of pixels without data. It replaces the value in the files (TIFF tag `GDAL_NODATA`, 42113; PNG chunk `tRNS`) |
| Isoline step | automatic | Distance between isolines; automatic gives about ten lines over the display range |

NoData pixels are drawn red and left out of the range, the statistics and the edges. NaN,
infinity and the lowest float32 number (-3.4028235e+38, the usual NoData value of GDAL and QGIS)
are always NoData.

### Example: Landsat Surface Temperature

The surface temperature band ST_B10 of Landsat Collection 2 holds uint16 numbers with
0 as NoData. With scale `0.00341802`, offset `149`, unit `K` and NoData `0`, a pixel stored as 44000
is shown as `299.3929 K`. Offset `-124.15` and unit `°C` give degrees Celsius.

## Selection Assistant and Statistics

The Selection Assistant commands work on these images as on thermal frames, with these differences:

- The status bar always shows the pixel value under the cursor, also with isotherms off.
- **Show Isotherms** uses the isoline step above, not the isotherm step in °C.
- **Temperature Statistics** opens as "Pixel Value Statistics". Its CSV has the columns `value_min`,
  `value_max`, `value_mean`, `value_std`, `delta`, `value_source` and `unit` instead of the
  temperature columns, and the suggested file name is `<name>.value_stats.csv`.
- No temperature file is looked up.

To see the values in colours instead of grey, use
[View > Colours](thermal-data.md#colours-on-the-screen).

## AI Plugins and Export

AI plugins get the rendered PNG from `rendered/images/`, with NoData in red. It is made again after
the file or one of the settings above changed. The project crop is not applied to these images, and
in a COCO export `file_name` is the name of the TIFF or PNG file.

## Building from Source

TIFF files are read by the plugin of the Qt Image Formats module (`qtimageformats`), which is not
part of the base Qt install. Select it in the Qt Online Installer under Additional Libraries, or use
`aqtinstall`:

```bash
aqt install-qt linux desktop 6.8.3 linux_gcc_64 -m qtimageformats -O ~/Qt
```

PolySeg builds and runs without the module, but then it cannot open TIFF files, and the TIFF tests
fail. The AppImage contains the plugin.
