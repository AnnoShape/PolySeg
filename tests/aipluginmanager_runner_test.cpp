#include <gtest/gtest.h>
#include <segcore/annotation_set.h>

#include <QAbstractButton>
#include <QApplication>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QMessageBox>
#include <QPixmap>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTimer>

#include <functional>
#include <iterator>
#include <memory>

#include "aipluginmanager.h"
#include "pluginrunner.h"
#include "plugintrust.h"
#include "polygoncanvas.h"
#include "projectconfig.h"

// AIPluginManager with a fake plugin runner: command lines handed to the
// runner, handling of process failures and parsing of the plugin output. No
// process is started. The plugin is trusted through the user settings, which
// main() in aipluginmanager_test.cpp redirects to a temporary directory.

namespace
{

constexpr char kOneDetection[] = R"({"success": true, "detections": [{"class": "leg", )"
                                 R"("points": [[0.1, 0.2], [0.5, 0.2], [0.5, 0.6]]}]})";

constexpr char kNoDetections[] = R"({"success": true, "detections": []})";

class FakePluginRunner : public IPluginRunner
{
 public:
  PluginRunResult Run(const PluginRunRequest& request) override
  {
    requests.append(request);
    return result;
  }

  QList<PluginRunRequest> requests;
  PluginRunResult result;
};

PluginRunResult Finished(const QByteArray& output, int exit_code = 0,
                         QProcess::ExitStatus exit_status = QProcess::NormalExit)
{
  PluginRunResult result;
  result.started = true;
  result.output = output;
  result.exit_code = exit_code;
  result.exit_status = exit_status;
  return result;
}

// Closes every modal dialog opened while it exists, so no test can hang on
// one. Message boxes get the next queued answer, or their escape button when
// none is queued; other dialogs are closed with `dialog_result`. Titles and
// texts are recorded in order. Dialogs are unexpected until Expect() is
// called (the fixture then fails the test).
class ModalResponder
{
 public:
  ModalResponder()
  {
    QObject::connect(&timer_, &QTimer::timeout, [this]() { AnswerActiveModal(); });
    timer_.start(1);
  }

  // Declares that the test opens dialogs and how to answer them. Clears the
  // recorded titles and texts.
  void Expect(QList<QMessageBox::StandardButton> answers = {},
              QDialog::DialogCode dialog_result = QDialog::Rejected)
  {
    expected_ = true;
    answers_ = std::move(answers);
    dialog_result_ = dialog_result;
    titles.clear();
    texts.clear();
  }

  bool expected() const { return expected_; }

  QStringList titles;
  QStringList texts;

 private:
  void AnswerActiveModal()
  {
    QWidget* modal = QApplication::activeModalWidget();
    if (auto* box = qobject_cast<QMessageBox*>(modal))
    {
      titles.append(box->windowTitle());
      texts.append(box->text());
      QAbstractButton* button =
          answers_.isEmpty() ? box->escapeButton() : box->button(answers_.takeFirst());
      if (button == nullptr)
        button = box->buttons().value(0);
      button->click();
    }
    else if (auto* dialog = qobject_cast<QDialog*>(modal))
    {
      titles.append(dialog->windowTitle());
      dialog->done(dialog_result_);
    }
  }

  bool expected_ = false;
  QList<QMessageBox::StandardButton> answers_;
  QDialog::DialogCode dialog_result_ = QDialog::Rejected;
  QTimer timer_;
};

class AIPluginManagerRunnerTest : public ::testing::Test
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

    WriteFile("plugin.py", "");  // only has to exist
    PluginConfig plugin;
    plugin.enabled = true;
    plugin.command = "python3";
    plugin.script_path = "plugin.py";
    plugin.detect_args = "{image}";
    plugin.train_args = "train --data {data_yaml}";
    config_.SetPluginConfig(plugin);

    manager_.SetProjectConfig(&config_);
    manager_.SetProjectDirectory(project_);
    auto runner = std::make_unique<FakePluginRunner>();
    runner_ = runner.get();
    manager_.SetPluginRunner(std::move(runner));
    TrustPlugin();
  }

  void TearDown() override
  {
    if (!modals_.expected())
    {
      EXPECT_TRUE(modals_.titles.isEmpty())
          << "unexpected dialog: " << modals_.titles.join(", ").toStdString();
    }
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
    if (!f.open(QIODevice::ReadOnly))
      return {};
    return f.readAll();
  }

  // Changes the plugin configuration and trusts the result.
  void UpdatePlugin(const std::function<void(PluginConfig&)>& change)
  {
    PluginConfig plugin = config_.GetPluginConfig();
    change(plugin);
    config_.SetPluginConfig(plugin);
    TrustPlugin();
  }

  void TrustPlugin()
  {
    SetStoredTrust(plugintrust::Fingerprint(config_.GetPluginConfig(), project_));
  }

  void SetStoredTrust(const QByteArray& fingerprint)
  {
    QSettings settings("PolySeg", "PolySeg");
    plugintrust::SettingsTrustStore(&settings).Set(plugintrust::ProjectKey(project_), fingerprint);
  }

  void AttachCanvas()
  {
    canvas_.SetAnnotationSet(&annotations_);
    canvas_.setPixmap(QPixmap::fromImage(QImage(image_path_)));
    manager_.SetCanvas(&canvas_);
  }

  // Runs single image detection with `output` as the plugin's answer.
  void AutoDetect(const QByteArray& output)
  {
    runner_->result = Finished(output);
    manager_.RunAutoDetect(image_path_);
  }

  int ClassId(const QString& name) const
  {
    for (const auto& cls : config_.GetClasses())
    {
      if (cls.name == name)
        return cls.id;
    }
    return -1;
  }

  QTemporaryDir dir_;
  QString project_;
  QString image_path_;
  ProjectConfig config_;
  segcore::AnnotationSet annotations_;
  PolygonCanvas canvas_{nullptr};
  AIPluginManager manager_;
  FakePluginRunner* runner_ = nullptr;
  ModalResponder modals_;
};

}  // namespace

// --- Command line handed to the runner ---------------------------------------

TEST_F(AIPluginManagerRunnerTest, AutoDetectRunsConfiguredCommandInProjectDirectory)
{
  ASSERT_TRUE(QDir().mkpath(project_ + "/my images"));
  const QString image = project_ + "/my images/img 1.png";
  ASSERT_TRUE(QFile::copy(image_path_, image));
  UpdatePlugin(
      [](PluginConfig& plugin)
      {
        plugin.detect_args =
            R"(detect --image "{image}" --conf {confidence} --out "{project}/o d")";
        plugin.settings["confidence"] = "0.25";
      });
  AttachCanvas();
  runner_->result = Finished(kNoDetections);

  modals_.Expect();
  manager_.RunAutoDetect(image);

  ASSERT_EQ(runner_->requests.size(), 1);
  const PluginRunRequest& request = runner_->requests.first();
  EXPECT_EQ(request.program, "python3");
  EXPECT_EQ(request.arguments, QStringList({project_ + "/plugin.py", "detect", "--image", image,
                                            "--conf", "0.25", "--out", project_ + "/o d"}));
  EXPECT_EQ(request.working_directory, project_);
  EXPECT_EQ(request.timeout_ms, 30000);
  EXPECT_TRUE(request.environment.isEmpty());
}

TEST_F(AIPluginManagerRunnerTest, VenvInterpreterReplacesCommandProgram)
{
  UpdatePlugin(
      [](PluginConfig& plugin)
      {
        plugin.command = "python3 -u";
        plugin.interpreter = ".venv/bin/python";
      });

  manager_.BatchDetectOnImage(image_path_);

  ASSERT_EQ(runner_->requests.size(), 1);
  EXPECT_EQ(runner_->requests.first().program, project_ + "/.venv/bin/python");
  EXPECT_EQ(runner_->requests.first().arguments,
            QStringList({"-u", project_ + "/plugin.py", image_path_}));
}

TEST_F(AIPluginManagerRunnerTest, InterpreterPathWithSpacesIsOneProgram)
{
  UpdatePlugin([](PluginConfig& plugin) { plugin.interpreter = "/opt/my env/bin/python"; });

  manager_.BatchDetectOnImage(image_path_);

  ASSERT_EQ(runner_->requests.size(), 1);
  EXPECT_EQ(runner_->requests.first().program, "/opt/my env/bin/python");
  EXPECT_EQ(runner_->requests.first().arguments,
            QStringList({project_ + "/plugin.py", image_path_}));
}

TEST_F(AIPluginManagerRunnerTest, BatchDetectPassesSettingsAndQuotedWords)
{
  UpdatePlugin(
      [](PluginConfig& plugin)
      {
        plugin.detect_args = R"(--model "{model}" --label "a b" "{image}")";
        plugin.settings["model"] = "models/my best.pt";
      });

  manager_.BatchDetectOnImage(image_path_);

  ASSERT_EQ(runner_->requests.size(), 1);
  EXPECT_EQ(runner_->requests.first().arguments,
            QStringList({project_ + "/plugin.py", "--model", "models/my best.pt", "--label", "a b",
                         image_path_}));
  EXPECT_EQ(runner_->requests.first().working_directory, project_);
}

TEST_F(AIPluginManagerRunnerTest, AutoDetectWithUnbalancedQuoteShowsErrorAndRunsNothing)
{
  UpdatePlugin([](PluginConfig& plugin) { plugin.detect_args = "\"{image}"; });

  modals_.Expect();
  manager_.RunAutoDetect(image_path_);

  EXPECT_TRUE(runner_->requests.isEmpty());
  EXPECT_EQ(modals_.titles, QStringList{"Plugin Error"});
}

TEST_F(AIPluginManagerRunnerTest, AutoDetectWithoutPluginOrImageRunsNothing)
{
  modals_.Expect();
  manager_.RunAutoDetect(QString());
  QFile::remove(project_ + "/plugin.py");
  manager_.RunAutoDetect(image_path_);

  EXPECT_TRUE(runner_->requests.isEmpty());
  EXPECT_EQ(modals_.titles, QStringList({"No Image", "Plugin Not Available"}));
}

TEST_F(AIPluginManagerRunnerTest, NullRunnerFallsBackToProcessRunner)
{
  WriteFile("plugin.sh", QByteArray("echo '") + kOneDetection + "'\n");
  UpdatePlugin(
      [](PluginConfig& plugin)
      {
        plugin.command = "/bin/sh";
        plugin.script_path = "plugin.sh";
      });
  manager_.SetPluginRunner(nullptr);

  manager_.BatchDetectOnImage(image_path_);

  EXPECT_EQ(ReadFile("labels/img.meta"), QByteArray("0 0.100000 0.200000 0.500000 0.200000 0.500000 0.600000\n"));
}

TEST_F(AIPluginManagerRunnerTest, UntrustedPluginIsNotRun)
{
  SetStoredTrust({});
  const QStringList images{"img.png"};
  manager_.SetImageList(&images);
  AttachCanvas();
  runner_->result = Finished(kOneDetection);

  modals_.Expect();  // the trust dialog is rejected: denied
  manager_.RunAutoDetect(image_path_);
  manager_.RunBatchDetect();
  manager_.BatchDetectOnImage(image_path_);

  EXPECT_TRUE(runner_->requests.isEmpty());
  EXPECT_EQ(modals_.titles, QStringList({"Run Plugin?", "Run Plugin?", "Run Plugin?"}));
  EXPECT_TRUE(annotations_.GetSegments().empty());
  EXPECT_FALSE(QFile::exists(project_ + "/labels/img.meta"));
}

// --- Process failures, single image -------------------------------------------

TEST_F(AIPluginManagerRunnerTest, AutoDetectReportsStartFailure)
{
  AttachCanvas();
  runner_->result.started = false;
  runner_->result.error = "No such file or directory";
  QSignalSpy done(&manager_, &AIPluginManager::DetectionComplete);

  modals_.Expect();
  manager_.RunAutoDetect(image_path_);

  EXPECT_EQ(done.count(), 0);
  ASSERT_EQ(modals_.titles, QStringList{"Plugin Error"});
  EXPECT_TRUE(modals_.texts.first().contains("python3"));
  EXPECT_TRUE(modals_.texts.first().contains("No such file or directory"));
}

TEST_F(AIPluginManagerRunnerTest, AutoDetectReportsTimeout)
{
  AttachCanvas();
  runner_->result.started = true;
  runner_->result.timed_out = true;
  QSignalSpy done(&manager_, &AIPluginManager::DetectionComplete);

  modals_.Expect();
  manager_.RunAutoDetect(image_path_);

  EXPECT_EQ(done.count(), 0);
  EXPECT_EQ(modals_.titles, QStringList{"Plugin Timeout"});
  ASSERT_EQ(modals_.texts.size(), 1);
  EXPECT_TRUE(modals_.texts[0].contains("30 seconds")) << modals_.texts[0].toStdString();
  EXPECT_TRUE(annotations_.GetSegments().empty());
}

TEST_F(AIPluginManagerRunnerTest, AutoDetectReportsNonZeroExitWithOutput)
{
  AttachCanvas();
  runner_->result = Finished("Traceback: model not found\n", 2);
  QSignalSpy done(&manager_, &AIPluginManager::DetectionComplete);

  modals_.Expect();
  manager_.RunAutoDetect(image_path_);

  EXPECT_EQ(done.count(), 0);
  ASSERT_EQ(modals_.titles, QStringList{"Plugin Error"});
  EXPECT_TRUE(modals_.texts.first().contains("error code 2"));
  EXPECT_TRUE(modals_.texts.first().contains("Traceback: model not found"));
}

// A crash is an error whatever the exit code (it is not meaningful then) and
// however valid the output looks.
TEST_F(AIPluginManagerRunnerTest, AutoDetectReportsCrash)
{
  AttachCanvas();
  runner_->result = Finished(kOneDetection, 0, QProcess::CrashExit);

  modals_.Expect();
  manager_.RunAutoDetect(image_path_);

  ASSERT_EQ(modals_.titles, QStringList{"Plugin Error"});
  EXPECT_TRUE(modals_.texts.first().contains("crashed"));
  EXPECT_TRUE(annotations_.GetSegments().empty());
}

// --- Output parsing, single image ---------------------------------------------

TEST_F(AIPluginManagerRunnerTest, AutoDetectAddsPolygonAfterLogLines)
{
  AttachCanvas();
  QSignalSpy done(&manager_, &AIPluginManager::DetectionComplete);
  QSignalSpy status(&manager_, &AIPluginManager::StatusMessage);

  modals_.Expect();
  AutoDetect(QByteArray("Loading model...\nWARNING: cpu only\n") + kOneDetection);

  ASSERT_EQ(done.count(), 1);
  EXPECT_EQ(done.first().first().toInt(), 1);
  ASSERT_EQ(modals_.titles, QStringList{"Detection Complete"});
  EXPECT_TRUE(modals_.texts.first().contains("class=\"leg\""));
  EXPECT_EQ(status.count(), 1);
  ASSERT_EQ(annotations_.GetSegments().size(), 1u);
  const auto& segment = annotations_.GetSegments().front();
  EXPECT_EQ(segment.class_id, ClassId("leg"));
  ASSERT_EQ(segment.points.size(), 3u);
  // Sub-pixel coordinates are kept: no rounding to whole pixels
  EXPECT_DOUBLE_EQ(segment.points[0].x, 3.2);  // 0.1 * 32
  EXPECT_DOUBLE_EQ(segment.points[0].y, 4.8);  // 0.2 * 24
  EXPECT_DOUBLE_EQ(segment.points[2].x, 16.0);
  EXPECT_DOUBLE_EQ(segment.points[2].y, 14.4);
}

TEST_F(AIPluginManagerRunnerTest, AutoDetectAcceptsFlatPointArray)
{
  AttachCanvas();

  modals_.Expect();
  AutoDetect(R"({"detections": [{"class": "leg", "points": [0.5, 0.5, 1.0, 0.5, 1.0, 1.0]}]})");

  ASSERT_EQ(annotations_.GetSegments().size(), 1u);
  const auto& points = annotations_.GetSegments().front().points;
  ASSERT_EQ(points.size(), 3u);
  EXPECT_EQ(points[1].x, 32);
  EXPECT_EQ(points[1].y, 12);
}

TEST_F(AIPluginManagerRunnerTest, AutoDetectSkipsIncompletePoints)
{
  AttachCanvas();
  QSignalSpy done(&manager_, &AIPluginManager::DetectionComplete);

  modals_.Expect();
  AutoDetect(R"({"detections": [)"
             // A pair with one value is skipped: three points remain.
             R"({"class": "leg", "points": [[0.1, 0.2], [0.3], [0.5, 0.2], [0.5, 0.6]]},)"
             // An odd trailing value is ignored: three points remain.
             R"({"class": "leg", "points": [0.1, 0.2, 0.5, 0.2, 0.5, 0.6, 0.7]},)"
             // Fewer than three points, no points, not an object: dropped.
             R"({"class": "leg", "points": [[0.1, 0.2], [0.3, 0.4]]},)"
             R"({"class": "leg", "points": []},)"
             R"(42]})");

  ASSERT_EQ(done.count(), 1);
  EXPECT_EQ(done.first().first().toInt(), 2);
  ASSERT_EQ(annotations_.GetSegments().size(), 2u);
  EXPECT_EQ(annotations_.GetSegments()[0].points.size(), 3u);
  EXPECT_EQ(annotations_.GetSegments()[1].points.size(), 3u);
}

// Coordinates outside [0, 1] but within the pixel range are clamped to the
// image; only huge values drop the detection (see
// AutoDetectSkipsDetectionWithHugeCoordinate).
TEST_F(AIPluginManagerRunnerTest, AutoDetectClampsCoordinatesToImage)
{
  AttachCanvas();

  modals_.Expect();
  AutoDetect(
      R"({"detections": [{"class": "leg", "points": [[-0.5, 0.0], [1.5, 0.0], [1.0, 2.0]]}]})");

  ASSERT_EQ(annotations_.GetSegments().size(), 1u);
  const auto& points = annotations_.GetSegments().front().points;
  ASSERT_EQ(points.size(), 3u);
  EXPECT_EQ(points[0].x, 0);
  EXPECT_EQ(points[1].x, 32);
  EXPECT_EQ(points[2].y, 24);
}

// Pins the current behaviour: class_id is a project class id (see
// AIPluginManagerTest.AutoDetectMapsClassIdById), an unknown name with a known
// id resolves to that class, and the batch path (.meta) ignores class_id
// altogether and creates a class by name.
TEST_F(AIPluginManagerRunnerTest, AutoDetectResolvesClassByNameThenIdElseCreatesIt)
{
  config_.AddClass("car", Qt::red);
  config_.AddClass("person", Qt::blue);
  AttachCanvas();
  QSignalSpy classes_updated(&manager_, &AIPluginManager::ClassesUpdated);
  const QByteArray triangle = R"("points": [[0.1, 0.1], [0.5, 0.1], [0.5, 0.5]])";

  modals_.Expect();
  AutoDetect(
      "{\"detections\": ["
      // Known name wins over the id.
      "{\"class\": \"car\", \"class_id\": 1, " +
      triangle +
      "},"
      // No name: project class id.
      "{\"class_id\": 1, " +
      triangle +
      "},"
      // Unknown id without a name: new class named after the id.
      "{\"class_id\": 7, " +
      triangle +
      "},"
      // Neither name nor id: new class named after the class count.
      "{" +
      triangle +
      "},"
      // Unknown name with a known id: the class with that id.
      "{\"class\": \"bike\", \"class_id\": 0, " +
      triangle +
      "},"
      // Unknown name: new class with that name.
      "{\"class\": \"bike\", " +
      triangle +
      "}"
      "]}");

  EXPECT_EQ(classes_updated.count(), 3);
  QStringList names;
  for (const auto& cls : config_.GetClasses())
    names.append(cls.name);
  EXPECT_EQ(names, QStringList({"car", "person", "Class_7", "Class_3", "bike"}));
  ASSERT_EQ(annotations_.GetSegments().size(), 6u);
  const auto& segments = annotations_.GetSegments();
  EXPECT_EQ(segments[0].class_id, ClassId("car"));
  EXPECT_EQ(segments[1].class_id, ClassId("person"));
  EXPECT_EQ(segments[2].class_id, ClassId("Class_7"));
  EXPECT_EQ(segments[3].class_id, ClassId("Class_3"));
  EXPECT_EQ(segments[4].class_id, ClassId("car"));
  EXPECT_EQ(segments[5].class_id, ClassId("bike"));
}

TEST_F(AIPluginManagerRunnerTest, AutoDetectReportsInvalidOutput)
{
  AttachCanvas();
  const struct
  {
    QByteArray output;
    QString message;
  } cases[] = {
      {"", "valid JSON"},
      {"no json here\n", "valid JSON"},
      {R"({"detections": [)", "valid JSON"},
      {R"(log line {"detections": )", "valid JSON"},
      {R"([{"class": "leg"}])", "valid JSON"},
      {R"({"success": true})", "missing 'detections'"},
      {R"({"detections": {"class": "leg"}})", "missing 'detections'"},
  };
  for (const auto& c : cases)
  {
    SCOPED_TRACE(c.output.toStdString());
    QSignalSpy done(&manager_, &AIPluginManager::DetectionComplete);
    modals_.Expect();
    AutoDetect(c.output);

    EXPECT_EQ(done.count(), 0);
    ASSERT_EQ(modals_.titles, QStringList{"Parse Error"});
    EXPECT_TRUE(modals_.texts.first().contains(c.message)) << modals_.texts.first().toStdString();
  }
  EXPECT_TRUE(annotations_.GetSegments().empty());
}

TEST_F(AIPluginManagerRunnerTest, AutoDetectWithNoDetectionsSaysSo)
{
  AttachCanvas();
  QSignalSpy done(&manager_, &AIPluginManager::DetectionComplete);

  modals_.Expect();
  AutoDetect(kNoDetections);

  ASSERT_EQ(done.count(), 1);
  EXPECT_EQ(done.first().first().toInt(), 0);
  ASSERT_EQ(modals_.titles, QStringList{"Detection Complete"});
  EXPECT_TRUE(modals_.texts.first().contains("No detections were added"));
}

TEST_F(AIPluginManagerRunnerTest, AutoDetectWithoutCanvasImageAddsNothing)
{
  canvas_.SetAnnotationSet(&annotations_);
  manager_.SetCanvas(&canvas_);  // no pixmap
  QSignalSpy done(&manager_, &AIPluginManager::DetectionComplete);

  modals_.Expect();
  AutoDetect(kOneDetection);

  EXPECT_EQ(done.count(), 0);
  EXPECT_EQ(modals_.titles, QStringList{"No Image"});
  EXPECT_TRUE(annotations_.GetSegments().empty());
}

// --- Batch detection of one image (.meta) -------------------------------------

TEST_F(AIPluginManagerRunnerTest, BatchDetectFailuresKeepPreviousMeta)
{
  const QByteArray previous = "1 0.5 0.5 0.6 0.6 0.7 0.5\n";
  WriteFile("labels/img.meta", previous);

  // Valid detections in the output: only the started/timed-out guard keeps
  // the previous .meta.
  PluginRunResult not_started = Finished(kOneDetection);
  not_started.started = false;
  not_started.error = "No such file or directory";
  PluginRunResult timed_out = Finished(kOneDetection);
  timed_out.timed_out = true;
  const struct
  {
    const char* name;
    PluginRunResult result;
  } cases[] = {
      {"not started", not_started},
      {"timed out", timed_out},
      {"non-zero exit", Finished(kOneDetection, 1)},
      {"crash", Finished(kOneDetection, 0, QProcess::CrashExit)},
      {"empty output", Finished("")},
      {"malformed", Finished(R"(log {"detections": [)")},
      {"plugin error", Finished(R"({"success": false, "error": "CUDA out of memory"})")},
      {"plugin error without message", Finished(R"({"success": false})")},
      {"no detections array", Finished(R"({"success": true})")},
      // Current behaviour: an empty result keeps the previous .meta.
      {"no detections", Finished(kNoDetections)},
  };
  for (const auto& c : cases)
  {
    SCOPED_TRACE(c.name);
    runner_->result = c.result;
    manager_.BatchDetectOnImage(image_path_);
    EXPECT_EQ(ReadFile("labels/img.meta"), previous);
  }
  EXPECT_EQ(runner_->requests.size(), static_cast<int>(std::size(cases)));
  EXPECT_TRUE(config_.GetClasses().isEmpty());
}

TEST_F(AIPluginManagerRunnerTest, BatchDetectWritesFlatAndPairDetectionsAfterLogLines)
{
  config_.AddClass("car", Qt::red);
  QSignalSpy classes_updated(&manager_, &AIPluginManager::ClassesUpdated);
  runner_->result = Finished(
      "Loading model...\n"
      R"({"detections": [)"
      R"({"class": "leg", "points": [0.1, 0.2, 0.5, 0.2, 0.5, 0.6, 0.7]},)"
      R"({"class": "car", "points": [[0.1, 0.2], [0.3], [0.5, 0.2], [0.5, 0.6]]},)"
      R"({"class": "leg", "points": []}]})");

  manager_.BatchDetectOnImage(image_path_);

  const QByteArray expected = QByteArray::number(ClassId("leg")) +
                              " 0.100000 0.200000 0.500000 0.200000 0.500000 0.600000\n" +
                              QByteArray::number(ClassId("car")) +
                              " 0.100000 0.200000 0.500000 0.200000 0.500000 0.600000\n";
  EXPECT_EQ(ReadFile("labels/img.meta"), expected);
  EXPECT_EQ(classes_updated.count(), 1);
}

// --- Batch detection over the project -----------------------------------------

TEST_F(AIPluginManagerRunnerTest, RunBatchDetectChecksPreconditions)
{
  const QStringList images{"img.png"};
  modals_.Expect();

  manager_.RunBatchDetect();  // no image list
  manager_.SetImageList(&images);
  UpdatePlugin([](PluginConfig& plugin) { plugin.detect_args = "\"{image}"; });
  manager_.RunBatchDetect();
  UpdatePlugin([](PluginConfig& plugin) { plugin.enabled = false; });
  manager_.RunBatchDetect();

  EXPECT_TRUE(runner_->requests.isEmpty());
  EXPECT_EQ(modals_.titles, QStringList({"No Project", "Plugin Error", "Plugin Not Available"}));
}

TEST_F(AIPluginManagerRunnerTest, RunBatchDetectDeclinedRunsNothing)
{
  const QStringList images{"img.png"};
  manager_.SetImageList(&images);

  modals_.Expect({QMessageBox::No});
  manager_.RunBatchDetect();

  EXPECT_TRUE(runner_->requests.isEmpty());
  EXPECT_EQ(modals_.titles, QStringList{"Batch Detection"});
}

TEST_F(AIPluginManagerRunnerTest, RunBatchDetectProcessesUnapprovedImages)
{
  WriteFile("labels/done.txt", "0 0.1 0.1 0.5 0.1 0.5 0.5\n");
  const QStringList images{"img.png", "done.png"};
  manager_.SetImageList(&images);
  runner_->result = Finished(kOneDetection);
  QSignalSpy next(&manager_, &AIPluginManager::RequestNextUnreviewed);

  modals_.Expect({QMessageBox::Yes});
  manager_.RunBatchDetect();

  ASSERT_EQ(runner_->requests.size(), 1);
  EXPECT_EQ(runner_->requests.first().arguments.last(), image_path_);
  EXPECT_EQ(ReadFile("labels/img.meta"), QByteArray("0 0.100000 0.200000 0.500000 0.200000 0.500000 0.600000\n"));
  EXPECT_EQ(next.count(), 1);
  ASSERT_EQ(modals_.titles, QStringList({"Batch Detection", "Batch Detection Complete"}));
  EXPECT_TRUE(modals_.texts[0].contains("Images to process: 1"));
  EXPECT_TRUE(modals_.texts[1].contains("Processed: 1 images"));
  EXPECT_TRUE(modals_.texts[1].contains("Detections found: 1 images"));
  EXPECT_TRUE(modals_.texts[1].contains("Skipped (approved): 1 images"));
}

// --- Training (stops before the training process is started) -----------------

TEST_F(AIPluginManagerRunnerTest, RunTrainModelChecksPreconditions)
{
  modals_.Expect();
  UpdatePlugin([&](PluginConfig& plugin) { plugin.script_path = project_ + "/plugin.py"; });
  manager_.SetProjectDirectory(QString());
  manager_.RunTrainModel();
  UpdatePlugin([](PluginConfig& plugin) { plugin.script_path.clear(); });
  manager_.RunTrainModel();

  EXPECT_EQ(modals_.titles, QStringList({"No Project", "Plugin Not Available"}));
}

TEST_F(AIPluginManagerRunnerTest, RunTrainModelWithInvalidArgumentsWritesDataYamlOnly)
{
  WriteFile("train.cache", "stale");
  config_.AddClass("leg", Qt::red);
  UpdatePlugin([](PluginConfig& plugin) { plugin.train_args = "\"{data_yaml}"; });

  modals_.Expect();
  manager_.RunTrainModel();

  EXPECT_EQ(modals_.titles, QStringList{"Plugin Error"});
  EXPECT_FALSE(QFile::exists(project_ + "/train.cache"));
  EXPECT_TRUE(ReadFile("data.yaml").contains("names:\n  0: leg\n"));
}

TEST_F(AIPluginManagerRunnerTest, RunTrainModelCancelledStartsNothing)
{
  QSignalSpy status(&manager_, &AIPluginManager::StatusMessage);
  UpdatePlugin([](PluginConfig& plugin) { plugin.env_setup = "conda activate thermal"; });

  modals_.Expect({QMessageBox::Cancel});
  manager_.RunTrainModel();

  EXPECT_EQ(modals_.titles, QStringList{"Start Training"});
  EXPECT_EQ(status.count(), 1);  // ignored env_setup notice
  EXPECT_TRUE(QFile::exists(project_ + "/data.yaml"));
  EXPECT_FALSE(QFile::exists(project_ + "/tmp"));
}

TEST_F(AIPluginManagerRunnerTest, RunTrainModelReportsSplitFileFailure)
{
  config_.GetSplitConfig().enabled = true;
  WriteFile("splits", "a file, not a directory");

  modals_.Expect();
  manager_.RunTrainModel();

  EXPECT_EQ(modals_.titles, QStringList{"Training Not Started"});
  EXPECT_FALSE(QFile::exists(project_ + "/data.yaml"));
}

TEST_F(AIPluginManagerRunnerTest, RunTrainModelReportsDataYamlFailure)
{
  ASSERT_TRUE(QDir().mkpath(project_ + "/data.yaml"));

  modals_.Expect();
  manager_.RunTrainModel();

  ASSERT_EQ(modals_.titles, QStringList{"Training Not Started"});
  EXPECT_TRUE(modals_.texts.first().contains("data.yaml"));
}

// --- Model registration -------------------------------------------------------

TEST_F(AIPluginManagerRunnerTest, PromptModelRegistrationCopiesLatestBestModel)
{
  ASSERT_TRUE(QDir().mkpath(project_ + "/runs/segment/train/weights"));
  WriteFile("runs/segment/train/weights/best.pt", "weights");
  ASSERT_TRUE(QDir().mkpath(project_ + "/models"));
  WriteFile("models/best.pt", "old");

  modals_.Expect({QMessageBox::No});
  manager_.PromptModelRegistration();

  EXPECT_EQ(ReadFile("models/best.pt"), QByteArray("weights"));
  ASSERT_EQ(modals_.titles, QStringList{"Training Complete"});
  EXPECT_TRUE(modals_.texts.first().contains("models/best.pt"));
}

TEST_F(AIPluginManagerRunnerTest, RegistrationDialogAcceptedRegistersModel)
{
  const QStringList images{"img.png"};
  manager_.SetImageList(&images);

  modals_.Expect({QMessageBox::Yes}, QDialog::Accepted);
  manager_.PromptModelRegistration();

  ASSERT_EQ(modals_.titles.size(), 3);
  EXPECT_EQ(modals_.titles.last(), "Model Registered");
  ASSERT_EQ(config_.GetModelVersions().size(), 1);
  EXPECT_EQ(config_.GetModelVersions().first().name, "model_v1_0imgs");
  EXPECT_EQ(config_.GetModelVersions().first().path, "models/best.pt");
  EXPECT_EQ(config_.GetPluginConfig().settings.value("model"), "models/best.pt");
}

TEST_F(AIPluginManagerRunnerTest, RegistrationDialogCancelledAddsNoModel)
{
  const QStringList images{"img.png"};
  manager_.SetImageList(&images);

  modals_.Expect({QMessageBox::Yes});
  manager_.PromptModelRegistration();  // no runs directory: nothing copied

  ASSERT_EQ(modals_.titles.size(), 2);
  EXPECT_EQ(modals_.titles.first(), "Training Complete");
  EXPECT_FALSE(modals_.texts.first().contains("models/best.pt"));
  EXPECT_TRUE(config_.GetModelVersions().isEmpty());
  EXPECT_FALSE(QFile::exists(project_ + "/models/best.pt"));
}

// --- Meta files and helpers ---------------------------------------------------

TEST_F(AIPluginManagerRunnerTest, SaveAndLoadMetaFileRoundTrip)
{
  AttachCanvas();
  canvas_.AddPolygonFromNormalized({QPointF(0, 0), QPointF(0.5, 0), QPointF(0.5, 0.5)}, 0);

  ASSERT_TRUE(manager_.SaveToMetaFile(image_path_));
  EXPECT_EQ(ReadFile("labels/img.meta"),
            QByteArray("0 0.000000 0.000000 0.500000 0.000000 0.500000 0.500000\n"));

  canvas_.ClearAllPolygons();
  manager_.LoadFromMetaFile(image_path_);
  ASSERT_EQ(annotations_.GetSegments().size(), 1u);
  EXPECT_EQ(annotations_.GetSegments().front().points.size(), 3u);

  manager_.DeleteMetaFile(image_path_);
  EXPECT_FALSE(QFile::exists(project_ + "/labels/img.meta"));
  manager_.LoadFromMetaFile(image_path_);  // no file: canvas unchanged
  EXPECT_EQ(annotations_.GetSegments().size(), 1u);
}

TEST_F(AIPluginManagerRunnerTest, CountUnreviewedImagesIgnoresApproved)
{
  EXPECT_EQ(manager_.CountUnreviewedImages(), 0);  // no image list
  WriteFile("labels/done.txt", "");
  const QStringList images{"img.png", "done.png"};
  manager_.SetImageList(&images);
  EXPECT_EQ(manager_.CountUnreviewedImages(), 1);
}

TEST_F(AIPluginManagerRunnerTest, IsPluginAvailableRequiresEnabledExistingScript)
{
  EXPECT_TRUE(manager_.IsPluginAvailable());
  UpdatePlugin([&](PluginConfig& plugin) { plugin.script_path = project_ + "/plugin.py"; });
  EXPECT_TRUE(manager_.IsPluginAvailable());
  UpdatePlugin([](PluginConfig& plugin) { plugin.script_path = "missing.py"; });
  EXPECT_FALSE(manager_.IsPluginAvailable());
  UpdatePlugin([](PluginConfig& plugin) { plugin.script_path.clear(); });
  EXPECT_FALSE(manager_.IsPluginAvailable());
  UpdatePlugin(
      [](PluginConfig& plugin)
      {
        plugin.script_path = "plugin.py";
        plugin.enabled = false;
      });
  EXPECT_FALSE(manager_.IsPluginAvailable());

  AIPluginManager unconfigured;
  EXPECT_FALSE(unconfigured.IsPluginAvailable());
}
