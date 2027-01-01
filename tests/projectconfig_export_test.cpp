#include <gtest/gtest.h>

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QTemporaryDir>

#include "datasetexportrequest.h"
#include "projectconfig.h"

namespace
{

QString WriteProjectFile(const QTemporaryDir& dir, const QByteArray& json)
{
  const QString path = dir.filePath("p.polyseg");
  QFile f(path);
  EXPECT_TRUE(f.open(QIODevice::WriteOnly));
  f.write(json);
  return path;
}

}  // namespace

TEST(ProjectConfigExportTest, DefaultsMatchNativeFormat)
{
  ProjectConfig config;
  EXPECT_EQ(config.GetExportOptions().format, DatasetExportFormat::kSegmentation);
  EXPECT_EQ(config.GetExportOptions().precision, 6);
}

TEST(ProjectConfigExportTest, SaveLoadRoundTrip)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = dir.filePath("p.polyseg");

  ProjectConfig saved;
  DatasetExportOptions options;
  options.format = DatasetExportFormat::kCocoJson;
  options.precision = 3;
  saved.SetExportOptions(options);
  ASSERT_TRUE(saved.SaveToFile(path));

  ProjectConfig loaded;
  ASSERT_TRUE(loaded.LoadFromFile(path));
  EXPECT_EQ(loaded.GetExportOptions().format, DatasetExportFormat::kCocoJson);
  EXPECT_EQ(loaded.GetExportOptions().precision, 3);

  QFile f(path);
  ASSERT_TRUE(f.open(QIODevice::ReadOnly));
  const QJsonObject export_json =
      QJsonDocument::fromJson(f.readAll()).object()["export_options"].toObject();
  EXPECT_EQ(export_json["format"].toString(), "coco");
  EXPECT_EQ(export_json["precision"].toInt(), 3);
}

TEST(ProjectConfigExportTest, MaskFormatRoundTrip)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  ProjectConfig saved;
  DatasetExportOptions options;
  options.format = DatasetExportFormat::kMaskPng;
  saved.SetExportOptions(options);
  ASSERT_TRUE(saved.SaveToFile(dir.filePath("p.polyseg")));
  ProjectConfig loaded;
  ASSERT_TRUE(loaded.LoadFromFile(dir.filePath("p.polyseg")));
  EXPECT_EQ(loaded.GetExportOptions().format, DatasetExportFormat::kMaskPng);
}

// Projects saved before the export options existed open with the defaults.
TEST(ProjectConfigExportTest, LegacyProjectUsesDefaults)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  ProjectConfig config;
  DatasetExportOptions options;
  options.format = DatasetExportFormat::kBoundingBox;
  config.SetExportOptions(options);  // must be reset by the load
  ASSERT_TRUE(config.LoadFromFile(WriteProjectFile(dir, R"({"version": "1.0", "name": "old"})")));
  EXPECT_EQ(config.GetExportOptions().format, DatasetExportFormat::kSegmentation);
  EXPECT_EQ(config.GetExportOptions().precision, 6);
}

TEST(ProjectConfigExportTest, InvalidValuesAreSanitized)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  ProjectConfig config;
  ASSERT_TRUE(config.LoadFromFile(
      WriteProjectFile(dir, R"({"export_options": {"format": "xml", "precision": 42}})")));
  EXPECT_EQ(config.GetExportOptions().format, DatasetExportFormat::kSegmentation);
  EXPECT_EQ(config.GetExportOptions().precision, segcore::kMaxNormalizedPrecision);

  // Precision below the minimum (e.g. 0 from an older settings dialog) loads as 3.
  ASSERT_TRUE(config.LoadFromFile(
      WriteProjectFile(dir, R"({"export_options": {"format": "bbox", "precision": 0}})")));
  EXPECT_EQ(config.GetExportOptions().format, DatasetExportFormat::kBoundingBox);
  EXPECT_EQ(config.GetExportOptions().precision, 3);

  DatasetExportOptions options;
  options.precision = -3;
  config.SetExportOptions(options);
  EXPECT_EQ(config.GetExportOptions().precision, segcore::kMinNormalizedPrecision);
}

namespace
{

ProjectConfig MakeSplitConfig()
{
  ProjectConfig config;
  config.SetProjectName("Thermal");
  config.AddClass("leg", Qt::red);
  config.AddClass("arm", Qt::blue);
  SplitConfig split;
  split.enabled = true;
  split.target_train_ratio = 0.4;
  split.target_val_ratio = 0.3;
  split.target_test_ratio = 0.3;
  split.hash_salt = "fixed-salt";
  config.SetSplitConfig(split);
  DatasetExportOptions options;
  options.format = DatasetExportFormat::kCocoJson;
  options.precision = 4;
  config.SetExportOptions(options);
  return config;
}

}  // namespace

TEST(BuildDatasetExportRequestTest, CopiesProjectSettings)
{
  const ProjectConfig config = MakeSplitConfig();
  const DatasetExportRequest request =
      BuildDatasetExportRequest(config, "/p", {"a.png", "b.png"}, "/out");
  EXPECT_EQ(request.project_directory, "/p");
  EXPECT_EQ(request.output_directory, "/out");
  EXPECT_EQ(request.images, (QStringList{"a.png", "b.png"}));
  EXPECT_EQ(request.description, "Thermal");
  EXPECT_EQ(request.options.format, DatasetExportFormat::kCocoJson);
  EXPECT_EQ(request.options.precision, 4);
  EXPECT_FALSE(request.replace_previous);
  ASSERT_EQ(request.classes.size(), 2);
  EXPECT_EQ(request.classes[0].id, config.GetClasses()[0].id);
  EXPECT_EQ(request.classes[1].name, "arm");
}

// Stored assignments win; unassigned images get the split UpdateImageSplits()
// would store, without modifying the config.
TEST(BuildDatasetExportRequestTest, UnassignedImagesGetDeterministicSplit)
{
  ProjectConfig config = MakeSplitConfig();
  QStringList images;
  for (int i = 0; i < 40; ++i)
    images.append(QString("img_%1.png").arg(i));
  const QString stored = config.DeterministicSplitForImage(images[0]) == "test" ? "train" : "test";
  config.SetImageSplit(images[0], stored);

  const DatasetExportRequest request = BuildDatasetExportRequest(config, "/p", images, "/out");
  EXPECT_EQ(config.GetImageSplits().size(), 1);
  ASSERT_EQ(request.splits.size(), images.size());
  EXPECT_EQ(request.splits.value(images[0]), stored);

  ProjectConfig updated = config;
  updated.UpdateImageSplits(images);
  QSet<QString> seen;
  for (const QString& image : images)
  {
    EXPECT_EQ(request.splits.value(image), updated.GetImageSplit(image)) << image.toStdString();
    seen.insert(request.splits.value(image));
  }
  EXPECT_EQ(seen.size(), 3);  // the 40 images spread over train, val and test
}

TEST(BuildDatasetExportRequestTest, NoSplitsWhenDisabled)
{
  ProjectConfig config = MakeSplitConfig();
  SplitConfig split = config.GetSplitConfig();
  split.enabled = false;
  config.SetSplitConfig(split);
  config.SetImageSplit("a.png", "train");
  EXPECT_TRUE(BuildDatasetExportRequest(config, "/p", {"a.png"}, "/out").splits.isEmpty());
}
