#include "oneshotpluginsession.h"

#include <gtest/gtest.h>
#include <signal.h>

#include <QFile>
#include <QStringList>
#include <QTemporaryDir>
#include <QTest>

#include <cerrno>
#include <memory>

// OneShotPluginSession against /bin/sh (POSIX) and ParseOneShotOutput. Waits
// have generous upper bounds only.

namespace
{

constexpr int kWaitLimitMs = 60000;

QStringList g_qt_warnings;

void RecordQtWarning(QtMsgType type, const QMessageLogContext&, const QString& message)
{
  if (type != QtDebugMsg && type != QtInfoMsg)
  {
    g_qt_warnings.append(message);
  }
}

class OneShotPluginSessionTest : public ::testing::Test
{
 protected:
  void SetUp() override
  {
    ASSERT_TRUE(dir_.isValid());
    session_ = std::make_unique<OneShotPluginSession>(
        [this](const QString& image_path, PluginRunRequest* request, QString* error)
        {
          built_for_.append(image_path);
          if (script_.isEmpty())
          {
            *error = "unbalanced quote in detect_args";
            return false;
          }
          request->program = program_;
          request->arguments = {"-c", script_, "plugin", image_path};
          request->working_directory = dir_.path();
          return true;
        });
    QObject::connect(session_.get(), &IPluginServeSession::Ready, [this]() { ++ready_count_; });
    QObject::connect(session_.get(), &IPluginServeSession::Result,
                     [this](const PluginServeResult& result) { results_.append(result); });
    QObject::connect(session_.get(), &IPluginServeSession::Failed,
                     [this](const QString& reason) { failures_.append(reason); });
  }

  void StartAndWaitReady()
  {
    session_->Start(PluginServeStart());
    ASSERT_TRUE(QTest::qWaitFor([this]() { return ready_count_ > 0; }, kWaitLimitMs));
  }

  // Runs one request with `script` (argument $1 is the image) and waits for its result.
  PluginServeResult RunOne(const QString& script, int timeout_ms = kWaitLimitMs)
  {
    script_ = script;
    const QString id = session_->Detect("img.png", 1, 1, timeout_ms);
    EXPECT_FALSE(id.isEmpty());
    // Never answered from within Detect
    EXPECT_TRUE(results_.isEmpty());
    EXPECT_TRUE(QTest::qWaitFor([this]() { return !results_.isEmpty(); }, kWaitLimitMs));
    if (results_.isEmpty())
      return {};
    EXPECT_EQ(results_.first().id, id);
    return results_.takeFirst();
  }

  QTemporaryDir dir_;
  QString program_ = "/bin/sh";
  QString script_;
  QStringList built_for_;
  std::unique_ptr<OneShotPluginSession> session_;
  int ready_count_ = 0;
  QList<PluginServeResult> results_;
  QStringList failures_;
};

}  // namespace

TEST_F(OneShotPluginSessionTest, RunsPluginPerRequest)
{
  EXPECT_TRUE(session_->Detect("img.png", 1, 1, kWaitLimitMs).isEmpty());
  StartAndWaitReady();

  const PluginServeResult first =
      RunOne(R"(echo "loading $1"; echo '{"success": true, "detections": [{"class": "leg"}]}')");
  const PluginServeResult second = RunOne(R"(echo '{"detections": []}')");

  EXPECT_TRUE(first.success) << first.error.toStdString();
  ASSERT_EQ(first.detections.size(), 1);
  EXPECT_TRUE(second.success);
  EXPECT_TRUE(second.detections.isEmpty());
  EXPECT_EQ(built_for_, QStringList({"img.png", "img.png"}));
  EXPECT_EQ(session_->GetState(), IPluginServeSession::State::kReady);
  EXPECT_TRUE(failures_.isEmpty());
}

TEST_F(OneShotPluginSessionTest, PluginErrorsAreFailedResults)
{
  StartAndWaitReady();

  EXPECT_EQ(RunOne(R"(echo '{"success": false, "error": "CUDA out of memory"}')").error,
            "CUDA out of memory");
  EXPECT_EQ(RunOne(R"(echo '{"status": "error", "message": "Model not found"}')").error,
            "Model not found");
  const PluginServeResult exit_code = RunOne("echo 'Traceback' >&2; exit 3");
  EXPECT_FALSE(exit_code.success);
  EXPECT_EQ(exit_code.error,
            "Plugin exited with error code 3\n\nPlugin stderr (last lines):\nTraceback");
  // An error object wins over the exit code
  EXPECT_EQ(RunOne(R"(echo '{"success": false, "error": "no weights"}'; exit 1)").error,
            "no weights");
  EXPECT_EQ(RunOne("kill -KILL $$").error, "Plugin crashed");
  EXPECT_EQ(session_->GetState(), IPluginServeSession::State::kReady);
  EXPECT_TRUE(failures_.isEmpty());
}

// Warnings on stderr, also with braces, do not reach the parser.
TEST_F(OneShotPluginSessionTest, ParsesStdoutOnlyWithWarningsOnStderr)
{
  StartAndWaitReady();

  const PluginServeResult result = RunOne(
      R"(echo 'UserWarning: {"detections": "deprecated"}' >&2; )"
      R"(echo '{"detections": [{"class": "leg"}]}'; echo 'Exception ignored in {' >&2)");

  EXPECT_TRUE(result.success) << result.error.toStdString();
  EXPECT_EQ(result.detections.size(), 1);
}

TEST_F(OneShotPluginSessionTest, CommandAndStartErrorsAreFailedResults)
{
  StartAndWaitReady();

  const PluginServeResult not_built = RunOne(QString());
  program_ = dir_.filePath("no-such-interpreter");
  const PluginServeResult not_started = RunOne("true");

  EXPECT_EQ(not_built.error, "unbalanced quote in detect_args");
  EXPECT_TRUE(not_started.error.startsWith("Failed to start plugin"))
      << not_started.error.toStdString();
}

// The plugin sleeps far longer than the timeout; only the outcome is checked.
TEST_F(OneShotPluginSessionTest, TimeoutKillsPlugin)
{
  StartAndWaitReady();
  const QString pid_file = dir_.filePath("pid");

  const PluginServeResult result = RunOne("echo $$ > \"" + pid_file + "\"; exec sleep 3600", 1000);

  EXPECT_EQ(result.error, "Plugin did not respond within 1 s");
  QFile file(pid_file);
  ASSERT_TRUE(file.open(QIODevice::ReadOnly));
  const pid_t pid = static_cast<pid_t>(file.readAll().trimmed().toLongLong());
  ASSERT_GT(pid, 0);
  EXPECT_TRUE(QTest::qWaitFor(
      [pid]()
      {
        errno = 0;
        return kill(pid, 0) == -1 && errno == ESRCH;
      },
      kWaitLimitMs));
}

TEST_F(OneShotPluginSessionTest, StopKillsRunningPluginWithoutResult)
{
  StartAndWaitReady();
  const QString pid_file = dir_.filePath("pid");
  script_ = "echo $$ > \"" + pid_file + "\"; exec sleep 3600";
  session_->Detect("img.png", 1, 1, kWaitLimitMs);
  ASSERT_TRUE(QTest::qWaitFor(
      [&]()
      {
        QFile file(pid_file);
        return file.open(QIODevice::ReadOnly) && !file.readAll().trimmed().isEmpty();
      },
      kWaitLimitMs));
  session_->Stop();

  QFile file(pid_file);
  ASSERT_TRUE(file.open(QIODevice::ReadOnly));
  const pid_t pid = static_cast<pid_t>(file.readAll().trimmed().toLongLong());
  EXPECT_TRUE(QTest::qWaitFor(
      [pid]()
      {
        errno = 0;
        return kill(pid, 0) == -1 && errno == ESRCH;
      },
      kWaitLimitMs));
  EXPECT_EQ(session_->GetState(), IPluginServeSession::State::kStopped);
  QTest::qWait(10);
  EXPECT_TRUE(results_.isEmpty());
}

// The destructor also reaps a plugin that Stop() killed and that has not finished yet, without
// leaving the QProcess to warn that it is destroyed while running.
TEST_F(OneShotPluginSessionTest, DestroyAfterStopReapsKilledPlugin)
{
  StartAndWaitReady();
  const QString pid_file = dir_.filePath("pid");
  script_ = "echo $$ > \"" + pid_file + "\"; exec sleep 3600";
  session_->Detect("img.png", 1, 1, kWaitLimitMs);
  ASSERT_TRUE(QTest::qWaitFor(
      [&]()
      {
        QFile file(pid_file);
        return file.open(QIODevice::ReadOnly) && !file.readAll().trimmed().isEmpty();
      },
      kWaitLimitMs));
  QFile file(pid_file);
  ASSERT_TRUE(file.open(QIODevice::ReadOnly));
  const pid_t pid = static_cast<pid_t>(file.readAll().trimmed().toLongLong());

  g_qt_warnings.clear();
  const QtMessageHandler previous = qInstallMessageHandler(RecordQtWarning);
  session_->Stop();
  session_.reset();
  qInstallMessageHandler(previous);

  errno = 0;
  EXPECT_TRUE(kill(pid, 0) == -1 && errno == ESRCH);
  EXPECT_TRUE(g_qt_warnings.isEmpty()) << g_qt_warnings.join('\n').toStdString();
}

TEST(ParseOneShotOutputTest, AcceptsJsonAfterLogLines)
{
  const PluginServeResult result =
      ParseOneShotOutput(R"(Loading model... {"detections": [{"class": "leg"}]})");

  EXPECT_TRUE(result.success);
  EXPECT_EQ(result.detections.size(), 1);
}

TEST(ParseOneShotOutputTest, RejectsInvalidOutput)
{
  EXPECT_EQ(ParseOneShotOutput("no json").error, "Plugin did not return valid JSON output");
  EXPECT_EQ(ParseOneShotOutput(R"({"success": true})").error,
            "Plugin output has no detections array");
  EXPECT_EQ(ParseOneShotOutput(R"({"success": false})").error, "Plugin reported an error");
}

TEST(ParseOneShotOutputTest, SkipsLogLinesAfterJson)
{
  const PluginServeResult result = ParseOneShotOutput(
      "Loading model\n{\"detections\": [{\"class\": \"leg\"}]}\nCleaning up {cache}\nDone\n");

  EXPECT_TRUE(result.success) << result.error.toStdString();
  EXPECT_EQ(result.detections.size(), 1);
}

TEST(ParseOneShotOutputTest, SkipsBracesInLogLinesBeforeJson)
{
  const PluginServeResult result = ParseOneShotOutput(
      "config {'conf': 0.5}\n{\"step\": 1}\n"
      "{\n  \"detections\": [\n    {\"class\": \"leg\"},\n    {\"class\": \"arm\"}\n  ]\n}\n"
      "bye\n");

  EXPECT_TRUE(result.success) << result.error.toStdString();
  EXPECT_EQ(result.detections.size(), 2);
}

TEST(ParseOneShotOutputTest, RejectsEmptyOutputAndNonObjectRoot)
{
  EXPECT_EQ(ParseOneShotOutput("").error, "Plugin did not return valid JSON output");
  EXPECT_EQ(ParseOneShotOutput(R"([{"detections": []}])").error,
            "Plugin did not return valid JSON output");
  EXPECT_EQ(ParseOneShotOutput("{}").error, "Plugin output has no detections array");
}

TEST(InterpretOneShotRunTest, PluginErrorWithExitZeroGivesItsMessageAndStderrTail)
{
  PluginRunResult run;
  run.started = true;
  run.output = R"({"success": false, "error": "Weights not found: m.pth"})";
  run.standard_error = "Traceback\nFileNotFoundError: m.pth\n";

  const PluginServeResult result = InterpretOneShotRun(run);

  EXPECT_FALSE(result.success);
  EXPECT_EQ(result.error,
            "Weights not found: m.pth\n\nPlugin stderr (last lines):\n"
            "Traceback\nFileNotFoundError: m.pth");
}

TEST(InterpretOneShotRunTest, SuccessIgnoresStderr)
{
  PluginRunResult run;
  run.started = true;
  run.output = R"({"status": "success", "detections": [{"class": "leg"}]} trailing)";
  run.standard_error = "warning\n";

  const PluginServeResult result = InterpretOneShotRun(run);

  EXPECT_TRUE(result.success) << result.error.toStdString();
  EXPECT_TRUE(result.error.isEmpty());
  EXPECT_EQ(result.detections.size(), 1);
}

// Without an error object the exit code is the error, even when stdout has detections.
TEST(InterpretOneShotRunTest, NonZeroExitWithoutErrorObjectQuotesStdout)
{
  PluginRunResult run;
  run.started = true;
  run.exit_code = 2;
  run.output = R"({"detections": []})";

  EXPECT_EQ(InterpretOneShotRun(run).error,
            "Plugin exited with error code 2\n\nPlugin output (last lines):\n"
            R"({"detections": []})");
  run.exit_status = QProcess::CrashExit;
  EXPECT_EQ(InterpretOneShotRun(run).error, "Plugin crashed");
}

TEST(PluginStderrTailTest, KeepsLastTwentyLinesAndTwoThousandChars)
{
  QByteArray many;
  for (int i = 1; i <= 30; ++i)
  {
    many += "line " + QByteArray::number(i) + "\n";
  }
  const QStringList lines = PluginStderrTail(many).split('\n');
  ASSERT_EQ(lines.size(), 20);
  EXPECT_EQ(lines.first(), "line 11");
  EXPECT_EQ(lines.last(), "line 30");

  const QString tail = PluginStderrTail(QByteArray(5000, 'x') + "END");
  EXPECT_EQ(tail.size(), 2000);
  EXPECT_TRUE(tail.endsWith("END"));
  EXPECT_TRUE(PluginStderrTail("  \n").isEmpty());
}

// A request started after Stop() and Start() gets exactly one result, its own, while the killed
// process of the abandoned one is still finishing.
TEST_F(OneShotPluginSessionTest, RestartWhileKilledPluginFinishesGivesOneResult)
{
  StartAndWaitReady();
  script_ = R"(trap 'echo "{\"detections\": [1]}"; exit 0' TERM; sleep 3600 & wait)";
  const QString abandoned = session_->Detect("img.png", 1, 1, kWaitLimitMs);
  ASSERT_FALSE(abandoned.isEmpty());
  session_->Stop();
  session_->Start(PluginServeStart());
  ASSERT_TRUE(QTest::qWaitFor([this]() { return ready_count_ > 1; }, kWaitLimitMs));

  script_ = R"(echo '{"detections": []}')";
  const QString id = session_->Detect("img.png", 1, 1, kWaitLimitMs);
  ASSERT_TRUE(QTest::qWaitFor([this]() { return !results_.isEmpty(); }, kWaitLimitMs));
  QTest::qWait(100);

  ASSERT_EQ(results_.size(), 1);
  EXPECT_EQ(results_[0].id, id);
  EXPECT_NE(id, abandoned);
  EXPECT_TRUE(results_[0].success);
  EXPECT_TRUE(failures_.isEmpty());
}
