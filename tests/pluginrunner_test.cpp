#include "pluginrunner.h"

#include <gtest/gtest.h>

#include <QFileInfo>
#include <QTemporaryDir>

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

TEST(QProcessPluginRunnerTest, ReturnsMergedOutputAndExitCode)
{
  QProcessPluginRunner runner;
  const PluginRunResult result = runner.Run(ShellRequest("echo out; echo err >&2; exit 3"));

  EXPECT_TRUE(result.started);
  EXPECT_FALSE(result.timed_out);
  EXPECT_EQ(result.exit_code, 3);
  EXPECT_EQ(result.exit_status, QProcess::NormalExit);
  EXPECT_EQ(result.output, QByteArray("out\nerr\n"));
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

// AIPluginManager treats any non-zero exit code as a failure; a crash must
// therefore not report exit code 0.
TEST(QProcessPluginRunnerTest, ReportsCrashWithNonZeroExitCode)
{
  QProcessPluginRunner runner;
  const PluginRunResult result = runner.Run(ShellRequest("kill -KILL $$"));

  ASSERT_TRUE(result.started);
  EXPECT_FALSE(result.timed_out);
  EXPECT_EQ(result.exit_status, QProcess::CrashExit);
  EXPECT_NE(result.exit_code, 0);
}

// The plugin sleeps far longer than the timeout; only the outcome is checked.
TEST(QProcessPluginRunnerTest, KillsPluginOnTimeout)
{
  PluginRunRequest request = ShellRequest("exec sleep 600");
  request.timeout_ms = 100;

  QProcessPluginRunner runner;
  const PluginRunResult result = runner.Run(request);

  EXPECT_TRUE(result.started);
  EXPECT_TRUE(result.timed_out);
  EXPECT_TRUE(result.output.isEmpty());
}
