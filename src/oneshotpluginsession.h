#ifndef ONESHOTPLUGINSESSION_H
#define ONESHOTPLUGINSESSION_H

#include <QByteArray>
#include <QProcess>
#include <QString>
#include <QTimer>

#include <functional>

#include "pluginrunner.h"
#include "pluginservesession.h"

// Interprets the stdout of a one-shot detect run: a JSON object with a
// `detections` array, possibly between log lines (README "Output"); `"success":
// false` or `"status": "error"` is a plugin error with its `error` or `message`.
PluginServeResult ParseOneShotOutput(const QByteArray& output);

// Interprets a finished one-shot detect run (`started` and not `timed_out`).
// Shared by auto-detect and batch detect, without widgets. A crash, a non-zero
// exit code or an output error fails; an error object on stdout gives the
// plugin's message, also with a non-zero exit code. A failure message ends
// with the last lines of stderr (PluginStderrTail); all of stderr is logged.
PluginServeResult InterpretOneShotRun(const PluginRunResult& run);

// The end of plugin stderr for error messages: at most the last 20 lines and
// 2000 characters, trimmed; empty for empty stderr.
QString PluginStderrTail(const QByteArray& standard_error);

// IPluginServeSession for a plugin without serve mode: every request runs the
// plugin once (detect_args) in an asynchronous QProcess, so a one-shot batch
// does not block the UI either. Start() is ready at once. A timeout, crash or
// error output is a failed Result (the next request starts a new process
// anyway), never Failed. Stop() kills a running process.
class OneShotPluginSession : public IPluginServeSession
{
  Q_OBJECT

 public:
  // Fills the command for one image (`timeout_ms` is ignored); false with
  // `error` when it cannot be built.
  using CommandBuilder =
      std::function<bool(const QString& image_path, PluginRunRequest* request, QString* error)>;

  explicit OneShotPluginSession(CommandBuilder builder, QObject* parent = nullptr);
  ~OneShotPluginSession() override;

  void Start(const PluginServeStart& start) override;
  QString Detect(const QString& image_path, int width, int height, int timeout_ms) override;
  void Stop() override;
  State GetState() const override { return state_; }

 private:
  void OnFinished(int exit_code, QProcess::ExitStatus exit_status);
  // Ends the pending request `id` with an error (queued, so never from within Detect).
  void FailLater(const QString& id, const QString& error);
  // `id` by value: callers pass pending_id_, which this clears.
  void Answer(QString id, PluginServeResult result);
  void KillProcess();

  CommandBuilder builder_;
  QProcess* process_ = nullptr;
  QTimer timer_;
  State state_ = State::kStopped;
  QString pending_id_;
  int timeout_ms_ = 0;
  qint64 next_id_ = 1;
};

#endif  // ONESHOTPLUGINSESSION_H
