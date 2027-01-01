#include "datasetexporter.h"

#include <gtest/gtest.h>
#include <segcore/mask_polygons.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#include <string>
#include <vector>

#include "labelstore.h"
#include "skiponwindows.h"

namespace
{

segcore::Segment MakeSegment(int class_id, std::vector<segcore::Point2D> points)
{
  segcore::Segment s;
  s.class_id = class_id;
  s.points = std::move(points);
  return s;
}

const QStringList kAllFormats = {"segmentation", "bbox", "coco", "mask"};

DatasetExportFormat Format(const QString& name)
{
  return *DatasetExportFormatFromString(name);
}

class DatasetExporterTest : public ::testing::Test
{
 protected:
  void SetUp() override
  {
    ASSERT_TRUE(project_dir_.isValid());
    ASSERT_TRUE(output_dir_.isValid());
    project_ = project_dir_.path();
    output_ = output_dir_.path() + "/dataset";
    store_.SetProjectDirectory(project_);

    AddImage("a.png", 320, 240);
    AddImage("b.png", 320, 240);
    AddImage("c.png", 64, 48);  // no label
    // Label files written exactly as the editor writes them.
    store_.WriteLabels("a.png",
                       {MakeSegment(0, {{10, 20}, {30, 20}, {30, 50}}),
                        MakeSegment(1, {{0, 0}, {319, 0}, {319, 239}, {0, 239}})},
                       320, 240);
    // Class 7 is not defined in the project.
    store_.WriteLabels("b.png", {MakeSegment(7, {{80, 60}, {240, 60}, {160, 180}})}, 320, 240);

    request_.project_directory = project_;
    request_.output_directory = output_;
    request_.images = {"a.png", "b.png", "c.png"};
    request_.classes = {{0, "leg"}, {1, "background \"area\""}};
    request_.description = "Test project";
  }

  void AddImage(const QString& name, int width, int height, const char* format = "PNG")
  {
    ASSERT_TRUE(QDir().mkpath(project_ + "/images"));
    QImage image(width, height, QImage::Format_RGB32);
    image.fill(Qt::gray);
    ASSERT_TRUE(image.save(project_ + "/images/" + name, format));
  }

  static void WriteFile(const QString& path, const QByteArray& bytes)
  {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write(bytes);
  }

  static QByteArray ReadFile(const QString& path)
  {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
      return {};
    return f.readAll();
  }

  static QJsonObject ReadJson(const QString& path)
  {
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(ReadFile(path), &error);
    EXPECT_EQ(error.error, QJsonParseError::NoError) << error.errorString().toStdString();
    return doc.object();
  }

  static QStringList SkippedNames(const DatasetExportResult& result)
  {
    QStringList names;
    for (const DatasetExportSkip& s : result.skipped_images)
      names.append(s.image);
    return names;
  }

  static QString ReasonFor(const DatasetExportResult& result, const QString& image)
  {
    for (const DatasetExportSkip& s : result.skipped_images)
    {
      if (s.image == image)
        return s.reason;
    }
    return {};
  }

  QTemporaryDir project_dir_;
  QTemporaryDir output_dir_;
  QString project_;
  QString output_;
  LabelStore store_;
  DatasetExportRequest request_;
};

}  // namespace

TEST(DatasetExportFormatTest, StringRoundTrip)
{
  for (DatasetExportFormat f :
       {DatasetExportFormat::kSegmentation, DatasetExportFormat::kBoundingBox,
        DatasetExportFormat::kCocoJson, DatasetExportFormat::kMaskPng})
  {
    EXPECT_EQ(DatasetExportFormatFromString(DatasetExportFormatToString(f)), f);
  }
  EXPECT_EQ(DatasetExportFormatToString(DatasetExportFormat::kBoundingBox), "bbox");
  EXPECT_EQ(DatasetExportFormatToString(DatasetExportFormat::kMaskPng), "mask");
  EXPECT_FALSE(DatasetExportFormatFromString("").has_value());
  EXPECT_FALSE(DatasetExportFormatFromString("yolo-obb").has_value());
}

TEST(DatasetExportOptionsTest, DefaultsKeepNativeFormat)
{
  DatasetExportOptions options;
  EXPECT_EQ(options.format, DatasetExportFormat::kSegmentation);
  EXPECT_EQ(options.precision, 6);
}

TEST(DatasetExportSkipsTest, FormatTruncates)
{
  QVector<DatasetExportSkip> skips = {{"a.png", "r1"}, {"b.png", "r2"}, {"c.png", "r3"}};
  EXPECT_EQ(FormatExportSkips(skips, 5), "a.png: r1\nb.png: r2\nc.png: r3");
  EXPECT_EQ(FormatExportSkips(skips, 2), "a.png: r1\nb.png: r2\n...and 1 more");
  EXPECT_EQ(FormatExportSkips({}, 2), "");
}

// Default options reproduce the project's label files byte for byte.
TEST_F(DatasetExporterTest, DefaultSegmentationIsByteIdentical)
{
  const DatasetExportResult result = ExportDataset(request_);
  ASSERT_TRUE(result.ok) << result.error.toStdString();
  EXPECT_EQ(result.exported_images, 2);
  EXPECT_EQ(result.exported_polygons, 3);
  EXPECT_EQ(result.skipped_polygons, 0);
  EXPECT_TRUE(result.skipped_images.isEmpty());
  EXPECT_EQ(ReadFile(output_ + "/labels/a.txt"), ReadFile(project_ + "/labels/a.txt"));
  EXPECT_EQ(ReadFile(output_ + "/labels/b.txt"), ReadFile(project_ + "/labels/b.txt"));
  EXPECT_FALSE(ReadFile(output_ + "/labels/a.txt").isEmpty());
  EXPECT_FALSE(QFile::exists(output_ + "/labels/c.txt"));
  EXPECT_EQ(result.written_files.size(), 2);
}

TEST_F(DatasetExporterTest, PrecisionAppliesToSegmentation)
{
  request_.options.precision = 3;
  ASSERT_TRUE(ExportDataset(request_).ok);
  EXPECT_EQ(ReadFile(output_ + "/labels/b.txt"),
            QByteArray("7 0.250 0.250 0.750 0.250 0.500 0.750\n"));
}

TEST_F(DatasetExporterTest, BoundingBoxExport)
{
  request_.options.format = DatasetExportFormat::kBoundingBox;
  request_.options.precision = 4;
  ASSERT_TRUE(ExportDataset(request_).ok);
  // Triangle x 10..30, y 20..50 and rectangle 0..319 x 0..239 in 320x240.
  EXPECT_EQ(ReadFile(output_ + "/labels/a.txt"), QByteArray("0 0.0625 0.1458 0.0625 0.1250\n"
                                                            "1 0.4984 0.4979 0.9969 0.9958\n"));
}

TEST_F(DatasetExporterTest, OutOfRangeVerticesAreClamped)
{
  WriteFile(project_ + "/labels/b.txt", "0 -0.1 -0.0001 1.2 0 1 1.5\n");
  ASSERT_TRUE(ExportDataset(request_).ok);
  EXPECT_EQ(ReadFile(output_ + "/labels/b.txt"),
            QByteArray("0 0.000000 0.000000 1.000000 0.000000 1.000000 1.000000\n"));
}

TEST_F(DatasetExporterTest, EveryFormatRefusesProjectDirectory)
{
  for (const QString& format : kAllFormats)
  {
    request_.options.format = Format(format);
    request_.output_directory = project_ + "/./";
    request_.replace_previous = true;
    const DatasetExportResult result = ExportDataset(request_);
    EXPECT_FALSE(result.ok) << format.toStdString();
    EXPECT_FALSE(result.error.isEmpty()) << format.toStdString();
    EXPECT_TRUE(result.written_files.isEmpty()) << format.toStdString();
    EXPECT_TRUE(result.removed_files.isEmpty()) << format.toStdString();
  }
  EXPECT_TRUE(QFile::exists(project_ + "/labels/a.txt"));
  EXPECT_FALSE(QFile::exists(project_ + "/instances.json"));
}

// A symlink to the project's labels must neither receive exported files nor be
// cleaned up as a previous export, even with replace_previous.
TEST_F(DatasetExporterTest, SymlinkedLabelsDirectoryIsRefused)
{
  SKIP_ON_WINDOWS("needs symbolic links");
  const QByteArray label_a = ReadFile(project_ + "/labels/a.txt");
  ASSERT_TRUE(QDir().mkpath(output_));
  ASSERT_TRUE(QFile::link(project_ + "/labels", output_ + "/labels"));
  for (const QString& format : kAllFormats)
  {
    request_.options.format = Format(format);
    request_.replace_previous = true;
    const DatasetExportResult result = ExportDataset(request_);
    EXPECT_FALSE(result.ok) << format.toStdString();
    EXPECT_TRUE(result.removed_files.isEmpty()) << format.toStdString();
  }
  EXPECT_EQ(ReadFile(project_ + "/labels/a.txt"), label_a);
  EXPECT_TRUE(QFile::exists(project_ + "/labels/b.txt"));
}

TEST_F(DatasetExporterTest, SymlinkedOutputDirectoryToProjectIsRefused)
{
  SKIP_ON_WINDOWS("needs symbolic links");
  const QString link = output_dir_.path() + "/link";
  ASSERT_TRUE(QFile::link(project_, link));
  request_.output_directory = link;
  request_.replace_previous = true;
  EXPECT_FALSE(ExportDataset(request_).ok);
  EXPECT_TRUE(QFile::exists(project_ + "/labels/a.txt"));
}

TEST_F(DatasetExporterTest, OtherProjectDirectoryIsRefused)
{
  ASSERT_TRUE(QDir().mkpath(output_ + "/labels"));
  WriteFile(output_ + "/other.polyseg", "{}");
  WriteFile(output_ + "/labels/x.txt", "0 0.1 0.1 0.2 0.1 0.2 0.2\n");
  for (const QString& format : kAllFormats)
  {
    request_.options.format = Format(format);
    request_.replace_previous = true;
    const DatasetExportResult result = ExportDataset(request_);
    EXPECT_FALSE(result.ok) << format.toStdString();
    EXPECT_TRUE(result.removed_files.isEmpty()) << format.toStdString();
  }
  EXPECT_TRUE(QFile::exists(output_ + "/labels/x.txt"));
}

TEST_F(DatasetExporterTest, ReplaceRemovesOnlyStaleFilesAfterWriting)
{
  ASSERT_TRUE(QDir().mkpath(output_ + "/labels"));
  WriteFile(output_ + "/labels/a.txt", "old\n");
  WriteFile(output_ + "/labels/stale.txt", "old\n");
  request_.replace_previous = true;
  const DatasetExportResult result = ExportDataset(request_);
  ASSERT_TRUE(result.ok) << result.error.toStdString();
  EXPECT_EQ(result.removed_files, QStringList{output_ + "/labels/stale.txt"});
  EXPECT_FALSE(QFile::exists(output_ + "/labels/stale.txt"));
  EXPECT_EQ(ReadFile(output_ + "/labels/a.txt"), ReadFile(project_ + "/labels/a.txt"));
}

// A write failure must leave the previous export in place.
TEST_F(DatasetExporterTest, FailedWriteKeepsPreviousExport)
{
  ASSERT_TRUE(QDir().mkpath(output_ + "/labels/b.txt"));  // a directory: cannot be written
  WriteFile(output_ + "/labels/stale.txt", "old\n");
  request_.replace_previous = true;
  const DatasetExportResult result = ExportDataset(request_);
  EXPECT_FALSE(result.ok);
  EXPECT_FALSE(result.error.isEmpty());
  EXPECT_TRUE(result.removed_files.isEmpty());
  EXPECT_EQ(ReadFile(output_ + "/labels/stale.txt"), QByteArray("old\n"));
}

TEST_F(DatasetExporterTest, MissingImageIsSkippedAndReported)
{
  QFile::remove(project_ + "/images/b.png");
  const DatasetExportResult result = ExportDataset(request_);
  ASSERT_TRUE(result.ok);
  EXPECT_EQ(result.exported_images, 1);
  EXPECT_EQ(SkippedNames(result), QStringList{"b.png"});
  EXPECT_EQ(ReasonFor(result, "b.png"), "image size could not be read");
  EXPECT_FALSE(QFile::exists(output_ + "/labels/b.txt"));
}

TEST_F(DatasetExporterTest, EmptyLabelFileIsSkippedAndReported)
{
  WriteFile(project_ + "/labels/b.txt", "");
  const DatasetExportResult result = ExportDataset(request_);
  ASSERT_TRUE(result.ok);
  EXPECT_EQ(ReasonFor(result, "b.png"), "label file is empty or cannot be read");
  EXPECT_FALSE(QFile::exists(output_ + "/labels/b.txt"));
}

TEST_F(DatasetExporterTest, LabelWithOnlyShortPolygonsIsSkipped)
{
  WriteFile(project_ + "/labels/b.txt", "0 0.1 0.2 0.3 0.4\n\n1 0.5 0.5\n");
  for (const QString& format : kAllFormats)
  {
    request_.options.format = Format(format);
    request_.replace_previous = true;
    const DatasetExportResult result = ExportDataset(request_);
    ASSERT_TRUE(result.ok) << format.toStdString();
    EXPECT_EQ(result.exported_images, 1) << format.toStdString();
    EXPECT_EQ(result.skipped_polygons, 2) << format.toStdString();
    EXPECT_EQ(ReasonFor(result, "b.png"), "no exportable polygon (2 skipped)")
        << format.toStdString();
  }
  EXPECT_FALSE(QFile::exists(output_ + "/labels/b.txt"));
}

TEST_F(DatasetExporterTest, ReportsImagesWithUnreadableLabelLines)
{
  WriteFile(project_ + "/labels/b.txt",
            "0 0.1 0.1 0.5 0.1 0.5 0.5\n0 0.5 0.5 0.2 0.3\n0 0.1 0.1 0.5 0.1 0.5 0.5 0.9\n");
  const DatasetExportResult result = ExportDataset(request_);
  ASSERT_TRUE(result.ok);
  EXPECT_EQ(result.skipped_polygons, 1);
  // a.png has two polygons; b.png keeps its first line and the odd-token line
  EXPECT_EQ(result.exported_images, 2);
  EXPECT_EQ(result.exported_polygons, 4);
  EXPECT_EQ(ReadFile(output_ + "/labels/b.txt").count('\n'), 2);
  ASSERT_EQ(result.unreadable_label_lines.size(), 1);
  EXPECT_EQ(result.unreadable_label_lines[0].image, "b.png");
  EXPECT_EQ(result.unreadable_label_lines[0].reason,
            "line 2: too few points; line 3: odd number of coordinates, last token ignored");
}

TEST_F(DatasetExporterTest, ZeroAreaPolygonsSkippedForBoxesAndCoco)
{
  store_.WriteLabels("b.png",
                     {MakeSegment(0, {{10, 10}, {20, 20}, {30, 30}}),  // collinear
                      MakeSegment(0, {{10, 10}, {10, 20}, {10, 40}}),  // zero width
                      MakeSegment(0, {{10, 10}, {20, 10}, {20, 20}})},
                     320, 240);
  request_.images = {"b.png"};

  ASSERT_TRUE(ExportDataset(request_).ok);  // native format keeps every polygon
  EXPECT_EQ(ReadFile(output_ + "/labels/b.txt"), ReadFile(project_ + "/labels/b.txt"));

  for (const QString& format : {QString("bbox"), QString("coco")})
  {
    request_.options.format = Format(format);
    request_.replace_previous = true;
    const DatasetExportResult result = ExportDataset(request_);
    ASSERT_TRUE(result.ok) << format.toStdString();
    EXPECT_EQ(result.exported_polygons, 1) << format.toStdString();
    EXPECT_EQ(result.skipped_polygons, 2) << format.toStdString();
  }
  EXPECT_EQ(ReadJson(output_ + "/instances.json")["annotations"].toArray().size(), 1);
}

// IsZeroArea only absorbs the 6-decimal resolution of the label file: a real
// polygon 0.01 px wide and 100 px long is exported.
TEST_F(DatasetExporterTest, ThinPolygonIsNotZeroArea)
{
  store_.WriteLabels("b.png", {MakeSegment(0, {{10, 10}, {10.01, 10}, {10.01, 110}, {10, 110}})},
                     320, 240);
  request_.images = {"b.png"};
  for (const QString& format : {QString("bbox"), QString("coco")})
  {
    request_.options.format = Format(format);
    request_.replace_previous = true;
    const DatasetExportResult result = ExportDataset(request_);
    ASSERT_TRUE(result.ok) << format.toStdString();
    EXPECT_EQ(result.exported_polygons, 1) << format.toStdString();
    EXPECT_EQ(result.skipped_polygons, 0) << format.toStdString();
  }
}

TEST_F(DatasetExporterTest, LabelNameCollisionSkipsSecondImage)
{
  AddImage("a.bmp", 320, 240, "BMP");  // uses labels/a.txt like a.png
  request_.images = {"a.png", "a.bmp", "b.png"};
  const DatasetExportResult result = ExportDataset(request_);
  ASSERT_TRUE(result.ok);
  EXPECT_EQ(result.exported_images, 2);
  EXPECT_EQ(SkippedNames(result), QStringList{"a.bmp"});
  EXPECT_TRUE(ReasonFor(result, "a.bmp").contains("a.png"));
}

TEST_F(DatasetExporterTest, NothingToExportFailsWithoutFiles)
{
  QFile::remove(project_ + "/labels/a.txt");
  QFile::remove(project_ + "/labels/b.txt");
  for (bool with_split : {false, true})
  {
    for (const QString& format : kAllFormats)
    {
      request_.options.format = Format(format);
      request_.splits.clear();
      if (with_split)
        request_.splits = {{"a.png", "train"}, {"b.png", "val"}};
      const DatasetExportResult result = ExportDataset(request_);
      EXPECT_FALSE(result.ok) << format.toStdString() << with_split;
      EXPECT_TRUE(result.error.startsWith("Nothing to export")) << result.error.toStdString();
      EXPECT_TRUE(result.written_files.isEmpty());
    }
  }
  EXPECT_FALSE(QFileInfo::exists(output_));
}

TEST_F(DatasetExporterTest, PreviousExportNeedsReplaceAndOnlyOwnedFilesAreDeleted)
{
  WriteFile(output_ + "/labels/stale.txt", "0 0.1 0.1 0.2 0.1 0.2 0.2\n");
  WriteFile(output_ + "/instances_old.json", "{}");
  WriteFile(output_ + "/notes.txt", "keep");
  WriteFile(output_ + "/labels/readme.md", "keep");
  EXPECT_EQ(FindPreviousExportFiles(output_),
            (QStringList{output_ + "/labels/stale.txt", output_ + "/instances_old.json"}));

  // Without replace_previous nothing is touched.
  DatasetExportResult result = ExportDataset(request_);
  EXPECT_FALSE(result.ok);
  EXPECT_TRUE(result.error.contains("previous export"));
  EXPECT_TRUE(QFile::exists(output_ + "/labels/stale.txt"));
  EXPECT_FALSE(QFile::exists(output_ + "/labels/a.txt"));

  request_.replace_previous = true;
  result = ExportDataset(request_);
  ASSERT_TRUE(result.ok) << result.error.toStdString();
  EXPECT_EQ(result.removed_files.size(), 2);
  EXPECT_FALSE(QFile::exists(output_ + "/labels/stale.txt"));
  EXPECT_FALSE(QFile::exists(output_ + "/instances_old.json"));
  EXPECT_TRUE(QFile::exists(output_ + "/labels/a.txt"));
  EXPECT_EQ(ReadFile(output_ + "/notes.txt"), QByteArray("keep"));
  EXPECT_EQ(ReadFile(output_ + "/labels/readme.md"), QByteArray("keep"));
}

TEST_F(DatasetExporterTest, CocoWithoutSplitStructure)
{
  request_.options.format = DatasetExportFormat::kCocoJson;
  const DatasetExportResult result = ExportDataset(request_);
  ASSERT_TRUE(result.ok) << result.error.toStdString();
  ASSERT_EQ(result.written_files, QStringList{output_ + "/instances.json"});
  EXPECT_EQ(result.exported_images, 2);
  EXPECT_EQ(result.exported_polygons, 3);

  const QJsonObject root = ReadJson(output_ + "/instances.json");
  EXPECT_EQ(root["info"].toObject()["description"].toString(), "Test project");
  EXPECT_TRUE(root["licenses"].isArray());

  const QJsonArray images = root["images"].toArray();
  ASSERT_EQ(images.size(), 2);  // c.png has no label
  EXPECT_EQ(images[0].toObject()["id"].toInt(), 1);
  EXPECT_EQ(images[0].toObject()["file_name"].toString(), "a.png");
  EXPECT_EQ(images[0].toObject()["width"].toInt(), 320);
  EXPECT_EQ(images[0].toObject()["height"].toInt(), 240);
  EXPECT_EQ(images[1].toObject()["id"].toInt(), 2);

  const QJsonArray annotations = root["annotations"].toArray();
  ASSERT_EQ(annotations.size(), 3);
  const QJsonObject first = annotations[0].toObject();
  EXPECT_EQ(first["id"].toInt(), 1);
  EXPECT_EQ(first["image_id"].toInt(), 1);
  EXPECT_EQ(first["category_id"].toInt(), 0);
  EXPECT_EQ(first["iscrowd"].toInt(), 0);
  // Round trip: pixel vertices are the ones the editor wrote to a.txt (rounded
  // to the resolution of the label file, so no 6-decimal noise).
  const QJsonArray polygon = first["segmentation"].toArray()[0].toArray();
  const QVector<int> expected = {10, 20, 30, 20, 30, 50};
  ASSERT_EQ(polygon.size(), expected.size());
  for (int i = 0; i < expected.size(); ++i)
    EXPECT_EQ(polygon[i].toDouble(), expected[i]) << i;
  EXPECT_EQ(first["bbox"].toArray(), (QJsonArray{10, 20, 20, 30}));
  EXPECT_DOUBLE_EQ(first["area"].toDouble(), 300.0);
  EXPECT_EQ(annotations[1].toObject()["bbox"].toArray(), (QJsonArray{0, 0, 319, 239}));
  EXPECT_DOUBLE_EQ(annotations[1].toObject()["area"].toDouble(), 319.0 * 239.0);
  EXPECT_EQ(annotations[2].toObject()["image_id"].toInt(), 2);
  EXPECT_EQ(annotations[2].toObject()["category_id"].toInt(), 7);

  const QJsonArray categories = root["categories"].toArray();
  ASSERT_EQ(categories.size(), 3);
  EXPECT_EQ(categories[0].toObject()["id"].toInt(), 0);
  EXPECT_EQ(categories[0].toObject()["name"].toString(), "leg");
  EXPECT_EQ(categories[1].toObject()["name"].toString(), "background \"area\"");
  EXPECT_EQ(categories[2].toObject()["id"].toInt(), 7);
  EXPECT_EQ(categories[2].toObject()["name"].toString(), "class_7");
}

TEST_F(DatasetExporterTest, CocoIsSplitAware)
{
  for (const QString& name : {QString("d.png"), QString("e.png"), QString("f.png")})
  {
    AddImage(name, 320, 240);
    store_.WriteLabels(name, {MakeSegment(0, {{0, 0}, {10, 0}, {0, 10}})}, 320, 240);
  }
  request_.images = {"a.png", "b.png", "c.png", "d.png", "e.png", "f.png"};
  // e.png has no assignment, f.png an unknown split, c.png is unlabeled.
  request_.splits = {{"a.png", "train"},
                     {"b.png", "val"},
                     {"c.png", "test"},
                     {"d.png", "train"},
                     {"f.png", "../holdout"}};
  request_.options.format = DatasetExportFormat::kCocoJson;

  const DatasetExportResult result = ExportDataset(request_);
  ASSERT_TRUE(result.ok) << result.error.toStdString();
  EXPECT_EQ(result.exported_images, 3);
  EXPECT_EQ(result.exported_polygons, 4);  // a: 2, b: 1, d: 1
  EXPECT_EQ(SkippedNames(result), (QStringList{"e.png", "f.png"}));
  EXPECT_EQ(ReasonFor(result, "e.png"), "no split assignment");
  EXPECT_TRUE(ReasonFor(result, "f.png").contains("not one of train/val/test"));
  EXPECT_EQ(result.written_files,
            (QStringList{output_ + "/instances_train.json", output_ + "/instances_val.json"}));
  EXPECT_FALSE(QFile::exists(output_ + "/instances_test.json"));
  EXPECT_FALSE(QFile::exists(output_ + "/instances.json"));
  EXPECT_EQ(QDir(output_).entryList(QDir::Files).size(), 2);

  const QJsonObject train = ReadJson(output_ + "/instances_train.json");
  const QJsonArray train_images = train["images"].toArray();
  ASSERT_EQ(train_images.size(), 2);
  EXPECT_EQ(train_images[0].toObject()["file_name"].toString(), "a.png");
  EXPECT_EQ(train_images[1].toObject()["file_name"].toString(), "d.png");
  EXPECT_EQ(train_images[1].toObject()["id"].toInt(), 4);  // ids unique across splits
  EXPECT_EQ(train["annotations"].toArray().size(), 3);
  EXPECT_EQ(train["annotations"].toArray()[2].toObject()["image_id"].toInt(), 4);

  const QJsonObject val = ReadJson(output_ + "/instances_val.json");
  ASSERT_EQ(val["images"].toArray().size(), 1);
  EXPECT_EQ(val["images"].toArray()[0].toObject()["id"].toInt(), 2);
  // Every split file carries the full category list.
  EXPECT_EQ(val["categories"].toArray().size(), 3);
}

TEST_F(DatasetExporterTest, Utf8FileNameInCoco)
{
  const QString name = QString::fromUtf8("caf\xc3\xa9 leg.png");
  AddImage(name, 320, 240);
  store_.WriteLabels(name, {MakeSegment(0, {{0, 0}, {10, 0}, {0, 10}})}, 320, 240);
  request_.images = {name};
  request_.options.format = DatasetExportFormat::kCocoJson;
  ASSERT_TRUE(ExportDataset(request_).ok);
  EXPECT_EQ(ReadJson(output_ + "/instances.json")["images"]
                .toArray()[0]
                .toObject()["file_name"]
                .toString(),
            name);
}

namespace
{

class MaskExportTest : public DatasetExporterTest
{
 protected:
  void SetUp() override
  {
    DatasetExporterTest::SetUp();
    request_.options.format = DatasetExportFormat::kMaskPng;
    AddImage("s.png", 6, 4);
    request_.images = {"s.png"};
  }

  void Label(const QString& image, const std::vector<segcore::Segment>& segments, int width = 6,
             int height = 4)
  {
    ASSERT_TRUE(store_.WriteLabels(image, segments, width, height));
  }

  // The pixel values as digits, one string per row; the file has to be 8-bit greyscale.
  std::vector<std::string> ReadMask(const QString& name) const
  {
    const QByteArray bytes = ReadFile(output_ + "/masks/" + name);
    EXPECT_GT(bytes.size(), 26);
    if (bytes.size() <= 26)
      return {};
    EXPECT_EQ(bytes[24], 8);  // IHDR: bit depth
    EXPECT_EQ(bytes[25], 0);  // IHDR: colour type greyscale
    for (const char* chunk : {"PLTE", "gAMA", "sRGB", "iCCP", "tRNS"})
      EXPECT_FALSE(bytes.contains(chunk)) << chunk;
    const QImage mask = QImage::fromData(bytes);
    EXPECT_EQ(mask.format(), QImage::Format_Grayscale8);
    std::vector<std::string> rows;
    for (int y = 0; y < mask.height(); ++y)
    {
      std::string row;
      for (int x = 0; x < mask.width(); ++x)
        row += static_cast<char>('0' + mask.constScanLine(y)[x]);
      rows.push_back(row);
    }
    return rows;
  }

  QJsonArray Classes() const
  {
    const QJsonObject json = ReadJson(output_ + "/mask_classes.json");
    EXPECT_EQ(json["background"].toInt(-1), 0);
    return json["classes"].toArray();
  }
};

using Rows = std::vector<std::string>;

segcore::Segment Square(int class_id, double x0, double y0, double x1, double y1)
{
  return MakeSegment(class_id, {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}});
}

}  // namespace

TEST_F(MaskExportTest, WritesClassValuesAndLaterPolygonWins)
{
  Label("s.png", {Square(1, 0, 0, 3, 3), Square(0, 2, 1, 5, 4)});
  const DatasetExportResult result = ExportDataset(request_);
  ASSERT_TRUE(result.ok) << result.error.toStdString();
  EXPECT_EQ(result.exported_images, 1);
  EXPECT_EQ(result.exported_polygons, 2);
  EXPECT_EQ(result.skipped_polygons, 0);
  EXPECT_EQ(result.written_files,
            (QStringList{output_ + "/mask_classes.json", output_ + "/masks/s.png"}));
  EXPECT_EQ(ReadMask("s.png"), (Rows{"222000", "221110", "221110", "001110"}));
  EXPECT_FALSE(QFile::exists(output_ + "/labels"));
}

// The value follows the order of the project classes, not their ids; ids only found in label
// files come after them.
TEST_F(MaskExportTest, ClassesFileNamesTheValues)
{
  request_.classes = {{5, "foot"}, {2, "leg"}};
  Label("s.png", {Square(9, 0, 0, 1, 1), Square(7, 1, 0, 2, 1), Square(2, 2, 0, 3, 1),
                  Square(5, 3, 0, 4, 1)});
  ASSERT_TRUE(ExportDataset(request_).ok);
  EXPECT_EQ(ReadMask("s.png"), (Rows{"432100", "000000", "000000", "000000"}));
  const QJsonArray classes = Classes();
  ASSERT_EQ(classes.size(), 4);
  const QVector<int> ids = {5, 2, 7, 9};
  const QStringList names = {"foot", "leg", "class_7", "class_9"};
  for (int i = 0; i < 4; ++i)
  {
    const QJsonObject entry = classes[i].toObject();
    EXPECT_EQ(entry["value"].toInt(), i + 1);
    EXPECT_EQ(entry["class_id"].toInt(), ids[i]);
    EXPECT_EQ(entry["name"].toString(), names[i]);
  }
}

TEST_F(MaskExportTest, AtMost255Classes)
{
  request_.classes.clear();
  for (int i = 0; i < 255; ++i)
    request_.classes.append({i, QString("c%1").arg(i)});
  Label("s.png", {Square(254, 0, 0, 6, 4)});
  ASSERT_TRUE(ExportDataset(request_).ok);
  const QImage mask(output_ + "/masks/s.png");
  ASSERT_EQ(mask.format(), QImage::Format_Grayscale8);
  EXPECT_EQ(mask.constScanLine(3)[5], 255);

  request_.output_directory = output_dir_.path() + "/refused";
  request_.classes.append({255, "one too many"});
  const DatasetExportResult result = ExportDataset(request_);
  EXPECT_FALSE(result.ok);
  EXPECT_TRUE(result.error.contains("255")) << result.error.toStdString();
  EXPECT_FALSE(QFile::exists(request_.output_directory));
}

TEST_F(MaskExportTest, HolesAndPolygonsBeyondTheImage)
{
  // A ring around the pixels (2, 1) and (3, 1), connected by a bridge
  Label("s.png",
        {MakeSegment(
            0, {{1, 0}, {2, 1}, {2, 2}, {4, 2}, {4, 1}, {2, 1}, {1, 0}, {5, 0}, {5, 3}, {1, 3}})});
  ASSERT_TRUE(ExportDataset(request_).ok);
  EXPECT_EQ(ReadMask("s.png"), (Rows{"011110", "010010", "011110", "000000"}));

  // A triangle that leaves the image on the left: clamped vertices would change its slope
  WriteFile(project_ + "/labels/s.txt", "0 -0.5 0 0.5 0 -0.5 1.5\n");
  request_.replace_previous = true;
  ASSERT_TRUE(ExportDataset(request_).ok);
  EXPECT_EQ(ReadMask("s.png"), (Rows{"110000", "100000", "000000", "000000"}));
}

// Only an image reviewed as empty is a negative example.
TEST_F(MaskExportTest, OnlyReviewedEmptyImagesGiveZeroMasks)
{
  for (const QString& name : {QString("blank.png"), QString("bad.png"), QString("tiny.png"),
                              QString("line.png"), QString("none.png")})
    AddImage(name, 6, 4);
  request_.images = {"s.png", "blank.png", "bad.png", "tiny.png", "line.png", "none.png"};
  WriteFile(project_ + "/labels/s.txt", "");
  WriteFile(project_ + "/labels/blank.txt", "\n");
  WriteFile(project_ + "/labels/bad.txt", "0 0.1 0.2 0.3 0.4\n");
  Label("tiny.png", {Square(0, 1.6, 1.6, 2.4, 2.4)});
  Label("line.png", {MakeSegment(0, {{0.5, 0.5}, {1.5, 1.5}, {3.5, 3.5}}),
                     MakeSegment(0, {{2, 2}, {2, 2}, {2, 2}})});
  const DatasetExportResult result = ExportDataset(request_);
  ASSERT_TRUE(result.ok) << result.error.toStdString();
  EXPECT_EQ(result.exported_images, 2);
  EXPECT_EQ(result.exported_polygons, 0);
  EXPECT_EQ(result.skipped_polygons, 4);
  EXPECT_EQ(ReadMask("s.png"), Rows(4, "000000"));
  EXPECT_EQ(ReadMask("blank.png"), Rows(4, "000000"));
  EXPECT_EQ(SkippedNames(result), (QStringList{"bad.png", "line.png", "tiny.png"}));
  EXPECT_EQ(ReasonFor(result, "tiny.png"), "no polygon covers the centre of a pixel");
  EXPECT_EQ(QDir(output_ + "/masks").entryList(QDir::Files).size(), 2);

  // Nothing but skipped images: no file at all
  request_.images = {"tiny.png"};
  request_.output_directory = output_dir_.path() + "/none";
  const DatasetExportResult nothing = ExportDataset(request_);
  EXPECT_FALSE(nothing.ok);
  EXPECT_TRUE(nothing.error.startsWith("Nothing to export"));
  EXPECT_TRUE(nothing.written_files.isEmpty());
}

TEST_F(MaskExportTest, SelfIntersectingPolygonIsDrawn)
{
  // Both triangles have the same area, so the signed area is zero
  Label("s.png", {MakeSegment(0, {{0, 0}, {4, 3.2}, {4, 0}, {0, 3.2}})});
  ASSERT_TRUE(ExportDataset(request_).ok);
  EXPECT_EQ(ReadMask("s.png"), (Rows{"100100", "111100", "100100", "000000"}));
}

TEST_F(MaskExportTest, TracingTheMaskGivesTheSameLabels)
{
  const std::vector<segcore::Point2D> shape = {{1, 0}, {4, 0}, {4, 2}, {5, 2},
                                               {5, 4}, {2, 4}, {2, 2}, {1, 2}};
  Label("s.png", {MakeSegment(0, shape)});
  ASSERT_TRUE(ExportDataset(request_).ok);
  const QImage image(output_ + "/masks/s.png");
  std::vector<uint8_t> mask;
  for (int y = 0; y < image.height(); ++y)
    mask.insert(mask.end(), image.constScanLine(y), image.constScanLine(y) + image.width());
  const segcore::MaskPolygons traced = segcore::TraceMask(mask, 6, 4);
  ASSERT_EQ(traced.outer.size(), 1U);
  EXPECT_TRUE(traced.holes.empty());
  EXPECT_EQ(traced.outer[0], shape);
}

TEST_F(MaskExportTest, FileNamesAndSharedStem)
{
  AddImage("s.bmp", 6, 4, "BMP");
  AddImage("x.y.PNG", 6, 4);
  request_.images = {"s.png", "s.bmp", "x.y.PNG"};
  request_.splits = {{"s.png", "train"}, {"x.y.PNG", "val"}};  // not used by masks
  Label("s.png", {Square(0, 0, 0, 1, 1)});
  Label("x.y.PNG", {Square(0, 0, 0, 1, 1)});
  const DatasetExportResult result = ExportDataset(request_);
  ASSERT_TRUE(result.ok);
  EXPECT_EQ(SkippedNames(result), QStringList{"s.bmp"});
  EXPECT_EQ(QDir(output_ + "/masks").entryList(QDir::Files), (QStringList{"s.png", "x.y.png"}));
}

TEST_F(MaskExportTest, ReplacesExactlyTheFilesOfAnEarlierExport)
{
  Label("s.png", {Square(0, 0, 0, 1, 1)});
  ASSERT_TRUE(ExportDataset(request_).ok);
  WriteFile(output_ + "/masks/stale.png", "old");
  WriteFile(output_ + "/masks/notes.txt", "keep");
  WriteFile(output_ + "/labels/stale.txt", "old");
  EXPECT_EQ(FindPreviousExportFiles(output_),
            (QStringList{output_ + "/labels/stale.txt", output_ + "/masks/s.png",
                         output_ + "/masks/stale.png", output_ + "/mask_classes.json"}));
  EXPECT_FALSE(ExportDataset(request_).ok);

  request_.replace_previous = true;
  DatasetExportResult result = ExportDataset(request_);
  ASSERT_TRUE(result.ok) << result.error.toStdString();
  EXPECT_EQ(result.removed_files,
            (QStringList{output_ + "/labels/stale.txt", output_ + "/masks/stale.png"}));

  request_.options.format = DatasetExportFormat::kSegmentation;
  result = ExportDataset(request_);
  ASSERT_TRUE(result.ok) << result.error.toStdString();
  EXPECT_FALSE(QFile::exists(output_ + "/masks/s.png"));
  EXPECT_FALSE(QFile::exists(output_ + "/mask_classes.json"));
  EXPECT_TRUE(QFile::exists(output_ + "/masks/notes.txt"));
}

// PNG files in masks/ without the classes file belong to the user.
TEST_F(MaskExportTest, ForeignMasksAreNeverTouched)
{
  Label("s.png", {Square(0, 0, 0, 1, 1)});
  WriteFile(output_ + "/masks/s.png", "mine");
  EXPECT_TRUE(FindPreviousExportFiles(output_).isEmpty());
  request_.replace_previous = true;
  const DatasetExportResult result = ExportDataset(request_);
  EXPECT_FALSE(result.ok);
  EXPECT_TRUE(result.error.contains("not from an export")) << result.error.toStdString();
  request_.options.format = DatasetExportFormat::kCocoJson;
  EXPECT_TRUE(ExportDataset(request_).ok);
  EXPECT_EQ(ReadFile(output_ + "/masks/s.png"), QByteArray("mine"));
}

TEST_F(MaskExportTest, MasksFolderOfTheProjectIsRefused)
{
  SKIP_ON_WINDOWS("needs symbolic links");
  Label("s.png", {Square(0, 0, 0, 1, 1)});
  const QByteArray image = ReadFile(project_ + "/images/s.png");
  // The project's images/ is a link to the folder the masks would go to
  ASSERT_TRUE(QDir().mkpath(output_));
  ASSERT_TRUE(QDir().rename(project_ + "/images", output_ + "/masks"));
  ASSERT_TRUE(QFile::link(output_ + "/masks", project_ + "/images"));
  request_.replace_previous = true;
  EXPECT_TRUE(ExportDataset(request_).error.contains("/images"));

  request_.output_directory = output_dir_.path() + "/linked";
  ASSERT_TRUE(QDir().mkpath(request_.output_directory));
  ASSERT_TRUE(QFile::link(output_ + "/masks", request_.output_directory + "/masks"));
  EXPECT_TRUE(ExportDataset(request_).error.contains("symbolic link"));
  // A classes file would make the other formats clean up masks/
  WriteFile(request_.output_directory + "/mask_classes.json", "{}");
  request_.options.format = DatasetExportFormat::kSegmentation;
  EXPECT_TRUE(ExportDataset(request_).error.contains("symbolic link"));
  EXPECT_EQ(ReadFile(output_ + "/masks/s.png"), image);
}

TEST_F(MaskExportTest, WriteFailuresAreReported)
{
  Label("s.png", {Square(0, 0, 0, 1, 1)});
  ASSERT_TRUE(QDir().mkpath(output_ + "/masks/s.png"));  // a directory: cannot be written
  DatasetExportResult result = ExportDataset(request_);
  EXPECT_FALSE(result.ok);
  EXPECT_TRUE(result.error.contains("masks/s.png")) << result.error.toStdString();

  request_.output_directory = output_dir_.path() + "/other";
  ASSERT_TRUE(QDir().mkpath(request_.output_directory + "/mask_classes.json"));
  request_.replace_previous = true;
  result = ExportDataset(request_);
  EXPECT_FALSE(result.ok);
  EXPECT_TRUE(result.error.contains("mask_classes.json")) << result.error.toStdString();
  EXPECT_FALSE(QFile::exists(request_.output_directory + "/masks"));
}

TEST_F(MaskExportTest, ImpossibleImageSizeIsSkipped)
{
  WriteFile(project_ + "/labels/s.txt", "");
  request_.image_size = [](const QString&) { return QSize(2000000000, 2000000000); };
  const DatasetExportResult result = ExportDataset(request_);
  EXPECT_FALSE(result.ok);
  EXPECT_TRUE(ReasonFor(result, "s.png").startsWith("not enough memory"))
      << ReasonFor(result, "s.png").toStdString();
}

TEST(DatasetExporterArgsTest, RequiresDirectories)
{
  EXPECT_FALSE(ExportDataset(DatasetExportRequest{}).ok);
}
