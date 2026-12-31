#ifndef AIPLUGINMANAGER_H
#define AIPLUGINMANAGER_H

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QPointF>
#include <QProcess>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>

#include <functional>
#include <memory>
#include <optional>

#include "batchdetectcontroller.h"
#include "labelstore.h"
#include "plugincommand.h"
#include "trainingrun.h"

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
  // A yes/no question for the user; `accept` and `reject` label the buttons.
  struct Question
  {
    QString title;
    QString text;
    QString accept;
    QString reject;
  };
  // Returns true when the user chose `accept`.
  using QuestionHandler = std::function<bool(const Question&)>;

  explicit AIPluginManager(QObject* parent = nullptr);
  ~AIPluginManager();

  // Dependency injection
  void SetProjectConfig(ProjectConfig* config);
  void SetCanvas(PolygonCanvas* canvas);
  void SetStatusBar(QStatusBar* status_bar);
  void SetProjectDirectory(const QString& dir);
  const QString& ProjectDirectory() const { return project_directory_; }
  void SetImageList(const QStringList* list);
  // File names of images that share a label file with another image. Their .meta and
  // .txt files are never written, promoted or deleted; batch detection skips and reports them.
  void SetLabelBlockedImages(const QSet<QString>& images);
  // Path of the image shown now: the detections of a serve auto-detect are
  // applied only while its image is still shown. Unset: always applied.
  void SetCurrentImageSource(std::function<QString()> source);
  // Runs the detection plugin processes; the default, also used for a null
  // `runner`, is a QProcessPluginRunner.
  void SetPluginRunner(std::unique_ptr<IPluginRunner> runner);
  // Sessions of the background batch: `serve` for a plugin with serve_args,
  // `one_shot` for the others. Null restores the default
  // (QProcessPluginServeSession, OneShotPluginSession). Cancels a running batch.
  void SetServeSession(std::unique_ptr<IPluginServeSession> session);
  void SetOneShotSession(std::unique_ptr<IPluginServeSession> session);
  // Asks the training questions (restart, stop, close); the default shows a
  // modal message box. Null restores the default.
  void SetQuestionHandler(QuestionHandler handler);
  bool Ask(const Question& question) const;

  // Plugin availability: enabled, and either the script exists or there is
  // no script and a command or interpreter is set (a binary or wrapper).
  bool IsPluginAvailable() const;
  // Why the plugin cannot run, for the user; empty when it is available.
  QString PluginUnavailableReason() const;

  // Single image detection. With serve_args it runs in the background through
  // the serve session (the model stays loaded); otherwise it blocks until the
  // plugin exits.
  void RunAutoDetect(const QString& current_image_path);

  // Click to Mask: outline of the object a prompt marks (docs/plugins.md, "Prompts").
  // Shows why it cannot work and returns false without an enabled plugin with serve mode.
  bool EnsurePromptsPossible() const;
  // Runs in the background through the serve session and ends in PromptResult with the same
  // `sequence`. While a prompt runs only the latest further one is kept; the others are dropped
  // without a result.
  void SegmentPrompt(const QString& image_path, const QJsonObject& prompt, int sequence);

  // Batch detection: asks for confirmation, then runs in the background
  // (BatchProgress, BatchFinished); the plugin's serve mode is used when
  // serve_args is set.
  void RunBatchDetect();
  // True while a batch, a serve auto-detect or a prompt runs (they share the controller).
  bool IsBatchRunning() const { return batch_->IsRunning(); }
  bool IsAutoDetectRunning() const { return auto_detect_ && batch_->IsRunning(); }
  bool IsPromptRunning() const { return prompting_ && batch_->IsRunning(); }
  void CancelBatch();
  // Stops every detection plugin process: a running batch or auto-detect is
  // cancelled and a loaded serve plugin is stopped. Training is not affected.
  void StopPlugins();
  // To be called after the plugin settings changed: stops a loaded serve
  // plugin the settings no longer use (plugin disabled or serve mode left).
  // A running batch checks the settings before each image itself and stops;
  // the change is applied once it has finished.
  void OnPluginConfigChanged();

  // Training. Rescans images/ and the label files, updates the split
  // assignments (ProjectConfig::PruneImageSplits(), UpdateImageSplits()) and
  // writes splits/*.txt and data.yaml before the plugin is started.
  // While a training runs it asks whether to stop it and start a new one.
  void RunTrainModel();
  bool IsTrainingRunning() const { return training_->IsRunning(); }
  // Kills a running training (no question); TrainingComplete(false) and
  // TrainingRunning(false) are emitted before it returns.
  void StopTraining();
  // Writes <project>/data.yaml (trainingdataset::DataYaml()) atomically;
  // `val_count` and `test_count` are the images in splits/val.txt and
  // splits/test.txt. Returns false and the reason in `error` when it cannot be
  // written.
  bool WriteDataYaml(int val_count, int test_count, QString* error = nullptr) const;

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
  // Emitted from the event loop after the batch ended (texts: batchreport.h).
  void BatchFinished(const BatchDetectSummary& summary);
  // A serve auto-detect started (true) or ended (false), for a lasting indicator.
  void AutoDetectRunning(bool running);
  // Outline (normalized, empty: none) for the prompt given with `sequence`.
  void PromptResult(int sequence, const QVector<QPointF>& outline);
  // The plugin cannot answer prompts at all (not started, not approved or not made for them).
  void PromptsUnavailable();
  // A training started (true) or ended (false), for a lasting indicator.
  void TrainingRunning(bool running);

 private:
  // Shows why the plugin cannot run and returns false when it is unavailable.
  bool EnsurePluginAvailable() const;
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
  // Writes the plugin's detections for one image to its .meta file. Without
  // valid detections (a successful but empty result) an existing .meta is
  // removed instead. False with the reason in `error` when the .meta cannot be
  // written or the stale one cannot be removed.
  bool WriteDetectionsMeta(const QString& image_path, const QJsonArray& detections, QString* error);
  // Approve, start, timeout and image size hooks shared by batch and serve auto-detect.
  BatchDetectController::Hooks SessionHooks(bool serve);
  // Auto-detect through the serve session, in the background.
  void RunServeAutoDetect(const QString& image_path);
  void OnServeAutoDetectFinished(const BatchDetectSummary& summary);
  void OnPromptFinished(const BatchDetectSummary& summary);
  void OnBatchFinished(const BatchDetectSummary& summary);
  void OnTrainingFinished(const TrainingRun::Result& result);
  void ExecutePluginCommand(const plugincommand::Invocation& invocation);
  // Adds the plugin's detections to the canvas. `modal`: messages and the
  // summary in message boxes (the blocking auto-detect); otherwise non-modal
  // only, for results that arrive while the user may be drawing.
  void ApplyDetections(const QJsonArray& detections, bool modal = true);
  // A warning that neither blocks nor takes the keyboard focus.
  void ShowNonModalWarning(const QString& title, const QString& text);
  LabelStore Labels() const { return LabelStore(project_directory_); }
  // True (and a status message unless `quiet`) for an image of SetLabelBlockedImages().
  bool LabelsBlocked(const QString& image_path, bool quiet = false);

  ProjectConfig* project_config_;
  PolygonCanvas* canvas_;
  QStatusBar* status_bar_;
  QString project_directory_;
  const QStringList* image_list_;
  std::unique_ptr<IPluginRunner> plugin_runner_;
  std::unique_ptr<IPluginServeSession> serve_session_;
  std::unique_ptr<IPluginServeSession> one_shot_session_;
  BatchDetectController* batch_;
  QSet<QString> label_blocked_images_;
  QStringList batch_blocked_;  // Images of SetLabelBlockedImages() left out of the batch.
  bool auto_detect_ = false;  // The controller runs a serve auto-detect, not a batch.
  QJsonArray auto_detect_detections_;
  QString auto_detect_image_;  // Image the running auto-detect belongs to.
  std::function<QString()> current_image_source_;
  struct Prompt
  {
    QString image_path;
    QJsonObject prompt;
    int sequence = 0;
  };
  bool prompting_ = false;  // The controller runs prompt_, not a batch.
  Prompt prompt_;
  QVector<QPointF> prompt_outline_;
  std::optional<Prompt> next_prompt_;  // Came while prompt_ ran.
  QString last_failure_;  // Reason of the last failed image.
  // OnPluginConfigChanged() came while a batch ran: applied when it finishes.
  bool plugin_config_changed_ = false;
  TrainingRun* training_;
  QString training_project_;  // Project directory of the running training.
  QuestionHandler question_handler_;
};

#endif  // AIPLUGINMANAGER_H
