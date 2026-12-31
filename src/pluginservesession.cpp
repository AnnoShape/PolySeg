#include "pluginservesession.h"

#include <QDeadlineTimer>
#include <QPointer>

#include "logger.h"

namespace
{

// Lines of plugin stderr kept for failure messages, and their maximum length.
constexpr int kStderrTailLines = 20;
constexpr int kStderrTailLineChars = 500;
// Characters of an ignored stdout line quoted in the warning.
constexpr int kQuotedLineChars = 200;

QString Seconds(int milliseconds)
{
  return QString::number(milliseconds / 1000.0) + " s";
}

}  // namespace

QProcessPluginServeSession::QProcessPluginServeSession(QObject* parent)
    : IPluginServeSession(parent)
{
  timer_.setSingleShot(true);
  connect(&timer_, &QTimer::timeout, this, &QProcessPluginServeSession::OnTimeout);
}

QProcessPluginServeSession::~QProcessPluginServeSession()
{
  if (process_ != nullptr)
  {
    Release(true);
  }
  // The current process and any still in their grace period after Stop(), sharing one grace
  // period
  const QDeadlineTimer deadline(kShutdownGraceMs);
  for (QProcess* process : findChildren<QProcess*>())
  {
    process->disconnect();
    if (process->state() != QProcess::NotRunning &&
        !process->waitForFinished(static_cast<int>(deadline.remainingTime())))
    {
      process->kill();
      process->waitForFinished();
    }
  }
}

void QProcessPluginServeSession::Start(const PluginServeStart& start)
{
  if (process_ != nullptr)
  {
    Release(true);
  }
  stdout_lines_.Clear();
  stderr_lines_.Clear();
  stderr_tail_.clear();
  pending_id_.clear();
  result_queued_ = false;
  ++generation_;

  process_ = new QProcess(this);
  process_->setProcessChannelMode(QProcess::SeparateChannels);
  if (!start.working_directory.isEmpty())
  {
    process_->setWorkingDirectory(start.working_directory);
  }
  if (!start.environment.isEmpty())
  {
    process_->setProcessEnvironment(start.environment);
  }
  connect(process_, &QProcess::readyReadStandardOutput, this,
          &QProcessPluginServeSession::ReadStdout);
  connect(process_, &QProcess::readyReadStandardError, this,
          &QProcessPluginServeSession::ReadStderr);
  connect(process_, &QProcess::finished, this, &QProcessPluginServeSession::OnFinished);
  // Possibly emitted from within start(): Failed must not be
  connect(process_, &QProcess::errorOccurred, this,
          [this](QProcess::ProcessError error)
          {
            if (process_ == nullptr)
            {
              return;
            }
            if (error == QProcess::FailedToStart)
            {
              FailLater(process_, "Failed to start plugin: " + process_->errorString());
            }
            else if (error == QProcess::WriteError)
            {
              // E.g. the plugin closed its stdin: the request never arrives
              FailLater(process_, "Failed to send request to plugin: " + process_->errorString());
            }
          });

  state_ = State::kStarting;
  timeout_ms_ = start.startup_timeout_ms;
  timer_.start(timeout_ms_);
  if (start.program.isEmpty())
  {
    FailLater(process_, "Failed to start plugin: no program given");
    return;
  }
  process_->start(start.program, start.arguments);
}

QString QProcessPluginServeSession::Detect(const QString& image_path, int width, int height,
                                           int timeout_ms)
{
  if (state_ != State::kReady || process_ == nullptr)
  {
    return QString();
  }
  const QString id = QString::number(next_id_++);
  const QByteArray request =
      serveprotocol::DetectRequest(id, image_path, width, height, TakePrompt());
  if (process_->write(request) != request.size())
  {
    // Nothing usable was sent: refuse the request, the failure follows from the event loop
    FailLater(process_, "Failed to send request to plugin: " + process_->errorString());
    state_ = State::kStopped;
    return QString();
  }
  pending_id_ = id;
  state_ = State::kBusy;
  timeout_ms_ = timeout_ms;
  timer_.start(timeout_ms_);
  return id;
}

void QProcessPluginServeSession::Stop()
{
  if (process_ != nullptr)
  {
    Release(true);
  }
  state_ = State::kStopped;
  pending_id_.clear();
  result_queued_ = false;
}

void QProcessPluginServeSession::ReadStdout()
{
  QProcess* const reading = process_;
  if (reading == nullptr)
  {
    return;
  }
  stdout_lines_.Append(reading->readAllStandardOutput());
  QByteArray line;
  // A signal emitted for one line may stop or restart the session (or delete it, against the
  // rule in the header): stop at once.
  const QPointer<QProcessPluginServeSession> alive(this);
  while (alive && process_ == reading && stdout_lines_.Next(&line))
  {
    HandleLine(line);
  }
  if (alive && process_ == reading && stdout_lines_.Overflowed())
  {
    Fail("Protocol error: plugin wrote a stdout line longer than 16 MiB");
  }
}

void QProcessPluginServeSession::ReadStderr()
{
  QProcess* const reading = process_;
  if (reading == nullptr)
  {
    return;
  }
  stderr_lines_.Append(reading->readAllStandardError());
  QByteArray bytes;
  const QPointer<QProcessPluginServeSession> alive(this);
  while (alive && process_ == reading)
  {
    if (!stderr_lines_.Next(&bytes))
    {
      if (!stderr_lines_.Overflowed())
      {
        break;
      }
      bytes = stderr_lines_.TakeOverlongPart();
    }
    const QString line = QString::fromUtf8(bytes).trimmed();
    if (line.isEmpty())
    {
      continue;  // Blank lines (or a lone CR) would push the cause out of the tail
    }
    AppendToStderrTail(line);
    emit LogLine(line);
  }
}

void QProcessPluginServeSession::HandleLine(const QByteArray& line)
{
  const serveprotocol::Message message = serveprotocol::Parse(line);
  switch (message.type)
  {
    case serveprotocol::MessageType::kEmpty:
      break;
    case serveprotocol::MessageType::kNotJson:
      Warn("Ignored plugin stdout line that is not a JSON object: " +
           QString::fromUtf8(line.trimmed().left(kQuotedLineChars)));
      break;
    case serveprotocol::MessageType::kUnknown:
      Warn(QString("Ignored plugin message of unknown type \"%1\"").arg(message.type_name));
      break;
    case serveprotocol::MessageType::kReady:
      HandleReady(message);
      break;
    case serveprotocol::MessageType::kResult:
      HandleResult(message.result);
      break;
  }
}

void QProcessPluginServeSession::HandleReady(const serveprotocol::Message& message)
{
  if (state_ != State::kStarting)
  {
    Warn("Ignored repeated ready message");
    return;
  }
  if (message.protocol != serveprotocol::kVersion)
  {
    Fail(QString("Plugin speaks serve protocol %1; PolySeg supports protocol %2")
             .arg(message.protocol_text)
             .arg(serveprotocol::kVersion));
    return;
  }
  timer_.stop();
  state_ = State::kReady;
  SetSupportsPrompts(message.prompts);
  emit Ready(message.name, message.classes);
}

void QProcessPluginServeSession::HandleResult(const PluginServeResult& result)
{
  if (state_ != State::kBusy || result.id != pending_id_)
  {
    Warn(QString("Ignored result for request \"%1\" (pending request: \"%2\")")
             .arg(result.id, pending_id_));
    return;
  }
  timer_.stop();
  pending_id_.clear();
  // Delivered from the event loop: a plugin that exits right after its answer is usually seen
  // exiting by then (OnFinished), so the next request starts it again instead of being sent to
  // the dead process and charged with its exit. Until then the session stays busy.
  result_queued_ = true;
  const quint64 generation = generation_;
  QMetaObject::invokeMethod(
      this,
      [this, generation, result]()
      {
        if (generation != generation_ || !result_queued_)
        {
          return;  // Stopped or restarted meanwhile: abandoned
        }
        result_queued_ = false;
        if (state_ == State::kBusy)
        {
          state_ = State::kReady;
        }
        emit Result(result);
      },
      Qt::QueuedConnection);
}

void QProcessPluginServeSession::OnFinished(int exit_code, QProcess::ExitStatus exit_status)
{
  QProcess* const finished = process_;
  if (finished == nullptr)
  {
    return;
  }
  // Lines written just before the exit (a ready, a result, the reason on stderr)
  const QPointer<QProcessPluginServeSession> alive(this);
  ReadStderr();
  if (alive)
  {
    ReadStdout();
  }
  if (!alive || process_ != finished)
  {
    return;
  }
  if (result_queued_)
  {
    // It answered the request and then exited: not a failure of that request
    spdlog::warn("Plugin serve session: plugin exited after its last result");
    Release(false);
    state_ = State::kStopped;
    return;
  }
  const QString how = exit_status == QProcess::CrashExit
                          ? QString("crashed")
                          : QString("exited with code %1").arg(exit_code);
  switch (state_)
  {
    case State::kStarting:
      Fail("Plugin " + how + " before it was ready");
      break;
    case State::kBusy:
      Fail("Plugin " + how + " while processing a request");
      break;
    default:
      Fail("Plugin " + how + " unexpectedly");
      break;
  }
}

void QProcessPluginServeSession::OnTimeout()
{
  if (state_ == State::kStarting)
  {
    Fail("Plugin was not ready within " + Seconds(timeout_ms_));
  }
  else if (state_ == State::kBusy)
  {
    Fail(QString("No result for request \"%1\" within %2").arg(pending_id_, Seconds(timeout_ms_)));
  }
}

void QProcessPluginServeSession::Fail(const QString& reason)
{
  // A LogLine slot may stop or restart the session (or delete it): then this failure is void
  const QPointer<QProcessPluginServeSession> alive(this);
  const QProcess* const failing = process_;
  ReadStderr();
  if (!alive || process_ != failing)
  {
    return;
  }
  const QString unfinished = QString::fromUtf8(stderr_lines_.TakeRemainder()).trimmed();
  if (!unfinished.isEmpty())
  {
    AppendToStderrTail(unfinished);
    emit LogLine(unfinished);
    if (!alive || process_ != failing)
    {
      return;
    }
  }
  QString message = reason;
  if (!stderr_tail_.isEmpty())
  {
    message += "\n\nPlugin stderr (last lines):\n" + stderr_tail_.join('\n');
  }
  if (process_ != nullptr)
  {
    Release(false);
  }
  state_ = State::kStopped;
  pending_id_.clear();
  result_queued_ = false;
  spdlog::error("Plugin serve session failed: {}", message.toStdString());
  emit Failed(message);
}

void QProcessPluginServeSession::FailLater(QProcess* process, const QString& reason)
{
  const QPointer<QProcess> failed(process);
  QTimer::singleShot(0, this,
                     [this, failed, reason]()
                     {
                       if (failed != nullptr && process_ == failed)
                       {
                         Fail(reason);
                       }
                     });
}

void QProcessPluginServeSession::AppendToStderrTail(const QString& line)
{
  stderr_tail_.append(line.left(kStderrTailLineChars));
  while (stderr_tail_.size() > kStderrTailLines)
  {
    stderr_tail_.removeFirst();
  }
}

void QProcessPluginServeSession::Warn(const QString& message)
{
  spdlog::warn("{}", message.toStdString());
  emit Warning(message);
}

void QProcessPluginServeSession::Release(bool graceful)
{
  QProcess* const process = process_;
  process_ = nullptr;
  timer_.stop();
  process->disconnect(this);
  if (process->state() == QProcess::NotRunning)
  {
    process->deleteLater();
    return;
  }
  connect(process, &QProcess::finished, process, &QObject::deleteLater);
  if (!graceful)
  {
    process->kill();
    return;
  }
  process->write(serveprotocol::ShutdownRequest());
  process->closeWriteChannel();
  QTimer::singleShot(kShutdownGraceMs, process, [process]() { process->kill(); });
}
