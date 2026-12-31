#include "datasetimporter.h"

#include <gtest/gtest.h>
#include <segcore/geometry.h>
#include <segcore/mask_polygons.h>
#include <segcore/rings.h>

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <algorithm>

#include "labelstore.h"

// Readers of the foreign formats and writing of the label files, without widgets.

namespace
{

const ImportedClass* ClassNamed(const ImportedDataset& dataset, const QString& name)
{
  for (const ImportedClass& cls : dataset.classes)
    if (cls.name == name)
      return &cls;
  return nullptr;
}

class DatasetImportTest : public ::testing::Test
{
 protected:
  void SetUp() override
  {
    ASSERT_TRUE(dir_.isValid());
    ASSERT_TRUE(QDir(dir_.path()).mkpath("project/images"));
    ASSERT_TRUE(QDir(dir_.path()).mkpath("project/labels"));
    request_.project_directory = dir_.filePath("project");
    request_.images = QStringList{"a.png", "b.png", "c.png"};
  }

  QString Write(const QString& relative, const QByteArray& bytes)
  {
    const QString path = dir_.filePath(relative);
    EXPECT_TRUE(QDir().mkpath(QFileInfo(path).path()));
    QFile file(path);
    EXPECT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(bytes);
    return path;
  }

  QByteArray Label(const QString& name) const
  {
    QFile file(dir_.filePath("project/labels/" + name));
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("(missing)");
  }

  QTemporaryDir dir_;
  LabelImportRequest request_;
};

// One image with one triangle of class 7.
ImportedDataset OneTriangle(const QString& name)
{
  ImportedDataset dataset;
  dataset.classes.append({7, "leg", 1});
  dataset.images.append({name, {{7, {{0.1, 0.2}, {0.5, 0.2}, {0.5, 0.6}}}}, 1});
  return dataset;
}

constexpr char kTriangle[] = "3 0.100000 0.200000 0.500000 0.200000 0.500000 0.600000\n";

}  // namespace

// --- COCO ----------------------------------------------------------------------------------------

TEST(CocoImportTest, PolygonsPartsAndSkippedAnnotations)
{
  const ImportedDataset dataset = ReadCocoDataset(R"({
    "images": [
      {"id": 10, "file_name": "train/a.png", "width": 100, "height": 50},
      {"id": 11, "file_name": "b.png", "width": 100, "height": 50}],
    "categories": [{"id": 1, "name": "cat"}, {"id": 5, "name": "dog"}],
    "annotations": [
      {"image_id": 10, "category_id": 5, "iscrowd": 0,
       "segmentation": [[10, 10, 50, 10, 50, 25], [60, 10, 90, 10, 90, 60]]},
      {"image_id": 10, "category_id": 1, "segmentation": [], "bbox": [1, 2, 3, 4]},
      {"image_id": 10, "category_id": 1, "segmentation": [[1, 2, 3, 4]]},
      {"image_id": 10, "category_id": 1, "segmentation": [[1, 2, 3, 4, 5]]},
      {"image_id": 10, "category_id": 9, "segmentation": [[10, 10, 50, 10, 50, 25]]},
      {"image_id": 10, "category_id": 1, "iscrowd": 1,
       "segmentation": {"size": [50, 100], "counts": [0, 5000]}},
      {"image_id": 99, "category_id": 1, "segmentation": [[10, 10, 50, 10, 50, 25]]}]
  })");

  ASSERT_TRUE(dataset.error.isEmpty()) << dataset.error.toStdString();
  ASSERT_EQ(dataset.images.size(), 2);
  const ImportedImage& a = dataset.images[0];
  EXPECT_EQ(a.name, "train/a.png");
  EXPECT_EQ(a.annotation_count, 6);
  ASSERT_EQ(a.objects.size(), 1);  // two parts of one annotation
  EXPECT_EQ(a.objects[0].source_class, 5);
  const auto parts = segcore::SplitRings(a.objects[0].points);
  ASSERT_EQ(parts.size(), 2u);
  EXPECT_EQ(parts[0], (std::vector<segcore::Point2D>{{0.1, 0.2}, {0.5, 0.2}, {0.5, 0.5}}));
  // Clamped to the image
  EXPECT_NE(std::find(parts[1].begin(), parts[1].end(), segcore::Point2D{0.9, 1.0}),
            parts[1].end());
  EXPECT_EQ(dataset.images[1].annotation_count, 0);
  ASSERT_NE(ClassNamed(dataset, "dog"), nullptr);
  EXPECT_EQ(ClassNamed(dataset, "dog")->object_count, 1);
  EXPECT_EQ(ClassNamed(dataset, "cat")->object_count, 0);

  int skipped = 0;
  for (const int count : dataset.skipped_objects)
    skipped += count;
  EXPECT_EQ(skipped, 6);
  EXPECT_EQ(dataset.skipped_objects.value("unknown class"), 1);
  EXPECT_EQ(dataset.skipped_objects.value("annotation of an unknown image"), 1);
  EXPECT_EQ(dataset.skipped_objects.value("crowd region (iscrowd)"), 1);
  EXPECT_EQ(dataset.skipped_objects.value("no segmentation (box only)"), 1);
}

TEST(CocoImportTest, RleMasksBecomePolygons)
{
  // 10 x 10 image, column-major: columns 2..5, rows 3..7 (4 x 5 pixels), uncompressed
  const QByteArray counts = "[23, 5, 5, 5, 5, 5, 5, 5, 42]";
  const ImportedDataset dataset = ReadCocoDataset(
      R"({"images": [{"id": 1, "file_name": "a.png", "width": 10, "height": 10}],
          "categories": [{"id": 1, "name": "cat"}],
          "annotations": [
            {"image_id": 1, "category_id": 1, "segmentation": {"size": [10, 10], "counts": )" +
      counts + R"(}},
            {"image_id": 1, "category_id": 1,
             "segmentation": {"size": [9, 10], "counts": "61X13mN000`0"}},
            {"image_id": 1, "category_id": 1,
             "segmentation": {"size": [9, 9], "counts": "61X13mN000`0"}}]})");

  ASSERT_EQ(dataset.images.size(), 1);
  const auto& objects = dataset.images[0].objects;
  ASSERT_GE(objects.size(), 2);
  EXPECT_EQ(objects[0].points,
            (std::vector<segcore::Point2D>{{0.2, 0.3}, {0.6, 0.3}, {0.6, 0.8}, {0.2, 0.8}}));
  EXPECT_EQ(dataset.skipped_objects.value("invalid RLE mask"), 1);  // size does not fit the runs
}

// 8 x 8 mask, column-major: a 6 x 6 square at (1, 1) with a 2 x 2 hole at (3, 3).
TEST(CocoImportTest, HolesOfMasksAreKept)
{
  const ImportedDataset dataset = ReadCocoDataset(
      R"({"images": [{"id": 1, "file_name": "a.png", "width": 8, "height": 8}],
          "categories": [{"id": 1, "name": "cat"}],
          "annotations": [{"image_id": 1, "category_id": 1, "segmentation": {"size": [8, 8],
            "counts": [9, 6, 2, 6, 2, 2, 2, 2, 2, 2, 2, 2, 2, 6, 2, 6, 9]}}]})");
  ASSERT_EQ(dataset.images.size(), 1);
  ASSERT_EQ(dataset.images[0].objects.size(), 1);
  const auto& points = dataset.images[0].objects[0].points;
  EXPECT_NEAR(segcore::PolygonDoubleArea(points) / 2.0, 32.0 / 64.0, 1e-9);
  EXPECT_FALSE(segcore::PointInPolygon(points, {0.5, 0.5}));
  EXPECT_TRUE(dataset.warnings.isEmpty());
}

// COCO polygons of one annotation mean their union, so an inner one is not a hole.
TEST(CocoImportTest, OverlappingPartsStaySeparate)
{
  const ImportedDataset dataset = ReadCocoDataset(
      R"({"images": [{"id": 1, "file_name": "a.png", "width": 100, "height": 100}],
          "categories": [{"id": 1, "name": "cat"}],
          "annotations": [
            {"image_id": 1, "category_id": 1, "segmentation":
              [[0, 0, 50, 0, 50, 50, 0, 50], [10, 10, 20, 10, 20, 20]]},
            {"image_id": 1, "category_id": 1, "segmentation":
              [[0, 0, 50, 0, 50, 50, 0, 50], [40, 40, 60, 40, 60, 60, 40, 60]]}]})");
  ASSERT_EQ(dataset.images.size(), 1);
  EXPECT_EQ(dataset.images[0].objects.size(), 4);
}

// A disc keeps its shape within a pixel, with far fewer vertices than pixel edges.
TEST(CocoImportTest, RleOutlineIsSimplified)
{
  const int size = 100;
  QByteArray counts = "[";
  int run = 0;
  bool object = false;
  int pixels = 0;
  std::vector<uint8_t> mask(static_cast<size_t>(size * size));
  for (int x = 0; x < size; ++x)
    for (int y = 0; y < size; ++y)
    {
      const double dx = x + 0.5 - 50.0;
      const double dy = y + 0.5 - 50.0;
      const bool inside = dx * dx + dy * dy < 40.0 * 40.0;
      pixels += inside ? 1 : 0;
      mask[static_cast<size_t>(y * size + x)] = inside ? 1 : 0;
      if (inside != object)
      {
        counts += QByteArray::number(run) + ",";
        run = 0;
        object = inside;
      }
      ++run;
    }
  counts += QByteArray::number(run) + "]";
  const ImportedDataset dataset = ReadCocoDataset(
      R"({"images": [{"id": 1, "file_name": "a.png", "width": 100, "height": 100}],
          "categories": [{"id": 1, "name": "cat"}], "annotations": [{"image_id": 1,
          "category_id": 1, "segmentation": {"size": [100, 100], "counts": )" +
      counts + "}}]}");

  const size_t corners = segcore::TraceMask(mask, size, size).outer.at(0).size();
  ASSERT_EQ(dataset.images[0].objects.size(), 1);
  std::vector<segcore::Point2D> points = dataset.images[0].objects[0].points;
  EXPECT_LT(points.size() * 2, corners);  // corners of the pixel outline
  for (segcore::Point2D& p : points)
  {
    p = {p.x * size, p.y * size};
    EXPECT_NEAR(std::hypot(p.x - 50.0, p.y - 50.0), 40.0, 1.5);
  }
  EXPECT_NEAR(segcore::PolygonDoubleArea(points) / 2.0, pixels, pixels * 0.03);
}

TEST(CocoImportTest, InvalidFiles)
{
  EXPECT_TRUE(ReadCocoDataset("{").error.contains("not valid JSON"));
  EXPECT_TRUE(ReadCocoDataset("{\"shapes\": []}").error.contains("not a COCO"));
  EXPECT_TRUE(ReadCocoDataset("[]").error.contains("not a COCO"));
}

// --- YOLO ----------------------------------------------------------------------------------------

TEST(YoloClassNamesTest, ReadsEveryNotation)
{
  const QMap<int, QString> expected{{0, "left leg"}, {1, "foot"}};
  EXPECT_EQ(ParseYoloClassNames("left leg\r\nfoot\r\n", false), expected);
  EXPECT_EQ(ParseYoloClassNames("path: x\nnames: ['left leg', foot]\nnc: 2\n", true), expected);
  EXPECT_EQ(ParseYoloClassNames("names: {0: \"left leg\", 1: foot}\n", true), expected);
  EXPECT_EQ(ParseYoloClassNames("names:\n  0: left leg # comment\n  1: foot\nnc: 2\n", true),
            expected);
  EXPECT_EQ(ParseYoloClassNames("names:\n- left leg\n- 'foot'\ntrain: a\n", true), expected);
  EXPECT_EQ(ParseYoloClassNames("names: [\n  left leg,\n  foot\n]\n", true), expected);
  EXPECT_EQ(ParseYoloClassNames("names: ['a, b', c]\n", true),
            (QMap<int, QString>{{0, "a, b"}, {1, "c"}}));
  EXPECT_TRUE(ParseYoloClassNames("nc: 2\n", true).isEmpty());
}

TEST_F(DatasetImportTest, YoloFolderWithSplits)
{
  Write("yolo/labels/train/a.txt",
        "0 0.1 0.2 0.5 0.2 0.5 0.6\n1 0.5 0.5 0.2 0.2\n\n0 0.1 0.2 0.5\n0 x 0.2 0.5 0.2 0.5 0.6\n");
  Write("yolo/labels/val/b.c.txt", "");
  Write("yolo/labels/train.txt", "./images/train/a.png\n");
  const QString names = Write("yolo/labels/classes.txt", "leg\nfoot\n");

  const ImportedDataset dataset = ReadYoloDataset(dir_.filePath("yolo/labels"), names);
  ASSERT_TRUE(dataset.error.isEmpty()) << dataset.error.toStdString();
  ASSERT_EQ(dataset.images.size(), 2);
  EXPECT_EQ(dataset.images[0].name, "train/a");
  EXPECT_EQ(dataset.images[0].annotation_count, 4);
  EXPECT_EQ(dataset.images[0].objects.size(), 1);
  EXPECT_EQ(dataset.images[1].name, "val/b.c");
  EXPECT_EQ(dataset.images[1].annotation_count, 0);
  EXPECT_EQ(dataset.skipped_objects.value("box line (class cx cy w h), not a polygon"), 1);
  ASSERT_EQ(dataset.classes.size(), 1);
  EXPECT_EQ(dataset.classes[0].name, "leg");
  EXPECT_EQ(dataset.warnings, QStringList{"train.txt is not a label file; left out."});
}

TEST_F(DatasetImportTest, YoloWithoutNamesOrLabels)
{
  Write("yolo/a.txt", "4 0.1 0.2 0.5 0.2 0.5 0.6\n");
  const ImportedDataset dataset = ReadYoloDataset(dir_.filePath("yolo"), QString());
  ASSERT_EQ(dataset.classes.size(), 1);
  EXPECT_EQ(dataset.classes[0].name, "class_4");

  EXPECT_TRUE(
      ReadYoloDataset(dir_.filePath("project/images"), QString()).error.contains("No label files"));
  EXPECT_TRUE(
      ReadYoloDataset(dir_.filePath("yolo"), dir_.filePath("none.yaml")).error.contains("Cannot"));
  EXPECT_TRUE(ReadYoloDataset(dir_.filePath("yolo"), Write("bad.yaml", "nc: 1\n"))
                  .error.contains("no class names"));
}

// --- LabelMe -------------------------------------------------------------------------------------

TEST_F(DatasetImportTest, LabelMeShapes)
{
  const QString file = Write("lm/a.json", R"({
    "imagePath": "..\\images\\a.png", "imageWidth": 100, "imageHeight": 50, "shapes": [
      {"label": "leg", "points": [[10, 10], [50, 10], [50, 25]], "shape_type": "polygon"},
      {"label": "foot", "points": [[10, 10], [50, 25]], "shape_type": "rectangle"},
      {"label": "leg", "points": [[10, 10], [50, 25]], "shape_type": "circle"},
      {"label": "leg", "points": [[10, 10], [50, 25]]}]})");
  const QString other = Write("lm/other.json", R"({"images": []})");

  const ImportedDataset dataset = ReadLabelMeDataset({file, other});
  ASSERT_TRUE(dataset.error.isEmpty());
  ASSERT_EQ(dataset.images.size(), 1);
  EXPECT_EQ(dataset.images[0].annotation_count, 4);
  ASSERT_EQ(dataset.images[0].objects.size(), 2);
  EXPECT_EQ(dataset.images[0].objects[1].points,
            (std::vector<segcore::Point2D>{{0.1, 0.2}, {0.5, 0.2}, {0.5, 0.5}, {0.1, 0.5}}));
  EXPECT_EQ(dataset.skipped_objects.value("LabelMe shape \"circle\""), 1);
  EXPECT_EQ(dataset.warnings, QStringList{"other.json is not a LabelMe file; left out."});
  EXPECT_FALSE(ReadLabelMeDataset({other}).error.isEmpty());

  request_.class_map = {{0, 3}};
  const LabelImportResult result = ImportLabels(dataset, request_);  // Windows path matched
  EXPECT_EQ(result.imported_images, 1);
  EXPECT_EQ(result.skipped_objects.value("class not imported"), 1);
}

// --- Writing -------------------------------------------------------------------------------------

TEST_F(DatasetImportTest, WritesMappedClassesInTheNativeFormat)
{
  request_.class_map = {{7, 3}};
  const LabelImportResult result = ImportLabels(OneTriangle("dir/a.png"), request_);

  EXPECT_EQ(result.imported_images, 1);
  EXPECT_EQ(result.imported_objects, 1);
  EXPECT_EQ(Label("a.txt"), QByteArray(kTriangle));
  EXPECT_TRUE(FormatImportDetails(result).isEmpty()) << FormatImportDetails(result).toStdString();
}

TEST_F(DatasetImportTest, MatchesNamesByFileThenBaseName)
{
  request_.class_map = {{7, 3}};
  request_.images = QStringList{"IMG_1.PNG", "x.png", "x.jpg", "a.b.png", "a.png"};
  const auto matched = [this](const QString& name)
  {
    QDir(dir_.filePath("project/labels")).removeRecursively();
    ImportLabels(OneTriangle(name), request_);
    return QDir(dir_.filePath("project/labels")).entryList(QDir::Files).join(",");
  };
  EXPECT_EQ(matched("img_1.png"), "IMG_1.txt");
  EXPECT_EQ(matched("img_1.jpg"), "IMG_1.txt");
  EXPECT_EQ(matched("x.jpg"), "x.txt");
  EXPECT_EQ(matched("x"), "");  // two images
  EXPECT_EQ(matched("train/a.b"), "a.b.txt");
  EXPECT_EQ(matched("a.c"), "");  // not a.png
}

TEST_F(DatasetImportTest, ExistingLabelsAreKeptOrReplacedWithABackup)
{
  Write("project/labels/a.txt", "0 0.1 0.1 0.2 0.1 0.2 0.2\n");
  request_.class_map = {{7, 3}};
  const ImportedDataset dataset = OneTriangle("a.png");
  EXPECT_EQ(CountLabeledMatches(dataset, request_), 1);

  LabelImportResult result = ImportLabels(dataset, request_);
  EXPECT_EQ(result.imported_images, 0);
  EXPECT_EQ(result.already_labeled, QStringList{"a.png"});
  EXPECT_EQ(Label("a.txt"), "0 0.1 0.1 0.2 0.1 0.2 0.2\n");

  request_.replace_existing = true;
  result = ImportLabels(dataset, request_);
  EXPECT_EQ(result.imported_images, 1);
  EXPECT_EQ(result.backups, 1);
  EXPECT_EQ(Label("a.txt"), QByteArray(kTriangle));
  EXPECT_EQ(Label("a.txt.bak"), "0 0.1 0.1 0.2 0.1 0.2 0.2\n");
}

// An empty label file means "reviewed, no objects": only for images the dataset says so.
TEST_F(DatasetImportTest, EmptyLabelOnlyForNegativeExamples)
{
  ImportedDataset dataset = OneTriangle("a.png");
  dataset.images.append({"b.png", {}, 0});
  dataset.images.append({"c.png", {}, 2});  // annotations that could not be read
  const LabelImportResult result = ImportLabels(dataset, request_);  // class 7 not imported

  EXPECT_EQ(Label("a.txt"), "(missing)");
  EXPECT_EQ(Label("b.txt"), "");
  EXPECT_EQ(Label("c.txt"), "(missing)");
  EXPECT_EQ(result.empty_images, 1);
  EXPECT_EQ(result.nothing_to_import, QStringList({"a.png", "c.png"}));
}

TEST_F(DatasetImportTest, ReportsUnmatchedDuplicateAndBlockedImages)
{
  request_.class_map = {{7, 3}};
  request_.blocked_images = {"b.png"};
  ImportedDataset dataset = OneTriangle("train/a.png");
  for (const char* name : {"val/a.png", "b.png", "zzz.png"})
    dataset.images.append(OneTriangle(name).images);
  const LabelImportResult result = ImportLabels(dataset, request_);

  EXPECT_EQ(result.imported_images, 1);
  EXPECT_EQ(result.unmatched, QStringList{"zzz.png"});
  ASSERT_EQ(result.failed.size(), 2);
  EXPECT_TRUE(result.failed[0].contains("already taken from train/a.png"));
  EXPECT_TRUE(result.failed[1].contains("shares its label file"));
  EXPECT_EQ(Label("b.txt"), "(missing)");
  const QString summary = FormatImportSummary(result);
  EXPECT_TRUE(summary.startsWith("Imported 1 polygons into 1 images.")) << summary.toStdString();
  EXPECT_TRUE(summary.contains("1 dataset images not found")) << summary.toStdString();
  EXPECT_TRUE(FormatImportDetails(result).contains("zzz.png"));
}
