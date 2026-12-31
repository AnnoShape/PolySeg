#include "batchdetectcontroller.h"

bool BatchDetectController::Start(IPluginServeSession* session, const QStringList& image_paths,
                                  Hooks hooks)
{
  if (running_)
  {
    return false;
  }
  if (session != session_)
  {
    // Nothing is known about what another session runs: start it before the first request
    started_session_ = nullptr;
  }
  session_ = session;
  hooks_ = std::move(hooks);
  images_ = image_paths;
  next_ = 0;
  consecutive_failures_ = 0;
  summary_ = BatchDetectSummary();
  summary_.total = static_cast<int>(images_.size());
  running_ = true;
  connect(session_, &IPluginServeSession::Ready, this, &BatchDetectController::OnReady);
  connect(session_, &IPluginServeSession::Result, this, &BatchDetectController::OnResult);
  connect(session_, &IPluginServeSession::Failed, this, &BatchDetectController::OnFailed);
  ProcessNext();
  return true;
}

void BatchDetectController::Cancel()
{
  if (!running_)
  {
    return;
  }
  summary_.cancelled = true;
  session_->Stop();
  Finish(QString());
}

void BatchDetectController::ProcessNext()
{
  if (!running_)
  {
    return;
  }
  while (next_ < images_.size() && Skips(images_[next_]))
  {
    ++summary_.skipped;
    ++next_;
  }
  if (next_ >= images_.size())
  {
    Finish(QString());
    return;
  }
  emit Progress(next_, summary_.total, images_[next_]);
  if (!running_)
  {
    return;  // Cancelled from a Progress slot
  }

  PluginServeStart spec;
  QString error;
  if (!hooks_.start_spec(&spec, &error))
  {
    session_->Stop();
    Finish(error.isEmpty() ? QString("The plugin cannot be started") : error);
    return;
  }
  if (session_ == started_session_ && spec == running_spec_ &&
      session_->GetState() == IPluginServeSession::State::kReady)
  {
    SendRequest();
    return;
  }
  // First start, restart after a failure, or the start parameters changed
  const bool approved = hooks_.approve();
  if (!running_)
  {
    return;  // Cancelled while approving (a trust dialog runs an event loop)
  }
  if (!approved)
  {
    session_->Stop();
    Finish(kNotApproved);
    return;
  }
  running_spec_ = spec;
  started_session_ = session_;
  starting_ = true;
  session_->Start(spec);
}

void BatchDetectController::SendRequest()
{
  const QString image = images_[next_];
  if (Skips(image))
  {
    // Left out while the plugin started
    ++summary_.skipped;
    ++next_;
    ProcessNext();
    return;
  }
  const bool approved = hooks_.approve();
  if (!running_)
  {
    return;  // Cancelled while approving
  }
  if (!approved)
  {
    session_->Stop();
    Finish(kNotApproved);
    return;
  }
  if (hooks_.prompt && !session_->SupportsPrompts())
  {
    Finish(kNoPrompts);
    return;
  }
  QString error;
  const QString file = hooks_.plugin_image ? hooks_.plugin_image(image, &error) : image;
  if (file.isEmpty())
  {
    if (MarkFailed(error))
    {
      ++next_;
      ProcessNext();
    }
    return;
  }
  // Informative only: an unknown size is sent as 0 x 0
  const QSize size =
      hooks_.image_size ? hooks_.image_size(image).expandedTo(QSize(0, 0)) : QSize(0, 0);
  if (hooks_.prompt)
    session_->SetPrompt(hooks_.prompt());
  pending_id_ = session_->Detect(file, size.width(), size.height(), hooks_.image_timeout_ms());
  if (pending_id_.isEmpty() && MarkFailed("Plugin is not ready for requests"))
  {
    ++next_;
    ProcessNext();
  }
}

void BatchDetectController::OnReady()
{
  if (!running_ || !starting_)
  {
    return;
  }
  starting_ = false;
  SendRequest();
}

void BatchDetectController::OnResult(const PluginServeResult& result)
{
  if (!running_ || pending_id_.isEmpty() || result.id != pending_id_)
  {
    return;
  }
  pending_id_.clear();
  QString error = result.error;
  if (Skips(images_[next_]))
  {
    ++summary_.skipped;  // Neither a success nor a failure of the plugin
  }
  else
  {
    const Outcome outcome = result.success
                                ? hooks_.handle_result(images_[next_], result.detections, &error)
                                : Outcome::kFailed;
    if (outcome != Outcome::kFailed)
    {
      ++summary_.succeeded;
      summary_.detected += outcome == Outcome::kDetected ? 1 : 0;
      consecutive_failures_ = 0;
    }
    else if (!MarkFailed(error))
    {
      return;
    }
  }
  ++next_;
  ProcessNext();
}

void BatchDetectController::OnFailed(const QString& reason)
{
  if (!running_)
  {
    return;
  }
  if (starting_)
  {
    starting_ = false;
    Finish("Plugin failed to start: " + reason);
    return;
  }
  if (pending_id_.isEmpty())
  {
    return;  // Between requests: the next image restarts the plugin
  }
  pending_id_.clear();
  if (MarkFailed(reason))
  {
    ++next_;
    ProcessNext();
  }
}

bool BatchDetectController::MarkFailed(const QString& reason)
{
  ++summary_.failed;
  ++consecutive_failures_;
  emit ImageFailed(images_[next_], reason);
  if (!running_)
  {
    return false;  // Cancelled from an ImageFailed slot
  }
  if (consecutive_failures_ < kMaxConsecutiveFailures)
  {
    return true;
  }
  session_->Stop();
  Finish(QString("Stopped after %1 failed images in a row. Last error: %2")
             .arg(kMaxConsecutiveFailures)
             .arg(reason));
  return false;
}

bool BatchDetectController::Skips(const QString& image_path) const
{
  return hooks_.skip && hooks_.skip(image_path);
}

void BatchDetectController::Finish(const QString& stop_reason)
{
  running_ = false;
  starting_ = false;
  pending_id_.clear();
  session_->disconnect(this);
  summary_.stop_reason = stop_reason;
  emit Progress(summary_.succeeded + summary_.failed + summary_.skipped, summary_.total, QString());
  emit Finished(summary_);
}
