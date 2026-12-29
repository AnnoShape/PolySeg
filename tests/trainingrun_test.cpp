#include "trainingrun.h"

#include <gtest/gtest.h>
#include <signal.h>

#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <cerrno>

// TrainingRun against /bin/sh (POSIX; built on Unix only, see CMakeLists.txt).
// Waits have generous upper bounds only.

namespace
{

constexpr int kWaitLimitMs = 60000;

class TrainingRunTest : public ::testing::Test
{
 protected:
  void SetUp() override { ASSERT_TRUE(dir_.isValid()); }

  QString LogDirectory() const { return dir_.path() + "/tmp"; }

  bool StartShell(const QString& script)
  {
    return run_.Start("/bin/sh", {"-c", script}, dir_.path(), LogDirectory());
  }

  TrainingRun::Result WaitForResult(QSignalSpy& finished)
  {
    EXPECT_TRUE(QTest::qWaitFor([&finished]() { return finished.count() > 0; }, kWaitLimitMs));
    if (finished.isEmpty())
      return {};
    return finished.first().first().value<TrainingRun::Result>();
  }

  QByteArray ReadLog(const QString& path) const
  {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
  }

  QTemporaryDir dir_;
  TrainingRun run_;
};

}  // namespace

TEST_F(TrainingRunTest, SuccessWritesBothLogs)
{
  QSignalSpy finished(&run_, &TrainingRun::Finished);
  ASSERT_TRUE(StartShell("echo epoch 1; echo warning >&2"));
  EXPECT_TRUE(run_.IsRunning());

  const TrainingRun::Result result = WaitForResult(finished);

  EXPECT_EQ(result.outcome, TrainingRun::Outcome::kSucceeded);
  EXPECT_FALSE(run_.IsRunning());
  EXPECT_EQ(result.output_log, LogDirectory() + "/training_output.log");
  EXPECT_EQ(result.error_log, LogDirectory() + "/training_error.log");
  EXPECT_EQ(ReadLog(result.output_log), "epoch 1\n");
  EXPECT_EQ(ReadLog(result.error_log), "warning\n");
}

TEST_F(TrainingRunTest, FailureMessageHasStderrTailAndLogPaths)
{
  QSignalSpy finished(&run_, &TrainingRun::Finished);
  ASSERT_TRUE(StartShell("echo 'CUDA out of memory' >&2; exit 3"));

  const TrainingRun::Result result = WaitForResult(finished);

  EXPECT_EQ(result.outcome, TrainingRun::Outcome::kFailed);
  EXPECT_EQ(result.exit_code, 3);
  EXPECT_EQ(result.stderr_tail, "CUDA out of memory");
  const QString message = TrainingFailureMessage(result);
  EXPECT_TRUE(message.contains("error code 3"));
  EXPECT_TRUE(message.contains("CUDA out of memory"));
  EXPECT_TRUE(message.contains(result.output_log));
  EXPECT_TRUE(message.contains(result.error_log));
  EXPECT_FALSE(message.contains("terminal"));
}

TEST_F(TrainingRunTest, CrashIsReported)
{
  QSignalSpy finished(&run_, &TrainingRun::Finished);
  ASSERT_TRUE(StartShell("kill -9 $$"));

  EXPECT_EQ(WaitForResult(finished).outcome, TrainingRun::Outcome::kCrashed);
}

TEST_F(TrainingRunTest, MissingProgramFailsToStart)
{
  QSignalSpy finished(&run_, &TrainingRun::Finished);
  ASSERT_TRUE(run_.Start(dir_.path() + "/no-such-trainer", {}, dir_.path(), LogDirectory()));

  const TrainingRun::Result result = WaitForResult(finished);

  EXPECT_EQ(result.outcome, TrainingRun::Outcome::kFailedToStart);
  EXPECT_FALSE(result.error.isEmpty());
  EXPECT_FALSE(run_.IsRunning());
  EXPECT_EQ(finished.count(), 1);
}

TEST_F(TrainingRunTest, StartWhileRunningStartsNothing)
{
  ASSERT_TRUE(StartShell("sleep 30"));
  EXPECT_FALSE(StartShell("sleep 30"));
  EXPECT_EQ(run_.findChildren<QProcess*>().size(), 1);
  run_.Stop();
}

TEST_F(TrainingRunTest, StopKillsProcessAndFinishesOnce)
{
  QSignalSpy finished(&run_, &TrainingRun::Finished);
  ASSERT_TRUE(StartShell("sleep 30"));
  auto* process = run_.findChild<QProcess*>();
  ASSERT_NE(process, nullptr);
  ASSERT_TRUE(process->waitForStarted(kWaitLimitMs));

  run_.Stop();

  ASSERT_EQ(finished.count(), 1);
  EXPECT_EQ(finished.first().first().value<TrainingRun::Result>().outcome,
            TrainingRun::Outcome::kStopped);
  EXPECT_FALSE(run_.IsRunning());
  // The killed process ends and is deleted without a second Finished
  EXPECT_TRUE(
      QTest::qWaitFor([this]() { return run_.findChildren<QProcess*>().isEmpty(); }, kWaitLimitMs));
  EXPECT_EQ(finished.count(), 1);
}

// The trainer started by a wrapper script is stopped too.
TEST_F(TrainingRunTest, StopKillsProcessesStartedByTrainer)
{
  ASSERT_TRUE(StartShell("sleep 30 & echo $! > child.pid; wait"));
  const QString pid_file = dir_.path() + "/child.pid";
  ASSERT_TRUE(QTest::qWaitFor([&pid_file]() { return QFile(pid_file).size() > 0; }, kWaitLimitMs));
  const pid_t child = static_cast<pid_t>(ReadLog(pid_file).trimmed().toLongLong());
  ASSERT_GT(child, 0);
  ASSERT_EQ(::kill(child, 0), 0);

  run_.Stop();

  // Gone once its new parent has reaped it
  EXPECT_TRUE(
      QTest::qWaitFor([child]() { return ::kill(child, 0) != 0 && errno == ESRCH; }, kWaitLimitMs));
}

// A finished signal of a replaced process must not end or reset the new run.
TEST_F(TrainingRunTest, StaleFinishedDoesNotTouchNewRun)
{
  QSignalSpy finished(&run_, &TrainingRun::Finished);
  ASSERT_TRUE(StartShell("sleep 30"));
  auto* old_process = run_.findChild<QProcess*>();
  ASSERT_NE(old_process, nullptr);
  ASSERT_TRUE(old_process->waitForStarted(kWaitLimitMs));
  run_.Stop();
  ASSERT_TRUE(StartShell("sleep 30"));
  ASSERT_EQ(finished.count(), 1);

  emit old_process->finished(1, QProcess::CrashExit);
  emit old_process->errorOccurred(QProcess::FailedToStart);
  // ...and the real one, once the killed process has ended
  ASSERT_TRUE(QTest::qWaitFor([this]() { return run_.findChildren<QProcess*>().size() == 1; },
                              kWaitLimitMs));

  EXPECT_TRUE(run_.IsRunning());
  EXPECT_EQ(finished.count(), 1);
  auto* new_process = run_.findChild<QProcess*>();
  ASSERT_NE(new_process, nullptr);
  EXPECT_NE(new_process->state(), QProcess::NotRunning);
  run_.Stop();
  EXPECT_EQ(finished.count(), 2);
}

TEST_F(TrainingRunTest, StopWithoutTrainingDoesNothing)
{
  QSignalSpy finished(&run_, &TrainingRun::Finished);
  run_.Stop();
  EXPECT_EQ(finished.count(), 0);
}
