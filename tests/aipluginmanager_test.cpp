#include "aipluginmanager.h"

#include <gtest/gtest.h>
#include <segcore/annotation_set.h>

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QLabel>
#include <QMessageBox>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

#include "plugintrust.h"
#include "polygoncanvas.h"
#include "projectconfig.h"
#include "skiponwindows.h"

namespace
{

// Plugin output for one detection with three points, in the "array of pairs" format.
constexpr char kPluginJson[] =
    R"({"success": true, "detections": [{"class": "leg", )"
    R"("points": [[0.1, 0.2], [0.3, 0.4], [0.5, 0.6]]}]})";

// Answers modal dialogs: clicks the button labelled `trust_answer` in the
// trust dialog (recording its text), "Yes" in questions and OK elsewhere.
class ModalAnswerer
{
 public:
  explicit ModalAnswerer(const QString& trust_answer)
  {
    QObject::connect(&timer_, &QTimer::timeout, [this, trust_answer]() { Answer(trust_answer); });
    timer_.start(10);
  }

  const QString& TrustText() const { return trust_text_; }
  int TrustPrompts() const { return trust_prompts_; }
  int OtherBoxes() const { return other_boxes_; }

 private:
  void Answer(const QString& trust_answer)
  {
    QWidget* modal = QApplication::activeModalWidget();
    if (auto* box = qobject_cast<QMessageBox*>(modal))
    {
      ++other_boxes_;
      QAbstractButton* yes = box->button(QMessageBox::Yes);
      yes != nullptr ? yes->click() : box->done(QMessageBox::Ok);
      return;
    }
    if (modal == nullptr)
      return;
    for (QPushButton* button : modal->findChildren<QPushButton*>())
    {
      if (button->text() == trust_answer)
      {
        ++trust_prompts_;
        trust_text_.clear();
        for (QLabel* label : modal->findChildren<QLabel*>())
          trust_text_ += label->text() + "\n";
        for (QPlainTextEdit* edit : modal->findChildren<QPlainTextEdit*>())
        {
          trust_text_ += edit->toPlainText();
        }
        button->click();
        return;
      }
    }
  }

  QTimer timer_;
  QString trust_text_;
  int trust_prompts_ = 0;
  int other_boxes_ = 0;
};

class AIPluginManagerTest : public ::testing::Test
{
 protected:
  void SetUp() override
  {
    ASSERT_TRUE(dir_.isValid());
    project_ = dir_.path();
    ASSERT_TRUE(QDir().mkpath(project_ + "/images"));
    ASSERT_TRUE(QDir().mkpath(project_ + "/labels"));

    QImage image(32, 24, QImage::Format_RGB32);
    image.fill(Qt::black);
    image_path_ = project_ + "/images/img.png";
    ASSERT_TRUE(image.save(image_path_, "PNG"));

    // A shell "plugin" that prints a fixed detection result.
    WriteFile("plugin.sh", QByteArray("cat <<'EOF'\n") + kPluginJson + "\nEOF\n");
    PluginConfig plugin;
    plugin.enabled = true;
    plugin.command = "sh";
    plugin.script_path = "plugin.sh";
    plugin.detect_args = "{image}";
    config_.SetPluginConfig(plugin);

    manager_.SetProjectConfig(&config_);
    manager_.SetProjectDirectory(project_);
    TrustPlugin();
  }

  void WriteFile(const QString& relative_path, const QByteArray& bytes)
  {
    QFile f(project_ + "/" + relative_path);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write(bytes);
  }

  QByteArray ReadFile(const QString& relative_path) const
  {
    QFile f(project_ + "/" + relative_path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return f.readAll();
  }

  // Returns false when directory permissions are not enforced (running as root).
  bool MakeLabelsDirectoryReadOnly()
  {
    const QString labels = project_ + "/labels";
    QFile::setPermissions(labels, QFileDevice::ReadOwner | QFileDevice::ExeOwner);
    QFile probe(labels + "/probe");
    if (probe.open(QIODevice::WriteOnly))
    {
      probe.close();
      probe.remove();
      RestoreLabelsDirectory();
      return false;
    }
    return true;
  }

  void RestoreLabelsDirectory()
  {
    QFile::setPermissions(project_ + "/labels", QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                                                    QFileDevice::ExeOwner);
  }

  // Marks the current plugin as trusted in the (redirected) user settings.
  void TrustPlugin()
  {
    QSettings settings("PolySeg", "PolySeg");
    plugintrust::SettingsTrustStore store(&settings);
    store.Set(plugintrust::ProjectKey(project_),
              plugintrust::Fingerprint(config_.GetPluginConfig(), project_));
  }

  void ForgetTrust()
  {
    QSettings settings("PolySeg", "PolySeg");
    plugintrust::SettingsTrustStore(&settings).Set(plugintrust::ProjectKey(project_), {});
  }

  QByteArray StoredTrust() const
  {
    QSettings settings("PolySeg", "PolySeg");
    return plugintrust::SettingsTrustStore(&settings).Get(plugintrust::ProjectKey(project_));
  }

  // Runs a batch over `images` in the background (OneShotPluginSession) and waits for its end.
  // The start question is answered with Yes, a trust dialog with `trust_answer`.
  void RunBatch(const QStringList& images = {"img.png"}, const QString& trust_answer = "Deny")
  {
    batch_images_ = images;
    manager_.SetImageList(&batch_images_);
    ModalAnswerer answerer(trust_answer);
    manager_.RunBatchDetect();
    // The upper bound is never reached by a passing test
    ASSERT_TRUE(QTest::qWaitFor([this]() { return !manager_.IsBatchRunning(); }, 60000));
  }

  // How many recorded status messages contain `text`.
  static int CountContaining(const QSignalSpy& status, const QString& text)
  {
    int count = 0;
    for (const QList<QVariant>& args : status)
      count += args.first().toString().contains(text) ? 1 : 0;
    return count;
  }

  QStringList LabelsDirectoryEntries() const
  {
    return QDir(project_ + "/labels").entryList(QDir::Files | QDir::Hidden | QDir::System);
  }

  QTemporaryDir dir_;
  QString project_;
  QString image_path_;
  ProjectConfig config_;
  QStringList batch_images_;
  AIPluginManager manager_;
};

}  // namespace

TEST_F(AIPluginManagerTest, BatchDetectWritesMetaFile)
{
  SKIP_ON_WINDOWS("runs a shell script");
  RunBatch();

  // Same format as a saved label file: class id, then normalized
  // coordinates with 6 decimals.
  EXPECT_EQ(ReadFile("labels/img.meta"),
            QByteArray("0 0.100000 0.200000 0.300000 0.400000 0.500000 0.600000\n"));
  EXPECT_EQ(LabelsDirectoryEntries(), QStringList{"img.meta"});
  ASSERT_EQ(config_.GetClasses().size(), 1);
  EXPECT_EQ(config_.GetClasses().first().name, "leg");
}

TEST_F(AIPluginManagerTest, BatchAnnouncesIgnoredEnvSetupOnce)
{
  SKIP_ON_WINDOWS("runs a shell script");
  QImage(32, 24, QImage::Format_RGB32).save(project_ + "/images/img2.png", "PNG");
  PluginConfig plugin = config_.GetPluginConfig();
  plugin.env_setup = "conda activate thermal";
  config_.SetPluginConfig(plugin);
  TrustPlugin();
  QSignalSpy status(&manager_, &AIPluginManager::StatusMessage);

  RunBatch({"img.png", "img2.png"});

  EXPECT_EQ(CountContaining(status, "env_setup"), 1);
  EXPECT_EQ(LabelsDirectoryEntries(), QStringList({"img.meta", "img2.meta"}));
}

TEST_F(AIPluginManagerTest, BatchDetectClampsToImageLikeInteractiveDetection)
{
  SKIP_ON_WINDOWS("runs a shell script");
  WriteFile("plugin.sh",
            "cat <<'EOF'\n"
            R"({"success": true, "detections": [)"
            R"({"class": "leg", "points": [[1.05, 0.2], [0.5, 0.25], [0.5, 0.5]]}]})"
            "\nEOF\n");
  TrustPlugin();

  RunBatch();

  EXPECT_EQ(ReadFile("labels/img.meta"),
            QByteArray("0 1.000000 0.200000 0.500000 0.250000 0.500000 0.500000\n"));
}

TEST_F(AIPluginManagerTest, BatchDetectDropsDetectionOutsideImage)
{
  SKIP_ON_WINDOWS("runs a shell script");
  WriteFile("plugin.sh",
            "cat <<'EOF'\n"
            R"({"success": true, "detections": [)"
            R"({"class": "leg", "points": [[1.2, 0.2], [1.5, 0.3], [1.3, 0.6]]},)"
            R"({"class": "leg", "points": [[0.1, 0.2], [0.3, 0.4]]},)"
            R"({"class": "leg", "points": [[0.1, 0.2], [0.3, 0.4], [0.5, 0.6]]}]})"
            "\nEOF\n");
  TrustPlugin();

  RunBatch();

  EXPECT_EQ(ReadFile("labels/img.meta"),
            QByteArray("0 0.100000 0.200000 0.300000 0.400000 0.500000 0.600000\n"));
}

TEST_F(AIPluginManagerTest, BatchDetectWithOnlyInvalidDetectionsWritesNothing)
{
  WriteFile("plugin.sh",
            "cat <<'EOF'\n"
            R"({"success": true, "detections": [)"
            R"({"class": "leg", "points": [[1.2, 0.2], [1.5, 0.3], [1.3, 0.6]]}]})"
            "\nEOF\n");
  TrustPlugin();

  RunBatch();

  EXPECT_FALSE(QFile::exists(project_ + "/labels/img.meta"));
  EXPECT_TRUE(config_.GetClasses().isEmpty());
}

TEST_F(AIPluginManagerTest, BatchDetectKeepsPreviousMetaWhenImageCannotBeLoaded)
{
  // Previously the .meta was truncated before the image was checked.
  WriteFile("labels/img.meta", "1 0.5 0.5 0.6 0.6 0.7 0.5\n");
  WriteFile("images/img.png", "not an image");

  RunBatch();

  EXPECT_EQ(ReadFile("labels/img.meta"), QByteArray("1 0.5 0.5 0.6 0.6 0.7 0.5\n"));
}

TEST_F(AIPluginManagerTest, BatchDetectWriteFailureKeepsPreviousMetaAndReportsIt)
{
  WriteFile("labels/img.meta", "1 0.5 0.5 0.6 0.6 0.7 0.5\n");
  if (!MakeLabelsDirectoryReadOnly()) GTEST_SKIP() << "directory permissions not enforced";

  QSignalSpy status(&manager_, &AIPluginManager::StatusMessage);
  RunBatch();
  RestoreLabelsDirectory();

  EXPECT_EQ(ReadFile("labels/img.meta"), QByteArray("1 0.5 0.5 0.6 0.6 0.7 0.5\n"));
  EXPECT_EQ(CountContaining(status, "img.meta"), 1);
}

// An empty result must not leave a stale .meta it could not remove behind silently.
TEST_F(AIPluginManagerTest, BatchDetectEmptyResultReportsMetaRemovalFailure)
{
  WriteFile("plugin.sh", "echo '{\"success\": true, \"detections\": []}'\n");
  TrustPlugin();
  WriteFile("labels/img.meta", "1 0.5 0.5 0.6 0.6 0.7 0.5\n");
  if (!MakeLabelsDirectoryReadOnly())
    GTEST_SKIP() << "directory permissions not enforced";

  QSignalSpy status(&manager_, &AIPluginManager::StatusMessage);
  RunBatch();
  RestoreLabelsDirectory();

  EXPECT_EQ(ReadFile("labels/img.meta"), QByteArray("1 0.5 0.5 0.6 0.6 0.7 0.5\n"));
  EXPECT_EQ(CountContaining(status, "img.meta"), 1);
}

// Runs as root too: QSaveFile cannot replace a directory with the .meta file.
TEST_F(AIPluginManagerTest, BatchDetectMetaOverDirectoryReportsIt)
{
  SKIP_ON_WINDOWS("runs a shell script");
  ASSERT_TRUE(QDir().mkpath(project_ + "/labels/img.meta"));

  QSignalSpy status(&manager_, &AIPluginManager::StatusMessage);
  RunBatch();

  EXPECT_TRUE(QFileInfo(project_ + "/labels/img.meta").isDir());
  EXPECT_EQ(CountContaining(status, "img.meta"), 1);
}

TEST_F(AIPluginManagerTest, WriteDataYamlListsClasses)
{
  config_.AddClass("leg", Qt::red);
  QString error;
  ASSERT_TRUE(manager_.WriteDataYaml(1, 1, &error)) << error.toStdString();
  const QByteArray yaml = ReadFile("data.yaml");
  EXPECT_TRUE(yaml.contains("path: \"" + project_.toUtf8() + "\"\n"));
  EXPECT_TRUE(yaml.contains("names:\n  0: \"leg\"\n"));
  EXPECT_TRUE(yaml.contains("nc: 1\n"));
  EXPECT_TRUE(yaml.contains("val: splits/val.txt\ntest: splits/test.txt\n"));
}

TEST_F(AIPluginManagerTest, WriteDataYamlWithEmptyValUsesTrainSplit)
{
  QString error;
  ASSERT_TRUE(manager_.WriteDataYaml(0, 0, &error)) << error.toStdString();
  const QByteArray yaml = ReadFile("data.yaml");
  EXPECT_TRUE(yaml.contains("\nval: splits/train.txt"));
  EXPECT_FALSE(yaml.contains("val.txt"));
  EXPECT_FALSE(yaml.contains("test:"));
}

TEST_F(AIPluginManagerTest, WriteDataYamlOverDirectoryFailsAndReportsError)
{
  ASSERT_TRUE(QDir().mkpath(project_ + "/data.yaml"));
  QString error;
  EXPECT_FALSE(manager_.WriteDataYaml(1, 1, &error));
  EXPECT_TRUE(error.contains("data.yaml")) << error.toStdString();
}

// Batch detection skips images whose label file is empty (reviewed,
// no objects) exactly like annotated ones.
TEST_F(AIPluginManagerTest, EmptyLabelCountsAsApprovedForBatchSkip)
{
  // Batch detection asks LabelStore::HasApprovedLabel.
  const LabelStore labels(project_);
  EXPECT_FALSE(labels.HasApprovedLabel(image_path_));
  WriteFile("labels/img.txt", QByteArray());
  EXPECT_TRUE(labels.HasApprovedLabel(image_path_));
}

TEST_F(AIPluginManagerTest, PromoteMetaToApprovedReplacesLabel)
{
  WriteFile("labels/img.txt", "old\n");
  WriteFile("labels/img.meta", "0 0.1 0.2 0.3 0.4 0.5 0.6\n");

  EXPECT_TRUE(manager_.PromoteMetaToApproved(image_path_));
  EXPECT_EQ(ReadFile("labels/img.txt"), QByteArray("0 0.1 0.2 0.3 0.4 0.5 0.6\n"));
  EXPECT_EQ(LabelsDirectoryEntries(), QStringList{"img.txt"});
}

TEST_F(AIPluginManagerTest, PromoteMetaToApprovedFailureKeepsBothFilesAndReportsIt)
{
  WriteFile("labels/img.txt", "old\n");
  WriteFile("labels/img.meta", "0 0.1 0.2 0.3 0.4 0.5 0.6\n");
  if (!MakeLabelsDirectoryReadOnly()) GTEST_SKIP() << "directory permissions not enforced";

  QSignalSpy status(&manager_, &AIPluginManager::StatusMessage);
  const bool ok = manager_.PromoteMetaToApproved(image_path_);
  RestoreLabelsDirectory();

  EXPECT_FALSE(ok);
  EXPECT_EQ(status.count(), 1);
  EXPECT_EQ(ReadFile("labels/img.txt"), QByteArray("old\n"));
  EXPECT_EQ(ReadFile("labels/img.meta"), QByteArray("0 0.1 0.2 0.3 0.4 0.5 0.6\n"));
}

// The .meta and .txt of an image that shares its label file are never touched
TEST_F(AIPluginManagerTest, BlockedImageMetaFilesAreNotTouched)
{
  WriteFile("labels/img.txt", "old\n");
  WriteFile("labels/img.meta", "0 0.1 0.2 0.3 0.4 0.5 0.6\n");
  manager_.SetLabelBlockedImages({"img.png", "img.jpg"});
  PolygonCanvas canvas(nullptr);
  manager_.SetCanvas(&canvas);
  QSignalSpy status(&manager_, &AIPluginManager::StatusMessage);

  QImage image(32, 24, QImage::Format_RGB32);
  image.fill(Qt::black);
  canvas.setPixmap(QPixmap::fromImage(image), image_path_);
  segcore::AnnotationSet set;
  canvas.SetAnnotationSet(&set);
  manager_.LoadFromMetaFile(image_path_);
  EXPECT_FALSE(canvas.HasAnnotations());

  EXPECT_FALSE(manager_.PromoteMetaToApproved(image_path_));
  EXPECT_FALSE(manager_.SaveToMetaFile(image_path_));
  manager_.DeleteMetaFile(image_path_);

  EXPECT_EQ(status.count(), 3);
  EXPECT_TRUE(status.first().first().toString().contains("img.png shares its label file"));
  EXPECT_EQ(ReadFile("labels/img.txt"), QByteArray("old\n"));
  EXPECT_EQ(ReadFile("labels/img.meta"), QByteArray("0 0.1 0.2 0.3 0.4 0.5 0.6\n"));
}

TEST_F(AIPluginManagerTest, SaveToMetaFileReportsCanvasFailure)
{
  PolygonCanvas canvas(nullptr);  // no image and no annotation set: export fails
  manager_.SetCanvas(&canvas);

  QSignalSpy status(&manager_, &AIPluginManager::StatusMessage);
  EXPECT_FALSE(manager_.SaveToMetaFile(image_path_));
  EXPECT_EQ(status.count(), 1);
  EXPECT_FALSE(QFile::exists(project_ + "/labels/img.meta"));
}

// .meta files store project class ids. The colors used to be a list by position, so after a
// class was removed the polygon of id 1 (blue, now at position 0) got the fallback red.
TEST_F(AIPluginManagerTest, LoadFromMetaFileColorsPolygonsByClassId)
{
  config_.AddClass("gone", Qt::green);  // id 0
  config_.AddClass("arm", Qt::blue);    // id 1
  config_.RemoveClass(0);
  ASSERT_EQ(config_.GetClasses().size(), 1);
  ASSERT_EQ(config_.GetClasses()[0].id, 1);
  WriteFile("labels/img.meta", "1 0.1 0.1 0.9 0.1 0.9 0.9 0.1 0.9\n");

  segcore::AnnotationSet annotations;
  PolygonCanvas canvas(nullptr);
  canvas.resize(64, 48);
  canvas.SetAnnotationSet(&annotations);
  canvas.setPixmap(QPixmap::fromImage(QImage(image_path_)));
  manager_.SetCanvas(&canvas);
  manager_.LoadFromMetaFile(image_path_);
  ASSERT_EQ(annotations.GetSegments().size(), 1u);
  ASSERT_EQ(annotations.GetSegments()[0].class_id, 1);

  // The image is black, so the outline and vertex colors dominate their pixels
  const QImage frame = canvas.grab().toImage().convertToFormat(QImage::Format_RGB32);
  int blue = 0;
  int red = 0;
  for (int y = 0; y < frame.height(); ++y)
  {
    for (int x = 0; x < frame.width(); ++x)
    {
      const QColor c = frame.pixelColor(x, y);
      if (c.blue() > c.red() + 100 && c.blue() > c.green() + 100) ++blue;
      if (c.red() > c.green() + 100 && c.red() > c.blue() + 100) ++red;
    }
  }
  EXPECT_GT(blue, 0);
  EXPECT_EQ(red, 0);
}

// A numeric class_id without a matching name is a project class id (label files and
// exported datasets use ids), not a list position; the name still has priority.
TEST_F(AIPluginManagerTest, AutoDetectMapsClassIdById)
{
  SKIP_ON_WINDOWS("runs a shell script");
  for (int i = 0; i < 10; ++i) config_.AddClass(QString("tmp%1").arg(i), Qt::gray);  // ids 0..9
  config_.UpdateClass(5, "leg", Qt::red);
  config_.UpdateClass(2, "arm", Qt::green);
  config_.UpdateClass(9, "head", Qt::blue);
  for (int id : {0, 1, 3, 4, 6, 7, 8}) config_.RemoveClass(id);
  config_.MoveClass(5, -1);  // leg (5), arm (2), head (9): position 2 is head
  ASSERT_EQ(config_.GetClasses().size(), 3);
  ASSERT_EQ(config_.GetClasses()[2].id, 9);
  WriteFile("plugin.sh",
            "cat <<'EOF'\n"
            R"({"success": true, "detections": [)"
            R"({"class_id": 2, "points": [[0.1, 0.1], [0.4, 0.1], [0.4, 0.4]]},)"
            R"({"class": "leg", "class_id": 2, "points": [[0.5, 0.5], [0.9, 0.5], [0.9, 0.9]]}]})"
            "\nEOF\n");
  TrustPlugin();
  segcore::AnnotationSet annotations;
  PolygonCanvas canvas(nullptr);
  canvas.SetAnnotationSet(&annotations);
  canvas.setPixmap(QPixmap::fromImage(QImage(image_path_)));
  manager_.SetCanvas(&canvas);
  QSignalSpy classes_updated(&manager_, &AIPluginManager::ClassesUpdated);

  QTimer dismiss;
  QObject::connect(&dismiss, &QTimer::timeout,
                   []()
                   {
                     if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
                     {
                       box->done(QMessageBox::Ok);
                     }
                   });
  dismiss.start(10);
  manager_.RunAutoDetect(image_path_);

  ASSERT_EQ(annotations.GetSegments().size(), 2u);
  EXPECT_EQ(annotations.GetSegments()[0].class_id, 2);
  EXPECT_EQ(annotations.GetSegments()[1].class_id, 5);
  EXPECT_EQ(config_.GetClasses().size(), 3);
  EXPECT_EQ(classes_updated.count(), 0);
}

// A plugin printing a huge (valid JSON) coordinate used to produce INT_MIN
// vertices through an out-of-range int cast; that detection is now dropped.
TEST_F(AIPluginManagerTest, AutoDetectSkipsDetectionWithHugeCoordinate)
{
  SKIP_ON_WINDOWS("runs a shell script");
  WriteFile("plugin.sh",
            "cat <<'EOF'\n"
            R"({"success": true, "detections": [)"
            R"({"class": "leg", "points": [[1e308, 0.2], [0.3, 0.4], [0.5, 0.6]]},)"
            R"({"class": "leg", "points": [0.1, 0.2, 0.3, -1e308, 0.5, 0.6]},)"
            R"({"class": "leg", "points": [[0.5, 0.5], [1.0, 0.5], [1.0, 1.0]]}]})"
            "\nEOF\n");
  TrustPlugin();
  segcore::AnnotationSet annotations;
  PolygonCanvas canvas(nullptr);
  canvas.SetAnnotationSet(&annotations);
  canvas.setPixmap(QPixmap::fromImage(QImage(image_path_)));
  manager_.SetCanvas(&canvas);

  // Dismisses the detection summary box
  QTimer dismiss;
  QObject::connect(&dismiss, &QTimer::timeout,
                   []()
                   {
                     if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
                     {
                       box->done(QMessageBox::Ok);
                     }
                   });
  dismiss.start(10);
  QSignalSpy done(&manager_, &AIPluginManager::DetectionComplete);
  manager_.RunAutoDetect(image_path_);

  ASSERT_EQ(done.count(), 1);
  EXPECT_EQ(done.first().first().toInt(), 1);
  ASSERT_EQ(annotations.GetSegments().size(), 1u);
  const auto& points = annotations.GetSegments().front().points;
  ASSERT_EQ(points.size(), 3u);
  EXPECT_EQ(points[1].x, 32);
  EXPECT_EQ(points[1].y, 12);
}

// A detection fully outside the image collapses onto the border after the
// clamp; it has no area and is not added.
TEST_F(AIPluginManagerTest, AutoDetectSkipsDetectionOutsideImage)
{
  SKIP_ON_WINDOWS("runs a shell script");
  WriteFile("plugin.sh",
            "cat <<'EOF'\n"
            R"({"success": true, "detections": [)"
            R"({"class": "leg", "points": [[1.2, 0.2], [1.5, 0.3], [1.3, 0.6]]},)"
            R"({"class": "leg", "points": [[0.5, 0.5], [1.0, 0.5], [1.0, 1.0]]}]})"
            "\nEOF\n");
  TrustPlugin();
  segcore::AnnotationSet annotations;
  PolygonCanvas canvas(nullptr);
  canvas.SetAnnotationSet(&annotations);
  canvas.setPixmap(QPixmap::fromImage(QImage(image_path_)));
  manager_.SetCanvas(&canvas);

  QTimer dismiss;
  QObject::connect(&dismiss, &QTimer::timeout,
                   []()
                   {
                     if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
                     {
                       box->done(QMessageBox::Ok);
                     }
                   });
  dismiss.start(10);
  QSignalSpy done(&manager_, &AIPluginManager::DetectionComplete);
  manager_.RunAutoDetect(image_path_);

  ASSERT_EQ(done.count(), 1);
  EXPECT_EQ(done.first().first().toInt(), 1);
  ASSERT_EQ(annotations.GetSegments().size(), 1u);
  EXPECT_EQ(annotations.GetSegments().front().points[1].x, 32);
}

// Invalid detections are dropped before their class is resolved: no class is
// created for a detection that adds no polygon.
TEST_F(AIPluginManagerTest, AutoDetectWithOnlyInvalidDetectionsCreatesNoClass)
{
  WriteFile("plugin.sh",
            "cat <<'EOF'\n"
            R"({"success": true, "detections": [)"
            R"({"class": "outside", "points": [[1.2, 0.2], [1.5, 0.3], [1.3, 0.6]]},)"
            R"({"class": "short", "points": [[0.1, 0.2], [0.3, 0.4]]}]})"
            "\nEOF\n");
  TrustPlugin();
  segcore::AnnotationSet annotations;
  PolygonCanvas canvas(nullptr);
  canvas.SetAnnotationSet(&annotations);
  canvas.setPixmap(QPixmap::fromImage(QImage(image_path_)));
  manager_.SetCanvas(&canvas);
  QSignalSpy classes_updated(&manager_, &AIPluginManager::ClassesUpdated);

  QTimer dismiss;
  QObject::connect(&dismiss, &QTimer::timeout,
                   []()
                   {
                     if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
                     {
                       box->done(QMessageBox::Ok);
                     }
                   });
  dismiss.start(10);
  manager_.RunAutoDetect(image_path_);

  EXPECT_TRUE(annotations.GetSegments().empty());
  EXPECT_TRUE(config_.GetClasses().isEmpty());
  EXPECT_EQ(classes_updated.count(), 0);
}

TEST_F(AIPluginManagerTest, AutoDetectDeniedPluginRunsNothing)
{
  ForgetTrust();
  ModalAnswerer answerer("Deny");
  QSignalSpy done(&manager_, &AIPluginManager::DetectionComplete);
  QSignalSpy status(&manager_, &AIPluginManager::StatusMessage);

  manager_.RunAutoDetect(image_path_);

  EXPECT_EQ(done.count(), 0);
  EXPECT_EQ(answerer.TrustPrompts(), 1);
  EXPECT_TRUE(answerer.TrustText().contains(project_ + "/plugin.sh"));
  EXPECT_TRUE(answerer.TrustText().contains("site-packages"));
  EXPECT_TRUE(StoredTrust().isEmpty());
  ASSERT_EQ(status.count(), 1);
  EXPECT_EQ(status.first().first().toString(), "Plugin not approved; nothing was run");
}

TEST_F(AIPluginManagerTest, BatchStopsWhenPluginChangesAndIsDenied)
{
  SKIP_ON_WINDOWS("runs a shell script");
  // The plugin edits itself, so the second image needs approval again.
  WriteFile("plugin.sh", QByteArray("echo '#' >> plugin.sh\ncat <<'EOF'\n") + kPluginJson +
                             "\nEOF\n");
  TrustPlugin();
  QImage(32, 24, QImage::Format_RGB32).save(project_ + "/images/img2.png", "PNG");
  const QStringList images = {"img.png", "img2.png"};
  manager_.SetImageList(&images);
  ModalAnswerer answerer("Deny");
  QSignalSpy status(&manager_, &AIPluginManager::StatusMessage);

  manager_.RunBatchDetect();
  // The batch runs in the background; the upper bound is never reached by a passing test
  ASSERT_TRUE(QTest::qWaitFor([this]() { return !manager_.IsBatchRunning(); }, 60000));

  EXPECT_EQ(answerer.TrustPrompts(), 1);
  EXPECT_EQ(answerer.OtherBoxes(), 1);  // Only the start confirmation, no summary.
  EXPECT_EQ(LabelsDirectoryEntries(), QStringList{"img.meta"});
  ASSERT_FALSE(status.isEmpty());
  EXPECT_EQ(status.last().first().toString(),
            "Batch stopped: plugin not approved (1 of 2 processed)");
}

TEST_F(AIPluginManagerTest, AutoDetectRunAndTrustRemembersPlugin)
{
  SKIP_ON_WINDOWS("runs a shell script");
  ForgetTrust();
  segcore::AnnotationSet annotations;
  PolygonCanvas canvas(nullptr);
  canvas.SetAnnotationSet(&annotations);
  canvas.setPixmap(QPixmap::fromImage(QImage(image_path_)));
  manager_.SetCanvas(&canvas);
  ModalAnswerer answerer("Run and trust");
  QSignalSpy done(&manager_, &AIPluginManager::DetectionComplete);

  manager_.RunAutoDetect(image_path_);

  EXPECT_EQ(done.count(), 1);
  EXPECT_FALSE(answerer.TrustText().isEmpty());
  EXPECT_EQ(StoredTrust(), plugintrust::Fingerprint(config_.GetPluginConfig(), project_));
}

namespace
{

// Training with a fake trainer: train.sh sleeps, or fails with a message on
// stderr for train_args "fail". Questions are answered by `answer` and
// recorded; nothing modal is shown.
class AIPluginManagerTrainingTest : public AIPluginManagerTest
{
 protected:
  void SetUp() override
  {
    SKIP_ON_WINDOWS("runs a shell script");
    AIPluginManagerTest::SetUp();
    WriteFile("train.sh",
              "if [ \"$1\" = fail ]; then echo 'CUDA out of memory' >&2; exit 2; fi\nsleep 30\n");
    UseTrainArgs("{project}");
    manager_.SetQuestionHandler(
        [this](const AIPluginManager::Question& question)
        {
          questions_ << question.title;
          return answer_;
        });
  }

  void TearDown() override
  {
    manager_.StopTraining();
    for (QWidget* widget : QApplication::topLevelWidgets())
    {
      if (qobject_cast<QMessageBox*>(widget) != nullptr)
        delete widget;
    }
  }

  void UseTrainArgs(const QString& train_args)
  {
    PluginConfig plugin = config_.GetPluginConfig();
    plugin.script_path = "train.sh";
    plugin.train_args = train_args;
    config_.SetPluginConfig(plugin);
    TrustPlugin();
  }

  // The running training process (a child of the manager's TrainingRun).
  QProcess* RunningProcess() const
  {
    for (QProcess* process : manager_.findChildren<QProcess*>())
    {
      if (process->state() != QProcess::NotRunning)
        return process;
    }
    return nullptr;
  }

  bool answer_ = true;
  QStringList questions_;
};

}  // namespace

TEST_F(AIPluginManagerTrainingTest, SecondTrainAsksAndKeepsRunningTrainingOnRefusal)
{
  QSignalSpy complete(&manager_, &AIPluginManager::TrainingComplete);
  QSignalSpy running(&manager_, &AIPluginManager::TrainingRunning);
  manager_.RunTrainModel();
  ASSERT_TRUE(manager_.IsTrainingRunning());
  EXPECT_EQ(questions_, QStringList{"Start Training"});
  ASSERT_EQ(running.count(), 1);
  EXPECT_TRUE(running.first().first().toBool());
  QProcess* first = manager_.findChild<QProcess*>();
  ASSERT_NE(first, nullptr);

  answer_ = false;
  manager_.RunTrainModel();

  EXPECT_EQ(questions_, (QStringList{"Start Training", "Training Running"}));
  EXPECT_TRUE(manager_.IsTrainingRunning());
  EXPECT_EQ(complete.count(), 0);
  EXPECT_EQ(manager_.findChildren<QProcess*>(), QList<QProcess*>{first});
}

// Restarting kills the old process; its late finished signal must not end the new training.
TEST_F(AIPluginManagerTrainingTest, RestartReplacesTrainingAndIgnoresStaleFinished)
{
  QSignalSpy complete(&manager_, &AIPluginManager::TrainingComplete);
  manager_.RunTrainModel();
  ASSERT_TRUE(manager_.IsTrainingRunning());
  ASSERT_TRUE(QTest::qWaitFor([this]() { return RunningProcess() != nullptr; }, 60000));
  QProcess* first = RunningProcess();
  WriteFile("train.cache", "written by the old training");

  manager_.RunTrainModel();  // Answered: stop and start a new one

  EXPECT_FALSE(QFile::exists(project_ + "/train.cache"));
  EXPECT_EQ(questions_, (QStringList{"Start Training", "Training Running"}));
  ASSERT_EQ(complete.count(), 1);
  EXPECT_FALSE(complete.first().first().toBool());
  ASSERT_TRUE(manager_.IsTrainingRunning());
  // The killed process ends (and is deleted); the new one keeps running
  ASSERT_TRUE(QTest::qWaitFor(
      [this, first]() { return !manager_.findChildren<QProcess*>().contains(first); }, 60000));
  EXPECT_TRUE(manager_.IsTrainingRunning());
  EXPECT_NE(RunningProcess(), nullptr);
  EXPECT_EQ(complete.count(), 1);
}

// "Stop and Start New" with a new training that cannot start keeps the running one.
TEST_F(AIPluginManagerTrainingTest, FailedRestartKeepsRunningTraining)
{
  QSignalSpy complete(&manager_, &AIPluginManager::TrainingComplete);
  manager_.RunTrainModel();
  ASSERT_TRUE(manager_.IsTrainingRunning());
  QProcess* first = manager_.findChild<QProcess*>();
  ASSERT_NE(first, nullptr);

  WriteFile("train.cache", "written by the running training");
  UseTrainArgs("\"{project}");  // Unbalanced quote: the invocation is invalid
  QStringList errors;
  QTimer dismiss;
  QObject::connect(&dismiss, &QTimer::timeout,
                   [&errors]()
                   {
                     if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
                     {
                       errors << box->windowTitle();
                       box->done(QMessageBox::Ok);
                     }
                   });
  dismiss.start(10);
  manager_.RunTrainModel();  // Answered: stop and start a new one
  dismiss.stop();

  EXPECT_EQ(questions_, (QStringList{"Start Training", "Training Running"}));
  EXPECT_EQ(errors, QStringList{"Plugin Error"});
  EXPECT_TRUE(QFile::exists(project_ + "/train.cache"));
  EXPECT_TRUE(manager_.IsTrainingRunning());
  EXPECT_EQ(complete.count(), 0);
  EXPECT_EQ(manager_.findChildren<QProcess*>(), QList<QProcess*>{first});
}

TEST_F(AIPluginManagerTrainingTest, StopKillsTrainingAndCompletesOnce)
{
  QSignalSpy complete(&manager_, &AIPluginManager::TrainingComplete);
  QSignalSpy running(&manager_, &AIPluginManager::TrainingRunning);
  manager_.RunTrainModel();
  ASSERT_TRUE(manager_.IsTrainingRunning());

  manager_.StopTraining();

  EXPECT_FALSE(manager_.IsTrainingRunning());
  ASSERT_EQ(complete.count(), 1);
  EXPECT_FALSE(complete.first().first().toBool());
  ASSERT_EQ(running.count(), 2);
  EXPECT_FALSE(running.last().first().toBool());
  EXPECT_TRUE(
      QTest::qWaitFor([this]() { return manager_.findChildren<QProcess*>().isEmpty(); }, 60000));
  EXPECT_EQ(complete.count(), 1);
  manager_.StopTraining();
  EXPECT_EQ(complete.count(), 1);
}

TEST_F(AIPluginManagerTrainingTest, FailureShowsErrorTailAndLogPaths)
{
  UseTrainArgs("fail");
  QSignalSpy complete(&manager_, &AIPluginManager::TrainingComplete);
  manager_.RunTrainModel();
  ASSERT_TRUE(QTest::qWaitFor([&complete]() { return complete.count() > 0; }, 60000));
  EXPECT_FALSE(complete.first().first().toBool());

  QMessageBox* failure = nullptr;
  for (QWidget* widget : QApplication::topLevelWidgets())
  {
    auto* box = qobject_cast<QMessageBox*>(widget);
    if (box != nullptr && box->windowTitle() == "Training Failed")
      failure = box;
  }
  ASSERT_NE(failure, nullptr);
  EXPECT_EQ(QApplication::activeModalWidget(), nullptr);
  const QString text = failure->text();
  EXPECT_TRUE(text.contains("CUDA out of memory")) << text.toStdString();
  EXPECT_TRUE(text.contains(project_ + "/tmp/training_output.log")) << text.toStdString();
  EXPECT_TRUE(text.contains(project_ + "/tmp/training_error.log")) << text.toStdString();
  EXPECT_FALSE(text.contains("terminal"));
}

// ctest reports this exit code as skipped (SKIP_RETURN_CODE in CMakeLists.txt).
constexpr int kSkipped = 77;

int main(int argc, char** argv)
{
  // Plugin trust is stored in the user's settings: keep real settings out.
  QTemporaryDir settings_dir;
  if (!settings_dir.isValid())
  {
    return kSkipped;
  }
  QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, settings_dir.path());
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings_dir.path());
  QApplication app(argc, argv);
  // POLYSEG_TEST_WINE: see mainwindow_test.cpp.
  if (!QSettings("PolySeg", "PolySeg").fileName().startsWith(settings_dir.path()) &&
      !qEnvironmentVariableIsSet("POLYSEG_TEST_WINE"))
  {
    return kSkipped;
  }
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
