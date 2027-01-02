#ifndef RAWDATA_H
#define RAWDATA_H

#include <QImage>
#include <QSize>
#include <QString>
#include <QStringList>

#include <memory>

#include "pixelvalues.h"
#include "projectconfig.h"
#include "thermalpalette.h"

// Raw data files (thermal TXT frames, numeric TIFF files and NumPy arrays, RawDataConfig) used as
// project images without a PNG copy in images/. They are rendered in memory with
// MetadataImporter; the label stem is the stem of the data file. No widgets.
//
// A TIFF file is a raw file when its pixels are measurements (numerictiff.h), whichever list
// has its extension: the project's image extensions or the raw data extensions. Other TIFF
// files stay ordinary images. In the same way a JPEG file with the sensor data of a FLIR camera
// (flirimage.h) is a raw file when RawDataConfig::flir_jpeg is on, and a 16-bit greyscale PNG
// (numericpng.h) when RawDataConfig::png16 is on and the project has no temperature file for it.
// A .npy file (npyfile.h) is always a raw file: no other reader knows it.
//
// Every function also accepts raster images, so callers need not tell the two apart.
namespace rawdata
{

// Colour of the NoData pixels in a rendered file of numbers; every valid pixel is grey.
constexpr QRgb kNoDataColor = 0xffb02030;

// True when the suffix of `path` is one of `config.extensions`, ignoring case. For TIFF, JPEG
// and (with RawDataConfig::png16) PNG files the content decides instead of the extension; it is
// read on every call. Always true for .npy files; ListImages() lists them only when one of the
// extension lists of the project has npy.
bool IsRawFile(const QString& path, const RawDataConfig& config);

// Files of <project>/images shown as project images, sorted by name: raster images, and raw
// data files that are not the temperature source of one of them. "a.txt" next to "a.png" or
// "metadata_a_4x3.png" stays what it was before raw files were listed. No raw file is listed
// when images/ and labels/ are the same directory: its label file would replace it.
QStringList ListImages(const QString& project_directory, const ProjectConfig& config);

// Why the raw file cannot be shown, from its first line or its TIFF, PNG or NumPy header only
// (cheap, for every file of a scan); empty when the header is fine and for raster images. JPEG
// files are not opened. The values are checked by LoadImage().
QString HeaderProblem(const QString& path, const RawDataConfig& config);

// The image to annotate; null with `error` set when the file cannot be read. `values` receives
// the numbers of a numeric TIFF, 16-bit PNG, NumPy array or FLIR JPEG, and null for every other
// file.
QImage LoadImage(const QString& path, const RawDataConfig& config, QString* error,
                 std::shared_ptr<const PixelValues>* values = nullptr);

// The temperatures of the thermal text frame `path`, for which LoadImage() gives no values. Null
// for other files and when the frame cannot be read.
std::shared_ptr<const PixelValues> FrameValues(const QString& path, const RawDataConfig& config);

// Range of the grey levels of a file: the one of the project, or the automatic one of the values.
thermalpalette::Range DisplayRange(const PixelValues& values, const RawDataConfig& config);

// The values in the colours of `palette` over `range`, NoData in kNoDataColor.
QImage ColourImage(const PixelValues& values, const thermalpalette::Range& range,
                   const thermalpalette::Palette& palette);

// Size of LoadImage() without rendering; invalid when unknown.
QSize ImageSize(const QString& path, const RawDataConfig& config);

// Directory of the PNG files made for plugins: <project>/rendered/images.
QString RenderedDirectory(const QString& project_directory);

// Path for a program that reads only raster images (AI plugins). A raster image: `path`. A raw
// file: <project>/rendered/images/<stem>.png, rendered again when the file or the settings
// changed. Empty with `error` set on failure.
QString PluginImagePath(const QString& project_directory, const QString& path,
                        const RawDataConfig& config, QString* error);

// Makes <project>/rendered/labels a link to <project>/labels, because training tools look for
// the labels of ".../images/a.png" in ".../labels/a.txt". False with `error` set on failure.
bool LinkRenderedLabels(const QString& project_directory, QString* error);

}  // namespace rawdata

#endif  // RAWDATA_H
