#ifndef BATCHDETECTCONTROLLER_H
#define BATCHDETECTCONTROLLER_H

#include <QJsonArray>
#include <QObject>
#include <QString>
#include <QStringList>

#include <functional>

#include "pluginservesession.h"

struct BatchDetectSummary
{
  int total = 0;
  int succeeded = 0;  // Result handled (with or without detections).
  int failed = 0;
  int skipped = 0;  // Left out by Hooks::skip while the batch ran.
  bool cancelled = false;
  // Non-empty: stopped before the end (not approved, invalid start, start failed, failures).
  QString stop_reason;
};

// Runs a plugin over a list of images in the background through an
// IPluginServeSession, one request at a time, driven by the session's signals
// (no event loop of its own, nothing blocks the caller).
//
// - The plugin is (re)started when the session is not ready or its start
//   parameters changed (e.g. plugin settings), always after `approve`.
// - `approve` is also asked before each request; a denial stops the batch.
// - `start_spec` is read before each image; when it fails (e.g. the plugin
//   was disabled meanwhile) the batch stops with its error.
// - `skip` is asked before each request and again before its result is
//   handled; a skipped image is counted apart, neither succeeded nor failed.
// - An image without a result (timeout, crash, plugin error) is marked failed
//   and the next one continues, restarting the plugin if it died;
//   kMaxConsecutiveFailures failures in a row stop the batch.
// - A plugin that fails to start stops the batch with the reason.
// - Cancel() abandons the pending request and stops the plugin.
// Results already handled stay handled: the caller writes them per image.
class BatchDetectController : public QObject
{
  Q_OBJECT

 public:
  static constexpr int kMaxConsecutiveFailures = 3;
  // BatchDetectSummary::stop_reason after a trust denial.
  static constexpr char kNotApproved[] = "Plugin not approved";

  struct Hooks
  {
    // Trust gate (plugintrust.h), asked before every plugin start and request.
    std::function<bool()> approve;
    // How the plugin starts; read before each image, a change restarts it.
    // False with `error` stops the batch (and the plugin).
    std::function<bool(PluginServeStart* start, QString* error)> start_spec;
    // Milliseconds one image may take; read before each request.
    std::function<int()> image_timeout_ms;
    // Handles one successful result; false marks the image failed with `error`.
    std::function<bool(const QString& image_path, const QJsonArray& detections, QString* error)>
        handle_result;
    // Optional: true leaves the image out (e.g. approved by the user meanwhile).
    std::function<bool(const QString& image_path)> skip;
  };

  using QObject::QObject;

  // Starts processing `image_paths` with `session`; false (nothing started)
  // while a batch is running. The session must outlive the batch.
  bool Start(IPluginServeSession* session, const QStringList& image_paths, Hooks hooks);
  void Cancel();
  bool IsRunning() const { return running_; }

 signals:
  // `done` images finished (succeeded, failed or skipped) of `total`; `current_image`
  // is being processed (empty at the end).
  void Progress(int done, int total, const QString& current_image);
  void ImageFailed(const QString& image_path, const QString& reason);
  void Finished(const BatchDetectSummary& summary);

 private:
  void ProcessNext();
  void SendRequest();
  void OnReady();
  void OnResult(const PluginServeResult& result);
  void OnFailed(const QString& reason);
  // Marks the current image failed; false when that stopped the batch.
  bool MarkFailed(const QString& reason);
  bool Skips(const QString& image_path) const;
  void Finish(const QString& stop_reason);

  IPluginServeSession* session_ = nullptr;
  Hooks hooks_;
  QStringList images_;
  int next_ = 0;  // Index of the current image.
  int consecutive_failures_ = 0;
  bool running_ = false;
  bool starting_ = false;                           // Waiting for Ready after a start.
  QString pending_id_;                              // Request in flight.
  IPluginServeSession* started_session_ = nullptr;  // Last session this controller started.
  PluginServeStart running_spec_;                   // What it was started with.
  BatchDetectSummary summary_;
};

#endif  // BATCHDETECTCONTROLLER_H
