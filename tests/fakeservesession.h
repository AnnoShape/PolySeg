#ifndef FAKESERVESESSION_H
#define FAKESERVESESSION_H

#include <QJsonArray>
#include <QList>

#include "pluginservesession.h"

// IPluginServeSession without a process: records starts, requests and stops;
// the test plays the plugin with the Emit* calls.
class FakeServeSession : public IPluginServeSession
{
 public:
  struct Request
  {
    QString id;
    QString image_path;
    int width = 0;
    int height = 0;
    int timeout_ms = 0;
    QJsonObject prompt;
  };

  void Start(const PluginServeStart& start) override
  {
    starts.append(start);
    state_ = State::kStarting;
    if (auto_ready)
    {
      EmitReady();
    }
  }

  QString Detect(const QString& image_path, int width, int height, int timeout_ms) override
  {
    if (state_ != State::kReady || refuse_detect)
    {
      return QString();
    }
    const QString id = QString::number(requests.size() + 1);
    requests.append({id, image_path, width, height, timeout_ms, TakePrompt()});
    state_ = State::kBusy;
    return id;
  }

  void Stop() override
  {
    ++stop_count;
    state_ = State::kStopped;
  }

  State GetState() const override { return state_; }

  void EmitReady()
  {
    state_ = State::kReady;
    SetSupportsPrompts(supports_prompts);
    emit Ready("fake", {});
  }

  // Answers the last request (or `id` when given).
  void EmitResult(const QJsonArray& detections = {}, const QString& id = QString())
  {
    PluginServeResult result;
    result.id = id.isEmpty() ? requests.last().id : id;
    result.success = true;
    result.detections = detections;
    state_ = State::kReady;
    emit Result(result);
  }

  void EmitError(const QString& message)
  {
    PluginServeResult result;
    result.id = requests.last().id;
    result.error = message;
    state_ = State::kReady;
    emit Result(result);
  }

  void EmitFailed(const QString& reason)
  {
    state_ = State::kStopped;
    emit Failed(reason);
  }

  bool auto_ready = true;      // Start() emits Ready at once.
  bool refuse_detect = false;  // Detect() returns no id although ready.
  QList<PluginServeStart> starts;
  QList<Request> requests;
  int stop_count = 0;
  bool supports_prompts = false;  // What the plugin says when it is ready.

 private:
  State state_ = State::kStopped;
};

#endif  // FAKESERVESESSION_H
