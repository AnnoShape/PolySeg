#include <gtest/gtest.h>
#include <segcore/annotation_set.h>

#include <QAbstractButton>
#include <QApplication>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QPixmap>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

#include <functional>
#include <iterator>
#include <memory>

#include "aipluginmanager.h"
#include "batchreport.h"
#include "fakeservesession.h"
#include "plugincommand.h"
#include "pluginrunner.h"
#include "plugintrust.h"
#include "polygoncanvas.h"
#include "projectconfig.h"
#include "skiponwindows.h"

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

QJsonArray Detections(const QByteArray& output)
{
  return QJsonDocument::fromJson(output).object().value("detections").toArray();
}

PluginRunResult Finished(const QByteArray& output, int exit_code = 0,
                         QProcess::ExitStatus exit_status = QProcess::NormalExit,
                         const QByteArray& standard_error = QByteArray())
{
  PluginRunResult result;
  result.started = true;
  result.output = output;
  result.standard_error = standard_error;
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
    // The background batch talks to fake sessions: no process is started
    auto serve = std::make_unique<FakeServeSession>();
    serve_ = serve.get();
    manager_.SetServeSession(std::move(serve));
    auto one_shot = std::make_unique<FakeServeSession>();
    one_shot_ = one_shot.get();
    manager_.SetOneShotSession(std::move(one_shot));
    batch_finished_ = std::make_unique<QSignalSpy>(&manager_, &AIPluginManager::BatchFinished);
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

  // The report for the first BatchFinished (emitted from the event loop); "(none)" if none came.
  QString WaitForBatchReport()
  {
    if (!QTest::qWaitFor([this]() { return batch_finished_->count() > 0; }, 60000))
      return "(none)";
    return FormatBatchReport(batch_finished_->first().first().value<BatchDetectSummary>());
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
    shown_image_ = image_path_;
    manager_.SetCurrentImageSource([this]() { return shown_image_; });
  }

  // Shows another image on the canvas, as navigating to it does.
  void ShowOtherImage()
  {
    QImage other(16, 16, QImage::Format_RGB32);
    other.fill(Qt::white);
    canvas_.setPixmap(QPixmap::fromImage(other));
    shown_image_ = project_ + "/images/other.png";
  }

  // The visible non-modal message box titled `title`, if any.
  static QMessageBox* NonModalBox(const QString& title)
  {
    for (QWidget* widget : QApplication::topLevelWidgets())
    {
      auto* box = qobject_cast<QMessageBox*>(widget);
      if (box != nullptr && box->isVisible() && box->windowTitle() == title)
        return box;
    }
    return nullptr;
  }

  // Runs a batch over the one image of the project with `detections` as the plugin's answer.
  void BatchDetect(const QJsonArray& detections)
  {
    batch_images_ = QStringList{"img.png"};
    manager_.SetImageList(&batch_images_);
    modals_.Expect({QMessageBox::Yes});
    manager_.RunBatchDetect();
    ASSERT_TRUE(manager_.IsBatchRunning());
    one_shot_->EmitResult(detections);
    ASSERT_FALSE(manager_.IsBatchRunning());
  }

  // Runs a batch over the one image with a shell script as the plugin and the real one-shot
  // session, and waits for its end.
  void BatchDetectWithScript(const QByteArray& script)
  {
    WriteFile("plugin.sh", script);
    UpdatePlugin(
        [](PluginConfig& plugin)
        {
          plugin.command = "/bin/sh";
          plugin.script_path = "plugin.sh";
        });
    manager_.SetOneShotSession(nullptr);
    batch_images_ = QStringList{"img.png"};
    manager_.SetImageList(&batch_images_);
    batch_finished_->clear();
    modals_.Expect({QMessageBox::Yes});
    manager_.RunBatchDetect();
    ASSERT_TRUE(QTest::qWaitFor([this]() { return batch_finished_->count() > 0; }, 60000));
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
  QString shown_image_;  // What the current image source reports.
  ProjectConfig config_;
  QStringList batch_images_;
  segcore::AnnotationSet annotations_;
  PolygonCanvas canvas_{nullptr};
  AIPluginManager manager_;
  FakePluginRunner* runner_ = nullptr;
  FakeServeSession* serve_ = nullptr;
  FakeServeSession* one_shot_ = nullptr;
  std::unique_ptr<QSignalSpy> batch_finished_;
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

  AttachCanvas();
  modals_.Expect();
  AutoDetect(kNoDetections);

  ASSERT_EQ(runner_->requests.size(), 1);
  EXPECT_EQ(runner_->requests.first().program, project_ + "/.venv/bin/python");
  EXPECT_EQ(runner_->requests.first().arguments,
            QStringList({"-u", project_ + "/plugin.py", image_path_}));
}

TEST_F(AIPluginManagerRunnerTest, InterpreterPathWithSpacesIsOneProgram)
{
  UpdatePlugin([](PluginConfig& plugin) { plugin.interpreter = "/opt/my env/bin/python"; });

  AttachCanvas();
  modals_.Expect();
  AutoDetect(kNoDetections);

  ASSERT_EQ(runner_->requests.size(), 1);
  EXPECT_EQ(runner_->requests.first().program, "/opt/my env/bin/python");
  EXPECT_EQ(runner_->requests.first().arguments,
            QStringList({project_ + "/plugin.py", image_path_}));
}

TEST_F(AIPluginManagerRunnerTest, BatchDetectPassesSettingsAndQuotedWords)
{
  SKIP_ON_WINDOWS("runs /bin/sh");
  UpdatePlugin(
      [](PluginConfig& plugin)
      {
        plugin.detect_args = R"(--model "{model}" --label "a b" "{image}")";
        plugin.settings["model"] = "models/my best.pt";
      });

  // Records its arguments in the working directory, which is the project
  BatchDetectWithScript(QByteArray("printf '%s\\n' \"$@\" > args.log\necho '") + kNoDetections +
                        "'\n");

  EXPECT_EQ(QString::fromUtf8(ReadFile("args.log")).split('\n', Qt::SkipEmptyParts),
            QStringList({"--model", "models/my best.pt", "--label", "a b", image_path_}));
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
  SKIP_ON_WINDOWS("runs /bin/sh");
  WriteFile("plugin.sh", QByteArray("echo '") + kOneDetection + "'\n");
  UpdatePlugin(
      [](PluginConfig& plugin)
      {
        plugin.command = "/bin/sh";
        plugin.script_path = "plugin.sh";
      });
  manager_.SetPluginRunner(nullptr);
  AttachCanvas();

  modals_.Expect();
  manager_.RunAutoDetect(image_path_);

  EXPECT_EQ(annotations_.GetSegments().size(), 1u);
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

  EXPECT_TRUE(runner_->requests.isEmpty());
  EXPECT_TRUE(one_shot_->requests.isEmpty());
  EXPECT_EQ(modals_.titles, QStringList({"Run Plugin?", "Run Plugin?"}));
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

// The plugin's error object is shown, not the exit code, with the end of stderr.
TEST_F(AIPluginManagerRunnerTest, AutoDetectNonZeroExitShowsPluginErrorAndStderrTail)
{
  AttachCanvas();
  runner_->result = Finished(R"({"status": "error", "message": "Model not found: m.pt"})", 1,
                             QProcess::NormalExit, "Traceback (most recent call last)\n");

  modals_.Expect();
  manager_.RunAutoDetect(image_path_);

  ASSERT_EQ(modals_.titles, QStringList{"Plugin Error"});
  const QString text = modals_.texts.first();
  EXPECT_TRUE(text.startsWith("Model not found: m.pt")) << text.toStdString();
  EXPECT_TRUE(text.contains("stderr (last lines):\nTraceback")) << text.toStdString();
  EXPECT_FALSE(text.contains("error code")) << text.toStdString();
}

TEST_F(AIPluginManagerRunnerTest, AutoDetectShowsPluginErrorWithExitZero)
{
  AttachCanvas();
  QSignalSpy done(&manager_, &AIPluginManager::DetectionComplete);

  modals_.Expect();
  AutoDetect(R"({"success": false, "error": "Weights not found: unet.pth"})");

  EXPECT_EQ(done.count(), 0);
  ASSERT_EQ(modals_.titles, QStringList{"Plugin Error"});
  EXPECT_EQ(modals_.texts.first(), "Weights not found: unet.pth");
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

// Only stdout is parsed: warnings on stderr (braces included) and text after the JSON object
// on stdout do not break the result.
TEST_F(AIPluginManagerRunnerTest, AutoDetectParsesStdoutWithWarningsOnStderrAndTrailingText)
{
  AttachCanvas();
  QSignalSpy done(&manager_, &AIPluginManager::DetectionComplete);
  runner_->result =
      Finished(QByteArray(kOneDetection) + "\nDone in 0.3 s {gpu: 0}\n", 0, QProcess::NormalExit,
               "UserWarning: {\"detections\" is deprecated\n{\"status\": \"error\"}\n");

  modals_.Expect();
  manager_.RunAutoDetect(image_path_);

  ASSERT_EQ(done.count(), 1);
  EXPECT_EQ(done.first().first().toInt(), 1);
  ASSERT_EQ(modals_.titles, QStringList{"Detection Complete"});
  EXPECT_EQ(annotations_.GetSegments().size(), 1u);
}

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

// One plugin output with every case of the class rule (ResolveDetectionClass), run
// through auto-detect and batch detect: both must give the same labels.
namespace
{

QByteArray MixedClassOutput()
{
  const QByteArray triangle = R"("points": [[0.1, 0.1], [0.5, 0.1], [0.5, 0.5]])";
  return "{\"detections\": ["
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
         // Neither name nor id: new class "Unnamed".
         "{" +
         triangle +
         "},"
         // Unknown name with a known id: the name wins, a new class.
         "{\"class\": \"bike\", \"class_id\": 0, " +
         triangle +
         "},"
         // The same unknown id (as a string) and the same name again: the classes made above.
         "{\"class_id\": \"7\", " +
         triangle +
         "},"
         "{\"class\": \"bike\", " +
         triangle +
         "}"
         "]}";
}

}  // namespace

TEST_F(AIPluginManagerRunnerTest, AutoDetectResolvesClassByNameElseIdElseCreatesIt)
{
  config_.AddClass("car", Qt::red);
  config_.AddClass("person", Qt::blue);
  AttachCanvas();
  QSignalSpy classes_updated(&manager_, &AIPluginManager::ClassesUpdated);

  modals_.Expect();
  AutoDetect(MixedClassOutput());

  EXPECT_EQ(classes_updated.count(), 3);
  QStringList names;
  for (const auto& cls : config_.GetClasses())
    names.append(cls.name);
  EXPECT_EQ(names, QStringList({"car", "person", "Class_7", "Unnamed", "bike"}));
  QList<int> ids;
  for (const auto& segment : annotations_.GetSegments())
    ids.append(segment.class_id);
  EXPECT_EQ(ids, QList<int>({ClassId("car"), ClassId("person"), ClassId("Class_7"),
                             ClassId("Unnamed"), ClassId("bike"), ClassId("Class_7"),
                             ClassId("bike")}));
}

TEST_F(AIPluginManagerRunnerTest, BatchDetectResolvesClassesLikeAutoDetect)
{
  config_.AddClass("car", Qt::red);
  config_.AddClass("person", Qt::blue);
  QSignalSpy classes_updated(&manager_, &AIPluginManager::ClassesUpdated);

  BatchDetect(Detections(MixedClassOutput()));

  EXPECT_EQ(classes_updated.count(), 3);
  QStringList names;
  for (const auto& cls : config_.GetClasses())
    names.append(cls.name);
  EXPECT_EQ(names, QStringList({"car", "person", "Class_7", "Unnamed", "bike"}));
  QList<int> ids;
  for (const QByteArray& line : ReadFile("labels/img.meta").split('\n'))
  {
    if (!line.isEmpty())
      ids.append(line.split(' ').first().toInt());
  }
  EXPECT_EQ(ids, QList<int>({ClassId("car"), ClassId("person"), ClassId("Class_7"),
                             ClassId("Unnamed"), ClassId("bike"), ClassId("Class_7"),
                             ClassId("bike")}));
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
      {R"({"success": true})", "no detections array"},
      {R"({"detections": {"class": "leg"}})", "no detections array"},
  };
  for (const auto& c : cases)
  {
    SCOPED_TRACE(c.output.toStdString());
    QSignalSpy done(&manager_, &AIPluginManager::DetectionComplete);
    modals_.Expect();
    AutoDetect(c.output);

    EXPECT_EQ(done.count(), 0);
    ASSERT_EQ(modals_.titles, QStringList{"Plugin Error"});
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
  SKIP_ON_WINDOWS("runs /bin/sh");
  const QByteArray previous = "1 0.5 0.5 0.6 0.6 0.7 0.5\n";
  WriteFile("labels/img.meta", previous);
  UpdatePlugin([](PluginConfig& plugin) { plugin.image_timeout_s = 1; });

  const auto print = [](const QByteArray& output) { return "echo '" + output + "'\n"; };
  const struct
  {
    const char* name;
    QByteArray script;
  } cases[] = {
      {"timed out", print(kOneDetection) + "exec sleep 30\n"},
      {"non-zero exit", print(kOneDetection) + "exit 1\n"},
      {"crash", print(kOneDetection) + "kill -9 $$\n"},
      {"empty output", ""},
      {"malformed", print(R"(log {"detections": [)")},
      {"plugin error", print(R"({"success": false, "error": "CUDA out of memory"})")},
      {"plugin error without message", print(R"({"success": false})")},
      {"no detections array", print(R"({"success": true})")},
      {"empty result with non-zero exit", print(kNoDetections) + "exit 2\n"},
      {"empty result after crash", print(kNoDetections) + "kill -9 $$\n"},
  };
  for (const auto& c : cases)
  {
    SCOPED_TRACE(c.name);
    BatchDetectWithScript(c.script);
    EXPECT_EQ(ReadFile("labels/img.meta"), previous);
    EXPECT_TRUE(WaitForBatchReport().contains("Failed: 1 images"));
  }
  EXPECT_TRUE(config_.GetClasses().isEmpty());
}

// A successful run that finds nothing replaces the detections of an older run.
TEST_F(AIPluginManagerRunnerTest, BatchDetectEmptyResultRemovesPreviousMeta)
{
  const struct
  {
    const char* name;
    const char* output;
  } cases[] = {
      {"no detections", kNoDetections},
      {"no valid detections",
       R"({"success": true, "detections": [{"class": "leg", "points": [[0.1, 0.2]]}]})"},
  };
  for (const auto& c : cases)
  {
    SCOPED_TRACE(c.name);
    WriteFile("labels/img.meta", "1 0.5 0.5 0.6 0.6 0.7 0.5\n");
    BatchDetect(Detections(c.output));
    EXPECT_FALSE(QFile::exists(project_ + "/labels/img.meta"));
  }
  EXPECT_TRUE(config_.GetClasses().isEmpty());
}

// A stale .meta that cannot be removed fails the image instead of counting as done.
// Runs as root too: a directory in place of the .meta cannot be removed as a file.
TEST_F(AIPluginManagerRunnerTest, BatchDetectEmptyResultFailsWhenMetaCannotBeRemoved)
{
  ASSERT_TRUE(QDir().mkpath(project_ + "/labels/img.meta"));
  const QStringList images{"img.png"};
  manager_.SetImageList(&images);

  modals_.Expect({QMessageBox::Yes});
  manager_.RunBatchDetect();
  QSignalSpy status(&manager_, &AIPluginManager::StatusMessage);
  one_shot_->EmitResult(QJsonArray());

  EXPECT_FALSE(manager_.IsBatchRunning());
  EXPECT_TRUE(QFileInfo(project_ + "/labels/img.meta").isDir());
  QStringList messages;
  for (const QList<QVariant>& args : status)
    messages.append(args.first().toString());
  EXPECT_TRUE(messages.join('\n').contains("Failed to remove stale AI detections"))
      << messages.join('\n').toStdString();
  EXPECT_TRUE(messages.join('\n').contains("img.meta")) << messages.join('\n').toStdString();
  const QString report = WaitForBatchReport();
  EXPECT_TRUE(report.contains("Failed: 1 images")) << report.toStdString();
  EXPECT_TRUE(report.contains("Detections found: 0 images")) << report.toStdString();
}

TEST_F(AIPluginManagerRunnerTest, BatchDetectEmptyResultWithoutMetaIsFine)
{
  BatchDetect(QJsonArray());

  EXPECT_TRUE(QDir(project_ + "/labels").isEmpty());
  EXPECT_TRUE(WaitForBatchReport().contains("Failed: 0 images"));
}

TEST_F(AIPluginManagerRunnerTest, BatchDetectResultReplacesPreviousMeta)
{
  WriteFile("labels/img.meta", "1 0.5 0.5 0.6 0.6 0.7 0.5\n");

  BatchDetect(Detections(kOneDetection));

  EXPECT_EQ(ReadFile("labels/img.meta"),
            QByteArray("0 0.100000 0.200000 0.500000 0.200000 0.500000 0.600000\n"));
}

TEST_F(AIPluginManagerRunnerTest, BatchDetectWritesFlatAndPairDetections)
{
  config_.AddClass("car", Qt::red);
  QSignalSpy classes_updated(&manager_, &AIPluginManager::ClassesUpdated);
  BatchDetect(
      Detections(R"({"detections": [)"
                 R"({"class": "leg", "points": [0.1, 0.2, 0.5, 0.2, 0.5, 0.6, 0.7]},)"
                 R"({"class": "car", "points": [[0.1, 0.2], [0.3], [0.5, 0.2], [0.5, 0.6]]},)"
                 R"({"class": "leg", "points": []}]})"));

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
  QSignalSpy progress(&manager_, &AIPluginManager::BatchProgress);

  modals_.Expect({QMessageBox::Yes});
  manager_.RunBatchDetect();
  // Runs in the background: the plugin has not answered yet
  EXPECT_TRUE(manager_.IsBatchRunning());
  ASSERT_EQ(one_shot_->requests.size(), 1);
  EXPECT_EQ(one_shot_->requests.first().image_path, image_path_);
  EXPECT_EQ(one_shot_->requests.first().width, 32);
  EXPECT_EQ(one_shot_->requests.first().height, 24);
  EXPECT_EQ(one_shot_->requests.first().timeout_ms, 30000);
  one_shot_->EmitResult(Detections(kOneDetection));

  EXPECT_FALSE(manager_.IsBatchRunning());
  EXPECT_TRUE(serve_->starts.isEmpty());
  EXPECT_EQ(ReadFile("labels/img.meta"), QByteArray("0 0.100000 0.200000 0.500000 0.200000 0.500000 0.600000\n"));
  EXPECT_EQ(progress.count(), 2);
  // The report follows from the event loop, without a modal box
  const QString report = WaitForBatchReport();
  ASSERT_EQ(modals_.titles, QStringList{"Batch Detection"});
  EXPECT_TRUE(modals_.texts[0].contains("Images to process: 1"));
  EXPECT_TRUE(report.contains("Batch detection complete!")) << report.toStdString();
  EXPECT_TRUE(report.contains("Processed: 1 images"));
  EXPECT_TRUE(report.contains("Detections found: 1 images"));
  EXPECT_TRUE(report.contains("Failed: 0 images"));
  EXPECT_TRUE(report.contains("Skipped (approved): 1 images"));
}

// Over the project the same rule applies: an image the plugin now finds empty
// loses its old .meta, a failed image keeps it.
TEST_F(AIPluginManagerRunnerTest, RunBatchDetectEmptyResultRemovesMetaAndErrorKeepsIt)
{
  const QByteArray previous = "1 0.5 0.5 0.6 0.6 0.7 0.5\n";
  WriteFile("labels/img.meta", previous);
  WriteFile("labels/img2.meta", previous);
  QImage(32, 24, QImage::Format_RGB32).save(project_ + "/images/img2.png", "PNG");
  const QStringList images{"img.png", "img2.png"};
  manager_.SetImageList(&images);

  modals_.Expect({QMessageBox::Yes});
  manager_.RunBatchDetect();
  one_shot_->EmitResult(QJsonArray());
  one_shot_->EmitError("cannot read image");

  EXPECT_FALSE(manager_.IsBatchRunning());
  EXPECT_FALSE(QFile::exists(project_ + "/labels/img.meta"));
  EXPECT_EQ(ReadFile("labels/img2.meta"), previous);
  const QString report = WaitForBatchReport();
  EXPECT_TRUE(report.contains("Detections found: 0 images")) << report.toStdString();
  EXPECT_TRUE(report.contains("Failed: 1 images")) << report.toStdString();
}

// Images that share a label file are left out of the batch and listed in the report
TEST_F(AIPluginManagerRunnerTest, RunBatchDetectSkipsAndReportsSharedLabelFiles)
{
  const QStringList images{"img.png", "x.jpg", "x.png"};
  manager_.SetImageList(&images);
  manager_.SetLabelBlockedImages({"x.jpg", "x.png"});

  modals_.Expect({QMessageBox::Yes});
  manager_.RunBatchDetect();
  ASSERT_EQ(one_shot_->requests.size(), 1);
  EXPECT_EQ(one_shot_->requests.first().image_path, image_path_);
  one_shot_->EmitResult(Detections(kOneDetection));

  const QString report = WaitForBatchReport();
  EXPECT_TRUE(report.contains("Processed: 1 images")) << report.toStdString();
  EXPECT_TRUE(report.contains("Skipped (shared label file): 2 images: x.jpg, x.png"))
      << report.toStdString();
  EXPECT_FALSE(QFile::exists(project_ + "/labels/x.meta"));
}

// The one-shot session builds the same command as single image batch detection.
TEST_F(AIPluginManagerRunnerTest, DefaultOneShotSessionRunsDetectCommand)
{
  SKIP_ON_WINDOWS("runs /bin/sh");
  WriteFile("plugin.sh", QByteArray("echo '") + kOneDetection + "'\n");
  UpdatePlugin(
      [](PluginConfig& plugin)
      {
        plugin.command = "/bin/sh";
        plugin.script_path = "plugin.sh";
      });
  manager_.SetOneShotSession(nullptr);
  const QStringList images{"img.png"};
  manager_.SetImageList(&images);

  modals_.Expect({QMessageBox::Yes});
  manager_.RunBatchDetect();
  ASSERT_TRUE(QTest::qWaitFor([this]() { return !manager_.IsBatchRunning(); }, 60000));

  EXPECT_EQ(ReadFile("labels/img.meta"),
            QByteArray("0 0.100000 0.200000 0.500000 0.200000 0.500000 0.600000\n"));
  EXPECT_TRUE(WaitForBatchReport().contains("Detections found: 1 images"));
  EXPECT_EQ(modals_.titles, QStringList{"Batch Detection"});
}

TEST_F(AIPluginManagerRunnerTest, RunBatchDetectUsesServeModeWithSettingsAndTimeouts)
{
  UpdatePlugin(
      [](PluginConfig& plugin)
      {
        plugin.serve_args = "serve --conf {confidence}";
        plugin.settings["confidence"] = "0.25";
        plugin.startup_timeout_s = 600;
        plugin.image_timeout_s = 7;
      });
  const QStringList images{"img.png"};
  manager_.SetImageList(&images);

  modals_.Expect({QMessageBox::Yes});
  manager_.RunBatchDetect();

  ASSERT_EQ(serve_->starts.size(), 1);
  const PluginServeStart& start = serve_->starts.first();
  EXPECT_EQ(start.program, "python3");
  EXPECT_EQ(start.arguments, QStringList({project_ + "/plugin.py", "serve", "--conf", "0.25"}));
  EXPECT_EQ(start.working_directory, project_);
  EXPECT_EQ(start.startup_timeout_ms, 600000);
  ASSERT_EQ(serve_->requests.size(), 1);
  EXPECT_EQ(serve_->requests.first().timeout_ms, 7000);
  EXPECT_TRUE(one_shot_->requests.isEmpty());
  serve_->EmitResult(Detections(kOneDetection));
  EXPECT_FALSE(manager_.IsBatchRunning());
  EXPECT_TRUE(QFile::exists(project_ + "/labels/img.meta"));
  // The plugin keeps its model loaded for the next run
  EXPECT_EQ(serve_->stop_count, 0);
}

TEST_F(AIPluginManagerRunnerTest, SettingsChangeRestartsServeModeBeforeNextImage)
{
  QImage(32, 24, QImage::Format_RGB32).save(project_ + "/images/img2.png", "PNG");
  UpdatePlugin(
      [](PluginConfig& plugin)
      {
        plugin.serve_args = "serve --conf {confidence}";
        plugin.settings["confidence"] = "0.25";
      });
  const QStringList images{"img.png", "img2.png"};
  manager_.SetImageList(&images);

  modals_.Expect({QMessageBox::Yes});
  manager_.RunBatchDetect();
  UpdatePlugin([](PluginConfig& plugin) { plugin.settings["confidence"] = "0.75"; });
  serve_->EmitResult();

  ASSERT_EQ(serve_->starts.size(), 2);
  EXPECT_EQ(serve_->starts[1].arguments.last(), "0.75");
  ASSERT_EQ(serve_->requests.size(), 2);
  EXPECT_EQ(serve_->requests[1].image_path, project_ + "/images/img2.png");
}

TEST_F(AIPluginManagerRunnerTest, CancelBatchStopsPluginAndKeepsDoneImages)
{
  QImage(32, 24, QImage::Format_RGB32).save(project_ + "/images/img2.png", "PNG");
  const QStringList images{"img.png", "img2.png"};
  manager_.SetImageList(&images);
  QSignalSpy status(&manager_, &AIPluginManager::StatusMessage);

  modals_.Expect({QMessageBox::Yes});
  manager_.RunBatchDetect();
  one_shot_->EmitResult(Detections(kOneDetection));
  manager_.CancelBatch();

  EXPECT_FALSE(manager_.IsBatchRunning());
  EXPECT_EQ(one_shot_->stop_count, 1);
  EXPECT_TRUE(QFile::exists(project_ + "/labels/img.meta"));
  EXPECT_FALSE(QFile::exists(project_ + "/labels/img2.meta"));
  EXPECT_EQ(modals_.titles, QStringList{"Batch Detection"});
  ASSERT_FALSE(status.isEmpty());
  EXPECT_EQ(status.last().first().toString(), "Batch detection cancelled (1 of 2 processed)");
  EXPECT_TRUE(WaitForBatchReport().isEmpty());  // Nothing to report: the window just closes
}

TEST_F(AIPluginManagerRunnerTest, BatchStopsAfterThreeFailedImages)
{
  QStringList images;
  for (int i = 0; i < 5; ++i)
  {
    images.append(QString("img%1.png").arg(i));
  }
  manager_.SetImageList(&images);

  modals_.Expect({QMessageBox::Yes});
  manager_.RunBatchDetect();
  one_shot_->EmitError("cannot read image");
  one_shot_->EmitError("cannot read image");
  one_shot_->EmitError("cannot read image");

  EXPECT_FALSE(manager_.IsBatchRunning());
  EXPECT_EQ(one_shot_->requests.size(), 3);
  const QString report = WaitForBatchReport();
  EXPECT_EQ(modals_.titles, QStringList{"Batch Detection"});
  EXPECT_TRUE(report.contains("Batch detection stopped."));
  EXPECT_TRUE(report.contains("Failed: 3 images"));
  EXPECT_TRUE(report.contains("3 failed images in a row"));
}

TEST_F(AIPluginManagerRunnerTest, SecondBatchWhileRunningIsRefused)
{
  const QStringList images{"img.png"};
  manager_.SetImageList(&images);
  QSignalSpy status(&manager_, &AIPluginManager::StatusMessage);

  modals_.Expect({QMessageBox::Yes});
  manager_.RunBatchDetect();
  manager_.RunBatchDetect();

  EXPECT_EQ(modals_.titles, QStringList{"Batch Detection"});
  EXPECT_EQ(one_shot_->requests.size(), 1);
  EXPECT_EQ(status.last().first().toString(), "Batch detection is already running");
}

// The plugin was disabled while the batch runs: no further image is processed.
TEST_F(AIPluginManagerRunnerTest, BatchStopsWhenPluginIsDisabledDuringBatch)
{
  QImage(32, 24, QImage::Format_RGB32).save(project_ + "/images/img2.png", "PNG");
  const QStringList images{"img.png", "img2.png"};
  manager_.SetImageList(&images);

  modals_.Expect({QMessageBox::Yes});
  manager_.RunBatchDetect();
  UpdatePlugin([](PluginConfig& plugin) { plugin.enabled = false; });
  one_shot_->EmitResult(Detections(kOneDetection));

  EXPECT_FALSE(manager_.IsBatchRunning());
  EXPECT_EQ(one_shot_->requests.size(), 1);
  EXPECT_EQ(one_shot_->stop_count, 1);
  EXPECT_TRUE(WaitForBatchReport().contains("The plugin was disabled"));
}

// Serve Args cleared during a serve batch: the plugin is not started again without them (a
// command the user never approved), the batch stops.
TEST_F(AIPluginManagerRunnerTest, ServeBatchStopsWhenServeArgsAreCleared)
{
  QImage(32, 24, QImage::Format_RGB32).save(project_ + "/images/img2.png", "PNG");
  UpdatePlugin([](PluginConfig& plugin) { plugin.serve_args = "serve"; });
  const QStringList images{"img.png", "img2.png"};
  manager_.SetImageList(&images);

  modals_.Expect({QMessageBox::Yes});
  manager_.RunBatchDetect();
  UpdatePlugin([](PluginConfig& plugin) { plugin.serve_args = " "; });
  serve_->EmitResult();

  EXPECT_FALSE(manager_.IsBatchRunning());
  EXPECT_EQ(serve_->starts.size(), 1);
  EXPECT_EQ(serve_->requests.size(), 1);
  EXPECT_EQ(serve_->stop_count, 1);
  EXPECT_TRUE(one_shot_->requests.isEmpty());
  EXPECT_TRUE(WaitForBatchReport().contains("Serve Args was cleared"));
}

TEST_F(AIPluginManagerRunnerTest, OneShotBatchStopsWhenServeArgsAreSet)
{
  QImage(32, 24, QImage::Format_RGB32).save(project_ + "/images/img2.png", "PNG");
  const QStringList images{"img.png", "img2.png"};
  manager_.SetImageList(&images);

  modals_.Expect({QMessageBox::Yes});
  manager_.RunBatchDetect();
  UpdatePlugin([](PluginConfig& plugin) { plugin.serve_args = "serve"; });
  one_shot_->EmitResult();

  EXPECT_FALSE(manager_.IsBatchRunning());
  EXPECT_EQ(one_shot_->requests.size(), 1);
  EXPECT_TRUE(serve_->starts.isEmpty());
  EXPECT_TRUE(WaitForBatchReport().contains("Serve Args was set"));
}

TEST_F(AIPluginManagerRunnerTest, ServeBatchStopsWhenServeArgsBecomeInvalid)
{
  QImage(32, 24, QImage::Format_RGB32).save(project_ + "/images/img2.png", "PNG");
  UpdatePlugin([](PluginConfig& plugin) { plugin.serve_args = "serve"; });
  const QStringList images{"img.png", "img2.png"};
  manager_.SetImageList(&images);

  modals_.Expect({QMessageBox::Yes});
  manager_.RunBatchDetect();
  UpdatePlugin([](PluginConfig& plugin) { plugin.serve_args = "serve \"--conf"; });
  serve_->EmitResult();

  EXPECT_FALSE(manager_.IsBatchRunning());
  EXPECT_EQ(serve_->starts.size(), 1);
  const QString report = WaitForBatchReport();
  EXPECT_TRUE(report.contains("serve_args")) << report.toStdString();
}

// An image the user approves while the batch runs gets no .meta file and counts as skipped.
TEST_F(AIPluginManagerRunnerTest, BatchSkipsImageApprovedDuringBatch)
{
  QImage(32, 24, QImage::Format_RGB32).save(project_ + "/images/img2.png", "PNG");
  const QStringList images{"img.png", "img2.png"};
  manager_.SetImageList(&images);

  modals_.Expect({QMessageBox::Yes});
  manager_.RunBatchDetect();
  // Approved while the plugin runs on the first image, and before the turn of the second one
  WriteFile("labels/img.txt", "0 0.1 0.1 0.5 0.1 0.5 0.5\n");
  WriteFile("labels/img2.txt", "0 0.1 0.1 0.5 0.1 0.5 0.5\n");
  one_shot_->EmitResult(Detections(kOneDetection));

  EXPECT_FALSE(manager_.IsBatchRunning());
  EXPECT_EQ(one_shot_->requests.size(), 1);
  EXPECT_FALSE(QFile::exists(project_ + "/labels/img.meta"));
  const QString report = WaitForBatchReport();
  EXPECT_TRUE(report.contains("Skipped (approved): 2 images")) << report.toStdString();
  EXPECT_TRUE(report.contains("Failed: 0 images"));
}

TEST_F(AIPluginManagerRunnerTest, LeavingServeModeStopsLoadedServePlugin)
{
  UpdatePlugin([](PluginConfig& plugin) { plugin.serve_args = "serve"; });
  manager_.OnPluginConfigChanged();
  EXPECT_EQ(serve_->stop_count, 0);  // Still serve mode: the plugin stays loaded

  UpdatePlugin([](PluginConfig& plugin) { plugin.serve_args.clear(); });
  manager_.OnPluginConfigChanged();
  EXPECT_EQ(serve_->stop_count, 1);

  UpdatePlugin(
      [](PluginConfig& plugin)
      {
        plugin.serve_args = "serve";
        plugin.enabled = false;
      });
  manager_.OnPluginConfigChanged();
  EXPECT_EQ(serve_->stop_count, 2);
}

// Serve mode left during the last image of a serve batch: the batch finishes without reading
// the settings again, then the loaded plugin is stopped.
TEST_F(AIPluginManagerRunnerTest, ConfigChangeDuringBatchStopsServePluginAtBatchEnd)
{
  UpdatePlugin([](PluginConfig& plugin) { plugin.serve_args = "serve"; });
  const QStringList images{"img.png"};
  manager_.SetImageList(&images);

  modals_.Expect({QMessageBox::Yes});
  manager_.RunBatchDetect();
  UpdatePlugin([](PluginConfig& plugin) { plugin.serve_args.clear(); });
  manager_.OnPluginConfigChanged();
  EXPECT_EQ(serve_->stop_count, 0);  // Not while its request runs
  serve_->EmitResult(Detections(kOneDetection));

  EXPECT_FALSE(manager_.IsBatchRunning());
  EXPECT_TRUE(QFile::exists(project_ + "/labels/img.meta"));
  EXPECT_EQ(serve_->stop_count, 1);
}

// A one-shot batch never reads the serve settings: a loaded serve plugin (e.g. of an earlier
// batch) is stopped when it ends, if the plugin was disabled meanwhile.
TEST_F(AIPluginManagerRunnerTest, PluginDisabledDuringOneShotBatchStopsServePluginAtEnd)
{
  const QStringList images{"img.png"};
  manager_.SetImageList(&images);

  modals_.Expect({QMessageBox::Yes});
  manager_.RunBatchDetect();
  UpdatePlugin([](PluginConfig& plugin) { plugin.enabled = false; });
  manager_.OnPluginConfigChanged();
  EXPECT_EQ(serve_->stop_count, 0);
  one_shot_->EmitResult();

  EXPECT_FALSE(manager_.IsBatchRunning());
  EXPECT_EQ(serve_->stop_count, 1);
}

TEST_F(AIPluginManagerRunnerTest, ProjectChangeCancelsRunningBatch)
{
  const QStringList images{"img.png"};
  manager_.SetImageList(&images);

  modals_.Expect({QMessageBox::Yes});
  manager_.RunBatchDetect();
  manager_.SetProjectDirectory(project_ + "/other");

  EXPECT_FALSE(manager_.IsBatchRunning());
  EXPECT_EQ(one_shot_->stop_count, 1);
  EXPECT_EQ(serve_->stop_count, 1);
  one_shot_->EmitResult(Detections(kOneDetection));
  EXPECT_FALSE(QFile::exists(project_ + "/labels/img.meta"));
}

TEST_F(AIPluginManagerRunnerTest, StopPluginsCancelsBatchAndStopsSessions)
{
  const QStringList images{"img.png"};
  manager_.SetImageList(&images);

  modals_.Expect({QMessageBox::Yes});
  manager_.RunBatchDetect();
  manager_.StopPlugins();

  EXPECT_FALSE(manager_.IsBatchRunning());
  EXPECT_GE(one_shot_->stop_count, 1);
  EXPECT_EQ(serve_->stop_count, 1);
}

// --- Auto-detect in serve mode ------------------------------------------------

TEST_F(AIPluginManagerRunnerTest, AutoDetectUsesServeSessionInBackground)
{
  UpdatePlugin([](PluginConfig& plugin) { plugin.serve_args = "serve"; });
  AttachCanvas();
  QSignalSpy done(&manager_, &AIPluginManager::DetectionComplete);
  QSignalSpy progress(&manager_, &AIPluginManager::BatchProgress);
  QSignalSpy finished(&manager_, &AIPluginManager::BatchFinished);
  QSignalSpy running(&manager_, &AIPluginManager::AutoDetectRunning);
  QSignalSpy status(&manager_, &AIPluginManager::StatusMessage);

  manager_.RunAutoDetect(image_path_);
  EXPECT_TRUE(manager_.IsBatchRunning());
  EXPECT_TRUE(manager_.IsAutoDetectRunning());
  ASSERT_EQ(running.count(), 1);
  EXPECT_TRUE(running.first().first().toBool());
  ASSERT_EQ(serve_->requests.size(), 1);
  EXPECT_EQ(serve_->requests.first().image_path, image_path_);
  serve_->EmitResult(Detections(kOneDetection));
  EXPECT_FALSE(manager_.IsAutoDetectRunning());
  ASSERT_EQ(running.count(), 2);
  EXPECT_FALSE(running.last().first().toBool());
  ASSERT_TRUE(QTest::qWaitFor([&]() { return done.count() == 1; }, 60000));

  EXPECT_TRUE(runner_->requests.isEmpty());
  EXPECT_EQ(annotations_.GetSegments().size(), 1u);
  // The result arrives while the user may be drawing: a status message, no modal box
  EXPECT_TRUE(modals_.titles.isEmpty());
  EXPECT_EQ(status.last().first().toString(), "Plugin detected 1 objects");
  EXPECT_EQ(progress.count(), 0);
  EXPECT_EQ(finished.count(), 0);
  // The model stays loaded: the next auto-detect needs no start
  manager_.RunAutoDetect(image_path_);
  EXPECT_EQ(serve_->starts.size(), 1);
  EXPECT_EQ(serve_->requests.size(), 2);
}

TEST_F(AIPluginManagerRunnerTest, AutoDetectServeDropsResultForChangedImage)
{
  UpdatePlugin([](PluginConfig& plugin) { plugin.serve_args = "serve"; });
  AttachCanvas();

  QSignalSpy status(&manager_, &AIPluginManager::StatusMessage);

  manager_.RunAutoDetect(image_path_);
  ShowOtherImage();
  serve_->EmitResult(Detections(kOneDetection));
  ASSERT_TRUE(QTest::qWaitFor(
      [&]() { return status.last().first().toString().contains("image changed"); }, 60000));

  // A status message, no modal box
  EXPECT_TRUE(annotations_.GetSegments().empty());
}

// The image also changes after the result arrived but before the detections are applied.
TEST_F(AIPluginManagerRunnerTest, AutoDetectServeDropsResultWhenImageChangesBeforeApplying)
{
  UpdatePlugin([](PluginConfig& plugin) { plugin.serve_args = "serve"; });
  AttachCanvas();
  QSignalSpy status(&manager_, &AIPluginManager::StatusMessage);

  manager_.RunAutoDetect(image_path_);
  serve_->EmitResult(Detections(kOneDetection));
  ShowOtherImage();
  ASSERT_TRUE(QTest::qWaitFor(
      [&]() { return status.last().first().toString().contains("image changed"); }, 60000));

  EXPECT_TRUE(annotations_.GetSegments().empty());
}

TEST_F(AIPluginManagerRunnerTest, AutoDetectServeStartFailureShowsReason)
{
  UpdatePlugin([](PluginConfig& plugin) { plugin.serve_args = "serve"; });
  AttachCanvas();
  serve_->auto_ready = false;

  manager_.RunAutoDetect(image_path_);
  serve_->EmitFailed("Plugin was not ready within 120 s");
  ASSERT_TRUE(QTest::qWaitFor([]() { return NonModalBox("Plugin Error") != nullptr; }, 60000));

  // Neither modal nor taking the focus: the next click or Enter still reaches the canvas
  QMessageBox* box = NonModalBox("Plugin Error");
  EXPECT_FALSE(manager_.IsBatchRunning());
  EXPECT_FALSE(box->isModal());
  EXPECT_TRUE(box->testAttribute(Qt::WA_ShowWithoutActivating));
  EXPECT_EQ(box->text(), "Plugin failed to start: Plugin was not ready within 120 s");
  EXPECT_TRUE(modals_.titles.isEmpty());
  box->close();
}

// Reloading the same image (e.g. another display mode) gives a new pixmap but keeps the result.
TEST_F(AIPluginManagerRunnerTest, AutoDetectServeKeepsResultWhenSameImageIsReloaded)
{
  UpdatePlugin([](PluginConfig& plugin) { plugin.serve_args = "serve"; });
  AttachCanvas();
  QSignalSpy done(&manager_, &AIPluginManager::DetectionComplete);

  manager_.RunAutoDetect(image_path_);
  canvas_.setPixmap(QPixmap::fromImage(QImage(image_path_)));
  serve_->EmitResult(Detections(kOneDetection));
  ASSERT_TRUE(QTest::qWaitFor([&]() { return done.count() == 1; }, 60000));

  EXPECT_EQ(annotations_.GetSegments().size(), 1u);
}

TEST_F(AIPluginManagerRunnerTest, AutoDetectServeCancelSaysSoAndEndsIndicator)
{
  UpdatePlugin([](PluginConfig& plugin) { plugin.serve_args = "serve"; });
  AttachCanvas();
  QSignalSpy running(&manager_, &AIPluginManager::AutoDetectRunning);
  QSignalSpy status(&manager_, &AIPluginManager::StatusMessage);

  manager_.RunAutoDetect(image_path_);
  manager_.CancelBatch();

  EXPECT_FALSE(manager_.IsAutoDetectRunning());
  ASSERT_EQ(running.count(), 2);
  EXPECT_FALSE(running.last().first().toBool());
  EXPECT_EQ(status.last().first().toString(), "Auto-detect cancelled");
}

// While a serve auto-detect runs, neither another auto-detect nor a batch starts; the message says
// which one is running.
TEST_F(AIPluginManagerRunnerTest, DetectionWhileAutoDetectRunsIsRefused)
{
  UpdatePlugin([](PluginConfig& plugin) { plugin.serve_args = "serve"; });
  AttachCanvas();
  const QStringList images{"img.png"};
  manager_.SetImageList(&images);
  QSignalSpy status(&manager_, &AIPluginManager::StatusMessage);

  manager_.RunAutoDetect(image_path_);
  manager_.RunAutoDetect(image_path_);
  EXPECT_EQ(status.last().first().toString(), "Auto-detect is already running");
  manager_.RunBatchDetect();
  EXPECT_TRUE(status.last().first().toString().startsWith("Auto-detect is running"));

  EXPECT_EQ(serve_->requests.size(), 1);
}

// --- Click to Mask ------------------------------------------------------------

class PluginPromptTest : public AIPluginManagerRunnerTest
{
 protected:
  void SetUp() override
  {
    AIPluginManagerRunnerTest::SetUp();
    UpdatePlugin([](PluginConfig& plugin) { plugin.serve_args = "serve"; });
    AttachCanvas();
    serve_->supports_prompts = true;
  }
  static QJsonObject Prompt(double x) { return {{"points", QJsonArray{QJsonArray{x, 0.5, 1}}}}; }
  void Segment(double x, int sequence) { manager_.SegmentPrompt(image_path_, Prompt(x), sequence); }

  QSignalSpy results_{&manager_, &AIPluginManager::PromptResult};
  QSignalSpy unavailable_{&manager_, &AIPluginManager::PromptsUnavailable};
  QSignalSpy status_{&manager_, &AIPluginManager::StatusMessage};
};

TEST_F(PluginPromptTest, AnswersWithTheOutlineOfTheFirstDetection)
{
  QSignalSpy progress(&manager_, &AIPluginManager::BatchProgress);
  EXPECT_TRUE(manager_.EnsurePromptsPossible());
  Segment(0.25, 7);
  EXPECT_TRUE(manager_.IsPromptRunning());
  ASSERT_EQ(serve_->requests.size(), 1);
  EXPECT_EQ(serve_->requests[0].prompt, Prompt(0.25));
  serve_->EmitResult(Detections(kOneDetection));
  EXPECT_FALSE(manager_.IsPromptRunning());
  ASSERT_EQ(results_.count(), 1);
  EXPECT_EQ(results_[0][0].toInt(), 7);
  EXPECT_GE(results_[0][1].value<QVector<QPointF>>().size(), 3);

  Segment(0.5, 8);
  serve_->EmitResult();
  ASSERT_EQ(results_.count(), 2);
  EXPECT_TRUE(results_[1][1].value<QVector<QPointF>>().isEmpty());
  EXPECT_TRUE(status_.last()[0].toString().contains("no object"));
  Segment(0.5, 9);
  serve_->EmitError("cannot read image");
  EXPECT_EQ(results_.count(), 3);
  EXPECT_TRUE(status_.last()[0].toString().contains("cannot read image"));

  // Nothing is added or saved: that is up to the user
  EXPECT_TRUE(annotations_.GetSegments().empty());
  EXPECT_TRUE(QDir(project_ + "/labels").isEmpty());
  EXPECT_EQ(progress.count() + batch_finished_->count() + unavailable_.count(), 0);
  EXPECT_EQ(serve_->starts.size(), 1);
}

TEST_F(PluginPromptTest, OnlyTheLatestWaitingPromptRuns)
{
  Segment(0.1, 1);
  Segment(0.2, 2);
  Segment(0.3, 3);
  EXPECT_EQ(serve_->requests.size(), 1);
  manager_.RunAutoDetect(image_path_);
  EXPECT_TRUE(status_.last()[0].toString().contains("mask"));
  serve_->EmitResult();
  ASSERT_TRUE(QTest::qWaitFor([&]() { return serve_->requests.size() == 2; }, 60000));
  EXPECT_EQ(serve_->requests[1].prompt, Prompt(0.3));
  serve_->EmitResult();
  EXPECT_EQ(results_.last()[0].toInt(), 3);

  // A cancelled one is over without a further request
  Segment(0.4, 4);
  Segment(0.5, 5);
  manager_.StopPlugins();
  QTest::qWait(1);
  EXPECT_FALSE(manager_.IsPromptRunning());
  EXPECT_EQ(serve_->requests.size(), 3);
}

TEST_F(PluginPromptTest, WaitsForARunningDetection)
{
  manager_.RunAutoDetect(image_path_);
  Segment(0.1, 1);
  EXPECT_FALSE(manager_.IsPromptRunning());
  EXPECT_EQ(serve_->requests.size(), 1);
  ASSERT_EQ(results_.count(), 1);
  EXPECT_TRUE(status_.last()[0].toString().contains("Detection is running"));
}

TEST_F(PluginPromptTest, SaysWhyItCannotWork)
{
  serve_->supports_prompts = false;
  Segment(0.1, 1);
  EXPECT_EQ(unavailable_.count(), 1);
  ASSERT_TRUE(QTest::qWaitFor([]() { return NonModalBox("Click to Mask") != nullptr; }, 60000));
  QMessageBox* box = NonModalBox("Click to Mask");
  EXPECT_EQ(box->text(), BatchDetectController::kNoPrompts);
  box->close();

  modals_.Expect();
  UpdatePlugin([](PluginConfig& plugin) { plugin.serve_args = " "; });
  EXPECT_FALSE(manager_.EnsurePromptsPossible());
  UpdatePlugin([](PluginConfig& plugin) { plugin.enabled = false; });
  EXPECT_FALSE(manager_.EnsurePromptsPossible());
  EXPECT_EQ(modals_.titles, QStringList({"Click to Mask", "Plugin Not Available"}));
}

TEST_F(AIPluginManagerRunnerTest, ProjectChangeStopsServePlugin)
{
  manager_.SetProjectDirectory(project_ + "/other");

  EXPECT_EQ(serve_->stop_count, 1);
}

// --- Training (stops before the training process is started) -----------------

TEST_F(AIPluginManagerRunnerTest, RunTrainModelChecksPreconditions)
{
  modals_.Expect();
  UpdatePlugin([&](PluginConfig& plugin) { plugin.script_path = project_ + "/plugin.py"; });
  manager_.SetProjectDirectory(QString());
  manager_.RunTrainModel();
  UpdatePlugin(
      [](PluginConfig& plugin)
      {
        plugin.script_path.clear();
        plugin.command.clear();
      });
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
  // Caches are removed right before a training starts; none started here
  EXPECT_TRUE(QFile::exists(project_ + "/train.cache"));
  EXPECT_TRUE(ReadFile("data.yaml").contains("names:\n  0: \"leg\"\n"));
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

// Train rescans the project: the split files list the labeled images on disk only and
// the assignment of a deleted image is dropped.
TEST_F(AIPluginManagerRunnerTest, RunTrainModelListsExistingLabeledImagesOnly)
{
  config_.GetSplitConfig().enabled = true;
  config_.GetSplitConfig().target_train_ratio = 1.0;
  config_.SetImageSplit("deleted.png", "train");
  WriteFile("labels/img.txt", "0 0.1 0.1 0.5 0.1 0.5 0.5\n");
  WriteFile("images/unlabeled.png", "x");
  UpdatePlugin([](PluginConfig& plugin) { plugin.train_args = "\"{data_yaml}"; });

  modals_.Expect();
  manager_.RunTrainModel();

  EXPECT_EQ(modals_.titles, QStringList{"Plugin Error"});  // stops before the process starts
  EXPECT_EQ(ReadFile("splits/train.txt"), (image_path_ + "\n").toUtf8());
  EXPECT_EQ(config_.GetImageFiles(), QStringList{"img.png"});
}

// With splits disabled, every labeled image goes to train.txt and val/test are empty;
// data.yaml validates on train.txt and has no test entry.
TEST_F(AIPluginManagerRunnerTest, RunTrainModelWithoutSplitsWritesAllToTrain)
{
  config_.SetImageSplit("img.png", "test");  // left from an earlier configuration
  WriteFile("labels/img.txt", "0 0.1 0.1 0.5 0.1 0.5 0.5\n");

  modals_.Expect({QMessageBox::Cancel});
  manager_.RunTrainModel();

  EXPECT_EQ(modals_.titles, QStringList{"Start Training"});
  EXPECT_EQ(ReadFile("splits/train.txt"), (image_path_ + "\n").toUtf8());
  EXPECT_TRUE(QFile::exists(project_ + "/splits/val.txt"));
  EXPECT_TRUE(ReadFile("splits/val.txt").isEmpty());
  EXPECT_TRUE(ReadFile("splits/test.txt").isEmpty());
  const QByteArray yaml = ReadFile("data.yaml");
  EXPECT_TRUE(yaml.contains("train: splits/train.txt\n"));
  EXPECT_TRUE(yaml.contains("\nval: splits/train.txt"));
  EXPECT_FALSE(yaml.contains("val.txt"));
  EXPECT_FALSE(yaml.contains("test:"));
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

TEST_F(AIPluginManagerRunnerTest, IsPluginAvailableNeedsExistingScriptOrCommand)
{
  EXPECT_TRUE(manager_.IsPluginAvailable());  // relative script in the project
  EXPECT_TRUE(manager_.PluginUnavailableReason().isEmpty());

  // An absolute script outside the project is not resolved against it
  QTemporaryDir other;
  ASSERT_TRUE(other.isValid());
  const QString outside = QDir(other.path()).absoluteFilePath("outside.py");
  QFile outside_file(outside);
  ASSERT_TRUE(outside_file.open(QIODevice::WriteOnly));
  outside_file.close();
  ASSERT_FALSE(QDir::isRelativePath(outside));
  UpdatePlugin([&](PluginConfig& plugin) { plugin.script_path = outside; });
  EXPECT_TRUE(manager_.IsPluginAvailable());

  UpdatePlugin([](PluginConfig& plugin) { plugin.script_path = "missing.py"; });
  EXPECT_FALSE(manager_.IsPluginAvailable());
  EXPECT_TRUE(manager_.PluginUnavailableReason().contains("script not found"));
  EXPECT_TRUE(manager_.PluginUnavailableReason().contains("missing.py"));

  // No script: the command runs the plugin itself (binary, docker run, ...)
  UpdatePlugin([](PluginConfig& plugin) { plugin.script_path.clear(); });
  EXPECT_TRUE(manager_.IsPluginAvailable());
  UpdatePlugin(
      [](PluginConfig& plugin)
      {
        plugin.command = "  ";
        plugin.interpreter = "/opt/env/bin/python";
      });
  EXPECT_TRUE(manager_.IsPluginAvailable());
  UpdatePlugin([](PluginConfig& plugin) { plugin.interpreter.clear(); });
  EXPECT_FALSE(manager_.IsPluginAvailable());
  EXPECT_TRUE(manager_.PluginUnavailableReason().contains("No plugin command"));

  // An existing script still needs a command or interpreter to run it
  UpdatePlugin([](PluginConfig& plugin) { plugin.script_path = "plugin.py"; });
  ASSERT_TRUE(QFileInfo(project_ + "/plugin.py").isFile());
  EXPECT_FALSE(manager_.IsPluginAvailable());
  EXPECT_TRUE(manager_.PluginUnavailableReason().contains("No plugin command"));
  EXPECT_FALSE(plugincommand::Build(config_.GetPluginConfig(), "", {}, project_).IsValid());

  UpdatePlugin(
      [](PluginConfig& plugin)
      {
        plugin.command = "python3";
        plugin.script_path = "plugin.py";
        plugin.enabled = false;
      });
  EXPECT_FALSE(manager_.IsPluginAvailable());
  EXPECT_TRUE(manager_.PluginUnavailableReason().contains("disabled"));

  AIPluginManager unconfigured;
  EXPECT_FALSE(unconfigured.IsPluginAvailable());
}

TEST_F(AIPluginManagerRunnerTest, AutoDetectWithoutCommandExplainsWhy)
{
  UpdatePlugin(
      [](PluginConfig& plugin)
      {
        plugin.command.clear();
        plugin.script_path.clear();
      });
  modals_.Expect();
  manager_.RunAutoDetect(image_path_);
  EXPECT_TRUE(runner_->requests.isEmpty());
  ASSERT_EQ(modals_.texts.size(), 1);
  EXPECT_TRUE(modals_.texts.first().contains("No plugin command or interpreter is configured"));
}
