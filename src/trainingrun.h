#ifndef TRAININGRUN_H
#define TRAININGRUN_H

#include <QByteArray>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>

class QFile;

// One background training process (QtCore only). stdout is appended to
// <log_directory>/training_output.log and stderr to training_error.log; the
// end of this run's stderr is kept for the failure message. Signals of a
// process that is no longer the current one (stopped, replaced) are ignored,
// so a late `finished` cannot touch a newer run.
class TrainingRun : public QObject
{
  Q_OBJECT

 public:
  enum class Outcome
  {
    kSucceeded,
    kFailed,         // Non-zero exit code.
    kCrashed,        // Killed by a signal or crashed.
    kFailedToStart,  // The program could not be started.
    kStopped,        // Stop() was called.
  };

  struct Result
  {
    Outcome outcome = Outcome::kFailed;
    int exit_code = 0;
    QString error;        // QProcess error string (failed to start, crash).
    QString stderr_tail;  // PluginStderrTail() of this run's stderr.
    QString output_log;
    QString error_log;
  };

  explicit TrainingRun(QObject* parent = nullptr);
  // Kills a running process and waits briefly for it and for processes
  // killed by Stop() that have not finished yet.
  ~TrainingRun() override;

  // Starts the process and returns at once; false (nothing started) while a
  // training runs. A program that cannot be started ends the run with
  // kFailedToStart through Finished, possibly before Start() returns.
  bool Start(const QString& program, const QStringList& arguments, const QString& working_directory,
             const QString& log_directory);
  bool IsRunning() const { return process_ != nullptr; }
  // Kills the running process (on Unix its process group, so also the
  // processes it started) without waiting for it; Finished(kStopped) is
  // emitted before Stop() returns. Does nothing when no training runs.
  void Stop();

  static QString OutputLogPath(const QString& log_directory);
  static QString ErrorLogPath(const QString& log_directory);

 signals:
  // Emitted once per started run.
  void Finished(const TrainingRun::Result& result);

 private:
  // Ends the run of `process` with `result` unless `process` is not the
  // current one (a stale signal).
  void Conclude(QProcess* process, Result result);
  void ReadOutput(QProcess* process);

  QProcess* process_ = nullptr;
  QFile* output_log_ = nullptr;  // Children of process_; null when not open.
  QFile* error_log_ = nullptr;
  QByteArray stderr_;  // The end of this run's stderr.
  QString output_log_path_;
  QString error_log_path_;
};

Q_DECLARE_METATYPE(TrainingRun::Result)

// Message for a run that did not succeed: the reason, the end of stderr and
// the paths of both log files.
QString TrainingFailureMessage(const TrainingRun::Result& result);

#endif  // TRAININGRUN_H
