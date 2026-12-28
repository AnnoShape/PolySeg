#ifndef AIPLUGINMANAGER_H
#define AIPLUGINMANAGER_H

#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>

#include <memory>

#include "labelstore.h"
#include "plugincommand.h"

class IPluginRunner;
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

  // Plugin availability
  bool IsPluginAvailable() const;

  // Single image detection
  void RunAutoDetect(const QString& current_image_path);

  // Batch detection
  void RunBatchDetect();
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
  void RequestNextUnreviewed();
  void ClassesUpdated();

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
  void ExecutePluginCommand(const plugincommand::Invocation& invocation);
  void ParseDetectionResults(const QString& json_output);
  LabelStore Labels() const { return LabelStore(project_directory_); }

  ProjectConfig* project_config_;
  PolygonCanvas* canvas_;
  QStatusBar* status_bar_;
  QString project_directory_;
  const QStringList* image_list_;
  std::unique_ptr<IPluginRunner> plugin_runner_;
  QProcess* training_process_;
};

#endif  // AIPLUGINMANAGER_H
