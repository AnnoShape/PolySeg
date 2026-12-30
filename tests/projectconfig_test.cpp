#include "projectconfig.h"

#include <gtest/gtest.h>

#include <QColor>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPoint>
#include <QString>
#include <QTemporaryDir>
#include <QVector>

#include <algorithm>
#include <cmath>

#include "skiponwindows.h"

class ProjectConfigTest : public ::testing::Test {
protected:
    void SetUp() override {
        argc_ = 1;
        argv_ = new char*[1];
        argv_[0] = const_cast<char*>("test");
        app_ = new QCoreApplication(argc_, argv_);
    }

    void TearDown() override {
        delete app_;
        delete[] argv_;
    }

    int argc_;
    char** argv_;
    QCoreApplication* app_;
};

TEST_F(ProjectConfigTest, BasicTest) {
    EXPECT_EQ(2 + 2, 4);
    EXPECT_TRUE(true);
}

TEST_F(ProjectConfigTest, ProjectConfigDefaultValues) {
    ProjectConfig config;

    EXPECT_FALSE(config.GetProjectName().isEmpty());
    EXPECT_FALSE(config.GetVersion().isEmpty());
    EXPECT_EQ(config.GetClasses().size(), 0);
    EXPECT_EQ(config.GetTotalImages(), 0);
    EXPECT_EQ(config.GetLabeledImages(), 0);
}

TEST_F(ProjectConfigTest, QtStringOperations) {
    QString testString = "PolySeg Test";
    EXPECT_EQ(testString.length(), 12);
    EXPECT_TRUE(testString.contains("Test"));
    EXPECT_TRUE(testString.startsWith("PolySeg"));
}

TEST_F(ProjectConfigTest, QPointOperations) {
    QPoint point1(10, 20);
    QPoint point2(30, 40);

    EXPECT_EQ(point1.x(), 10);
    EXPECT_EQ(point1.y(), 20);
    EXPECT_EQ(point2.x(), 30);
    EXPECT_EQ(point2.y(), 40);

    QVector<QPoint> points;
    points.append(point1);
    points.append(point2);

    EXPECT_EQ(points.size(), 2);
    EXPECT_EQ(points[0], point1);
    EXPECT_EQ(points[1], point2);
}

TEST_F(ProjectConfigTest, DistanceCalculation) {
    auto distance = [](const QPoint& p1, const QPoint& p2) -> double {
        int dx = p2.x() - p1.x();
        int dy = p2.y() - p1.y();
        return std::sqrt(dx * dx + dy * dy);
    };

    QPoint p1(0, 0);
    QPoint p2(3, 4);

    double dist = distance(p1, p2);
    EXPECT_NEAR(dist, 5.0, 0.001);  // 3-4-5 triangle
}

TEST_F(ProjectConfigTest, CoordinateNormalization) {
    auto normalize = [](int coord, int max_size) -> double {
        return static_cast<double>(coord) / static_cast<double>(max_size);
    };

    int imageWidth = 800;
    int imageHeight = 600;

    EXPECT_NEAR(normalize(0, imageWidth), 0.0, 0.001);
    EXPECT_NEAR(normalize(imageWidth, imageWidth), 1.0, 0.001);
    EXPECT_NEAR(normalize(400, imageWidth), 0.5, 0.001);

    EXPECT_NEAR(normalize(0, imageHeight), 0.0, 0.001);
    EXPECT_NEAR(normalize(imageHeight, imageHeight), 1.0, 0.001);
    EXPECT_NEAR(normalize(300, imageHeight), 0.5, 0.001);
}

namespace
{

QByteArray ReadAll(const QString& path)
{
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly)) return {};
  return f.readAll();
}

}  // namespace

TEST_F(ProjectConfigTest, SaveAndLoadRoundTrip)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = dir.filePath("project.polyseg");

  ProjectConfig config;
  config.SetProjectName("Thermal");
  config.AddClass("leg", QColor(10, 20, 30));
  QString error;
  ASSERT_TRUE(config.SaveToFile(path, &error)) << error.toStdString();
  EXPECT_TRUE(error.isEmpty());
  EXPECT_EQ(QDir(dir.path()).entryList(QDir::Files | QDir::Hidden), QStringList{"project.polyseg"});

  ProjectConfig loaded;
  ASSERT_TRUE(loaded.LoadFromFile(path));
  EXPECT_EQ(loaded.GetProjectName(), "Thermal");
  ASSERT_EQ(loaded.GetClasses().size(), 1);
  EXPECT_EQ(loaded.GetClasses().first().name, "leg");
}

TEST_F(ProjectConfigTest, FailedSaveKeepsPreviousFile)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = dir.filePath("project.polyseg");
  const QByteArray previous("{\n    \"project_name\": \"Old\"\n}\n");
  {
    QFile f(path);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write(previous);
  }

  // A read-only directory prevents QSaveFile from creating its temporary file.
  QFile::setPermissions(dir.path(), QFileDevice::ReadOwner | QFileDevice::ExeOwner);
  QFile probe(dir.filePath("probe"));
  const bool permissions_enforced = !probe.open(QIODevice::WriteOnly);

  ProjectConfig config;
  config.SetProjectName("New");
  QString error;
  const bool ok = config.SaveToFile(path, &error);
  QFile::setPermissions(dir.path(),
                        QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
  if (!permissions_enforced) GTEST_SKIP() << "directory permissions not enforced";

  EXPECT_FALSE(ok);
  EXPECT_TRUE(error.contains(path)) << error.toStdString();
  EXPECT_EQ(ReadAll(path), previous);
}

// Runs as root too: QSaveFile cannot replace a directory with the project file.
TEST_F(ProjectConfigTest, SaveOverDirectoryFailsAndReportsError)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = dir.filePath("project.polyseg");
  ASSERT_TRUE(QDir().mkpath(path));

  ProjectConfig config;
  QString error;
  EXPECT_FALSE(config.SaveToFile(path, &error));
  EXPECT_TRUE(error.contains(path)) << error.toStdString();
  EXPECT_TRUE(QFileInfo(path).isDir());
}

TEST_F(ProjectConfigTest, GenerateSplitFilesOverDirectoryFailsAndReportsError)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  ASSERT_TRUE(QDir().mkpath(dir.filePath("splits/val.txt")));

  ProjectConfig config;
  config.GetSplitConfig().enabled = true;
  config.SetImageSplit("a.png", "train");
  QString error;
  EXPECT_FALSE(config.GenerateSplitFiles(dir.path(), {"a.png"}, nullptr, &error));
  EXPECT_TRUE(error.contains("val.txt")) << error.toStdString();
  EXPECT_TRUE(QFileInfo(dir.filePath("splits/val.txt")).isDir());
}

TEST_F(ProjectConfigTest, CreateProjectWritesLayoutAndProjectFile)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString project = dir.filePath("Thermal");

  ProjectConfig config;
  config.AddClass("leg", QColor(10, 20, 30));
  QString file;
  QString error;
  ASSERT_TRUE(config.CreateProject(project, "Thermal", &file, &error)) << error.toStdString();
  EXPECT_EQ(file, project + "/Thermal.polyseg");
  for (const char* sub : {"images", "labels", "models"})
    EXPECT_TRUE(QFileInfo(project + "/" + sub).isDir()) << sub;

  ProjectConfig loaded;
  ASSERT_TRUE(loaded.LoadFromFile(file));
  EXPECT_EQ(loaded.GetProjectName(), "Thermal");
  ASSERT_EQ(loaded.GetClasses().size(), 1);
}

// A failed project file write must not leave the folders behind: a retry with
// the same name would otherwise report "Project already exists".
TEST_F(ProjectConfigTest, CreateProjectFailureRemovesCreatedFolders)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  // A name with a path separator puts the project file into a folder that
  // does not exist (<loc>/a/b/a/b.polyseg); this fails as root too.
  const QString project = dir.filePath("a/b");

  ProjectConfig config;
  QString file = "unchanged";
  QString error;
  EXPECT_FALSE(config.CreateProject(project, "a/b", &file, &error));
  EXPECT_FALSE(error.isEmpty());
  EXPECT_EQ(file, "unchanged");
  EXPECT_FALSE(QFile::exists(project));
}

TEST_F(ProjectConfigTest, CreateProjectFailureKeepsForeignFiles)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString project = dir.filePath("P");
  ASSERT_TRUE(QDir().mkpath(project + "/images"));
  {
    QFile f(project + "/images/keep.png");
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
  }
  ASSERT_TRUE(QDir().mkpath(project + "/P.polyseg"));  // project file cannot be written

  ProjectConfig config;
  EXPECT_FALSE(config.CreateProject(project, "P", nullptr));
  EXPECT_TRUE(QFile::exists(project + "/images/keep.png"));
  EXPECT_FALSE(QFile::exists(project + "/labels"));
}

TEST_F(ProjectConfigTest, GenerateSplitFilesWritesOnePathPerLine)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());

  ProjectConfig config;
  config.GetSplitConfig().enabled = true;
  config.SetImageSplit("a.png", "train");
  config.SetImageSplit("b.png", "train");
  config.SetImageSplit("c.png", "val");
  config.SetImageSplit("unlabeled.png", "train");  // assigned, but not in the labeled list
  ProjectConfig::SplitCounts counts;
  QString error;
  ASSERT_TRUE(config.GenerateSplitFiles(dir.path(), {"a.png", "b.png", "c.png"}, &counts, &error))
      << error.toStdString();

  const QString images = dir.path() + "/images/";
  EXPECT_EQ(ReadAll(dir.filePath("splits/train.txt")),
            (images + "a.png\n" + images + "b.png\n").toUtf8());
  EXPECT_EQ(ReadAll(dir.filePath("splits/val.txt")), (images + "c.png\n").toUtf8());
  EXPECT_TRUE(QFile::exists(dir.filePath("splits/test.txt")));
  EXPECT_TRUE(ReadAll(dir.filePath("splits/test.txt")).isEmpty());
  EXPECT_EQ(counts.train, 2);
  EXPECT_EQ(counts.val, 1);
  EXPECT_EQ(counts.test, 0);
}

// A labeled image without an assignment gets the deterministic split
// (not stored); with splits disabled every labeled image is in train.txt.
TEST_F(ProjectConfigTest, GenerateSplitFilesUnassignedAndDisabled)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString images = dir.path() + "/images/";

  ProjectConfig config;
  config.GetSplitConfig().enabled = true;
  config.GetSplitConfig().target_train_ratio = 0.0;
  config.GetSplitConfig().target_val_ratio = 1.0;
  config.SetImageSplit("a.png", "test");
  QString error;
  ASSERT_TRUE(config.GenerateSplitFiles(dir.path(), {"a.png", "new.png"}, nullptr, &error));
  EXPECT_EQ(ReadAll(dir.filePath("splits/val.txt")), (images + "new.png\n").toUtf8());
  EXPECT_EQ(ReadAll(dir.filePath("splits/test.txt")), (images + "a.png\n").toUtf8());
  EXPECT_EQ(config.GetImageSplit("new.png"), "");

  config.GetSplitConfig().enabled = false;
  ProjectConfig::SplitCounts counts;
  ASSERT_TRUE(config.GenerateSplitFiles(dir.path(), {"a.png", "new.png"}, &counts, &error));
  EXPECT_EQ(ReadAll(dir.filePath("splits/train.txt")),
            (images + "a.png\n" + images + "new.png\n").toUtf8());
  EXPECT_TRUE(ReadAll(dir.filePath("splits/val.txt")).isEmpty());
  EXPECT_TRUE(ReadAll(dir.filePath("splits/test.txt")).isEmpty());
  EXPECT_EQ(counts.train, 2);
  EXPECT_EQ(counts.val + counts.test, 0);
}

// Assignments of deleted or renamed images are removed; the others
// keep their split.
TEST_F(ProjectConfigTest, PruneImageSplitsRemovesMissingImagesOnly)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  QFile kept(dir.filePath("kept.png"));
  ASSERT_TRUE(kept.open(QIODevice::WriteOnly));
  kept.close();

  ProjectConfig config;
  config.SetImageSplit("kept.png", "test");
  config.SetImageSplit("deleted.png", "train");
  config.PruneImageSplits(dir.path());

  EXPECT_EQ(config.GetImageFiles(), QStringList{"kept.png"});
  EXPECT_EQ(config.GetImageSplit("kept.png"), "test");
}

// An images/ that is not there (unmounted drive) keeps every assignment.
TEST_F(ProjectConfigTest, PruneImageSplitsKeepsAllWhenImagesDirIsMissing)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());

  ProjectConfig config;
  config.SetImageSplit("a.png", "test");
  config.SetImageSplit("b.png", "val");
  config.PruneImageSplits(dir.filePath("images"));

  EXPECT_EQ(config.GetImageSplit("a.png"), "test");
  EXPECT_EQ(config.GetImageSplit("b.png"), "val");
}

TEST_F(ProjectConfigTest, GenerateSplitFilesFailureKeepsPreviousFilesAndReportsError)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString splits = dir.filePath("splits");
  ASSERT_TRUE(QDir().mkpath(splits));
  const QByteArray previous("/old/train/image.png\n");
  {
    QFile f(splits + "/train.txt");
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write(previous);
  }

  QFile::setPermissions(splits, QFileDevice::ReadOwner | QFileDevice::ExeOwner);
  QFile probe(splits + "/probe");
  const bool permissions_enforced = !probe.open(QIODevice::WriteOnly);

  ProjectConfig config;
  config.GetSplitConfig().enabled = true;
  config.SetImageSplit("a.png", "train");
  QString error;
  const bool ok = config.GenerateSplitFiles(dir.path(), {"a.png"}, nullptr, &error);
  QFile::setPermissions(splits,
                        QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
  if (!permissions_enforced) GTEST_SKIP() << "directory permissions not enforced";

  EXPECT_FALSE(ok);
  EXPECT_TRUE(error.contains("train.txt")) << error.toStdString();
  EXPECT_EQ(ReadAll(splits + "/train.txt"), previous);
}

// ---------------------------------------------------------------------------
// Project file (.polyseg) load/save contract.
//
// Decisions documented by these tests:
// - Unknown keys are kept on save: keys this version does not know,
//   at the top level, inside every section object and inside class and model
//   version entries, are written back unchanged. Plugin "settings" is a
//   free-form string map that keeps every key anyway.
// - "version" is written back as loaded. A newer major version still loads;
//   IsNewerMajorVersion() lets the caller ask the user first.
// - "modified" is written on every save and ignored on load.
// - Model version timestamps are stored with second precision.
// - A file that cannot be opened or is not a JSON object makes LoadFromFile
//   return false, leaves the config unchanged and reports the reason (path,
//   and line, column and offset for invalid JSON). Any JSON object loads:
//   missing keys and values of the wrong type fall back to the defaults.
// - Plugin "interpreter" replaces the legacy "env_setup" shell
//   snippet. On load, "source X/bin/activate" (or ". X/bin/activate") becomes
//   interpreter "X/bin/python" and env_setup is cleared. Any other env_setup is
//   kept, ignored when the plugin runs, and written back only while non-empty.
// ---------------------------------------------------------------------------

namespace
{

QString FixturePath(const QString& name)
{
  return QStringLiteral(POLYSEG_TEST_DATA_DIR "/projectconfig/") + name;
}

void WriteBytes(const QString& path, const QByteArray& bytes)
{
  QFile f(path);
  ASSERT_TRUE(f.open(QIODevice::WriteOnly | QIODevice::Truncate)) << path.toStdString();
  ASSERT_EQ(f.write(bytes), bytes.size());
}

QJsonObject ReadJsonObject(const QString& path)
{
  return QJsonDocument::fromJson(ReadAll(path)).object();
}

QJsonObject WithoutModified(QJsonObject obj)
{
  obj.remove("modified");
  return obj;
}

// Loads `json` through a temporary file into `config`.
bool LoadFromBytes(ProjectConfig* config, const QByteArray& json)
{
  QTemporaryDir dir;
  if (!dir.isValid())
  {
    return false;
  }
  const QString path = dir.filePath("project.polyseg");
  QFile f(path);
  if (!f.open(QIODevice::WriteOnly))
  {
    return false;
  }
  f.write(json);
  f.close();
  return config->LoadFromFile(path);
}

// Builds a config where every persisted field differs from its default.
ProjectConfig MakeFullConfig()
{
  ProjectConfig config;
  config.SetProjectName("Full Project");
  config.SetAnnotationType(AnnotationType::BoundingBox);
  config.AddClass("leg", QColor("#c061cb"));
  config.AddClass("foot", QColor("#3584e4"), 7);

  PluginConfig plugin;
  plugin.enabled = true;
  plugin.name = "Detector";
  plugin.interpreter = "venv/bin/python";
  plugin.command = "python3.12";
  plugin.script_path = "./plugins/p.py";
  plugin.detect_args = "detect --image {image}";
  plugin.train_args = "train --data {dataset}";
  plugin.serve_args = "serve --conf {confidence}";
  plugin.startup_timeout_s = 300;
  plugin.image_timeout_s = 5;
  plugin.settings["confidence"] = "0.5";
  plugin.settings["base_model"] = "base.pt";
  plugin.settings["model"] = "best.pt";
  plugin.plugin_id = "smp";
  plugin.architecture = "UnetPlusPlus";
  plugin.backbone = "efficientnet-b3";
  plugin.pretrained_model_id = "imagenet";
  plugin.model_source = "downloaded";
  plugin.use_project_venv = true;
  config.SetPluginConfig(plugin);

  config.UpdateStatistics(12, 5, 33);

  CropConfig crop;
  crop.enabled = true;
  crop.x = 4;
  crop.y = 8;
  crop.width = 320;
  crop.height = 240;
  config.SetCropConfig(crop);

  ImportPathConfig import_path;
  import_path.base_path = "/data/images";
  import_path.skip_folders = QStringList{"RAW", "tmp"};
  config.SetImportPathConfig(import_path);
  config.SetImageExtensions({"png", "tif"});

  SplitConfig split;
  split.enabled = true;
  split.target_train_ratio = 0.6;
  split.target_val_ratio = 0.25;
  split.target_test_ratio = 0.15;
  split.hash_salt = "fixed-salt";
  config.SetSplitConfig(split);
  config.SetImageSplit("a.png", "train");
  config.SetImageSplit("b.png", "val");
  config.SetImageSplit("c.png", "test");

  ModelVersion model;
  model.name = "v1";
  model.path = "models/v1.pt";
  model.timestamp = QDateTime(QDate(2026, 5, 1), QTime(18, 45, 12));
  model.training_images_count = 42;
  model.notes = "baseline";
  config.AddModelVersion(model);
  return config;
}

void ExpectSameConfig(const ProjectConfig& a, const ProjectConfig& b)
{
  EXPECT_EQ(a.GetVersion(), b.GetVersion());
  EXPECT_EQ(a.GetProjectName(), b.GetProjectName());
  EXPECT_EQ(a.GetAnnotationType(), b.GetAnnotationType());

  ASSERT_EQ(a.GetClasses().size(), b.GetClasses().size());
  for (int i = 0; i < a.GetClasses().size(); ++i)
  {
    const ProjectClass& ca = a.GetClasses()[i];
    const ProjectClass& cb = b.GetClasses()[i];
    EXPECT_EQ(ca.id, cb.id) << "class " << i;
    EXPECT_EQ(ca.index, cb.index) << "class " << i;
    EXPECT_EQ(ca.name, cb.name) << "class " << i;
    EXPECT_EQ(ca.color, cb.color) << "class " << i;
  }

  const PluginConfig& pa = a.GetPluginConfig();
  const PluginConfig& pb = b.GetPluginConfig();
  EXPECT_EQ(pa.enabled, pb.enabled);
  EXPECT_EQ(pa.name, pb.name);
  EXPECT_EQ(pa.interpreter, pb.interpreter);
  EXPECT_EQ(pa.env_setup, pb.env_setup);
  EXPECT_EQ(pa.command, pb.command);
  EXPECT_EQ(pa.script_path, pb.script_path);
  EXPECT_EQ(pa.detect_args, pb.detect_args);
  EXPECT_EQ(pa.train_args, pb.train_args);
  EXPECT_EQ(pa.serve_args, pb.serve_args);
  EXPECT_EQ(pa.startup_timeout_s, pb.startup_timeout_s);
  EXPECT_EQ(pa.image_timeout_s, pb.image_timeout_s);
  EXPECT_EQ(pa.settings, pb.settings);
  EXPECT_EQ(pa.plugin_id, pb.plugin_id);
  EXPECT_EQ(pa.architecture, pb.architecture);
  EXPECT_EQ(pa.backbone, pb.backbone);
  EXPECT_EQ(pa.pretrained_model_id, pb.pretrained_model_id);
  EXPECT_EQ(pa.model_source, pb.model_source);
  EXPECT_EQ(pa.use_project_venv, pb.use_project_venv);

  EXPECT_EQ(a.GetTotalImages(), b.GetTotalImages());
  EXPECT_EQ(a.GetLabeledImages(), b.GetLabeledImages());
  EXPECT_EQ(a.GetTotalPolygons(), b.GetTotalPolygons());

  const CropConfig& ka = a.GetCropConfig();
  const CropConfig& kb = b.GetCropConfig();
  EXPECT_EQ(ka.enabled, kb.enabled);
  EXPECT_EQ(ka.x, kb.x);
  EXPECT_EQ(ka.y, kb.y);
  EXPECT_EQ(ka.width, kb.width);
  EXPECT_EQ(ka.height, kb.height);

  EXPECT_EQ(a.GetImportPathConfig().base_path, b.GetImportPathConfig().base_path);
  EXPECT_EQ(a.GetImportPathConfig().skip_folders, b.GetImportPathConfig().skip_folders);
  EXPECT_EQ(a.GetImageExtensions(), b.GetImageExtensions());

  const SplitConfig& sa = a.GetSplitConfig();
  const SplitConfig& sb = b.GetSplitConfig();
  EXPECT_EQ(sa.enabled, sb.enabled);
  EXPECT_DOUBLE_EQ(sa.target_train_ratio, sb.target_train_ratio);
  EXPECT_DOUBLE_EQ(sa.target_val_ratio, sb.target_val_ratio);
  EXPECT_DOUBLE_EQ(sa.target_test_ratio, sb.target_test_ratio);
  EXPECT_EQ(sa.hash_salt, sb.hash_salt);
  EXPECT_EQ(a.GetImageSplits(), b.GetImageSplits());

  ASSERT_EQ(a.GetModelVersions().size(), b.GetModelVersions().size());
  for (int i = 0; i < a.GetModelVersions().size(); ++i)
  {
    const ModelVersion& ma = a.GetModelVersions()[i];
    const ModelVersion& mb = b.GetModelVersions()[i];
    EXPECT_EQ(ma.name, mb.name) << "model " << i;
    EXPECT_EQ(ma.path, mb.path) << "model " << i;
    EXPECT_EQ(ma.timestamp, mb.timestamp) << "model " << i;
    EXPECT_EQ(ma.training_images_count, mb.training_images_count) << "model " << i;
    EXPECT_EQ(ma.notes, mb.notes) << "model " << i;
  }
}

}  // namespace

// --- Round trip -------------------------------------------------------------

TEST_F(ProjectConfigTest, RoundTripPreservesEveryField)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString first = dir.filePath("first.polyseg");
  const QString second = dir.filePath("second.polyseg");

  ProjectConfig original = MakeFullConfig();
  ASSERT_TRUE(original.SaveToFile(first));

  ProjectConfig loaded;
  ASSERT_TRUE(loaded.LoadFromFile(first));
  ExpectSameConfig(original, loaded);

  // Saving the loaded config writes the same document again.
  ASSERT_TRUE(loaded.SaveToFile(second));
  EXPECT_EQ(WithoutModified(ReadJsonObject(first)), WithoutModified(ReadJsonObject(second)));
}

TEST_F(ProjectConfigTest, SavedFileHasDocumentedTopLevelKeys)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = dir.filePath("project.polyseg");
  ASSERT_TRUE(MakeFullConfig().SaveToFile(path));

  const QJsonObject json = ReadJsonObject(path);
  QStringList keys = json.keys();
  keys.sort();
  EXPECT_EQ(keys, (QStringList{"annotation_type", "classes", "crop_config", "export_options",
                               "image_extensions", "image_splits", "import_path_config",
                               "model_versions", "modified", "name", "plugin", "split_config",
                               "statistics", "version"}));
  EXPECT_EQ(json["version"].toString(), "1.0");
  EXPECT_EQ(json["annotation_type"].toString(), "boundingbox");
  EXPECT_TRUE(QDateTime::fromString(json["modified"].toString(), Qt::ISODate).isValid());

  const QJsonObject cls = json["classes"].toArray().at(1).toObject();
  EXPECT_EQ(cls["id"].toInt(), 1);
  EXPECT_EQ(cls["index"].toInt(), 7);
  EXPECT_EQ(cls["name"].toString(), "foot");
  EXPECT_EQ(cls["color"].toString(), "#3584e4");

  EXPECT_EQ(json["model_versions"].toArray().at(0).toObject()["timestamp"].toString(),
            "2026-05-01T18:45:12");
}

TEST_F(ProjectConfigTest, ImageExtensionsRoundTrip)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = dir.filePath("project.polyseg");
  ProjectConfig config;
  config.SetImageExtensions({" .TIF", "*.png", "tif", "a/b"});
  EXPECT_EQ(config.GetImageExtensions(), (QStringList{"tif", "png"}));
  ASSERT_TRUE(config.SaveToFile(path));
  EXPECT_EQ(ReadJsonObject(path)["image_extensions"].toArray(), (QJsonArray{"tif", "png"}));

  ProjectConfig loaded;
  ASSERT_TRUE(loaded.LoadFromFile(path));
  EXPECT_EQ(loaded.GetImageExtensions(), (QStringList{"tif", "png"}));
}

TEST_F(ProjectConfigTest, DefaultImageExtensionsAreNotWritten)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = dir.filePath("project.polyseg");
  ProjectConfig config;
  EXPECT_EQ(config.GetImageExtensions(), (QStringList{"jpg", "jpeg", "png", "bmp"}));
  config.SetImageExtensions({});
  EXPECT_EQ(config.GetImageExtensions(), (QStringList{"jpg", "jpeg", "png", "bmp"}));
  ASSERT_TRUE(config.SaveToFile(path));
  EXPECT_FALSE(ReadJsonObject(path).contains("image_extensions"));
}

TEST_F(ProjectConfigTest, MissingOrInvalidImageExtensionsLoadDefaults)
{
  ProjectConfig config;
  config.SetImageExtensions({"tif"});
  ASSERT_TRUE(LoadFromBytes(&config, R"({"name": "No list"})"));
  EXPECT_EQ(config.GetImageExtensions(), (QStringList{"jpg", "jpeg", "png", "bmp"}));

  ASSERT_TRUE(LoadFromBytes(&config, R"({"image_extensions": "png"})"));
  EXPECT_EQ(config.GetImageExtensions(), (QStringList{"jpg", "jpeg", "png", "bmp"}));
  ASSERT_TRUE(LoadFromBytes(&config, R"({"image_extensions": [1, "*", ""]})"));
  EXPECT_EQ(config.GetImageExtensions(), (QStringList{"jpg", "jpeg", "png", "bmp"}));
  ASSERT_TRUE(LoadFromBytes(&config, R"({"image_extensions": [1, "PNG", "png", "webp"]})"));
  EXPECT_EQ(config.GetImageExtensions(), (QStringList{"png", "webp"}));
}

TEST_F(ProjectConfigTest, PolygonAnnotationTypeIsSavedAsPolygon)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = dir.filePath("project.polyseg");
  ProjectConfig config;
  ASSERT_TRUE(config.SaveToFile(path));
  EXPECT_EQ(ReadJsonObject(path)["annotation_type"].toString(), "polygon");
}

TEST_F(ProjectConfigTest, UnknownKeysAreKeptOnSave)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString in = dir.filePath("in.polyseg");
  const QString out = dir.filePath("out.polyseg");
  WriteBytes(in, R"({
    "name": "With extras",
    "future_feature": {"a": [1, 2]},
    "crop_config": {"enabled": true, "x": 1, "y": 2, "width": 3, "height": 4, "rotation": 90},
    "statistics": {"total_images": 5, "reviewed_images": 3},
    "split_config": {"enabled": true, "hash_salt": "s", "strategy": "stratified"},
    "classes": [{"id": 0, "index": 0, "name": "leg", "color": "#112233", "alias": "l"}],
    "model_versions": [{"name": "m", "path": "models/m.pt", "metrics": {"map": 0.5}}],
    "plugin": {"enabled": true, "settings": {"custom_flag": "on"}, "gpu": 1}
  })");

  ProjectConfig config;
  ASSERT_TRUE(config.LoadFromFile(in));
  // Edits of known fields are saved next to the kept keys.
  config.GetCropConfig().height = 40;
  config.UpdateClass(0, "foot", QColor("#445566"));
  ASSERT_TRUE(config.SaveToFile(out));

  const QJsonObject json = ReadJsonObject(out);
  EXPECT_EQ(json["future_feature"].toObject(), (QJsonObject{{"a", QJsonArray{1, 2}}}));
  EXPECT_EQ(json["crop_config"].toObject()["rotation"].toInt(), 90);
  EXPECT_EQ(json["crop_config"].toObject()["height"].toInt(), 40);
  EXPECT_EQ(json["statistics"].toObject()["reviewed_images"].toInt(), 3);
  EXPECT_EQ(json["split_config"].toObject()["strategy"].toString(), "stratified");
  const QJsonObject cls = json["classes"].toArray().at(0).toObject();
  EXPECT_EQ(cls["alias"].toString(), "l");
  EXPECT_EQ(cls["name"].toString(), "foot");
  EXPECT_EQ(json["model_versions"].toArray().at(0).toObject()["metrics"].toObject()["map"], 0.5);
  EXPECT_EQ(json["plugin"].toObject()["gpu"].toInt(), 1);
  EXPECT_EQ(json["plugin"].toObject()["settings"].toObject()["custom_flag"].toString(), "on");

  // A second round trip writes the same document.
  ProjectConfig reloaded;
  ASSERT_TRUE(reloaded.LoadFromFile(out));
  const QString again = dir.filePath("again.polyseg");
  ASSERT_TRUE(reloaded.SaveToFile(again));
  EXPECT_EQ(WithoutModified(ReadJsonObject(again)), WithoutModified(json));
}

// Keys this version writes only when set are known keys: clearing the value
// removes them, they do not come back as "unknown" keys of the loaded file.
TEST_F(ProjectConfigTest, ClearedOptionalKeysAreNotWrittenBack)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString in = dir.filePath("in.polyseg");
  const QString out = dir.filePath("out.polyseg");
  WriteBytes(in, R"({
    "edge_assist": {"radius": 3},
    "image_extensions": ["png"],
    "classes": [{"id": 0, "name": "leg", "color": "#112233", "description": "Lower limb"}],
    "plugin": {"serve_args": "serve", "startup_timeout_s": 300}
  })");

  ProjectConfig config;
  ASSERT_TRUE(config.LoadFromFile(in));
  config.SetEdgeAssistSettings({});
  config.SetImageExtensions({});
  config.GetPluginConfig().serve_args.clear();
  config.GetPluginConfig().startup_timeout_s = PluginConfig().startup_timeout_s;
  ProjectClass* cls = config.GetClass(0);
  ASSERT_NE(cls, nullptr);
  cls->description.clear();
  ASSERT_TRUE(config.SaveToFile(out));

  const QJsonObject json = ReadJsonObject(out);
  EXPECT_FALSE(json.contains("edge_assist"));
  EXPECT_FALSE(json.contains("image_extensions"));
  EXPECT_FALSE(json["plugin"].toObject().contains("serve_args"));
  EXPECT_FALSE(json["plugin"].toObject().contains("startup_timeout_s"));
  EXPECT_FALSE(json["classes"].toArray().at(0).toObject().contains("description"));
}

TEST_F(ProjectConfigTest, MajorVersionParsesLeadingNumber)
{
  EXPECT_EQ(ProjectConfig::MajorVersion("1.0"), 1);
  EXPECT_EQ(ProjectConfig::MajorVersion("2"), 2);
  EXPECT_EQ(ProjectConfig::MajorVersion(" 10.4.1 "), 10);
  EXPECT_EQ(ProjectConfig::MajorVersion(""), 0);
  EXPECT_EQ(ProjectConfig::MajorVersion("v2"), 0);
  EXPECT_EQ(ProjectConfig::MajorVersion("-1"), 0);
}

// A project of a newer major version loads, is flagged, and keeps its version
// and its unknown keys on save: never silently downgraded to this version.
TEST_F(ProjectConfigTest, NewerMajorVersionIsFlaggedAndNotDowngraded)
{
  ProjectConfig current;
  ASSERT_TRUE(LoadFromBytes(&current, R"({"version": "1.7"})"));
  EXPECT_FALSE(current.IsNewerMajorVersion());
  ProjectConfig missing;
  ASSERT_TRUE(LoadFromBytes(&missing, "{}"));
  EXPECT_FALSE(missing.IsNewerMajorVersion());
  EXPECT_FALSE(ProjectConfig().IsNewerMajorVersion());

  ProjectConfig numeric;
  ASSERT_TRUE(LoadFromBytes(&numeric, R"({"version": 2})"));
  EXPECT_TRUE(numeric.IsNewerMajorVersion());

  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = dir.filePath("newer.polyseg");
  WriteBytes(path, R"({"version": "2.1", "name": "Future", "layers": [{"id": 1}]})");
  ProjectConfig newer;
  ASSERT_TRUE(newer.LoadFromFile(path));
  EXPECT_TRUE(newer.IsNewerMajorVersion());
  EXPECT_EQ(newer.GetVersion(), "2.1");
  ASSERT_TRUE(newer.SaveToFile(path));
  const QJsonObject json = ReadJsonObject(path);
  EXPECT_EQ(json["version"].toString(), "2.1");
  EXPECT_EQ(json["layers"].toArray().at(0).toObject()["id"].toInt(), 1);
}

TEST_F(ProjectConfigTest, LoadErrorsNameFileAndPosition)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  ProjectConfig config;
  QString error;

  const QString missing = dir.filePath("missing.polyseg");
  EXPECT_FALSE(config.LoadFromFile(missing, &error));
  EXPECT_TRUE(error.startsWith("Cannot open " + QDir::toNativeSeparators(missing)))
      << error.toStdString();

  const QString empty = dir.filePath("empty.polyseg");
  WriteBytes(empty, "  \n");
  EXPECT_FALSE(config.LoadFromFile(empty, &error));
  EXPECT_EQ(error, QDir::toNativeSeparators(empty) + " is empty.");

  // Trailing comma: Qt reports the offset after the "}" that ends the object
  // (offset 23), shown as line 4, column 2.
  const QString invalid = dir.filePath("invalid.polyseg");
  WriteBytes(invalid, "{\n  \"a\": 1,\n  \"b\": 2,\n}\n");
  EXPECT_FALSE(config.LoadFromFile(invalid, &error));
  EXPECT_TRUE(error.startsWith("Invalid JSON in " + QDir::toNativeSeparators(invalid) +
                               " at line 4, column 2 (offset 23): "))
      << error.toStdString();

  const QString array = dir.filePath("array.polyseg");
  WriteBytes(array, "[1, 2]");
  EXPECT_FALSE(config.LoadFromFile(array, &error));
  EXPECT_TRUE(error.contains("JSON root is not an object")) << error.toStdString();
  EXPECT_TRUE(error.contains(QDir::toNativeSeparators(array))) << error.toStdString();

  // Without an error pointer the failure is only returned.
  EXPECT_FALSE(config.LoadFromFile(array));
}

// Open Project: a folder with a project file of any name (renamed or copied
// project folder), or the project file itself.
TEST_F(ProjectConfigTest, FindProjectFilesInFolderOrFile)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QString renamed = root.filePath("MyProject_v2");
  ASSERT_TRUE(QDir().mkpath(renamed));
  const QString file = renamed + "/MyProject.polyseg";
  ASSERT_TRUE(ProjectConfig().SaveToFile(file));
  WriteBytes(renamed + "/notes.txt", "x");

  EXPECT_EQ(ProjectConfig::FindProjectFiles(renamed), QStringList{file});
  EXPECT_EQ(ProjectConfig::FindProjectFiles(file), QStringList{file});
  EXPECT_TRUE(ProjectConfig::FindProjectFiles(renamed + "/notes.txt").isEmpty());
  EXPECT_TRUE(ProjectConfig::FindProjectFiles(root.filePath("missing")).isEmpty());
  EXPECT_TRUE(ProjectConfig::FindProjectFiles(root.path()).isEmpty());  // not recursive

  ProjectConfig loaded;
  ASSERT_TRUE(loaded.LoadFromFile(ProjectConfig::FindProjectFiles(renamed).first()));

  // Several candidates: the conventional "<folder>.polyseg" first, then by name.
  const QString conventional = renamed + "/MyProject_v2.polyseg";
  const QString backup = renamed + "/A_backup.polyseg";
  ASSERT_TRUE(ProjectConfig().SaveToFile(conventional));
  ASSERT_TRUE(ProjectConfig().SaveToFile(backup));
  EXPECT_EQ(ProjectConfig::FindProjectFiles(renamed), (QStringList{conventional, backup, file}));
}

TEST_F(ProjectConfigTest, ModelVersionTimestampIsStoredWithSecondPrecision)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = dir.filePath("project.polyseg");

  ProjectConfig config;
  ModelVersion model;
  model.timestamp = QDateTime(QDate(2026, 3, 4), QTime(5, 6, 7, 890));
  config.AddModelVersion(model);
  ASSERT_TRUE(config.SaveToFile(path));

  ProjectConfig loaded;
  ASSERT_TRUE(loaded.LoadFromFile(path));
  ASSERT_EQ(loaded.GetModelVersions().size(), 1);
  EXPECT_EQ(loaded.GetModelVersions()[0].timestamp, QDateTime(QDate(2026, 3, 4), QTime(5, 6, 7)));
}

TEST_F(ProjectConfigTest, NextClassIdContinuesAfterHighestLoadedId)
{
  ProjectConfig config;
  ASSERT_TRUE(config.LoadFromFile(FixturePath("legacy_2026-01_basic.polyseg")));
  config.AddClass("dog", Qt::blue);
  ASSERT_EQ(config.GetClasses().size(), 3);
  EXPECT_EQ(config.GetClasses().last().id, 3);
  EXPECT_EQ(config.GetClasses().last().index, 2);
}

// --- Fixtures of older project files ----------------------------------------

TEST_F(ProjectConfigTest, LegacyBasicFixtureLoadsWithDefaults)
{
  // Earliest format (January 2026): no annotation_type, plugin or split sections.
  const QString path = FixturePath("legacy_2026-01_basic.polyseg");
  const QByteArray before = ReadAll(path);
  ASSERT_FALSE(before.isEmpty());

  ProjectConfig config;
  ASSERT_TRUE(config.LoadFromFile(path));
  EXPECT_EQ(ReadAll(path), before);  // loading never rewrites the file

  EXPECT_EQ(config.GetVersion(), "1.0");
  EXPECT_EQ(config.GetProjectName(), "Early Project");
  EXPECT_EQ(config.GetAnnotationType(), AnnotationType::Polygon);
  ASSERT_EQ(config.GetClasses().size(), 2);
  EXPECT_EQ(config.GetClasses()[1].id, 2);
  EXPECT_EQ(config.GetClasses()[1].index, 1);
  EXPECT_EQ(config.GetClasses()[1].name, "car");
  EXPECT_EQ(config.GetClasses()[1].color, QColor("#00ff00"));
  EXPECT_EQ(config.GetTotalImages(), 10);
  EXPECT_EQ(config.GetLabeledImages(), 3);
  EXPECT_EQ(config.GetTotalPolygons(), 7);

  EXPECT_FALSE(config.IsPluginEnabled());
  EXPECT_EQ(config.GetPluginConfig().name, "AI Plugin");
  EXPECT_EQ(config.GetPluginConfig().command, "python3");
  EXPECT_TRUE(config.GetPluginConfig().serve_args.isEmpty());
  EXPECT_EQ(config.GetPluginConfig().startup_timeout_s, 120);
  EXPECT_EQ(config.GetPluginConfig().image_timeout_s, 30);
  EXPECT_FALSE(config.IsCropEnabled());
  EXPECT_EQ(config.GetImportPathConfig().skip_folders, (QStringList{"BMP", "Dane_Surowe"}));
  EXPECT_EQ(config.GetImageExtensions(), (QStringList{"jpg", "jpeg", "png", "bmp"}));
  EXPECT_FALSE(config.IsSplitEnabled());
  EXPECT_FALSE(config.GetSplitConfig().hash_salt.isEmpty());
  EXPECT_TRUE(config.GetImageSplits().isEmpty());
  EXPECT_TRUE(config.GetModelVersions().isEmpty());
}

TEST_F(ProjectConfigTest, LegacyPluginWithoutWizardFieldsLoads)
{
  // Format of commit ccc4121: plugin section without the wizard fields.
  ProjectConfig config;
  ASSERT_TRUE(config.LoadFromFile(FixturePath("legacy_2026-01_plugin_v1.polyseg")));

  EXPECT_EQ(config.GetProjectName(), "Thermal Legs");
  const PluginConfig& plugin = config.GetPluginConfig();
  EXPECT_TRUE(plugin.enabled);
  EXPECT_EQ(plugin.name, "AI Detector");
  EXPECT_EQ(plugin.interpreter, "venv/bin/python");  // migrated from env_setup
  EXPECT_TRUE(plugin.env_setup.isEmpty());
  EXPECT_EQ(plugin.script_path, "./plugins/detector_plugin.py");
  EXPECT_EQ(plugin.settings.value("confidence"), "0.60");
  EXPECT_TRUE(plugin.settings.contains("base_model"));  // default key added on load
  EXPECT_EQ(plugin.settings.value("base_model"), "");
  EXPECT_TRUE(plugin.plugin_id.isEmpty());
  EXPECT_TRUE(plugin.architecture.isEmpty());
  EXPECT_TRUE(plugin.model_source.isEmpty());
  EXPECT_FALSE(plugin.use_project_venv);

  const CropConfig& crop = config.GetCropConfig();
  EXPECT_TRUE(crop.enabled);
  EXPECT_EQ(crop.x, 10);
  EXPECT_EQ(crop.y, 0);
  EXPECT_EQ(crop.width, 300);
  EXPECT_EQ(crop.height, 240);

  EXPECT_EQ(config.GetImportPathConfig().base_path, "/data/thermal");
  EXPECT_TRUE(config.IsSplitEnabled());
  EXPECT_EQ(config.GetSplitConfig().hash_salt, "{1b2c3d4e-0000-4000-8000-000000000001}");
  EXPECT_EQ(config.GetTrainCount(), 1);
  EXPECT_EQ(config.GetValCount(), 1);
  EXPECT_EQ(config.GetTestCount(), 1);

  ASSERT_EQ(config.GetModelVersions().size(), 1);
  const ModelVersion& model = config.GetModelVersions()[0];
  EXPECT_EQ(model.name, "model_v1");
  EXPECT_EQ(model.path, "models/model_v1.pt");
  EXPECT_EQ(model.timestamp, QDateTime(QDate(2026, 1, 17), QTime(13, 11, 17)));
  EXPECT_EQ(model.training_images_count, 80);
  EXPECT_EQ(model.notes, "first run");
}

TEST_F(ProjectConfigTest, CurrentFixtureLoadsAndResavesIdentically)
{
  const QString path = FixturePath("current_2026-12_interpreter.polyseg");
  ProjectConfig config;
  ASSERT_TRUE(config.LoadFromFile(path));

  EXPECT_EQ(config.GetProjectName(), "Camera B");
  EXPECT_EQ(config.GetAnnotationType(), AnnotationType::BoundingBox);
  ASSERT_EQ(config.GetClasses().size(), 2);
  EXPECT_EQ(config.GetClasses()[1].id, 3);
  EXPECT_EQ(config.GetClasses()[1].index, 0);
  EXPECT_EQ(config.GetPluginConfig().plugin_id, "yolo");
  EXPECT_TRUE(config.GetPluginConfig().use_project_venv);
  EXPECT_EQ(config.GetPluginConfig().interpreter, ".venv/bin/python");
  EXPECT_TRUE(config.GetPluginConfig().env_setup.isEmpty());
  EXPECT_EQ(config.GetImportPathConfig().skip_folders, QStringList{"RAW"});
  EXPECT_DOUBLE_EQ(config.GetSplitConfig().target_train_ratio, 0.65);
  EXPECT_EQ(config.GetTrainCount(), 2);
  EXPECT_EQ(config.GetModelVersions().size(), 2);

  // The file predates the dataset export options: they load as defaults.
  EXPECT_EQ(config.GetExportOptions().format, DatasetExportOptions{}.format);
  EXPECT_EQ(config.GetExportOptions().precision, DatasetExportOptions{}.precision);

  // Everything else is written back unchanged (apart from "modified"); the save adds
  // the export options section.
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString out = dir.filePath("out.polyseg");
  ASSERT_TRUE(config.SaveToFile(out));
  QJsonObject saved = WithoutModified(ReadJsonObject(out));
  EXPECT_TRUE(saved.contains("export_options"));
  saved.remove("export_options");
  EXPECT_EQ(saved, WithoutModified(ReadJsonObject(path)));
}

TEST_F(ProjectConfigTest, LegacyFixturesResaveAsCurrentFormatWithoutLoss)
{
  for (const char* name : {"legacy_2026-01_basic.polyseg", "legacy_2026-01_plugin_v1.polyseg",
                           "current_2026-05_full.polyseg", "legacy_2026-06_wizard_venv.polyseg"})
  {
    SCOPED_TRACE(name);
    ProjectConfig original;
    ASSERT_TRUE(original.LoadFromFile(FixturePath(name)));

    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString out = dir.filePath("out.polyseg");
    ASSERT_TRUE(original.SaveToFile(out));

    ProjectConfig reloaded;
    ASSERT_TRUE(reloaded.LoadFromFile(out));
    ExpectSameConfig(original, reloaded);

    // Every key of the old file is still present in the new one.
    const QJsonObject old_json = ReadJsonObject(FixturePath(name));
    const QJsonObject new_json = ReadJsonObject(out);
    for (const QString& key : old_json.keys())
    {
      EXPECT_TRUE(new_json.contains(key)) << key.toStdString();
    }
  }
}

// --- Plugin env_setup -> interpreter migration -------------------------

TEST_F(ProjectConfigTest, PreInterpreterFixtureResavesWithInterpreterInsteadOfEnvSetup)
{
  // May 2026 format: "env_setup": "" and no "interpreter". On save the empty
  // env_setup is dropped and an empty interpreter is added to the plugin
  // section; the dataset export options section is added with its defaults.
  const QString path = FixturePath("current_2026-05_full.polyseg");
  ProjectConfig config;
  ASSERT_TRUE(config.LoadFromFile(path));
  EXPECT_TRUE(config.GetPluginConfig().interpreter.isEmpty());
  EXPECT_TRUE(config.GetPluginConfig().env_setup.isEmpty());

  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString out = dir.filePath("out.polyseg");
  ASSERT_TRUE(config.SaveToFile(out));

  QJsonObject expected = WithoutModified(ReadJsonObject(path));
  QJsonObject plugin = expected["plugin"].toObject();
  plugin.remove("env_setup");
  plugin["interpreter"] = "";
  expected["plugin"] = plugin;
  QJsonObject saved = WithoutModified(ReadJsonObject(out));
  EXPECT_TRUE(saved.contains("export_options"));
  saved.remove("export_options");
  EXPECT_EQ(saved, expected);
}

TEST_F(ProjectConfigTest, LegacyActivateEnvSetupMigratesToInterpreterAndIsNotWrittenBack)
{
  // Format of commit ccc4121, env_setup "source venv/bin/activate".
  ProjectConfig config;
  ASSERT_TRUE(config.LoadFromFile(FixturePath("legacy_2026-01_plugin_v1.polyseg")));
  ASSERT_EQ(config.GetPluginConfig().interpreter, "venv/bin/python");

  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString out = dir.filePath("out.polyseg");
  ASSERT_TRUE(config.SaveToFile(out));
  const QJsonObject plugin = ReadJsonObject(out)["plugin"].toObject();
  EXPECT_EQ(plugin["interpreter"].toString(), "venv/bin/python");
  EXPECT_FALSE(plugin.contains("env_setup"));

  ProjectConfig reloaded;
  ASSERT_TRUE(reloaded.LoadFromFile(out));
  EXPECT_EQ(reloaded.GetPluginConfig().interpreter, "venv/bin/python");
  EXPECT_TRUE(reloaded.GetPluginConfig().env_setup.isEmpty());
}

TEST_F(ProjectConfigTest, WizardVenvEnvSetupWithQuotedPathMigrates)
{
  // Written by the plugin wizard of old versions: absolute, quoted activate path.
  ProjectConfig config;
  ASSERT_TRUE(config.LoadFromFile(FixturePath("legacy_2026-06_wizard_venv.polyseg")));
  const PluginConfig& plugin = config.GetPluginConfig();
  EXPECT_EQ(plugin.interpreter, "/home/user/thermal project/.venv/bin/python");
  EXPECT_TRUE(plugin.env_setup.isEmpty());
  EXPECT_TRUE(plugin.use_project_venv);
  EXPECT_EQ(plugin.command, "python3");
}

TEST_F(ProjectConfigTest, OtherEnvSetupIsKeptIgnoredAndWrittenBack)
{
  const char* inputs[] = {
      "conda activate thermal",
      "source venv/bin/activate && export CUDA_VISIBLE_DEVICES=0",
      "source $HOME/venv/bin/activate",
  };
  for (const char* env_setup : inputs)
  {
    SCOPED_TRACE(env_setup);
    QJsonObject plugin;
    plugin["enabled"] = true;
    plugin["env_setup"] = env_setup;
    QJsonObject root;
    root["plugin"] = plugin;

    ProjectConfig config;
    ASSERT_TRUE(LoadFromBytes(&config, QJsonDocument(root).toJson()));
    EXPECT_TRUE(config.GetPluginConfig().interpreter.isEmpty());
    EXPECT_EQ(config.GetPluginConfig().env_setup, env_setup);

    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString out = dir.filePath("out.polyseg");
    ASSERT_TRUE(config.SaveToFile(out));
    const QJsonObject saved = ReadJsonObject(out)["plugin"].toObject();
    EXPECT_EQ(saved["env_setup"].toString(), env_setup);
    EXPECT_EQ(saved["interpreter"].toString(), "");
  }
}

TEST_F(ProjectConfigTest, ExplicitInterpreterWinsOverLegacyEnvSetup)
{
  ProjectConfig config;
  ASSERT_TRUE(LoadFromBytes(&config, R"({"plugin": {
    "interpreter": "/opt/py/bin/python3",
    "env_setup": "source other/bin/activate"
  }})"));
  EXPECT_EQ(config.GetPluginConfig().interpreter, "/opt/py/bin/python3");
  EXPECT_EQ(config.GetPluginConfig().env_setup, "source other/bin/activate");
}

TEST_F(ProjectConfigTest, LoadingIntoUsedConfigResetsMissingSections)
{
  ProjectConfig config;
  ASSERT_TRUE(config.LoadFromFile(FixturePath("current_2026-05_full.polyseg")));
  ASSERT_TRUE(config.IsPluginEnabled());
  ASSERT_TRUE(config.IsSplitEnabled());
  config.GetCropConfig().enabled = true;

  ASSERT_TRUE(config.LoadFromFile(FixturePath("legacy_2026-01_basic.polyseg")));
  EXPECT_FALSE(config.IsPluginEnabled());
  EXPECT_TRUE(config.GetPluginConfig().plugin_id.isEmpty());
  EXPECT_FALSE(config.IsCropEnabled());
  EXPECT_EQ(config.GetImportPathConfig().base_path, "");
  EXPECT_FALSE(config.IsSplitEnabled());
  EXPECT_NE(config.GetSplitConfig().hash_salt, "4f1e2d3c-0000-4000-8000-000000000002");
  EXPECT_TRUE(config.GetImageSplits().isEmpty());
  EXPECT_TRUE(config.GetModelVersions().isEmpty());
}

// --- Invalid input ----------------------------------------------------------

TEST_F(ProjectConfigTest, MissingFileFailsAndKeepsState)
{
  ProjectConfig config;
  config.SetProjectName("Keep me");
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  EXPECT_FALSE(config.LoadFromFile(dir.filePath("does_not_exist.polyseg")));
  EXPECT_EQ(config.GetProjectName(), "Keep me");
}

TEST_F(ProjectConfigTest, CorruptOrNonObjectJsonFailsAndKeepsState)
{
  const QByteArray inputs[] = {
      "",                                   // empty file
      "{\n  \"name\": \"Truncated\",\n  ",  // truncated write
      "not json at all",
      "[1, 2, 3]",          // valid JSON, wrong root type
      "\"just a string\"",  // valid JSON scalar
  };
  for (const QByteArray& input : inputs)
  {
    SCOPED_TRACE(input.toStdString());
    ProjectConfig config;
    ASSERT_TRUE(LoadFromBytes(&config, R"({"name": "Previous", "classes": [{"id": 4}]})"));
    EXPECT_FALSE(LoadFromBytes(&config, input));
    EXPECT_EQ(config.GetProjectName(), "Previous");
    EXPECT_EQ(config.GetClasses().size(), 1);
  }
}

TEST_F(ProjectConfigTest, EmptyObjectLoadsDefaults)
{
  ProjectConfig config;
  ASSERT_TRUE(LoadFromBytes(&config, "{}"));
  EXPECT_EQ(config.GetVersion(), "1.0");
  EXPECT_EQ(config.GetProjectName(), "Untitled Project");
  EXPECT_EQ(config.GetAnnotationType(), AnnotationType::Polygon);
  EXPECT_TRUE(config.GetClasses().isEmpty());
  EXPECT_EQ(config.GetTotalImages(), 0);
  EXPECT_EQ(config.GetLabeledImages(), 0);
  EXPECT_EQ(config.GetTotalPolygons(), 0);
  EXPECT_FALSE(config.IsPluginEnabled());
  EXPECT_FALSE(config.IsCropEnabled());
  EXPECT_FALSE(config.IsSplitEnabled());
  EXPECT_TRUE(config.GetModelVersions().isEmpty());

  config.AddClass("first", Qt::red);
  EXPECT_EQ(config.GetClasses().first().id, 0);
}

TEST_F(ProjectConfigTest, WrongValueTypesFallBackToDefaults)
{
  ProjectConfig config;
  // A numeric "version" is not a wrong type: it counts as that version (see
  // NewerMajorVersionIsFlaggedAndNotDowngraded).
  ASSERT_TRUE(LoadFromBytes(&config, R"({
    "version": true,
    "name": 5,
    "annotation_type": true,
    "classes": {"id": 1},
    "statistics": "many",
    "plugin": ["not", "an", "object"],
    "crop_config": {"enabled": "yes", "x": "10", "y": null, "width": 32.0, "height": []},
    "import_path_config": {"base_path": 7, "skip_folders": "BMP"},
    "split_config": {"enabled": 1, "target_train_ratio": "0.5", "hash_salt": 9},
    "image_splits": ["a.png"],
    "model_versions": {"name": "v1"}
  })"));

  EXPECT_EQ(config.GetVersion(), "1.0");
  EXPECT_EQ(config.GetProjectName(), "Untitled Project");
  EXPECT_EQ(config.GetAnnotationType(), AnnotationType::Polygon);
  EXPECT_TRUE(config.GetClasses().isEmpty());
  EXPECT_EQ(config.GetTotalImages(), 0);

  EXPECT_FALSE(config.IsPluginEnabled());
  EXPECT_EQ(config.GetPluginConfig().name, "AI Plugin");
  EXPECT_EQ(config.GetPluginConfig().command, "python3");

  const CropConfig& crop = config.GetCropConfig();
  EXPECT_FALSE(crop.enabled);
  EXPECT_EQ(crop.x, 0);
  EXPECT_EQ(crop.y, 0);
  EXPECT_EQ(crop.width, 32);  // integral doubles are accepted as ints
  EXPECT_EQ(crop.height, 0);

  EXPECT_EQ(config.GetImportPathConfig().base_path, "");
  EXPECT_EQ(config.GetImportPathConfig().skip_folders, (QStringList{"BMP", "Dane_Surowe"}));

  const SplitConfig& split = config.GetSplitConfig();
  EXPECT_FALSE(split.enabled);
  EXPECT_DOUBLE_EQ(split.target_train_ratio, 0.7);
  EXPECT_FALSE(split.hash_salt.isEmpty());
  EXPECT_TRUE(config.GetImageSplits().isEmpty());
  EXPECT_TRUE(config.GetModelVersions().isEmpty());
}

TEST_F(ProjectConfigTest, UnknownAnnotationTypeFallsBackToPolygon)
{
  ProjectConfig config;
  config.SetAnnotationType(AnnotationType::BoundingBox);
  ASSERT_TRUE(LoadFromBytes(&config, R"({"annotation_type": "ellipse"})"));
  EXPECT_EQ(config.GetAnnotationType(), AnnotationType::Polygon);
}

TEST_F(ProjectConfigTest, ClassWithMissingFieldsGetsDefaults)
{
  ProjectConfig config;
  ASSERT_TRUE(
      LoadFromBytes(&config, R"({"classes": [{"name": "leg"}, {"id": 5, "color": "bad"}]})"));
  ASSERT_EQ(config.GetClasses().size(), 2);
  EXPECT_EQ(config.GetClasses()[0].id, 0);
  EXPECT_EQ(config.GetClasses()[0].index, 0);
  EXPECT_EQ(config.GetClasses()[0].name, "leg");
  EXPECT_FALSE(config.GetClasses()[0].color.isValid());
  EXPECT_EQ(config.GetClasses()[1].id, 5);
  EXPECT_TRUE(config.GetClasses()[1].name.isEmpty());
  EXPECT_FALSE(config.GetClasses()[1].color.isValid());

  // An invalid color is written as black.
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = dir.filePath("project.polyseg");
  ASSERT_TRUE(config.SaveToFile(path));
  EXPECT_EQ(ReadJsonObject(path)["classes"].toArray().at(0).toObject()["color"].toString(),
            "#000000");
}

TEST_F(ProjectConfigTest, ModelVersionWithBadTimestampLoadsAsInvalidTime)
{
  ProjectConfig config;
  ASSERT_TRUE(LoadFromBytes(&config, R"({"model_versions": [{"name": "v", "timestamp": "x"}]})"));
  ASSERT_EQ(config.GetModelVersions().size(), 1);
  EXPECT_EQ(config.GetModelVersions()[0].name, "v");
  EXPECT_FALSE(config.GetModelVersions()[0].timestamp.isValid());
  EXPECT_EQ(config.GetModelVersions()[0].training_images_count, 0);
}

TEST_F(ProjectConfigTest, MalformedArrayEntriesAreSkipped)
{
  ProjectConfig config;
  ASSERT_TRUE(LoadFromBytes(&config, R"({
    "classes": [1, "leg", null, [], {"id": 2, "index": 0, "name": "leg", "color": "#ff0000"}],
    "model_versions": [true, {"name": "v1", "timestamp": "2026-01-02T03:04:05"}, 3.5],
    "image_splits": {"a.png": "train", "b.png": 1, "c.png": null, "d.png": {}}
  })"));

  ASSERT_EQ(config.GetClasses().size(), 1);
  EXPECT_EQ(config.GetClasses()[0].id, 2);
  EXPECT_EQ(config.GetClasses()[0].name, "leg");
  ASSERT_EQ(config.GetModelVersions().size(), 1);
  EXPECT_EQ(config.GetModelVersions()[0].name, "v1");
  EXPECT_EQ(config.GetImageFiles(), QStringList{"a.png"});

  // Skipped split entries are assigned again like new images.
  config.GetSplitConfig().enabled = true;
  config.UpdateImageSplits({"a.png", "b.png"});
  EXPECT_FALSE(config.GetImageSplit("b.png").isEmpty());
}

// --- Class management -------------------------------------------------------

TEST_F(ProjectConfigTest, AddUpdateRemoveClasses)
{
  ProjectConfig config;
  config.AddClass("a", Qt::red);
  config.AddClass("b", Qt::green, 5);
  config.AddClass("c", Qt::blue);
  ASSERT_EQ(config.GetClasses().size(), 3);
  EXPECT_EQ(config.GetClasses()[1].index, 5);
  EXPECT_EQ(config.GetClasses()[2].index, 2);

  config.UpdateClass(1, "bee", Qt::yellow);
  ASSERT_NE(config.GetClass(1), nullptr);
  EXPECT_EQ(config.GetClass(1)->name, "bee");
  EXPECT_EQ(config.GetClass(1)->color, QColor(Qt::yellow));
  EXPECT_EQ(config.GetClass(1)->index, 5);  // index -1 keeps the old index
  config.UpdateClass(1, "bee", Qt::yellow, 9);
  EXPECT_EQ(config.GetClass(1)->index, 9);
  config.UpdateClass(42, "ghost", Qt::black);  // unknown id: no-op
  EXPECT_EQ(config.GetClass(42), nullptr);

  config.RemoveClass(0);
  config.RemoveClass(42);  // unknown id: no-op
  ASSERT_EQ(config.GetClasses().size(), 2);
  EXPECT_EQ(config.GetClasses()[0].id, 1);

  // Ids are never reused after a removal.
  config.AddClass("d", Qt::cyan);
  EXPECT_EQ(config.GetClasses().last().id, 3);
}

TEST_F(ProjectConfigTest, MoveAndReorderClassesReindex)
{
  ProjectConfig config;
  config.AddClass("a", Qt::red);
  config.AddClass("b", Qt::green);
  config.AddClass("c", Qt::blue);

  config.MoveClass(2, -1);  // c up
  ASSERT_EQ(config.GetClasses().size(), 3);
  EXPECT_EQ(config.GetClasses()[1].name, "c");
  EXPECT_EQ(config.GetClasses()[1].index, 1);
  EXPECT_EQ(config.GetClasses()[2].name, "b");
  EXPECT_EQ(config.GetClasses()[2].index, 2);

  config.MoveClass(0, -1);   // already first
  config.MoveClass(1, +1);   // already last
  config.MoveClass(99, +1);  // unknown
  EXPECT_EQ(config.GetClasses()[0].name, "a");
  EXPECT_EQ(config.GetClasses()[2].name, "b");

  QVector<ProjectClass> order = config.GetClasses();
  std::reverse(order.begin(), order.end());
  config.ReorderClasses(order);
  EXPECT_EQ(config.GetClasses()[0].name, "b");
  for (int i = 0; i < config.GetClasses().size(); ++i)
  {
    EXPECT_EQ(config.GetClasses()[i].index, i);
  }
}

// --- Statistics and model versions -------------------------------------------

TEST_F(ProjectConfigTest, StatisticsSetters)
{
  ProjectConfig config;
  config.SetTotalImages(4);
  config.IncrementLabeledImages();
  config.IncrementLabeledImages();
  EXPECT_EQ(config.GetTotalImages(), 4);
  EXPECT_EQ(config.GetLabeledImages(), 2);
  config.UpdateStatistics(10, 6, 20);
  EXPECT_EQ(config.GetTotalImages(), 10);
  EXPECT_EQ(config.GetLabeledImages(), 6);
  EXPECT_EQ(config.GetTotalPolygons(), 20);
}

TEST_F(ProjectConfigTest, ModelVersionsAddUpdateRemoveWithBoundsChecks)
{
  ProjectConfig config;
  ModelVersion a;
  a.name = "a";
  ModelVersion b;
  b.name = "b";
  config.AddModelVersion(a);
  config.AddModelVersion(b);

  ModelVersion c;
  c.name = "c";
  config.UpdateModelVersion(1, c);
  config.UpdateModelVersion(2, a);   // out of range: no-op
  config.UpdateModelVersion(-1, a);  // out of range: no-op
  ASSERT_EQ(config.GetModelVersions().size(), 2);
  EXPECT_EQ(config.GetModelVersions()[1].name, "c");

  config.RemoveModelVersion(5);
  config.RemoveModelVersion(-1);
  EXPECT_EQ(config.GetModelVersions().size(), 2);
  config.RemoveModelVersion(0);
  ASSERT_EQ(config.GetModelVersions().size(), 1);
  EXPECT_EQ(config.GetModelVersions()[0].name, "c");
}

// --- Splits -------------------------------------------------------------------

TEST_F(ProjectConfigTest, DeterministicSplitDependsOnSaltAndRatios)
{
  ProjectConfig config;
  EXPECT_EQ(config.DeterministicSplitForImage("a.png"), "");  // disabled

  SplitConfig split;
  split.enabled = true;
  split.hash_salt = "salt";
  split.target_train_ratio = 1.0;
  split.target_val_ratio = 0.0;
  split.target_test_ratio = 0.0;
  config.SetSplitConfig(split);
  EXPECT_EQ(config.DeterministicSplitForImage("a.png"), "train");

  split.target_train_ratio = 0.0;
  split.target_val_ratio = 1.01;
  config.SetSplitConfig(split);
  EXPECT_EQ(config.DeterministicSplitForImage("a.png"), "val");

  split.target_val_ratio = 0.0;
  config.SetSplitConfig(split);
  EXPECT_EQ(config.DeterministicSplitForImage("a.png"), "test");

  // Same salt and ratios -> same answer in another config instance.
  split.target_train_ratio = 0.5;
  split.target_val_ratio = 0.3;
  config.SetSplitConfig(split);
  ProjectConfig other;
  other.SetSplitConfig(split);
  for (const QString& name : {"x.png", "y.png", "z.png", "w.png"})
  {
    EXPECT_EQ(config.DeterministicSplitForImage(name), other.DeterministicSplitForImage(name));
  }
}

TEST_F(ProjectConfigTest, UpdateImageSplitsKeepsExistingAssignments)
{
  ProjectConfig config;
  config.UpdateImageSplits({"a.png"});  // disabled: no-op
  EXPECT_TRUE(config.GetImageSplits().isEmpty());

  config.GetSplitConfig().enabled = true;
  config.GetSplitConfig().target_train_ratio = 1.0;
  config.SetImageSplit("old.png", "test");
  config.UpdateImageSplits({"old.png", "new1.png", "new2.png"});

  EXPECT_EQ(config.GetImageSplit("old.png"), "test");
  EXPECT_EQ(config.GetImageSplit("new1.png"), "train");
  EXPECT_EQ(config.GetImageSplit("missing.png"), "");
  EXPECT_EQ(config.GetTrainCount(), 2);
  EXPECT_EQ(config.GetValCount(), 0);
  EXPECT_EQ(config.GetTestCount(), 1);
  EXPECT_EQ(config.GetImageFiles(), (QStringList{"new1.png", "new2.png", "old.png"}));

  config.ClearImageSplits();
  EXPECT_TRUE(config.GetImageFiles().isEmpty());
}

TEST_F(ProjectConfigTest, ResetAllSplitsArchivesModelsAndChangesSalt)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  ASSERT_TRUE(QDir().mkpath(dir.filePath("models")));
  WriteBytes(dir.filePath("models/best.pt"), "weights");

  ProjectConfig config;
  config.SetProjectDirectory(dir.path());
  config.GetSplitConfig().hash_salt = "old";
  config.SetImageSplit("a.png", "train");
  ModelVersion model;
  model.name = "v1";
  config.AddModelVersion(model);

  config.ResetAllSplits();

  EXPECT_TRUE(config.GetImageSplits().isEmpty());
  EXPECT_NE(config.GetSplitConfig().hash_salt, "old");
  EXPECT_FALSE(config.GetSplitConfig().hash_salt.isEmpty());
  EXPECT_EQ(config.GetModelVersions().size(), 1);  // kept; the files are archived

  QDir project(dir.path());
  EXPECT_TRUE(project.exists("models"));
  EXPECT_TRUE(QDir(dir.filePath("models")).isEmpty());
  const QStringList archives = project.entryList({"models_old_*"}, QDir::Dirs);
  ASSERT_EQ(archives.size(), 1);
  EXPECT_TRUE(QFile::exists(dir.filePath(archives[0] + "/best.pt")));
}

TEST_F(ProjectConfigTest, ResetAllSplitsWithoutProjectDirectoryOnlyClearsSplits)
{
  ProjectConfig config;
  config.SetImageSplit("a.png", "val");
  config.ResetAllSplits();
  EXPECT_TRUE(config.GetImageSplits().isEmpty());
  EXPECT_EQ(config.GetProjectDirectory(), "");
}

TEST_F(ProjectConfigTest, GenerateSplitFilesReportsUncreatableDirectory)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  // A regular file where the project directory should be: mkpath fails.
  const QString not_a_dir = dir.filePath("file");
  WriteBytes(not_a_dir, "x");

  ProjectConfig config;
  config.GetSplitConfig().enabled = true;
  QString error;
  EXPECT_FALSE(config.GenerateSplitFiles(not_a_dir, {}, nullptr, &error));
  EXPECT_TRUE(error.contains("splits")) << error.toStdString();
}

// ---------------------------------------------------------------------------
// Class annotation guidelines (description + example images).
// Kept as one block at the end of the file; path validation and copying of the
// example images are tested in classguidelines_test.cpp.
// ---------------------------------------------------------------------------

namespace
{

QJsonArray SavedClasses(const QString& path)
{
  return QJsonDocument::fromJson(ReadAll(path)).object()["classes"].toArray();
}

}  // namespace

TEST_F(ProjectConfigTest, GuidelineRoundTrip)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = dir.filePath("project.polyseg");

  ProjectConfig config;
  config.AddClass("leg", QColor(10, 20, 30));
  config.AddClass("arm", QColor(40, 50, 60));
  ProjectClass* leg = config.GetClass(config.GetClasses().first().id);
  ASSERT_NE(leg, nullptr);
  leg->description = "Whole lower limb.\nExclude shoes, \"socks\" & <tape>.";
  leg->example_images = {"guidelines/class_0/a.png", "guidelines/class_0/b b.jpg"};
  ASSERT_TRUE(config.SaveToFile(path));

  ProjectConfig loaded;
  ASSERT_TRUE(loaded.LoadFromFile(path));
  ASSERT_EQ(loaded.GetClasses().size(), 2);
  EXPECT_EQ(loaded.GetClasses()[0].description, leg->description);
  EXPECT_EQ(loaded.GetClasses()[0].example_images, leg->example_images);
  EXPECT_TRUE(loaded.GetClasses()[1].description.isEmpty());
  EXPECT_TRUE(loaded.GetClasses()[1].example_images.isEmpty());

  // A class without a guideline is written without the optional keys.
  const QJsonArray classes = SavedClasses(path);
  ASSERT_EQ(classes.size(), 2);
  EXPECT_TRUE(classes[0].toObject().contains("description"));
  EXPECT_TRUE(classes[0].toObject().contains("example_images"));
  EXPECT_FALSE(classes[1].toObject().contains("description"));
  EXPECT_FALSE(classes[1].toObject().contains("example_images"));
}

TEST_F(ProjectConfigTest, GuidelineOldProjectOpensAndSavesWithoutNewKeys)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = dir.filePath("project.polyseg");
  {
    QFile f(path);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write(R"({"version": "1.0", "name": "Old", "annotation_type": "polygon",
                "classes": [{"id": 3, "index": 0, "name": "leg", "color": "#ff0000"}]})");
  }

  ProjectConfig config;
  ASSERT_TRUE(config.LoadFromFile(path));
  ASSERT_EQ(config.GetClasses().size(), 1);
  EXPECT_EQ(config.GetClasses()[0].id, 3);
  EXPECT_EQ(config.GetClasses()[0].name, "leg");
  EXPECT_TRUE(config.GetClasses()[0].description.isEmpty());
  EXPECT_TRUE(config.GetClasses()[0].example_images.isEmpty());

  ASSERT_TRUE(config.SaveToFile(path));
  const QJsonArray classes = SavedClasses(path);
  ASSERT_EQ(classes.size(), 1);
  QStringList keys = classes[0].toObject().keys();
  keys.sort();
  EXPECT_EQ(keys, (QStringList{"color", "id", "index", "name"}));
}

TEST_F(ProjectConfigTest, GuidelineIgnoresMalformedExampleEntries)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = dir.filePath("project.polyseg");
  {
    QFile f(path);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write(R"({"classes": [{"id": 0, "index": 0, "name": "leg", "color": "#ff0000",
                "description": 7, "example_images": ["a.png", 5, null, "b.png"]}]})");
  }

  ProjectConfig config;
  ASSERT_TRUE(config.LoadFromFile(path));
  ASSERT_EQ(config.GetClasses().size(), 1);
  EXPECT_TRUE(config.GetClasses()[0].description.isEmpty());
  EXPECT_EQ(config.GetClasses()[0].example_images, (QStringList{"a.png", "b.png"}));
}

TEST_F(ProjectConfigTest, GuidelineExampleImagesNotAnArrayIsIgnored)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = dir.filePath("project.polyseg");
  {
    QFile f(path);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write(R"({"classes": [{"id": 0, "index": 0, "name": "leg", "color": "#ff0000",
                "example_images": "guidelines/class_0/a.png"}]})");
  }

  ProjectConfig config;
  ASSERT_TRUE(config.LoadFromFile(path));
  ASSERT_EQ(config.GetClasses().size(), 1);
  EXPECT_TRUE(config.GetClasses()[0].example_images.isEmpty());
}

TEST_F(ProjectConfigTest, GuidelineMoreThanMaxImagesAreKeptOnLoad)
{
  // The limit of example images is applied when adding images in the UI, not
  // on load: a hand-edited project keeps all of its entries.
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = dir.filePath("project.polyseg");
  {
    QFile f(path);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write(R"({"classes": [{"id": 0, "index": 0, "name": "leg", "color": "#ff0000",
                "example_images": ["1.png", "2.png", "3.png", "4.png", "5.png", "6.png", "7.png"]}]})");
  }

  ProjectConfig config;
  ASSERT_TRUE(config.LoadFromFile(path));
  ASSERT_EQ(config.GetClasses().size(), 1);
  EXPECT_EQ(config.GetClasses()[0].example_images.size(), 7);
}

// Serve mode fields are additive: a plugin section without them loads with the defaults,
// timeouts below one second fall back to the defaults and longer than an hour are cut.
TEST(PluginConfigServeTest, MissingOrInvalidServeFieldsGetDefaults)
{
  const PluginConfig missing = PluginConfig::FromJson(QJsonObject{{"detect_args", "{image}"}});
  EXPECT_TRUE(missing.serve_args.isEmpty());
  EXPECT_EQ(missing.startup_timeout_s, 120);
  EXPECT_EQ(missing.image_timeout_s, 30);

  const PluginConfig invalid =
      PluginConfig::FromJson(QJsonObject{{"startup_timeout_s", 0}, {"image_timeout_s", "ten"}});
  EXPECT_EQ(invalid.startup_timeout_s, 120);
  EXPECT_EQ(invalid.image_timeout_s, 30);

  const PluginConfig set = PluginConfig::FromJson(QJsonObject{
      {"serve_args", "serve --model {model}"}, {"startup_timeout_s", 600}, {"image_timeout_s", 2}});
  EXPECT_EQ(set.serve_args, "serve --model {model}");
  EXPECT_EQ(set.startup_timeout_s, 600);
  EXPECT_EQ(set.image_timeout_s, 2);

  // In milliseconds 2147484 s overflows an int (no timeout at all): cut to one hour
  const PluginConfig huge = PluginConfig::FromJson(
      QJsonObject{{"startup_timeout_s", 2147484}, {"image_timeout_s", 3601}});
  EXPECT_EQ(huge.startup_timeout_s, 3600);
  EXPECT_EQ(huge.image_timeout_s, 3600);

  // Beyond the int range or fractional: still cut, not refused
  const PluginConfig beyond_int =
      PluginConfig::FromJson(QJsonObject{{"startup_timeout_s", 1e10}, {"image_timeout_s", 2.5}});
  EXPECT_EQ(beyond_int.startup_timeout_s, 3600);
  EXPECT_EQ(beyond_int.image_timeout_s, 2);
}

TEST(PluginConfigServeTest, WritesServeFieldsOnlyWhenSet)
{
  PluginConfig plugin;
  QJsonObject json = plugin.ToJson();
  EXPECT_FALSE(json.contains("serve_args"));
  EXPECT_FALSE(json.contains("startup_timeout_s"));
  EXPECT_FALSE(json.contains("image_timeout_s"));

  plugin.serve_args = "serve";
  plugin.startup_timeout_s = 10;
  plugin.image_timeout_s = 3;
  json = plugin.ToJson();
  EXPECT_EQ(json.value("serve_args").toString(), "serve");
  EXPECT_EQ(json.value("startup_timeout_s").toInt(), 10);
  EXPECT_EQ(json.value("image_timeout_s").toInt(), 3);
}

// Paths a project refers to are stored relative to the project
// directory when inside it, so a copied or restored project folder keeps working.
namespace
{

// Copies `from` into the new directory `to`, byte for byte.
bool CopyTree(const QString& from, const QString& to)
{
  if (!QDir().mkpath(to))
    return false;
  const QDir source(from);
  for (const QFileInfo& entry :
       source.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden))
  {
    const QString target = to + "/" + entry.fileName();
    const bool ok =
        entry.isDir() ? CopyTree(entry.filePath(), target) : QFile::copy(entry.filePath(), target);
    if (!ok)
      return false;
  }
  return true;
}

bool Touch(const QString& path)
{
  QFile file(path);
  return QDir().mkpath(QFileInfo(path).path()) && file.open(QIODevice::WriteOnly) &&
         file.write("x") == 1;
}

}  // namespace

TEST(ProjectPathsTest, StoredPathIsRelativeInsideAndAbsoluteOutside)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QString base = QDir::cleanPath(root.path());
  const QString project = base + "/proj";

  EXPECT_EQ(ProjectConfig::StoredPath(project + "/models/best.pt", project), "models/best.pt");
  EXPECT_EQ(ProjectConfig::StoredPath(project + "/models/best.pt", project + "/"),
            "models/best.pt");
  EXPECT_EQ(ProjectConfig::StoredPath("models/best.pt", project), "models/best.pt");
  EXPECT_EQ(ProjectConfig::StoredPath("./models/../models/best.pt", project), "models/best.pt");
  EXPECT_EQ(ProjectConfig::StoredPath(project, project), ".");
  // A sibling folder whose name starts with the project's name is outside.
  EXPECT_EQ(ProjectConfig::StoredPath(base + "/proj2/x.pt", project), base + "/proj2/x.pt");
  // "../" would point elsewhere once the folder is copied: stored absolute.
  EXPECT_EQ(ProjectConfig::StoredPath("../shared/x.pt", project), base + "/shared/x.pt");
  EXPECT_EQ(ProjectConfig::StoredPath("", project), "");
  EXPECT_EQ(ProjectConfig::StoredPath("models/best.pt", ""), "models/best.pt");
}

TEST(ProjectPathsTest, ShownPathMarksPathsOutsideTheProject)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QString base = QDir::cleanPath(root.path());
  const QString project = base + "/proj";

  EXPECT_FALSE(ProjectConfig::IsOutsideProject("models/best.pt", project));
  EXPECT_FALSE(ProjectConfig::IsOutsideProject(project + "/models/best.pt", project));
  EXPECT_TRUE(ProjectConfig::IsOutsideProject(base + "/other/best.pt", project));
  EXPECT_TRUE(ProjectConfig::IsOutsideProject("../other/best.pt", project));
  EXPECT_FALSE(ProjectConfig::IsOutsideProject("", project));

  EXPECT_EQ(ProjectConfig::ShownPath("models/best.pt", project),
            QDir::toNativeSeparators("models/best.pt"));
  EXPECT_EQ(ProjectConfig::ShownPath(base + "/other/best.pt", project),
            QDir::toNativeSeparators(base + "/other/best.pt") + " (outside the project)");
}

#ifdef Q_OS_UNIX
// A file dialog returns canonical paths; a project opened through a symbolic
// link still gets relative paths. (Symbolic links need Unix; QFile::link makes
// a .lnk shortcut on Windows.)
TEST(ProjectPathsTest, StoredPathIsRelativeThroughSymbolicLink)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QString real = root.path() + "/real";
  const QString link = root.path() + "/link";
  ASSERT_TRUE(Touch(real + "/models/best.pt"));
  ASSERT_TRUE(QFile::link(real, link));

  EXPECT_EQ(
      ProjectConfig::StoredPath(QFileInfo(real + "/models/best.pt").canonicalFilePath(), link),
      "models/best.pt");
}
#endif

TEST(ProjectPathsTest, ModelVersionPathIsStoredRelativeToProject)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QString project = QDir::cleanPath(root.path()) + "/proj";
  const QString outside = QDir::cleanPath(root.path()) + "/shared/base.pt";

  ProjectConfig config;
  config.SetProjectDirectory(project);
  ModelVersion model;
  model.name = "v1";
  model.path = project + "/models/v1.pt";
  config.AddModelVersion(model);
  model.name = "base";
  model.path = outside;
  config.AddModelVersion(model);

  ASSERT_EQ(config.GetModelVersions().size(), 2);
  EXPECT_EQ(config.GetModelVersions()[0].path, "models/v1.pt");
  EXPECT_EQ(config.ModelFilePath(config.GetModelVersions()[0]), project + "/models/v1.pt");
  EXPECT_EQ(config.GetModelVersions()[1].path, outside);
  EXPECT_EQ(config.ModelFilePath(config.GetModelVersions()[1]), outside);

  model.path = project + "/models/v2.pt";
  config.UpdateModelVersion(1, model);
  EXPECT_EQ(config.GetModelVersions()[1].path, "models/v2.pt");
}

// Projects saved by old versions hold absolute model paths. They load unchanged;
// with the project directory set, each path is rewritten to point at the same
// file (relative inside the project, absolute outside it).
TEST(ProjectPathsTest, OldAbsoluteModelPathsBecomeRelativeAfterLoad)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QString base = QDir::cleanPath(root.path());
  const QString project = base + "/proj";
  ASSERT_TRUE(QDir().mkpath(project));
  const QJsonArray models{QJsonObject{{"name", "inside"}, {"path", project + "/models/best.pt"}},
                          QJsonObject{{"name", "outside"}, {"path", base + "/shared/base.pt"}},
                          QJsonObject{{"name", "parent"}, {"path", "../shared/up.pt"}},
                          QJsonObject{{"name", "relative"}, {"path", "models/last.pt"}}};
  const QString file = project + "/proj.polyseg";
  {
    QFile out(file);
    ASSERT_TRUE(out.open(QIODevice::WriteOnly));
    out.write(
        QJsonDocument(QJsonObject{{"version", "1.0"}, {"name", "proj"}, {"model_versions", models}})
            .toJson());
  }

  ProjectConfig config;
  ASSERT_TRUE(config.LoadFromFile(file));
  ASSERT_EQ(config.GetModelVersions().size(), 4);
  EXPECT_EQ(config.GetModelVersions()[0].path, project + "/models/best.pt");

  config.SetProjectDirectory(project);
  config.StoreModelPathsRelative();
  EXPECT_EQ(config.GetModelVersions()[0].path, "models/best.pt");
  EXPECT_EQ(config.GetModelVersions()[1].path, base + "/shared/base.pt");
  EXPECT_EQ(config.GetModelVersions()[2].path, base + "/shared/up.pt");
  EXPECT_EQ(config.GetModelVersions()[3].path, "models/last.pt");

  ASSERT_TRUE(config.SaveToFile(file));
  ProjectConfig reloaded;
  ASSERT_TRUE(reloaded.LoadFromFile(file));
  EXPECT_EQ(reloaded.GetModelVersions()[0].path, "models/best.pt");
}

TEST(ProjectPathsTest, MissingFilesWarningListsEachMissingFileOnce)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QString project = QDir::cleanPath(root.path()) + "/proj";
  ASSERT_TRUE(Touch(project + "/models/best.pt"));
  ASSERT_TRUE(Touch(project + "/scripts/detect.py"));

  ProjectConfig config;
  config.SetProjectDirectory(project);
  ModelVersion model;
  model.name = "v1";
  model.path = "models/best.pt";
  config.AddModelVersion(model);
  config.GetPluginConfig().script_path = "scripts/detect.py";
  EXPECT_TRUE(config.MissingFilesWarning().isEmpty());

  ASSERT_TRUE(QFile::remove(project + "/models/best.pt"));
  ASSERT_TRUE(QFile::remove(project + "/scripts/detect.py"));
  model.name = "external";
  model.path = QDir::cleanPath(root.path()) + "/gone/base.pt";
  config.AddModelVersion(model);

  const QString warning = config.MissingFilesWarning();
  EXPECT_TRUE(warning.startsWith("3 file(s)")) << warning.toStdString();
  EXPECT_EQ(warning.count("Model 'v1': " + QDir::toNativeSeparators("models/best.pt")), 1)
      << warning.toStdString();
  EXPECT_EQ(warning.count("Plugin script: " + QDir::toNativeSeparators("scripts/detect.py")), 1)
      << warning.toStdString();
  EXPECT_TRUE(warning.contains("base.pt (outside the project)")) << warning.toStdString();
}

// The plugin's "model" setting is checked when it is a path; it is not
// rewritten (it is part of the plugin trust fingerprint).
TEST(ProjectPathsTest, MissingFilesWarningIncludesModelSettingPath)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QString base = QDir::cleanPath(root.path());
  const QString project = base + "/proj";
  ASSERT_TRUE(Touch(project + "/models/best.pt"));

  ProjectConfig config;
  config.SetProjectDirectory(project);
  QMap<QString, QString>& settings = config.GetPluginConfig().settings;

  // A bare name may be downloaded by the plugin: never reported.
  settings["model"] = "yolov8n-seg.pt";
  EXPECT_TRUE(config.MissingFilesWarning().isEmpty()) << config.MissingFilesWarning().toStdString();
  settings["model"] = "models/best.pt";
  EXPECT_TRUE(config.MissingFilesWarning().isEmpty()) << config.MissingFilesWarning().toStdString();

  settings["model"] = "models/gone.pt";
  QString warning = config.MissingFilesWarning();
  EXPECT_TRUE(warning.startsWith("1 file(s)")) << warning.toStdString();
  EXPECT_TRUE(
      warning.contains("Plugin setting 'model': " + QDir::toNativeSeparators("models/gone.pt")))
      << warning.toStdString();

  settings["model"] = base + "/old disk/best.pt";
  warning = config.MissingFilesWarning();
  EXPECT_TRUE(warning.contains("best.pt (outside the project)")) << warning.toStdString();

  // The same missing file as a model version is listed once.
  settings["model"] = "models/gone.pt";
  ModelVersion model;
  model.name = "v1";
  model.path = project + "/models/gone.pt";
  config.AddModelVersion(model);
  warning = config.MissingFilesWarning();
  EXPECT_TRUE(warning.startsWith("1 file(s)")) << warning.toStdString();
  EXPECT_TRUE(warning.contains("Model 'v1'")) << warning.toStdString();
  EXPECT_EQ(settings.value("model"), "models/gone.pt");
}

// The copy-and-open test: a project with a registered model and split files is
// copied byte for byte under another folder name, the original is deleted,
// and the copy opens with every path inside the copy.
TEST(ProjectPathsTest, CopiedProjectFolderDoesNotPointIntoOriginal)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QString original = QDir::cleanPath(root.path()) + "/Original";
  const QString copy = QDir::cleanPath(root.path()) + "/Restored copy";
  ASSERT_TRUE(Touch(original + "/images/a.png"));
  ASSERT_TRUE(Touch(original + "/labels/a.txt"));
  ASSERT_TRUE(Touch(original + "/models/best.pt"));
  ASSERT_TRUE(Touch(original + "/scripts/detect.py"));

  {
    ProjectConfig config;
    config.SetProjectName("Original");
    config.SetProjectDirectory(original);
    ModelVersion model;
    model.name = "v1";
    // As chosen in the registration file dialog: absolute.
    model.path = original + "/models/best.pt";
    config.AddModelVersion(model);
    config.GetPluginConfig().script_path =
        ProjectConfig::StoredPath(original + "/scripts/detect.py", original);
    config.GetPluginConfig().settings["model"] = config.GetModelVersions()[0].path;
    SplitConfig split = config.GetSplitConfig();
    split.enabled = true;
    config.SetSplitConfig(split);
    config.SetImageSplit("a.png", "train");
    QString error;
    ASSERT_TRUE(config.GenerateSplitFiles(original, {"a.png"}, nullptr, &error))
        << error.toStdString();
    ASSERT_TRUE(config.SaveToFile(original + "/Original.polyseg", &error)) << error.toStdString();
  }

  ASSERT_TRUE(CopyTree(original, copy));
  ASSERT_TRUE(QDir(original).removeRecursively());

  QFile project_file(copy + "/Original.polyseg");
  ASSERT_TRUE(project_file.open(QIODevice::ReadOnly));
  const QByteArray stored = project_file.readAll();
  EXPECT_FALSE(stored.contains(original.toUtf8())) << stored.toStdString();

  ProjectConfig opened;
  ASSERT_TRUE(opened.LoadFromFile(copy + "/Original.polyseg"));
  opened.SetProjectDirectory(copy);  // as MainWindow::ApplyLoadedProject does
  opened.StoreModelPathsRelative();
  ASSERT_EQ(opened.GetModelVersions().size(), 1);
  EXPECT_EQ(opened.ModelFilePath(opened.GetModelVersions()[0]), copy + "/models/best.pt");
  EXPECT_EQ(opened.GetPluginConfig().script_path, "scripts/detect.py");
  EXPECT_EQ(opened.GetPluginConfig().settings.value("model"), "models/best.pt");
  EXPECT_TRUE(opened.MissingFilesWarning().isEmpty()) << opened.MissingFilesWarning().toStdString();

  // The split files copied from the original still list its images; training
  // writes them again for the copy (AIPluginManager::RunTrainModel).
  QString error;
  ASSERT_TRUE(opened.GenerateSplitFiles(copy, {"a.png"}, nullptr, &error)) << error.toStdString();
  QFile train(copy + "/splits/train.txt");
  ASSERT_TRUE(train.open(QIODevice::ReadOnly));
  const QByteArray train_list = train.readAll();
  EXPECT_EQ(train_list.trimmed(), (copy + "/images/a.png").toUtf8());
}

TEST(ImportPathConfigTest, FilePrefixUsesFoldersBelowTheBasePath)
{
  SKIP_ON_WINDOWS("uses absolute paths without a drive");
  ImportPathConfig config;
  config.base_path = "/data/Projects";
  config.skip_folders = QStringList{"BMP", "RawData"};
  EXPECT_EQ(config.FilePrefix("/data/Projects/BMP/RawData/Location_A/photo.jpg"), "Location_A_");
  EXPECT_EQ(config.FilePrefix("/data/Projects/photo.jpg"), "");
  // Outside the base path the whole folder path is used
  EXPECT_EQ(config.FilePrefix("/other/cam1/photo.jpg"), "other_cam1_");
}

#ifdef Q_OS_WIN
// The prefix becomes part of a file name, which must not contain the colon of the drive.
TEST(ImportPathConfigTest, WindowsPathsGiveValidPrefixes)
{
  ImportPathConfig config;
  EXPECT_EQ(config.FolderPathPrefix("C:/data/cam1/frame.png"), "C_data_cam1_");
  config.base_path = "c:\\Data";
  EXPECT_EQ(config.FilePrefix("C:/data/cam1/frame.png"), "cam1_");
}
#endif

// Without a base path (the default) no prefix is used; the folder path prefix that Add
// Images used then is still available to recognise images added that way.
TEST(ImportPathConfigTest, DefaultConfigHasNoFilePrefix)
{
  SKIP_ON_WINDOWS("uses absolute paths without a drive");
  const ImportPathConfig config;
  ASSERT_TRUE(config.base_path.isEmpty());
  EXPECT_EQ(config.FilePrefix("/home/user/data/cam1/frame.png"), "");
  EXPECT_EQ(config.FolderPathPrefix("/home/user/data/cam1/frame.png"), "home_user_data_cam1_");
  EXPECT_EQ(config.FolderPathPrefix("/home/user/BMP/frame.png"), "home_user_");
}
