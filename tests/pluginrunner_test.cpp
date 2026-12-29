#include "pluginrunner.h"

#include <gtest/gtest.h>
#include <signal.h>

#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#include <cerrno>

// QProcessPluginRunner against /bin/sh (POSIX), no plugin interpreter needed.

namespace
{

PluginRunRequest ShellRequest(const QString& script)
{
  PluginRunRequest request;
  request.program = "/bin/sh";
  request.arguments = {"-c", script};
  return request;
}

}  // namespace

TEST(QProcessPluginRunnerTest, ReturnsSeparateOutputChannelsAndExitCode)
{
  QProcessPluginRunner runner;
  const PluginRunResult result = runner.Run(ShellRequest("echo out; echo err >&2; exit 3"));

  EXPECT_TRUE(result.started);
  EXPECT_FALSE(result.timed_out);
  EXPECT_EQ(result.exit_code, 3);
  EXPECT_EQ(result.exit_status, QProcess::NormalExit);
  EXPECT_EQ(result.output, QByteArray("out\n"));
  EXPECT_EQ(result.standard_error, QByteArray("err\n"));
}

TEST(QProcessPluginRunnerTest, RunsInWorkingDirectory)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PluginRunRequest request = ShellRequest("pwd -P");
  request.working_directory = dir.path();

  QProcessPluginRunner runner;
  const PluginRunResult result = runner.Run(request);

  ASSERT_TRUE(result.started);
  EXPECT_EQ(QString::fromUtf8(result.output).trimmed(), QFileInfo(dir.path()).canonicalFilePath());
}

TEST(QProcessPluginRunnerTest, PassesEnvironment)
{
  PluginRunRequest request = ShellRequest("echo \"$POLYSEG_RUNNER_TEST\"");
  request.environment.insert("POLYSEG_RUNNER_TEST", "value with spaces");

  QProcessPluginRunner runner;
  const PluginRunResult result = runner.Run(request);

  ASSERT_TRUE(result.started);
  EXPECT_EQ(result.output, QByteArray("value with spaces\n"));
}

TEST(QProcessPluginRunnerTest, ReportsStartFailure)
{
  PluginRunRequest request;
  request.program = "/nonexistent/polyseg-plugin";

  QProcessPluginRunner runner;
  const PluginRunResult result = runner.Run(request);

  EXPECT_FALSE(result.started);
  EXPECT_FALSE(result.timed_out);
  EXPECT_FALSE(result.error.isEmpty());
}

// A plugin killed by a signal is a crash; its exit code is not meaningful.
TEST(QProcessPluginRunnerTest, ReportsCrashExit)
{
  QProcessPluginRunner runner;
  const PluginRunResult result = runner.Run(ShellRequest("kill -KILL $$"));

  ASSERT_TRUE(result.started);
  EXPECT_FALSE(result.timed_out);
  EXPECT_EQ(result.exit_status, QProcess::CrashExit);
}

// A non-empty environment replaces the inherited one; an empty one inherits it. A variable of
// the test process is used (not PATH: dash sets a default PATH when it is unset).
TEST(QProcessPluginRunnerTest, NonEmptyEnvironmentReplacesInheritedOne)
{
  const char* kParentVar = "POLYSEG_RUNNER_PARENT_VAR";
  qputenv(kParentVar, "inherited");
  PluginRunRequest request = ShellRequest("echo \"${POLYSEG_RUNNER_PARENT_VAR-unset}\"");
  request.environment.insert("POLYSEG_RUNNER_TEST", "1");

  QProcessPluginRunner runner;
  const PluginRunResult replaced = runner.Run(request);
  request.environment = QProcessEnvironment();
  const PluginRunResult inherited = runner.Run(request);
  qunsetenv(kParentVar);

  ASSERT_TRUE(replaced.started);
  EXPECT_EQ(replaced.output, QByteArray("unset\n"));
  ASSERT_TRUE(inherited.started);
  EXPECT_EQ(inherited.output, QByteArray("inherited\n"));
}

// The plugin sleeps far longer than the timeout; only the outcome is checked, not the time.
TEST(QProcessPluginRunnerTest, KillsPluginOnTimeout)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString pid_file = dir.filePath("pid");
  PluginRunRequest request = ShellRequest("echo $$ > \"" + pid_file + "\"; exec sleep 600");
  // Long enough for the shell to write its pid even on a loaded machine
  request.timeout_ms = 1000;

  QProcessPluginRunner runner;
  const PluginRunResult result = runner.Run(request);

  EXPECT_TRUE(result.started);
  EXPECT_TRUE(result.timed_out);
  EXPECT_TRUE(result.output.isEmpty());
  EXPECT_FALSE(result.error.isEmpty());

  // exec keeps the shell's pid for sleep: after Run the process is gone and reaped
  QFile file(pid_file);
  ASSERT_TRUE(file.open(QIODevice::ReadOnly));
  bool ok = false;
  const pid_t pid = static_cast<pid_t>(file.readAll().trimmed().toLongLong(&ok));
  ASSERT_TRUE(ok);
  errno = 0;
  EXPECT_EQ(kill(pid, 0), -1);
  EXPECT_EQ(errno, ESRCH);
}
