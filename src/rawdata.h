#ifndef RAWDATA_H
#define RAWDATA_H

#include <QImage>
#include <QSize>
#include <QString>
#include <QStringList>

#include "projectconfig.h"

// Raw data files (thermal TXT frames, RawDataConfig) used as project images without a PNG copy
// in images/ (PS-981). They are rendered in memory with MetadataImporter; the label stem is the
// stem of the data file. No widgets.
//
// Every function also accepts raster images, so callers need not tell the two apart.
namespace rawdata
{

// True when the suffix of `file` is one of `config.extensions`, ignoring case.
bool IsRawFile(const QString& file, const RawDataConfig& config);

// Files of <project>/images shown as project images, sorted by name: raster images, and raw
// data files that are not the temperature source of one of them. "a.txt" next to "a.png" or
// "metadata_a_4x3.png" stays what it was before raw files were listed. No raw file is listed
// when images/ and labels/ are the same directory: its label file would replace it.
QStringList ListImages(const QString& project_directory, const ProjectConfig& config);

// Why the raw file cannot be shown, from its first line only (cheap, for every file of a
// scan); empty when the header is fine and for raster images. The values are checked by
// LoadImage().
QString HeaderProblem(const QString& path, const RawDataConfig& config);

// The image to annotate; null with `error` set when the file cannot be read.
QImage LoadImage(const QString& path, const RawDataConfig& config, QString* error);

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
