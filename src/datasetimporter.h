#ifndef DATASETIMPORTER_H
#define DATASETIMPORTER_H

#include <segcore/types.h>

#include <QByteArray>
#include <QMap>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>

#include <vector>

// Import of labels made with other tools into a project, in two steps:
//   1. Read*(): the foreign files -> ImportedDataset, with nothing written;
//   2. ImportLabels(): dataset + class mapping -> labels/<image>.txt.
// Widget-free (QtCore, QtGui for image sizes, segcore, LabelStore).
//
// Only labels are imported. Images must already be in the project; they are
// matched by file name (see ImportLabels()).

// One polygon, normalized to the image ([0, 1], pixel-edge convention of Point2D).
struct ImportedObject
{
  int source_class = -1;  // ImportedClass::id
  std::vector<segcore::Point2D> points;
};

struct ImportedImage
{
  QString name;  // file name in the dataset, possibly with directories
  QVector<ImportedObject> objects;
  // Annotations of this image, also those that could not be read. 0 marks a
  // negative example: the image was labeled and holds no object.
  int annotation_count = 0;
};

struct ImportedClass
{
  int id = -1;  // identifies the class within the dataset
  QString name;
  int object_count = 0;
};

struct ImportedDataset
{
  QString error;  // not empty: the dataset could not be read at all
  QVector<ImportedClass> classes;
  QVector<ImportedImage> images;
  // Reason -> number of annotations left out while reading.
  QMap<QString, int> skipped_objects;
  // Files or images left out while reading, and details worth telling.
  QStringList warnings;

  int ObjectCount() const;
};

// COCO instance segmentation (`images`, `annotations`, `categories`). Every
// ring of a polygon segmentation becomes one polygon. RLE masks, compressed or
// not, are traced along the pixel edges and simplified (deviation below one
// pixel); holes are filled. Left out: crowd regions (`iscrowd` 1), annotations
// without a segmentation (boxes only) and degenerate polygons.
ImportedDataset ReadCocoDataset(const QByteArray& json);

// YOLO segmentation: every *.txt below `labels_directory`, one line per object
// (`class x1 y1 x2 y2 ...`, normalized). `class_file` is a data.yaml with
// `names` or a text file with one class name per line; without it the classes
// are named "class_<id>". Box lines (`class cx cy w h`) are left out.
// ImportedImage::name is the path of the label file without ".txt".
ImportedDataset ReadYoloDataset(const QString& labels_directory, const QString& class_file);

// LabelMe: one JSON file per image. Shapes `polygon` and `rectangle` are read;
// other shapes are left out.
ImportedDataset ReadLabelMeDataset(const QStringList& json_files);

// Class names of a YOLO class file: `names` of a YAML file (.yaml, .yml; block or
// inline, list or mapping) or one name per line. Empty when there are none.
QMap<int, QString> ParseYoloClassNames(const QString& text, bool yaml);

struct LabelImportRequest
{
  QString project_directory;
  QStringList images;            // file names relative to <project>/images
  QSet<QString> blocked_images;  // share a label file with another image: never written
  // ImportedClass::id -> project class id. Objects of other classes are left out.
  QMap<int, int> class_map;
  // Replace existing labels; each one is copied to labels/<name>.txt.bak first
  // (LabelStore::BackupLabelFile()). When false, labeled images are left alone.
  bool replace_existing = false;
};

struct LabelImportResult
{
  int imported_images = 0;  // label files written, with or without objects
  int empty_images = 0;     // of these, negative examples
  int imported_objects = 0;
  int backups = 0;
  QMap<QString, int> skipped_objects;  // reason -> count, with those of the dataset
  QStringList already_labeled;         // project images left alone
  QStringList unmatched;               // dataset images without a project image
  QStringList nothing_to_import;       // images whose objects were all left out
  QStringList failed;                  // "image: reason"
  QStringList warnings;                // of the dataset
};

// Writes the labels of `dataset`. A dataset image matches the project image of
// the same file name (directories ignored), otherwise the only project image
// with the same base name; upper and lower case are the same when that is
// unambiguous. A second dataset image for the same project image is reported
// as failed. An image with annotations, all of them left out, gets no label
// file, because an empty one means "reviewed, no objects".
LabelImportResult ImportLabels(const ImportedDataset& dataset, const LabelImportRequest& request);

// Number of project images that ImportLabels() would match and that have a label.
int CountLabeledMatches(const ImportedDataset& dataset, const LabelImportRequest& request);

// The result for the user: a short summary, and all details (empty when there are none).
QString FormatImportSummary(const LabelImportResult& result);
QString FormatImportDetails(const LabelImportResult& result);

#endif  // DATASETIMPORTER_H
