#ifndef BATCHDETECTCONTROLLER_H
#define BATCHDETECTCONTROLLER_H

#include <QJsonArray>
#include <QObject>
#include <QSize>
#include <QString>
#include <QStringList>

#include <functional>

#include "pluginservesession.h"

struct BatchDetectSummary
{
  int total = 0;
  int succeeded = 0;  // Result handled (with or without detections).
  int detected = 0;   // Of the succeeded ones, those with detections (Outcome::kDetected).
  int failed = 0;
  int skipped = 0;  // Left out by Hooks::skip, before or while the batch ran.
  bool cancelled = false;
  // Non-empty: stopped before the end (not approved, invalid start, start failed, failures).
  QString stop_reason;
  // File names of images the caller never passed to Start() because they share
  // their label file; filled in by the caller, not counted in `total`.
  QStringList shared_label_images;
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
  static constexpr char kNoPrompts[] =
      "The configured plugin does not answer clicks. Click to Mask needs one that does, for "
      "example the Segment Anything plugin (docs/example-plugins.md).";

  // What Hooks::handle_result did with a result.
  enum class Outcome
  {
    kFailed,        // The image counts as failed.
    kNothingFound,  // Handled, no usable detections.
    kDetected,      // Handled, with detections.
  };

  struct Hooks
  {
    // Trust gate (plugintrust.h), asked before every plugin start and request.
    std::function<bool()> approve;
    // How the plugin starts; read before each image, a change restarts it.
    // False with `error` stops the batch (and the plugin).
    std::function<bool(PluginServeStart* start, QString* error)> start_spec;
    // Milliseconds one image may take; read before each request.
    std::function<int()> image_timeout_ms;
    // Optional: the file the plugin reads for an image (raw data is rendered first); empty
    // with `error` marks the image failed. Everything else keeps using the image's own path.
    std::function<QString(const QString& image_path, QString* error)> plugin_image;
    // Handles one successful result; kFailed marks the image failed with `error`.
    std::function<Outcome(const QString& image_path, const QJsonArray& detections, QString* error)>
        handle_result;
    // Optional: pixel size sent with the request; 0 x 0 (also when unset) means unknown.
    std::function<QSize(const QString& image_path)> image_size;
    // Optional: true leaves the image out (e.g. approved by the user meanwhile).
    std::function<bool(const QString& image_path)> skip;
    // Optional: prompt sent with the request. A plugin that does not answer prompts stops the
    // batch with kNoPrompts; it would return every object of the image.
    std::function<QJsonObject()> prompt;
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
