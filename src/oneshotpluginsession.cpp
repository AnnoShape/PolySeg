#include "oneshotpluginsession.h"

#include <QDeadlineTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QStringList>

#include "logger.h"

namespace
{

// Upper bound for reaping killed plugins in the destructor.
constexpr int kKillWaitMs = 5000;
// Limits of the plugin output quoted in an error message.
constexpr int kTailLines = 20;
constexpr int kTailChars = 2000;

// True for an object that looks like detect output rather than a log message in JSON.
bool IsOutputObject(const QJsonObject& object)
{
  return object.contains("detections") || object.contains("success") || object.contains("status");
}

// The JSON object in plugin stdout: the whole output, or else the first
// object in it that looks like detect output (log lines before or after it, also with braces,
// are skipped), or else the first object at all. False when there is none or the whole output is
// JSON but not an object.
bool FindOutputObject(const QByteArray& output, QJsonObject* found_object)
{
  QJsonParseError error{};
  const QJsonDocument whole = QJsonDocument::fromJson(output, &error);
  if (error.error == QJsonParseError::NoError)
  {
    *found_object = whole.object();
    return whole.isObject();
  }
  bool found = false;
  qsizetype from = 0;
  while ((from = output.indexOf('{', from)) >= 0)
  {
    // An object followed by more output is "garbage at end": parse it again without the rest
    const QByteArray rest = output.mid(from);
    QJsonDocument document = QJsonDocument::fromJson(rest, &error);
    qsizetype length = rest.size();
    if (error.error == QJsonParseError::GarbageAtEnd)
    {
      length = error.offset;
      document = QJsonDocument::fromJson(rest.left(length), &error);
    }
    if (error.error != QJsonParseError::NoError || !document.isObject())
    {
      ++from;
      continue;
    }
    const QJsonObject object = document.object();
    if (IsOutputObject(object))
    {
      *found_object = object;
      return true;
    }
    if (!found)
    {
      *found_object = object;
      found = true;
    }
    from += length;  // Braces inside this object are not output objects
  }
  return found;
}

// The last `kTailLines` lines and `kTailChars` characters of `bytes`.
QString Tail(const QByteArray& bytes)
{
  QStringList lines = QString::fromUtf8(bytes).trimmed().split('\n');
  if (lines.size() > kTailLines)
  {
    lines = lines.mid(lines.size() - kTailLines);
  }
  return lines.join('\n').right(kTailChars);
}

// ParseOneShotOutput; `plugin_error` tells whether the plugin reported the error itself.
PluginServeResult ParseOutput(const QByteArray& output, bool* plugin_error)
{
  PluginServeResult result;
  *plugin_error = false;
  QJsonObject root;
  if (!FindOutputObject(output, &root))
  {
    result.error = "Plugin did not return valid JSON output";
    return result;
  }
  if ((root.contains("success") && !root.value("success").toBool()) ||
      root.value("status").toString() == "error")
  {
    *plugin_error = true;
    result.error = root.value("error").toString(root.value("message").toString());
    if (result.error.isEmpty())
    {
      result.error = "Plugin reported an error";
    }
    return result;
  }
  if (!root.value("detections").isArray())
  {
    result.error = "Plugin output has no detections array";
    return result;
  }
  result.success = true;
  result.detections = root.value("detections").toArray();
  return result;
}

}  // namespace

PluginServeResult ParseOneShotOutput(const QByteArray& output)
{
  bool plugin_error = false;
  return ParseOutput(output, &plugin_error);
}

PluginServeResult InterpretOneShotRun(const PluginRunResult& run)
{
  if (!run.standard_error.isEmpty())
  {
    spdlog::info("Plugin stderr:\n{}", run.standard_error.toStdString());
  }
  PluginServeResult result;
  if (run.exit_status != QProcess::NormalExit)
  {
    result.error = "Plugin crashed";
  }
  else
  {
    bool plugin_error = false;
    result = ParseOutput(run.output, &plugin_error);
    if (run.exit_code != 0 && !plugin_error)
    {
      // The exit code says why; the output may be a traceback, not an error object
      result = PluginServeResult();
      result.error = QString("Plugin exited with error code %1").arg(run.exit_code);
      const QString output_tail = Tail(run.output);
      if (!output_tail.isEmpty())
      {
        result.error += "\n\nPlugin output (last lines):\n" + output_tail;
      }
    }
  }
  const QString stderr_tail = PluginStderrTail(run.standard_error);
  if (!result.success && !stderr_tail.isEmpty())
  {
    result.error += "\n\nPlugin stderr (last lines):\n" + stderr_tail;
  }
  return result;
}

QString PluginStderrTail(const QByteArray& standard_error)
{
  return Tail(standard_error);
}

OneShotPluginSession::OneShotPluginSession(CommandBuilder builder, QObject* parent)
    : IPluginServeSession(parent), builder_(std::move(builder))
{
  timer_.setSingleShot(true);
  connect(&timer_, &QTimer::timeout, this,
          [this]()
          {
            Answer(pending_id_,
                   {QString(),
                    false,
                    {},
                    QString("Plugin did not respond within %1 s").arg(timeout_ms_ / 1000.0)});
          });
}

OneShotPluginSession::~OneShotPluginSession()
{
  // The running process and any killed by Stop() that has not finished yet
  const QDeadlineTimer deadline(kKillWaitMs);
  for (QProcess* process : findChildren<QProcess*>())
  {
    process->disconnect();
    if (process->state() != QProcess::NotRunning)
    {
      process->kill();
      process->waitForFinished(static_cast<int>(deadline.remainingTime()));
    }
  }
}

void OneShotPluginSession::Start(const PluginServeStart& /*start*/)
{
  Stop();
  state_ = State::kStarting;
  QTimer::singleShot(0, this,
                     [this]()
                     {
                       if (state_ == State::kStarting)
                       {
                         state_ = State::kReady;
                         emit Ready(QString(), {});
                       }
                     });
}

QString OneShotPluginSession::Detect(const QString& image_path, int /*width*/, int /*height*/,
                                     int timeout_ms)
{
  if (state_ != State::kReady)
  {
    return QString();
  }
  const QString id = QString::number(next_id_++);
  pending_id_ = id;
  state_ = State::kBusy;

  PluginRunRequest request;
  QString error;
  if (!builder_(image_path, &request, &error))
  {
    FailLater(id, error);
    return id;
  }
  process_ = new QProcess(this);
  if (!request.working_directory.isEmpty())
  {
    process_->setWorkingDirectory(request.working_directory);
  }
  if (!request.environment.isEmpty())
  {
    process_->setProcessEnvironment(request.environment);
  }
  connect(process_, &QProcess::finished, this, &OneShotPluginSession::OnFinished);
  connect(process_, &QProcess::errorOccurred, this,
          [this, id](QProcess::ProcessError process_error)
          {
            if (process_error == QProcess::FailedToStart && process_ != nullptr)
            {
              FailLater(id, "Failed to start plugin: " + process_->errorString());
            }
          });
  timeout_ms_ = timeout_ms;
  timer_.start(timeout_ms_);
  process_->start(request.program, request.arguments);
  return id;
}

void OneShotPluginSession::Stop()
{
  KillProcess();
  state_ = State::kStopped;
  pending_id_.clear();
}

void OneShotPluginSession::OnFinished(int exit_code, QProcess::ExitStatus exit_status)
{
  PluginRunResult run;
  run.started = true;
  run.exit_code = exit_code;
  run.exit_status = exit_status;
  run.output = process_->readAllStandardOutput();
  run.standard_error = process_->readAllStandardError();
  Answer(pending_id_, InterpretOneShotRun(run));
}

void OneShotPluginSession::FailLater(const QString& id, const QString& error)
{
  QTimer::singleShot(0, this, [this, id, error]() { Answer(id, {QString(), false, {}, error}); });
}

void OneShotPluginSession::Answer(QString id, PluginServeResult result)
{
  if (state_ != State::kBusy || id != pending_id_)
  {
    return;
  }
  KillProcess();
  state_ = State::kReady;
  pending_id_.clear();
  result.id = id;
  emit Result(result);
}

void OneShotPluginSession::KillProcess()
{
  timer_.stop();
  if (process_ == nullptr)
  {
    return;
  }
  QProcess* const process = process_;
  process_ = nullptr;
  process->disconnect(this);
  if (process->state() == QProcess::NotRunning)
  {
    process->deleteLater();
    return;
  }
  connect(process, &QProcess::finished, process, &QObject::deleteLater);
  process->kill();
}
