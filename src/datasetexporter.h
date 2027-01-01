#ifndef DATASETEXPORTER_H
#define DATASETEXPORTER_H

#include <QMap>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QVector>

#include <functional>

#include "datasetexportoptions.h"

// Export of a whole project into a dataset directory, outside the project.
// Widget-free (QtCore, QtGui for image sizes, segcore, LabelStore) so that it
// can be unit tested without a QApplication.
//
// The project's own label files are never written: they stay in the native
// format (`class_id x1 y1 ...`, six decimals) whatever the export options are.

struct DatasetExportClass
{
  int id = 0;  // class id stored in the label files
  QString name;
};

struct DatasetExportRequest
{
  QString project_directory;
  QString output_directory;
  QStringList images;  // file names relative to <project>/images, in export order
  QVector<DatasetExportClass> classes;
  // image file name -> split name. Empty when the project has no split. Only
  // the COCO format uses it; see ExportDataset().
  QMap<QString, QString> splits;
  QString description;  // COCO info.description, usually the project name
  DatasetExportOptions options;
  // Size of an image file (absolute path); unset: read by QImageReader. Set for projects with
  // raw data files, which Qt cannot read.
  std::function<QSize(const QString& path)> image_size;
  // When the output directory holds files of a previous export
  // (FindPreviousExportFiles()), delete exactly those files before writing.
  // When false, such files make the export fail without touching anything.
  bool replace_previous = false;
};

// A labeled image that was not exported, with a human-readable reason.
struct DatasetExportSkip
{
  QString image;
  QString reason;
};

struct DatasetExportResult
{
  bool ok = false;
  QString error;              // set when ok is false
  int exported_images = 0;    // images written to the output
  int exported_polygons = 0;  // polygons written
  // polygons left out: < 3 vertices, zero area for boxes/COCO, no pixel for masks
  int skipped_polygons = 0;
  QVector<DatasetExportSkip> skipped_images;  // labeled images left out
  // Images whose label file has lines that could not be read exactly (skipped
  // lines or an ignored trailing token); the reason lists them. These images
  // may still be exported with their remaining polygons.
  QVector<DatasetExportSkip> unreadable_label_lines;
  QStringList removed_files;                  // previous export files deleted (replace_previous)
  QStringList written_files;                  // absolute paths; on failure the files written so far
};

// Split names accepted in COCO file names (instances_<split>.json).
QStringList DatasetSplitNames();

// Files a previous export may have left in `output_directory`:
// labels/*.txt, instances.json / instances_*.json and, when mask_classes.json
// exists, that file and masks/*.png. Nothing else is ever considered
// exporter-owned.
QStringList FindPreviousExportFiles(const QString& output_directory);

// One "image: reason" line per skip, at most `max_lines` of them, followed by
// "...and N more" when the list is longer.
QString FormatExportSkips(const QVector<DatasetExportSkip>& skips, int max_lines);

// Output layout:
//   kSegmentation, kBoundingBox: <out>/labels/<image complete base name>.txt
//     (the project's label file names; written in text mode like LabelStore).
//   kCocoJson without split: <out>/instances.json.
//   kCocoJson with split:    <out>/instances_<split>.json per split in
//     DatasetSplitNames() that has exported images. Image ids are 1-based
//     positions in `images`: unique across the split files of one export, but
//     not stable across exports when the image list changes.
//   kMaskPng: <out>/masks/<image complete base name>.png, 8-bit greyscale in
//     the size of the image, and <out>/mask_classes.json, which names the pixel
//     values. 0 is background; the project classes are 1, 2, ... in their
//     order, followed by class ids that only occur in label files, ascending.
//     A pixel belongs to a polygon when its centre is inside
//     (segcore::RasterizeOutline()); where polygons overlap, the later line of
//     the label file wins, as it is drawn on top. Splits are not used.
//
// Vertices are clamped to the image ([0, w] x [0, h]), as the editor does; masks
// clip the polygon at the image edge instead.
// Polygons with fewer than kMinPolygonPoints vertices are skipped; the box and
// COCO formats also skip polygons with zero area or a zero-width/height box, masks
// those that cover no pixel. Images without a label file are not exported. An
// image reviewed as empty (empty label file) gives an all-zero mask and is
// skipped by the other formats. Labeled images that cannot be exported are
// skipped and reported in DatasetExportResult::skipped_images: unreadable image
// size, empty or unreadable label file, no exportable polygon, a label file
// shared with an earlier image (a.png and a.jpg both use labels/a.txt), and for
// COCO with a split: no split assignment or a split name outside
// DatasetSplitNames().
//
// The export fails without writing anything when:
//   - the output directory is the project directory, <out>/labels is a
//     symlink, or <out>/labels resolves to the project's labels directory;
//   - <out>/masks is a symlink or resolves to the project directory or its
//     images or labels directory (masks, or when mask_classes.json exists);
//   - masks: there are more than 255 classes, or <out>/masks holds PNG files but
//     no mask_classes.json tells that they come from an export;
//   - nothing can be exported;
//   - previous export files exist and replace_previous is false.
// With replace_previous the new files are written first; previous export files
// that were not rewritten are removed only after every write succeeded.
DatasetExportResult ExportDataset(const DatasetExportRequest& request);

#endif  // DATASETEXPORTER_H
