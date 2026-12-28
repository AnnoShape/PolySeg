#ifndef AIPLUGINMANAGER_H
#define AIPLUGINMANAGER_H

#include <QJsonArray>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>

#include <memory>

#include "batchdetectcontroller.h"
#include "labelstore.h"
#include "plugincommand.h"

class IPluginRunner;
class IPluginServeSession;
struct PluginRunRequest;
class ProjectConfig;
class PolygonCanvas;
class QStatusBar;

class AIPluginManager : public QObject
{
  Q_OBJECT

 public:
  explicit AIPluginManager(QObject* parent = nullptr);
  ~AIPluginManager();

  // Dependency injection
  void SetProjectConfig(ProjectConfig* config);
  void SetCanvas(PolygonCanvas* canvas);
  void SetStatusBar(QStatusBar* status_bar);
  void SetProjectDirectory(const QString& dir);
  const QString& ProjectDirectory() const { return project_directory_; }
  void SetImageList(const QStringList* list);
  // Runs the detection plugin processes; the default, also used for a null
  // `runner`, is a QProcessPluginRunner.
  void SetPluginRunner(std::unique_ptr<IPluginRunner> runner);
  // Sessions of the background batch: `serve` for a plugin with serve_args,
  // `one_shot` for the others. Null restores the default
  // (QProcessPluginServeSession, OneShotPluginSession). Cancels a running batch.
  void SetServeSession(std::unique_ptr<IPluginServeSession> session);
  void SetOneShotSession(std::unique_ptr<IPluginServeSession> session);

  // Plugin availability
  bool IsPluginAvailable() const;

  // Single image detection. With serve_args it runs in the background through
  // the serve session (the model stays loaded); otherwise it blocks until the
  // plugin exits.
  void RunAutoDetect(const QString& current_image_path);

  // Batch detection: asks for confirmation, then runs in the background
  // (BatchProgress, BatchFinished); the plugin's serve mode is used when
  // serve_args is set.
  void RunBatchDetect();
  bool IsBatchRunning() const { return batch_->IsRunning(); }
  void CancelBatch();
  // Stops every detection plugin process: a running batch or auto-detect is
  // cancelled and a loaded serve plugin is stopped. Training is not affected.
  void StopPlugins();
  // To be called after the plugin settings changed: stops a loaded serve
  // plugin the settings no longer use (plugin disabled or serve mode left).
  // A running batch checks the settings before each image itself and stops;
  // the change is applied once it has finished.
  void OnPluginConfigChanged();
  // Runs the plugin on one image and writes its .meta file. Runs nothing
  // unless the plugin is approved (see plugintrust.h).
  void BatchDetectOnImage(const QString& image_path);

  // Training
  void RunTrainModel();
  // Writes <project>/data.yaml (dataset paths and class names) atomically.
  // Returns false and the reason in `error` when it cannot be written.
  bool WriteDataYaml(QString* error = nullptr) const;

  // Model registration
  void PromptModelRegistration();
  void RegisterModelManually();

  // Meta file operations
  // Return false (and emit StatusMessage) when the file could not be written.
  bool SaveToMetaFile(const QString& image_path);
  void LoadFromMetaFile(const QString& image_path);
  bool PromoteMetaToApproved(const QString& image_path);
  void DeleteMetaFile(const QString& image_path);
  int CountUnreviewedImages() const;

 signals:
  void DetectionComplete(int count);
  void TrainingComplete(bool success);
  void StatusMessage(const QString& message, int timeout = 0);
  void ClassesUpdated();
  void BatchProgress(int done, int total, const QString& image_path);
  // Emitted from the event loop after the batch ended. `report` is the
  // summary for the user; empty when it was cancelled or not approved.
  void BatchFinished(const BatchDetectSummary& summary, const QString& report);

 private:
  // Program and arguments for the configured plugin (see plugincommand.h).
  // `args_field` names the template's setting in error messages.
  plugincommand::Invocation BuildInvocation(const QString& args_template,
                                            const QString& args_field,
                                            const QMap<QString, QString>& variables) const;
  // Logs and shows the notice for an ignored legacy env_setup, if any. Called
  // once per user action (one detect, one training, one batch).
  void AnnounceIgnoredEnvSetup();
  // True when the user trusts the current plugin (asks if new or changed);
  // otherwise reports that nothing was run.
  bool ApprovePlugin();
  // Project and plugin settings as {placeholders}.
  QMap<QString, QString> PluginVariables() const;
  // One-shot detect command for one image; false with the reason in `error`.
  bool BuildDetectRequest(const QString& image_path, PluginRunRequest* request,
                          QString* error) const;
  // Start parameters of a detection session started in serve mode (`serve`)
  // or one-shot mode. False with the reason in `error` when the current
  // settings do not allow it (plugin disabled, the mode changed, invalid
  // serve_args).
  bool SessionStart(bool serve, PluginServeStart* start, QString* error) const;
  // Writes the plugin's detections for one image to its .meta file (nothing
  // without valid detections). False with the reason in `error`.
  bool WriteDetectionsMeta(const QString& image_path, const QJsonArray& detections, QString* error);
  // Approve, start and timeout hooks shared by batch and serve auto-detect.
  BatchDetectController::Hooks SessionHooks(bool serve);
  // Auto-detect through the serve session, in the background.
  void RunServeAutoDetect(const QString& image_path);
  void OnServeAutoDetectFinished(const BatchDetectSummary& summary);
  void OnBatchFinished(const BatchDetectSummary& summary);
  void ExecutePluginCommand(const plugincommand::Invocation& invocation);
  void ParseDetectionResults(const QString& json_output);
  LabelStore Labels() const { return LabelStore(project_directory_); }

  ProjectConfig* project_config_;
  PolygonCanvas* canvas_;
  QStatusBar* status_bar_;
  QString project_directory_;
  const QStringList* image_list_;
  std::unique_ptr<IPluginRunner> plugin_runner_;
  std::unique_ptr<IPluginServeSession> serve_session_;
  std::unique_ptr<IPluginServeSession> one_shot_session_;
  BatchDetectController* batch_;
  int batch_skipped_ = 0;     // Approved images left out of the running batch.
  int batch_detected_ = 0;    // Images of the running batch with a .meta file.
  bool auto_detect_ = false;  // The controller runs a serve auto-detect, not a batch.
  QJsonArray auto_detect_detections_;
  qint64 auto_detect_pixmap_key_ = 0;  // Image the running auto-detect belongs to.
  QString last_failure_;               // Reason of the last failed image.
  // OnPluginConfigChanged() came while a batch ran: applied when it finishes.
  bool plugin_config_changed_ = false;
  QProcess* training_process_;
};

#endif  // AIPLUGINMANAGER_H
