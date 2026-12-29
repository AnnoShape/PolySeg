#include "pluginrunner.h"

namespace
{

// Upper bound for reaping the plugin after kill() on timeout (SIGKILL on Unix,
// so it normally returns at once).
constexpr int kKillWaitMs = 5000;

}  // namespace

PluginRunResult QProcessPluginRunner::Run(const PluginRunRequest& request)
{
  PluginRunResult result;

  QProcess process;
  if (!request.working_directory.isEmpty())
  {
    process.setWorkingDirectory(request.working_directory);
  }
  if (!request.environment.isEmpty())
  {
    process.setProcessEnvironment(request.environment);
  }

  process.start(request.program, request.arguments);
  if (!process.waitForStarted())
  {
    result.error = process.errorString();
    return result;
  }
  result.started = true;

  if (!process.waitForFinished(request.timeout_ms))
  {
    result.timed_out = true;
    result.error = process.errorString();
    process.kill();
    process.waitForFinished(kKillWaitMs);
    return result;
  }

  result.output = process.readAllStandardOutput();
  result.standard_error = process.readAllStandardError();
  result.exit_code = process.exitCode();
  result.exit_status = process.exitStatus();
  return result;
}
