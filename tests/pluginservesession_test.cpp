#include "pluginservesession.h"

#include <gtest/gtest.h>

#include <QFile>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

#include "processgone.h"

// QProcessPluginServeSession against the fake serve plugin built with the
// tests (tests/plugins/fake_serve_plugin.cpp). Waits have generous upper
// bounds only; timeouts under test are far shorter than the fake's sleeps.

namespace
{

// Upper bound for any wait; a passing test never gets near it.
constexpr int kWaitLimitMs = 60000;
// Timeouts under test: the fake sleeps for an hour, so they always expire.
constexpr int kShortTimeoutMs = 300;

class SessionProbe
{
 public:
  explicit SessionProbe(IPluginServeSession* session)
  {
    QObject::connect(session, &IPluginServeSession::Ready,
                     [this](const QString& name, const QStringList& classes)
                     {
                       ++ready_count;
                       ready_name = name;
                       ready_classes = classes;
                     });
    QObject::connect(session, &IPluginServeSession::Result,
                     [this](const PluginServeResult& result) { results.append(result); });
    QObject::connect(session, &IPluginServeSession::Failed,
                     [this](const QString& reason) { failures.append(reason); });
    QObject::connect(session, &IPluginServeSession::Warning,
                     [this](const QString& message) { warnings.append(message); });
    QObject::connect(session, &IPluginServeSession::LogLine,
                     [this](const QString& line) { log_lines.append(line); });
  }

  int ready_count = 0;
  QString ready_name;
  QStringList ready_classes;
  QList<PluginServeResult> results;
  QStringList failures;
  QStringList warnings;
  QStringList log_lines;
};

class PluginServeSessionTest : public ::testing::Test
{
 protected:
  void SetUp() override
  {
    ASSERT_TRUE(dir_.isValid());
    state_file_ = dir_.filePath("state.txt");
    session_ = std::make_unique<QProcessPluginServeSession>();
    probe_ = std::make_unique<SessionProbe>(session_.get());
  }

  PluginServeStart FakeStart(const QString& mode, int startup_timeout_ms = kWaitLimitMs) const
  {
    PluginServeStart start;
    start.program = FAKE_SERVE_PLUGIN;
    start.arguments = {mode, state_file_};
    start.startup_timeout_ms = startup_timeout_ms;
    return start;
  }

  bool StartAndWaitReady(const QString& mode)
  {
    const int before = probe_->ready_count;
    session_->Start(FakeStart(mode));
    return QTest::qWaitFor([&]() { return probe_->ready_count > before; }, kWaitLimitMs);
  }

  bool WaitForResults(qsizetype count)
  {
    return QTest::qWaitFor([&]() { return probe_->results.size() >= count; }, kWaitLimitMs);
  }

  bool WaitForFailure()
  {
    return QTest::qWaitFor([this]() { return !probe_->failures.isEmpty(); }, kWaitLimitMs);
  }

  QStringList StateLines() const
  {
    QFile file(state_file_);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
      return {};
    return QString::fromUtf8(file.readAll()).split('\n', Qt::SkipEmptyParts);
  }

  qint64 FakePid() const
  {
    const QStringList lines = StateLines();
    return lines.isEmpty() ? 0 : lines.first().mid(4).toLongLong();
  }

  // True once the process is gone and reaped.
  static bool WaitForProcessGone(qint64 pid)
  {
    return QTest::qWaitFor(
        [pid]()
        {
          errno = 0;
          return ProcessGone(pid);
        },
        kWaitLimitMs);
  }

  QTemporaryDir dir_;
  QString state_file_;
  std::unique_ptr<QProcessPluginServeSession> session_;
  std::unique_ptr<SessionProbe> probe_;
};

}  // namespace

TEST_F(PluginServeSessionTest, AnswersRequestsAfterReady)
{
  ASSERT_TRUE(StartAndWaitReady("ok"));
  EXPECT_EQ(probe_->ready_name, "fake");
  EXPECT_EQ(probe_->ready_classes, QStringList{"leg"});
  EXPECT_EQ(session_->GetState(), IPluginServeSession::State::kReady);

  const QString first = session_->Detect(dir_.filePath("a.png"), 32, 24, kWaitLimitMs);
  ASSERT_FALSE(first.isEmpty());
  EXPECT_EQ(session_->GetState(), IPluginServeSession::State::kBusy);
  ASSERT_TRUE(WaitForResults(1));
  const QString second = session_->Detect(dir_.filePath("b.png"), 32, 24, kWaitLimitMs);
  ASSERT_TRUE(WaitForResults(2));

  // One process served both requests
  EXPECT_EQ(probe_->ready_count, 1);
  EXPECT_NE(first, second);
  EXPECT_EQ(probe_->results[0].id, first);
  EXPECT_EQ(probe_->results[1].id, second);
  EXPECT_TRUE(probe_->results[0].success);
  ASSERT_EQ(probe_->results[0].detections.size(), 1);
  EXPECT_EQ(probe_->results[0].detections[0].toObject().value("class").toString(), "leg");
  EXPECT_EQ(session_->GetState(), IPluginServeSession::State::kReady);
  EXPECT_TRUE(probe_->failures.isEmpty());
  EXPECT_TRUE(probe_->log_lines.contains("fake plugin: mode ok"));
}

TEST_F(PluginServeSessionTest, SendsImagePathAsUtf8)
{
  ASSERT_TRUE(StartAndWaitReady("ok"));
  const QString image = dir_.filePath(QString::fromUtf8("zdj\u0119cie \u00fc.png"));
  session_->Detect(image, 320, 240, kWaitLimitMs);
  ASSERT_TRUE(WaitForResults(1));

  EXPECT_TRUE(StateLines().contains("detect " + image + " 320x240"));
}

TEST_F(PluginServeSessionTest, DetectIsRefusedUnlessReady)
{
  EXPECT_TRUE(session_->Detect("a.png", 1, 1, kWaitLimitMs).isEmpty());

  session_->Start(FakeStart("slow_start"));
  EXPECT_EQ(session_->GetState(), IPluginServeSession::State::kStarting);
  EXPECT_TRUE(session_->Detect("a.png", 1, 1, kWaitLimitMs).isEmpty());
}

TEST_F(PluginServeSessionTest, ErrorResultKeepsSessionRunning)
{
  ASSERT_TRUE(StartAndWaitReady("error_result"));
  session_->Detect("a.png", 1, 1, kWaitLimitMs);
  ASSERT_TRUE(WaitForResults(1));
  session_->Detect("b.png", 1, 1, kWaitLimitMs);
  ASSERT_TRUE(WaitForResults(2));

  EXPECT_FALSE(probe_->results[0].success);
  EXPECT_EQ(probe_->results[0].error, "cannot read image");
  EXPECT_EQ(session_->GetState(), IPluginServeSession::State::kReady);
  EXPECT_TRUE(probe_->failures.isEmpty());
}

TEST_F(PluginServeSessionTest, IgnoresNonJsonAndUnknownLinesWithWarning)
{
  ASSERT_TRUE(StartAndWaitReady("garbage_stdout"));
  session_->Detect("a.png", 1, 1, kWaitLimitMs);
  ASSERT_TRUE(WaitForResults(1));

  EXPECT_TRUE(probe_->results[0].success);
  EXPECT_TRUE(probe_->failures.isEmpty());
  const QString warnings = probe_->warnings.join('\n');
  EXPECT_TRUE(warnings.contains("not a JSON object: loading model")) << warnings.toStdString();
  EXPECT_TRUE(warnings.contains("not a JSON object: [1, 2]")) << warnings.toStdString();
  EXPECT_TRUE(warnings.contains("unknown type \"progress\"")) << warnings.toStdString();
  EXPECT_TRUE(warnings.contains("unknown type \"news\"")) << warnings.toStdString();
}

TEST_F(PluginServeSessionTest, IgnoresResultWithStaleId)
{
  ASSERT_TRUE(StartAndWaitReady("stale_id"));
  const QString id = session_->Detect("a.png", 1, 1, kWaitLimitMs);
  ASSERT_TRUE(WaitForResults(1));
  // A second request round-trips, so nothing else was queued from the first
  session_->Detect("b.png", 1, 1, kWaitLimitMs);
  ASSERT_TRUE(WaitForResults(2));

  EXPECT_EQ(probe_->results.size(), 2);
  EXPECT_EQ(probe_->results[0].id, id);
  EXPECT_TRUE(probe_->warnings.join('\n').contains("\"stale\""));
}

TEST_F(PluginServeSessionTest, RefusesOtherProtocolVersion)
{
  session_->Start(FakeStart("bad_protocol"));
  ASSERT_TRUE(WaitForFailure());

  EXPECT_EQ(probe_->ready_count, 0);
  EXPECT_TRUE(probe_->failures[0].contains("protocol 2")) << probe_->failures[0].toStdString();
  EXPECT_EQ(session_->GetState(), IPluginServeSession::State::kStopped);
}

TEST_F(PluginServeSessionTest, FailsAndKillsPluginNotReadyInTime)
{
  session_->Start(FakeStart("slow_start", kShortTimeoutMs));
  ASSERT_TRUE(WaitForFailure());

  EXPECT_EQ(probe_->ready_count, 0);
  EXPECT_TRUE(probe_->failures[0].contains("not ready within 0.3 s"))
      << probe_->failures[0].toStdString();
  EXPECT_TRUE(probe_->failures[0].contains("fake plugin: mode slow_start"));
  EXPECT_EQ(session_->GetState(), IPluginServeSession::State::kStopped);
  const qint64 pid = FakePid();
  ASSERT_GT(pid, 0);
  EXPECT_TRUE(WaitForProcessGone(pid));
}

TEST_F(PluginServeSessionTest, FailsWhenPluginExitsBeforeReady)
{
  session_->Start(FakeStart("exit_before_ready"));
  ASSERT_TRUE(WaitForFailure());

  const QString reason = probe_->failures[0];
  EXPECT_TRUE(reason.contains("exited with code 1 before it was ready")) << reason.toStdString();
  EXPECT_TRUE(reason.contains("fake plugin: cannot load model")) << reason.toStdString();
  EXPECT_TRUE(probe_->log_lines.contains("fake plugin: cannot load model"));
}

// An overlong stderr line is split instead of swallowing the lines after it, and the failure
// quotes at most the last 20 lines, including an unfinished one.
TEST_F(PluginServeSessionTest, FailureQuotesLastStderrLinesAfterOverlongLine)
{
  session_->Start(FakeStart("noisy_exit"));
  ASSERT_TRUE(WaitForFailure());

  const QString reason = probe_->failures[0];
  EXPECT_TRUE(reason.contains("fake plugin: real cause")) << reason.toStdString();
  EXPECT_TRUE(reason.endsWith("fake plugin: unfinished")) << reason.toStdString();
  const QString tail = reason.section("Plugin stderr (last lines):\n", 1);
  EXPECT_EQ(tail.split('\n').size(), 20) << tail.toStdString();
  EXPECT_TRUE(probe_->log_lines.contains("fake plugin: real cause"));
  EXPECT_TRUE(probe_->log_lines.contains("fake plugin: unfinished"));
  // 100 KiB in parts of 64 KiB
  EXPECT_TRUE(probe_->log_lines.contains(QString(64 * 1024, 'x')));
  EXPECT_TRUE(probe_->log_lines.contains(QString(36 * 1024, 'x')));
}

TEST_F(PluginServeSessionTest, BlankStderrLinesDoNotPushOutCause)
{
  session_->Start(FakeStart("blank_stderr_exit"));
  ASSERT_TRUE(WaitForFailure());

  EXPECT_TRUE(probe_->failures[0].endsWith("fake plugin: real cause"))
      << probe_->failures[0].toStdString();
  EXPECT_FALSE(probe_->log_lines.contains(QString()));
}

// The unfinished last stderr line is logged too, and a LogLine slot restarting the session
// voids the failure being reported: the new plugin is neither killed nor charged with it.
TEST_F(PluginServeSessionTest, RestartFromLogLineDuringFailureKeepsNewPlugin)
{
  bool restarted = false;
  QObject::connect(session_.get(), &IPluginServeSession::LogLine,
                   [this, &restarted](const QString& line)
                   {
                     if (line == "fake plugin: unfinished" && !restarted)
                     {
                       restarted = true;
                       session_->Start(FakeStart("ok"));
                     }
                   });
  session_->Start(FakeStart("noisy_exit"));
  ASSERT_TRUE(QTest::qWaitFor([this]() { return probe_->ready_count > 0; }, kWaitLimitMs));

  EXPECT_TRUE(restarted);
  EXPECT_TRUE(probe_->failures.isEmpty()) << probe_->failures.join('|').toStdString();
  EXPECT_EQ(session_->GetState(), IPluginServeSession::State::kReady);

  // A later failure quotes only the new plugin's stderr
  session_->Start(FakeStart("exit_before_ready"));
  ASSERT_TRUE(WaitForFailure());
  EXPECT_FALSE(probe_->failures[0].contains("noise")) << probe_->failures[0].toStdString();
  EXPECT_FALSE(probe_->failures[0].contains("unfinished")) << probe_->failures[0].toStdString();
}

TEST_F(PluginServeSessionTest, FailsWhenProgramCannotStart)
{
  PluginServeStart start;
  start.program = dir_.filePath("no-such-plugin");
  session_->Start(start);
  EXPECT_TRUE(probe_->failures.isEmpty());  // Not from within Start
  ASSERT_TRUE(WaitForFailure());

  EXPECT_TRUE(probe_->failures[0].startsWith("Failed to start plugin"));
  EXPECT_EQ(session_->GetState(), IPluginServeSession::State::kStopped);
}

TEST_F(PluginServeSessionTest, RequestTimeoutKillsPlugin)
{
  ASSERT_TRUE(StartAndWaitReady("hang_on_image"));
  session_->Detect("a.png", 1, 1, kShortTimeoutMs);
  ASSERT_TRUE(WaitForFailure());

  EXPECT_TRUE(probe_->results.isEmpty());
  EXPECT_TRUE(probe_->failures[0].contains("No result for request"))
      << probe_->failures[0].toStdString();
  EXPECT_EQ(session_->GetState(), IPluginServeSession::State::kStopped);
  EXPECT_TRUE(WaitForProcessGone(FakePid()));
}

TEST_F(PluginServeSessionTest, CrashDuringRequestFails)
{
  ASSERT_TRUE(StartAndWaitReady("crash_on_image"));
  session_->Detect("a.png", 1, 1, kWaitLimitMs);
  ASSERT_TRUE(WaitForFailure());

  const QString reason = probe_->failures[0];
  EXPECT_TRUE(reason.contains("exited with code 3 while processing a request"))
      << reason.toStdString();
  EXPECT_TRUE(reason.contains("fake plugin: crashed on image")) << reason.toStdString();
  EXPECT_TRUE(probe_->results.isEmpty());
}

TEST_F(PluginServeSessionTest, OverlongLineIsProtocolError)
{
  ASSERT_TRUE(StartAndWaitReady("huge_line"));
  session_->Detect("a.png", 1, 1, kWaitLimitMs);
  ASSERT_TRUE(WaitForFailure());

  EXPECT_TRUE(probe_->failures[0].contains("longer than 16 MiB"))
      << probe_->failures[0].toStdString();
  EXPECT_TRUE(probe_->results.isEmpty());
  EXPECT_TRUE(WaitForProcessGone(FakePid()));
}

TEST_F(PluginServeSessionTest, StopSendsShutdown)
{
  ASSERT_TRUE(StartAndWaitReady("ok"));
  session_->Stop();

  EXPECT_EQ(session_->GetState(), IPluginServeSession::State::kStopped);
  EXPECT_TRUE(
      QTest::qWaitFor([this]() { return StateLines().contains("shutdown"); }, kWaitLimitMs));
  EXPECT_TRUE(WaitForProcessGone(FakePid()));
  EXPECT_TRUE(probe_->failures.isEmpty());
}

// The plugin is stuck in a request and never reads `shutdown`: killed after the grace period, and
// the abandoned request reports nothing.
TEST_F(PluginServeSessionTest, StopKillsPluginThatIgnoresShutdown)
{
  ASSERT_TRUE(StartAndWaitReady("hang_on_image"));
  session_->Detect("a.png", 1, 1, kWaitLimitMs);
  ASSERT_TRUE(QTest::qWaitFor([this]() { return StateLines().size() >= 2; }, kWaitLimitMs));
  session_->Stop();

  EXPECT_TRUE(WaitForProcessGone(FakePid()));
  EXPECT_FALSE(StateLines().contains("shutdown"));
  EXPECT_TRUE(probe_->results.isEmpty());
  EXPECT_TRUE(probe_->failures.isEmpty());
}

// The request cannot be written (the plugin closed its stdin): a failure at once instead of waiting
// for the request timeout.
TEST_F(PluginServeSessionTest, FailsWhenRequestCannotBeSent)
{
  ASSERT_TRUE(StartAndWaitReady("close_stdin"));
  session_->Detect("a.png", 1, 1, kWaitLimitMs);
  ASSERT_TRUE(WaitForFailure());

  EXPECT_TRUE(probe_->failures[0].startsWith("Failed to send request to plugin"))
      << probe_->failures[0].toStdString();
  EXPECT_TRUE(probe_->results.isEmpty());
  EXPECT_EQ(session_->GetState(), IPluginServeSession::State::kStopped);
}

TEST_F(PluginServeSessionTest, StartsAgainAfterFailure)
{
  session_->Start(FakeStart("bad_protocol"));
  ASSERT_TRUE(WaitForFailure());
  ASSERT_TRUE(StartAndWaitReady("ok"));

  session_->Detect("a.png", 1, 1, kWaitLimitMs);
  EXPECT_TRUE(WaitForResults(1));
}

// Starting while a plugin runs replaces it; the old one gets `shutdown`.
TEST_F(PluginServeSessionTest, StartReplacesRunningPlugin)
{
  ASSERT_TRUE(StartAndWaitReady("ok"));
  const qint64 first = FakePid();
  ASSERT_TRUE(StartAndWaitReady("ok"));

  EXPECT_TRUE(WaitForProcessGone(first));
  EXPECT_TRUE(StateLines().contains("shutdown"));
  EXPECT_EQ(session_->GetState(), IPluginServeSession::State::kReady);
}

// The plugin answers and exits at once, and PolySeg sees both together: the answer counts, and the
// request sent from the Result slot is refused (the next one starts the plugin again) instead of
// failing with the exit.
TEST_F(PluginServeSessionTest, PluginExitingAfterResultIsNotChargedToNextRequest)
{
  ASSERT_TRUE(StartAndWaitReady("exit_after_result"));
  QString next_id = "not called";
  QObject::connect(session_.get(), &IPluginServeSession::Result, session_.get(),
                   [this, &next_id]() { next_id = session_->Detect("b.png", 1, 1, kWaitLimitMs); });
  session_->Detect("a.png", 1, 1, kWaitLimitMs);
  ASSERT_TRUE(QTest::qWaitFor([this]() { return StateLines().size() >= 2; }, kWaitLimitMs));
  // Without running the event loop: let the plugin answer and wait until it has exited
  QFile go(state_file_ + ".go");
  ASSERT_TRUE(go.open(QIODevice::WriteOnly));
  go.close();
  ASSERT_TRUE(WaitForChildExit(FakePid()));
  ASSERT_TRUE(WaitForResults(1));

  EXPECT_TRUE(probe_->results[0].success);
  EXPECT_TRUE(next_id.isEmpty()) << next_id.toStdString();
  EXPECT_EQ(session_->GetState(), IPluginServeSession::State::kStopped);
  ASSERT_TRUE(StartAndWaitReady("ok"));
  EXPECT_TRUE(probe_->failures.isEmpty()) << probe_->failures.join('\n').toStdString();
}

// Stopping also closes stdin, so a plugin that does not know `shutdown` sees end of file.
TEST_F(PluginServeSessionTest, StopClosesPluginStdin)
{
  ASSERT_TRUE(StartAndWaitReady("ignore_shutdown"));
  session_->Stop();

  EXPECT_TRUE(QTest::qWaitFor([this]() { return StateLines().contains("eof"); }, kWaitLimitMs));
  EXPECT_TRUE(StateLines().contains("shutdown"));
  EXPECT_TRUE(WaitForProcessGone(FakePid()));
}

// Destroying the session gives a running plugin its grace period to shut down; the destructor
// returns when it is gone.
TEST_F(PluginServeSessionTest, DestroyingSessionShutsPluginDown)
{
  ASSERT_TRUE(StartAndWaitReady("ok"));
  const qint64 pid = FakePid();
  session_.reset();

  EXPECT_TRUE(StateLines().contains("shutdown"));
  errno = 0;
  EXPECT_TRUE(ProcessGone(pid));
}

// Also a plugin still in its grace period after Stop() is waited for, and killed when it ignores
// the shutdown.
TEST_F(PluginServeSessionTest, DestroyingSessionKillsStoppedPluginThatIgnoresShutdown)
{
  ASSERT_TRUE(StartAndWaitReady("hang_on_image"));
  session_->Detect("a.png", 1, 1, kWaitLimitMs);
  ASSERT_TRUE(QTest::qWaitFor([this]() { return StateLines().size() >= 2; }, kWaitLimitMs));
  const qint64 pid = FakePid();
  session_->Stop();
  session_.reset();

  errno = 0;
  EXPECT_TRUE(ProcessGone(pid));
  EXPECT_FALSE(StateLines().contains("shutdown"));
}

TEST_F(PluginServeSessionTest, EmptyProgramFailsFromEventLoop)
{
  session_->Start(PluginServeStart());
  EXPECT_TRUE(probe_->failures.isEmpty());  // Not from within Start
  ASSERT_TRUE(WaitForFailure());

  EXPECT_EQ(probe_->failures[0], "Failed to start plugin: no program given");
  EXPECT_EQ(session_->GetState(), IPluginServeSession::State::kStopped);
}

TEST_F(PluginServeSessionTest, PromptIsSentOnceToAPluginThatAnswersPrompts)
{
  ASSERT_TRUE(StartAndWaitReady("prompts"));
  EXPECT_TRUE(session_->SupportsPrompts());
  session_->SetPrompt({{"box", QJsonArray{0.1, 0.1, 0.5, 0.5}}});
  session_->Detect("a.png", 32, 24, kWaitLimitMs);
  ASSERT_TRUE(WaitForResults(1));
  session_->Detect("b.png", 32, 24, kWaitLimitMs);
  ASSERT_TRUE(WaitForResults(2));
  EXPECT_TRUE(StateLines().contains("detect a.png 32x24 prompt"));
  EXPECT_TRUE(StateLines().contains("detect b.png 32x24"));

  ASSERT_TRUE(StartAndWaitReady("ok"));
  EXPECT_FALSE(session_->SupportsPrompts());
}
