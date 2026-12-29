#ifndef PLUGINRUNNER_H
#define PLUGINRUNNER_H

#include <QByteArray>
#include <QProcess>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>

// Process boundary of the AI plugin calls that block until the plugin exits
// (single image detection, batch detection). AIPluginManager talks to an
// IPluginRunner only, so tests replace the real process with canned output.
//
// The runner only runs the process: building the command line
// (plugincommand::Build) and interpreting the output stay with the caller.
// Long-running or persistent plugin processes need an asynchronous interface
// of their own: serve mode uses IPluginServeSession (pluginservesession.h).

struct PluginRunRequest
{
  QString program;
  QStringList arguments;
  QString working_directory;  // Empty: the working directory of PolySeg.
  // Empty: the plugin inherits the environment of PolySeg. Non-empty: the
  // plugin gets exactly these variables (nothing is inherited, not even
  // PATH); to add or change variables start from
  // QProcessEnvironment::systemEnvironment().
  QProcessEnvironment environment;
  // Milliseconds to wait for the plugin to exit; -1 waits without limit (as
  // QProcess::waitForFinished). Callers always set it.
  int timeout_ms = -1;
};

struct PluginRunResult
{
  bool started = false;    // False: the program could not be started, see `error`.
  bool timed_out = false;  // True: killed after `timeout_ms`; output and exit code are not set.
  int exit_code = 0;
  QProcess::ExitStatus exit_status = QProcess::NormalExit;
  QByteArray output;          // Standard output.
  QByteArray standard_error;  // Standard error, captured separately (logs, warnings).
  QString error;              // Process error description when not started or timed out.
};

class IPluginRunner
{
 public:
  virtual ~IPluginRunner() = default;

  // Runs the plugin and blocks until it exits or the timeout expires.
  virtual PluginRunResult Run(const PluginRunRequest& request) = 0;
};

// Runs the plugin in a QProcess (separate output channels, killed on timeout).
// Known gap: only the started process is killed on timeout; processes it
// started itself (e.g. a wrapper script running python) keep running.
class QProcessPluginRunner : public IPluginRunner
{
 public:
  PluginRunResult Run(const PluginRunRequest& request) override;
};

#endif  // PLUGINRUNNER_H
