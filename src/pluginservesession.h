#ifndef PLUGINSERVESESSION_H
#define PLUGINSERVESESSION_H

#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>
#include <QTimer>

#include <utility>

#include "pluginserveprotocol.h"

// Persistent plugin process ("serve mode", protocol v1, see
// docs/plugins.md): the plugin starts once, loads its model, announces `ready` and then
// answers one `detect` request after another over JSON lines on stdin/stdout.
// Unlike the blocking one-shot IPluginRunner (pluginrunner.h) a session is
// asynchronous: requests return at once and the outcome arrives as a signal.
//
// The session only runs the process and speaks the protocol. Trust checks
// (plugintrust.h), building the command line and interpreting the detections
// stay with the caller.
//
// Do not delete a session from a slot connected to one of its signals (it is
// still reading the plugin's output then); use deleteLater().

struct PluginServeStart
{
  QString program;
  QStringList arguments;
  QString working_directory;  // Empty: the working directory of PolySeg.
  // Empty: inherited from PolySeg; non-empty: exactly these variables (as
  // PluginRunRequest::environment).
  QProcessEnvironment environment;
  // Milliseconds from the start until the `ready` line (model load).
  int startup_timeout_ms = 120000;

  bool operator==(const PluginServeStart& other) const
  {
    return program == other.program && arguments == other.arguments &&
           working_directory == other.working_directory && environment == other.environment &&
           startup_timeout_ms == other.startup_timeout_ms;
  }
  bool operator!=(const PluginServeStart& other) const { return !(*this == other); }
};

class IPluginServeSession : public QObject
{
  Q_OBJECT

 public:
  enum class State
  {
    kStopped,   // No process (never started, stopped or failed).
    kStarting,  // Process started, waiting for `ready`.
    kReady,     // Idle, accepts a request.
    kBusy,      // One request pending.
  };

  using QObject::QObject;

  // Starts the plugin; a running process is stopped first. Ends in Ready or
  // Failed, never emitted from within Start itself.
  virtual void Start(const PluginServeStart& start) = 0;
  // Sends one detect request when the session is ready; returns its id, or an
  // empty string (nothing sent) in any other state or when writing the
  // request fails (then Failed follows from the event loop). Ends in Result (also for a
  // per-image error reported by the plugin) or Failed (no result within
  // `timeout_ms`, process died, protocol error), never emitted from within
  // Detect itself.
  virtual QString Detect(const QString& image_path, int width, int height, int timeout_ms) = 0;
  // Asks the plugin to exit (`shutdown`), kills it after a short grace period.
  // A pending request is abandoned: no Result or Failed follows.
  virtual void Stop() = 0;
  virtual State GetState() const = 0;

  // Prompt of the next Detect only (docs/plugins.md, "Prompts").
  void SetPrompt(const QJsonObject& prompt) { prompt_ = prompt; }
  // Whether the running plugin said at its start that it answers prompts.
  bool SupportsPrompts() const { return supports_prompts_; }

 signals:
  void Ready(const QString& name, const QStringList& classes);
  void Result(const PluginServeResult& result);
  // The process is gone (killed if still running); the reason includes the
  // last lines the plugin wrote to stderr.
  void Failed(const QString& reason);
  // One line the plugin wrote to stderr.
  void LogLine(const QString& line);
  // A protocol line that was ignored (not JSON, unknown type, stale id).
  void Warning(const QString& message);

 protected:
  QJsonObject TakePrompt() { return std::exchange(prompt_, QJsonObject()); }
  void SetSupportsPrompts(bool supported) { supports_prompts_ = supported; }

 private:
  QJsonObject prompt_;
  bool supports_prompts_ = false;
};

// Session over a QProcess. Known gap (as QProcessPluginRunner): only the
// started process is killed; processes it started itself keep running.
class QProcessPluginServeSession : public IPluginServeSession
{
  Q_OBJECT

 public:
  static constexpr int kShutdownGraceMs = 2000;

  explicit QProcessPluginServeSession(QObject* parent = nullptr);
  // Stops the plugin and waits for it and any still in their grace period
  // (together at most the grace period, then they are killed).
  ~QProcessPluginServeSession() override;

  void Start(const PluginServeStart& start) override;
  QString Detect(const QString& image_path, int width, int height, int timeout_ms) override;
  void Stop() override;
  State GetState() const override { return state_; }

 private:
  void ReadStdout();
  void ReadStderr();
  void HandleLine(const QByteArray& line);
  void HandleReady(const serveprotocol::Message& message);
  void HandleResult(const PluginServeResult& result);
  void OnFinished(int exit_code, QProcess::ExitStatus exit_status);
  void OnTimeout();
  // Kills the process, forgets it and emits Failed.
  void Fail(const QString& reason);
  // Fail(reason) from the event loop, unless `process` was replaced or stopped by then.
  void FailLater(QProcess* process, const QString& reason);
  void AppendToStderrTail(const QString& line);
  void Warn(const QString& message);
  // Disconnects the process and leaves it to exit (after `shutdown`) or be
  // killed after the grace period; it deletes itself.
  void Release(bool graceful);

  QProcess* process_ = nullptr;
  State state_ = State::kStopped;
  QTimer timer_;
  serveprotocol::LineSplitter stdout_lines_{serveprotocol::kMaxLineBytes};
  serveprotocol::LineSplitter stderr_lines_{64 * 1024};  // Longer log lines are split.
  QStringList stderr_tail_;
  QString pending_id_;
  // A result is waiting to be emitted from the event loop (see HandleResult).
  bool result_queued_ = false;
  quint64 generation_ = 0;  // Counts starts; a queued result of an earlier one is dropped.
  int timeout_ms_ = 0;      // Of the running timer (startup or request).
  qint64 next_id_ = 1;
};

#endif  // PLUGINSERVESESSION_H
