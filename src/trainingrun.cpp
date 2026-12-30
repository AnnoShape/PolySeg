#include "trainingrun.h"

#include <QDeadlineTimer>
#include <QDir>
#include <QFile>

#include "logger.h"
#include "oneshotpluginsession.h"

#ifdef Q_OS_UNIX
#include <signal.h>
#include <unistd.h>
#endif

namespace
{

// Upper bound for reaping killed processes in the destructor.
constexpr int kKillWaitMs = 5000;
// stderr kept for the failure message; PluginStderrTail() quotes less.
constexpr qsizetype kStderrKeepBytes = 64 * 1024;

// Opens `path` for appending; null (and a warning) when it cannot be opened.
QFile* OpenLog(const QString& path, QObject* parent)
{
  auto* file = new QFile(path, parent);
  if (!file->open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Append))
  {
    spdlog::warn("Could not open training log {}: {}", path.toStdString(),
                 file->errorString().toStdString());
    delete file;
    return nullptr;
  }
  return file;
}

// Kills the process and the processes it started (on Unix its process group,
// Start() makes it the leader; on Windows its process tree): a wrapper (shell script, conda run)
// would otherwise leave the actual training running.
void KillProcessGroup(QProcess* process)
{
#ifdef Q_OS_UNIX
  const qint64 pid = process->processId();
  if (pid > 0)
  {
    ::kill(-static_cast<pid_t>(pid), SIGKILL);
  }
#elif defined(Q_OS_WIN)
  const qint64 pid = process->processId();
  if (pid > 0)
  {
    QProcess::execute(QStringLiteral("taskkill"), {QStringLiteral("/F"), QStringLiteral("/T"),
                                                   QStringLiteral("/PID"), QString::number(pid)});
  }
#endif
  process->kill();
}

}  // namespace

TrainingRun::TrainingRun(QObject* parent) : QObject(parent) {}

TrainingRun::~TrainingRun()
{
  const QDeadlineTimer deadline(kKillWaitMs);
  for (QProcess* process : findChildren<QProcess*>(Qt::FindDirectChildrenOnly))
  {
    process->disconnect(this);
    if (process->state() != QProcess::NotRunning)
    {
      KillProcessGroup(process);
      process->waitForFinished(static_cast<int>(deadline.remainingTime()));
    }
  }
}

QString TrainingRun::OutputLogPath(const QString& log_directory)
{
  return log_directory + "/training_output.log";
}

QString TrainingRun::ErrorLogPath(const QString& log_directory)
{
  return log_directory + "/training_error.log";
}

bool TrainingRun::Start(const QString& program, const QStringList& arguments,
                        const QString& working_directory, const QString& log_directory)
{
  if (IsRunning())
  {
    return false;
  }
  QDir().mkpath(log_directory);
  output_log_path_ = OutputLogPath(log_directory);
  error_log_path_ = ErrorLogPath(log_directory);
  stderr_.clear();

  auto* process = new QProcess(this);
  process_ = process;
  process->setProcessChannelMode(QProcess::SeparateChannels);
  process->setWorkingDirectory(working_directory);
#ifdef Q_OS_UNIX
  // Its own process group, so that Stop() reaches the processes it starts.
  process->setChildProcessModifier([]() { ::setpgid(0, 0); });
#endif
  output_log_ = OpenLog(output_log_path_, process);
  error_log_ = OpenLog(error_log_path_, process);
  spdlog::info("Training working directory: {}", working_directory.toStdString());
  spdlog::info("Training logs: {}", output_log_path_.toStdString());

  // Every handler names its process: one that is no longer current is ignored.
  connect(process, &QProcess::readyReadStandardOutput, this,
          [this, process]() { ReadOutput(process); });
  connect(process, &QProcess::readyReadStandardError, this,
          [this, process]() { ReadOutput(process); });
  connect(process, &QProcess::finished, this,
          [this, process](int exit_code, QProcess::ExitStatus exit_status)
          {
            Result result;
            result.exit_code = exit_code;
            if (exit_status == QProcess::CrashExit)
            {
              result.outcome = Outcome::kCrashed;
              result.error = process->errorString();
            }
            else
            {
              result.outcome = exit_code == 0 ? Outcome::kSucceeded : Outcome::kFailed;
            }
            Conclude(process, result);
          });
  // A crash is reported by `finished` too; only a failed start ends the run here.
  connect(process, &QProcess::errorOccurred, this,
          [this, process](QProcess::ProcessError error)
          {
            if (error == QProcess::FailedToStart)
            {
              Result result;
              result.outcome = Outcome::kFailedToStart;
              result.error = process->errorString();
              Conclude(process, result);
            }
          });
  process->start(program, arguments);
  return true;
}

void TrainingRun::Stop()
{
  if (process_ == nullptr)
  {
    return;
  }
  QProcess* const process = process_;
  ReadOutput(process);
  Result result;
  result.outcome = Outcome::kStopped;
  Conclude(process, result);
  if (process->state() != QProcess::NotRunning)
  {
    // Conclude() scheduled the deletion; it must wait for the process to end.
    connect(process, &QProcess::finished, process, &QObject::deleteLater);
    KillProcessGroup(process);
  }
}

void TrainingRun::ReadOutput(QProcess* process)
{
  if (process != process_)
  {
    return;
  }
  const QByteArray output = process->readAllStandardOutput();
  if (!output.isEmpty())
  {
    spdlog::info("{}", output.toStdString());
    if (output_log_ != nullptr)
    {
      output_log_->write(output);
      output_log_->flush();
    }
  }
  const QByteArray error_output = process->readAllStandardError();
  if (!error_output.isEmpty())
  {
    spdlog::error("{}", error_output.toStdString());
    if (error_log_ != nullptr)
    {
      error_log_->write(error_output);
      error_log_->flush();
    }
    stderr_.append(error_output);
    if (stderr_.size() > kStderrKeepBytes)
    {
      stderr_.remove(0, stderr_.size() - kStderrKeepBytes);
    }
  }
}

void TrainingRun::Conclude(QProcess* process, Result result)
{
  if (process != process_)
  {
    return;
  }
  ReadOutput(process);
  process->disconnect(this);
  process_ = nullptr;
  // Closed and deleted with the process.
  output_log_ = nullptr;
  error_log_ = nullptr;
  if (process->state() == QProcess::NotRunning)
  {
    process->deleteLater();
  }
  result.stderr_tail = PluginStderrTail(stderr_);
  result.output_log = output_log_path_;
  result.error_log = error_log_path_;
  emit Finished(result);
}

QString TrainingFailureMessage(const TrainingRun::Result& result)
{
  QString message;
  switch (result.outcome)
  {
    case TrainingRun::Outcome::kSucceeded:
      message = "Training completed successfully.";
      break;
    case TrainingRun::Outcome::kStopped:
      message = "Training was stopped.";
      break;
    case TrainingRun::Outcome::kFailedToStart:
      message = "The training command could not be started: " + result.error;
      break;
    case TrainingRun::Outcome::kCrashed:
      message = "The training process crashed.";
      break;
    case TrainingRun::Outcome::kFailed:
      message = QString("Training exited with error code %1.").arg(result.exit_code);
      break;
  }
  if (!result.stderr_tail.isEmpty())
  {
    message += "\n\nError output (last lines):\n" + result.stderr_tail;
  }
  message += "\n\nLogs:\n" + result.output_log + "\n" + result.error_log;
  return message;
}
