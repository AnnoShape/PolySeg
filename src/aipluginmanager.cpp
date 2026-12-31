#include "aipluginmanager.h"

#include <segcore/normalized_format_serializer.h>
#include <segcore/segment.h>

#include <QAbstractButton>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QMessageBox>
#include <QStatusBar>
#include <QTimer>

#include <utility>
#include <vector>

#include "atomicfile.h"
#include "batchreport.h"
#include "builtinplugins.h"
#include "classlookup.h"
#include "logger.h"
#include "modelregistrationdialog.h"
#include "oneshotpluginsession.h"
#include "pluginpoints.h"
#include "pluginrunner.h"
#include "plugintrustdialog.h"
#include "polygoncanvas.h"
#include "projectconfig.h"
#include "rawdata.h"
#include "trainingdataset.h"

namespace
{

constexpr int kPluginTimeoutMs = 30000;

constexpr char kImageChangedMessage[] =
    "Auto-detect: the image changed before the plugin answered; its detections were dropped";

// Serve mode is used when Serve Args holds more than whitespace.
bool UsesServeMode(const PluginConfig& plugin)
{
  return !plugin.serve_args.trimmed().isEmpty();
}

PluginRunRequest RunRequestFor(const plugincommand::Invocation& invocation,
                               const QString& working_directory)
{
  PluginRunRequest request;
  request.program = invocation.program;
  request.arguments = invocation.arguments;
  request.working_directory = working_directory;
  request.timeout_ms = kPluginTimeoutMs;
  return request;
}

}  // namespace

AIPluginManager::AIPluginManager(QObject* parent)
    : QObject(parent),
      project_config_(nullptr),
      canvas_(nullptr),
      status_bar_(nullptr),
      image_list_(nullptr),
      plugin_runner_(std::make_unique<QProcessPluginRunner>()),
      batch_(new BatchDetectController(this)),
      training_(new TrainingRun(this))
{
  SetServeSession(nullptr);
  SetOneShotSession(nullptr);
  connect(batch_, &BatchDetectController::Progress, this,
          [this](int done, int total, const QString& image_path)
          {
            if (!auto_detect_ && !prompting_)
            {
              emit BatchProgress(done, total, image_path);
            }
          });
  connect(batch_, &BatchDetectController::ImageFailed, this,
          [this](const QString& image_path, const QString& reason)
          {
            spdlog::warn("Detection failed for {}: {}", image_path.toStdString(),
                         reason.toStdString());
            last_failure_ = reason;
          });
  connect(batch_, &BatchDetectController::Finished, this, &AIPluginManager::OnBatchFinished);
  connect(training_, &TrainingRun::Finished, this, &AIPluginManager::OnTrainingFinished);
  SetQuestionHandler(nullptr);
}

// training_ (a child) kills a running training.
AIPluginManager::~AIPluginManager() = default;

void AIPluginManager::SetQuestionHandler(QuestionHandler handler)
{
  if (handler)
  {
    question_handler_ = std::move(handler);
    return;
  }
  question_handler_ = [this](const Question& question)
  {
    QWidget* parent = canvas_ != nullptr ? canvas_->window() : nullptr;
    // Standard buttons with the question's labels; Esc and the default reject
    QMessageBox box(QMessageBox::Question, question.title, question.text,
                    QMessageBox::Ok | QMessageBox::Cancel, parent);
    box.button(QMessageBox::Ok)->setText(question.accept);
    box.button(QMessageBox::Cancel)->setText(question.reject);
    box.setDefaultButton(QMessageBox::Cancel);
    return box.exec() == QMessageBox::Ok;
  };
}

bool AIPluginManager::Ask(const Question& question) const
{
  return question_handler_(question);
}

void AIPluginManager::SetProjectConfig(ProjectConfig* config)
{
  project_config_ = config;
}

void AIPluginManager::SetCanvas(PolygonCanvas* canvas)
{
  canvas_ = canvas;
}

void AIPluginManager::SetStatusBar(QStatusBar* status_bar)
{
  status_bar_ = status_bar;
}

void AIPluginManager::SetProjectDirectory(const QString& dir)
{
  if (dir != project_directory_)
  {
    // The plugin of the previous project is not needed any more
    CancelBatch();
    serve_session_->Stop();
  }
  project_directory_ = dir;
}

void AIPluginManager::SetLabelBlockedImages(const QSet<QString>& images)
{
  label_blocked_images_ = images;
}

bool AIPluginManager::LabelsBlocked(const QString& image_path, bool quiet)
{
  const QString name = QFileInfo(image_path).fileName();
  if (!label_blocked_images_.contains(name))
    return false;
  if (!quiet)
  {
    emit StatusMessage(
        QString("%1 shares its label file with another image: AI results not saved").arg(name),
        5000);
  }
  return true;
}

void AIPluginManager::SetImageList(const QStringList* list)
{
  image_list_ = list;
}

void AIPluginManager::SetCurrentImageSource(std::function<QString()> source)
{
  current_image_source_ = std::move(source);
}

void AIPluginManager::SetPluginRunner(std::unique_ptr<IPluginRunner> runner)
{
  plugin_runner_ = runner ? std::move(runner) : std::make_unique<QProcessPluginRunner>();
}

void AIPluginManager::SetServeSession(std::unique_ptr<IPluginServeSession> session)
{
  CancelBatch();
  serve_session_ = session ? std::move(session) : std::make_unique<QProcessPluginServeSession>();
}

void AIPluginManager::SetOneShotSession(std::unique_ptr<IPluginServeSession> session)
{
  CancelBatch();
  if (!session)
  {
    session = std::make_unique<OneShotPluginSession>(
        [this](const QString& image_path, PluginRunRequest* request, QString* error)
        { return BuildDetectRequest(image_path, request, error); });
  }
  one_shot_session_ = std::move(session);
}

void AIPluginManager::CancelBatch()
{
  batch_->Cancel();
}

void AIPluginManager::StopPlugins()
{
  CancelBatch();
  serve_session_->Stop();
  one_shot_session_->Stop();
}

void AIPluginManager::OnPluginConfigChanged()
{
  if (IsBatchRunning())
  {
    // It checks the settings before its next image itself; a serve plugin it leaves loaded at
    // the end (the change came during its last image, or a one-shot batch) is stopped then
    plugin_config_changed_ = true;
    return;
  }
  plugin_config_changed_ = false;
  if (project_config_ == nullptr)
  {
    return;
  }
  const PluginConfig& plugin = project_config_->GetPluginConfig();
  if (!plugin.enabled || !UsesServeMode(plugin))
  {
    serve_session_->Stop();
  }
}

bool AIPluginManager::IsPluginAvailable() const
{
  return PluginUnavailableReason().isEmpty();
}

QString AIPluginManager::PluginUnavailableReason() const
{
  if (project_config_ == nullptr)
  {
    return QStringLiteral("No project is open.");
  }

  const PluginConfig& plugin = project_config_->GetPluginConfig();
  if (!plugin.enabled)
  {
    return QStringLiteral("The AI plugin is disabled.");
  }

  // Even with a script something has to run it; a plugin without a script
  // runs its command or interpreter directly.
  if (plugin.command.trimmed().isEmpty() && plugin.interpreter.trimmed().isEmpty())
  {
    return QStringLiteral("No plugin command or interpreter is configured.");
  }
  if (plugin.script_path.isEmpty())
  {
    return {};
  }

  const QString script = plugincommand::ResolveProjectPath(plugin.script_path, project_directory_);
  if (!QFileInfo(script).isFile())
  {
    return QStringLiteral("Plugin script not found: %1").arg(QDir::toNativeSeparators(script));
  }
  return {};
}

bool AIPluginManager::EnsurePluginAvailable() const
{
  const QString reason = PluginUnavailableReason();
  if (reason.isEmpty())
  {
    return true;
  }
  QMessageBox::warning(nullptr, "Plugin Not Available",
                       QString("The AI plugin cannot run. %1\n\n"
                               "Go to Edit -> Project Settings -> Plugin Configuration to set "
                               "it up.")
                           .arg(reason));
  return false;
}

plugincommand::Invocation AIPluginManager::BuildInvocation(
    const QString& args_template, const QString& args_field,
    const QMap<QString, QString>& variables) const
{
  return plugincommand::Build(project_config_->GetPluginConfig(), args_template, variables,
                              project_directory_, args_field);
}

bool AIPluginManager::ApprovePlugin()
{
  if (plugintrust::EnsureTrustedInteractive(project_config_->GetPluginConfig(),
                                            project_directory_))
  {
    return true;
  }
  emit StatusMessage("Plugin not approved; nothing was run", 10000);
  return false;
}

void AIPluginManager::AnnounceIgnoredEnvSetup()
{
  const QString notice =
      plugincommand::IgnoredEnvSetupNotice(project_config_->GetPluginConfig().env_setup);
  if (!notice.isEmpty())
  {
    spdlog::warn("{}", notice.toStdString());
    emit StatusMessage(notice, 10000);
  }
}

void AIPluginManager::ExecutePluginCommand(const plugincommand::Invocation& invocation)
{
  if (!invocation.IsValid())
  {
    QMessageBox::critical(nullptr, "Plugin Error", invocation.error);
    return;
  }

  // The plugin runs in the project directory
  if (!project_directory_.isEmpty())
  {
    spdlog::info("Working directory: {}", project_directory_.toStdString());
  }

  spdlog::info("Executing: {}", plugincommand::FormatForLog(invocation).toStdString());
  const PluginRunResult result = plugin_runner_->Run(RunRequestFor(invocation, project_directory_));

  if (!result.started)
  {
    QMessageBox::critical(
        nullptr, "Plugin Error",
        "Failed to start plugin command:\n" + invocation.program + "\n\n" + result.error);
    return;
  }

  if (result.timed_out)
  {
    QMessageBox::warning(nullptr, "Plugin Timeout",
                         QString("Plugin did not respond within %1 seconds.\nProcess terminated.")
                             .arg(kPluginTimeoutMs / 1000));
    return;
  }

  spdlog::info("Plugin exit code: {}", result.exit_code);
  spdlog::info("Plugin output:\n{}", result.output.toStdString());

  const PluginServeResult parsed = InterpretOneShotRun(result);
  if (!parsed.success)
  {
    QMessageBox::critical(nullptr, "Plugin Error", parsed.error);
    return;
  }
  ApplyDetections(parsed.detections);
}

void AIPluginManager::ApplyDetections(const QJsonArray& detections, bool modal)
{
  const auto warn = [this, modal](const QString& title, const QString& text)
  {
    if (modal)
    {
      QMessageBox::warning(nullptr, title, text);
    }
    else
    {
      ShowNonModalWarning(title, text);
    }
  };
  int added = 0;

  // Detections are placed on the current image
  QPixmap pixmap = canvas_->GetPixmap();
  if (pixmap.isNull())
  {
    warn("No Image", "No image loaded.");
    return;
  }

  // Collect detection details for summary
  QStringList detection_details;

  for (const QJsonValue& det_val : detections)
  {
    QJsonObject det = det_val.toObject();

    QString class_name = det["class"].toString();
    double confidence = det["confidence"].toDouble(0.0);
    // Normalized points as reported by the plugin (flat array or array of pairs), validated
    // before a class is looked up or created, so a dropped detection leaves no new class behind
    const QVector<QPointF> polygon_points =
        plugin_points::ParseNormalizedPoints(det["points"].toArray());
    const QSize image_size = canvas_->GetOriginalImageSize();
    const size_t valid_points = plugin_points::NormalizedToImagePolygon(
                                    polygon_points, image_size.width(), image_size.height())
                                    .size();
    if (valid_points == 0)
    {
      continue;
    }

    const DetectionClass resolved =
        ResolveDetectionClass(*project_config_, class_name, DetectionClassId(det["class_id"]));
    if (resolved.created)
    {
      emit ClassesUpdated();
      spdlog::info("Auto-created class: {}", resolved.name.toStdString());
    }

    // The canvas scales the points to the image without rounding, clamps them to [0, 1] and
    // drops non-finite ones
    if (canvas_->AddPolygonFromNormalized(polygon_points, resolved.id))
    {
      added++;

      // Collect detection info for summary (points added, without the dropped non-finite ones)
      QString detail = QString("  #%1: class=\"%2\" (id=%3), confidence=%4%, points=%5")
                           .arg(added)
                           .arg(resolved.name)
                           .arg(resolved.id)
                           .arg(confidence * 100.0, 0, 'f', 1)
                           .arg(valid_points);
      detection_details.append(detail);
    }
  }

  // Build detailed summary message
  QString summary;
  if (added > 0)
  {
    summary = QString(
                  "Detection successful!\n\n"
                  "Added %1 detection(s):\n%2\n\n"
                  "Review and adjust as needed.")
                  .arg(added)
                  .arg(detection_details.join("\n"));
  }
  else
  {
    summary =
        "No detections were added.\n\n"
        "The plugin ran but no valid polygons were found.";
  }

  if (modal)
  {
    QMessageBox::information(nullptr, "Detection Complete", summary);
  }

  emit StatusMessage(QString("Plugin detected %1 objects").arg(added), 5000);
  emit DetectionComplete(added);
}

void AIPluginManager::RunAutoDetect(const QString& current_image_path)
{
  if (!EnsurePluginAvailable())
  {
    return;
  }

  if (current_image_path.isEmpty())
  {
    QMessageBox::warning(nullptr, "No Image", "Please load an image first.");
    return;
  }
  if (IsBatchRunning())
  {
    emit StatusMessage(prompting_     ? QString("A mask is being computed; try again")
                       : auto_detect_ ? QString("Auto-detect is already running")
                                      : QString("Batch detection is running; try Auto-Detect again "
                                                "when it has finished"),
                       5000);
    return;
  }
  if (!ApprovePlugin())
  {
    return;
  }

  const PluginConfig& plugin = project_config_->GetPluginConfig();
  AnnounceIgnoredEnvSetup();
  if (UsesServeMode(plugin))
  {
    RunServeAutoDetect(current_image_path);
    return;
  }

  // Build variable substitutions
  QMap<QString, QString> vars;
  QString error;
  const QString plugin_image = rawdata::PluginImagePath(
      project_directory_, current_image_path, project_config_->GetRawDataConfig(), &error);
  if (plugin_image.isEmpty())
  {
    QMessageBox::warning(nullptr, "Auto-Detect", "The image cannot be prepared:\n" + error);
    return;
  }
  vars["image"] = plugin_image;
  vars["project"] = project_directory_;

  // Add all plugin settings as variables
  for (auto it = plugin.settings.begin(); it != plugin.settings.end(); ++it)
  {
    vars[it.key()] = it.value();
  }

  ExecutePluginCommand(BuildInvocation(plugin.detect_args, QStringLiteral("detect_args"), vars));
}

BatchDetectController::Hooks AIPluginManager::SessionHooks(bool serve)
{
  BatchDetectController::Hooks hooks;
  hooks.approve = [this]() { return ApprovePlugin(); };
  hooks.start_spec = [this, serve](PluginServeStart* start, QString* error)
  { return SessionStart(serve, start, error); };
  hooks.plugin_image = [this](const QString& image_path, QString* error)
  {
    return rawdata::PluginImagePath(project_directory_, image_path,
                                    project_config_->GetRawDataConfig(), error);
  };
  hooks.image_timeout_ms = [this]()
  { return project_config_->GetPluginConfig().image_timeout_s * 1000; };
  // Reads the image header only; an invalid size for an unreadable file
  hooks.image_size = [this](const QString& image_path)
  { return rawdata::ImageSize(image_path, project_config_->GetRawDataConfig()); };
  return hooks;
}

void AIPluginManager::RunServeAutoDetect(const QString& image_path)
{
  // The detections belong to the image shown now; if another one is shown when they
  // are applied, they are dropped (OnServeAutoDetectFinished)
  auto_detect_image_ = image_path;
  auto_detect_ = true;
  emit AutoDetectRunning(true);
  auto_detect_detections_ = QJsonArray();
  last_failure_.clear();
  BatchDetectController::Hooks hooks = SessionHooks(true);
  hooks.handle_result = [this](const QString&, const QJsonArray& detections, QString*)
  {
    auto_detect_detections_ = detections;
    return detections.isEmpty() ? BatchDetectController::Outcome::kNothingFound
                                : BatchDetectController::Outcome::kDetected;
  };
  emit StatusMessage("Auto-detect running (serve mode)...");
  batch_->Start(serve_session_.get(), {image_path}, std::move(hooks));
}

void AIPluginManager::OnServeAutoDetectFinished(const BatchDetectSummary& summary)
{
  auto_detect_ = false;
  emit AutoDetectRunning(false);
  // The result arrives while the user may be drawing: nothing below is modal or takes the focus
  if (summary.cancelled)
  {
    emit StatusMessage("Auto-detect cancelled", 5000);
    return;
  }
  if (summary.stop_reason == BatchDetectController::kNotApproved)
  {
    return;
  }
  if (summary.succeeded == 0)
  {
    const QString reason = summary.stop_reason.isEmpty() ? last_failure_ : summary.stop_reason;
    // Shown once the plugin's signal handling has returned
    QTimer::singleShot(0, this, [this, reason]() { ShowNonModalWarning("Plugin Error", reason); });
    return;
  }
  const QJsonArray detections = auto_detect_detections_;
  const QString image = auto_detect_image_;
  QTimer::singleShot(0, this,
                     [this, detections, image]()
                     {
                       // The path, not the pixmap: a reload of the same image (display mode)
                       // keeps the detections
                       if (current_image_source_ && current_image_source_() != image)
                       {
                         emit StatusMessage(kImageChangedMessage, 10000);
                         return;
                       }
                       ApplyDetections(detections, false);
                     });
}

bool AIPluginManager::EnsurePromptsPossible() const
{
  if (!EnsurePluginAvailable())
  {
    return false;
  }
  if (!UsesServeMode(project_config_->GetPluginConfig()))
  {
    QMessageBox::warning(
        nullptr, "Click to Mask",
        QString("The plugin settings have no Serve Args.\n\n") + BatchDetectController::kNoPrompts);
    return false;
  }
  return true;
}

void AIPluginManager::SegmentPrompt(const QString& image_path, const QJsonObject& prompt,
                                    int sequence)
{
  if (IsPromptRunning())
  {
    next_prompt_ = Prompt{image_path, prompt, sequence};
    return;
  }
  if (IsBatchRunning())
  {
    emit StatusMessage("Detection is running; click again when it has finished", 5000);
    emit PromptResult(sequence, {});
    return;
  }
  prompting_ = true;
  prompt_ = Prompt{image_path, prompt, sequence};
  prompt_outline_.clear();
  last_failure_.clear();
  BatchDetectController::Hooks hooks = SessionHooks(true);
  hooks.prompt = [this]() { return prompt_.prompt; };
  hooks.handle_result = [this](const QString&, const QJsonArray& detections, QString*)
  {
    if (detections.isEmpty())
      return BatchDetectController::Outcome::kNothingFound;
    // The best mask; its class is the one chosen in PolySeg
    prompt_outline_ = plugin_points::ParseNormalizedPoints(detections.first()["points"].toArray());
    return BatchDetectController::Outcome::kDetected;
  };
  if (serve_session_->GetState() == IPluginServeSession::State::kStopped)
  {
    emit StatusMessage("Click to Mask: loading the model...");
  }
  batch_->Start(serve_session_.get(), {image_path}, std::move(hooks));
}

void AIPluginManager::OnPromptFinished(const BatchDetectSummary& summary)
{
  prompting_ = false;
  const std::optional<Prompt> next = std::exchange(next_prompt_, std::nullopt);
  emit PromptResult(prompt_.sequence, prompt_outline_);
  if (summary.cancelled)
  {
    return;
  }
  if (!summary.stop_reason.isEmpty())
  {
    if (summary.stop_reason != BatchDetectController::kNotApproved)
    {
      const QString reason = summary.stop_reason;
      // Shown once the plugin's signal handling has returned
      QTimer::singleShot(0, this,
                         [this, reason]() { ShowNonModalWarning("Click to Mask", reason); });
    }
    emit PromptsUnavailable();
    return;
  }
  if (summary.failed > 0)
  {
    emit StatusMessage("Click to Mask: " + last_failure_.section('\n', 0, 0), 10000);
  }
  else if (prompt_outline_.isEmpty())
  {
    emit StatusMessage("Click to Mask: no object found there", 5000);
  }
  else
  {
    emit StatusMessage(
        "Click to Mask: click adds, Shift+click removes, Enter accepts, Esc starts over");
  }
  if (next)
  {
    QTimer::singleShot(
        0, this, [this, next]() { SegmentPrompt(next->image_path, next->prompt, next->sequence); });
  }
}

void AIPluginManager::ShowNonModalWarning(const QString& title, const QString& text)
{
  QWidget* parent = canvas_ != nullptr ? canvas_->window() : nullptr;
  auto* box = new QMessageBox(QMessageBox::Warning, title, text, QMessageBox::Close, parent);
  box->setAttribute(Qt::WA_DeleteOnClose);
  box->setAttribute(Qt::WA_ShowWithoutActivating);
  box->setWindowModality(Qt::NonModal);
  box->show();
  emit StatusMessage(title + ": " + text.section('\n', 0, 0), 10000);
}

bool AIPluginManager::WriteDataYaml(int val_count, int test_count, QString* error) const
{
  QString data_yaml_path = project_directory_ + "/data.yaml";
  trainingdataset::SplitPresence splits;
  splits.val = val_count > 0;
  splits.test = test_count > 0;
  const QByteArray data_yaml =
      trainingdataset::DataYaml(project_directory_, project_config_->GetClasses(), splits);

  QString yaml_error;
  if (!atomicfile::WriteFile(data_yaml_path, data_yaml, atomicfile::Mode::kText, &yaml_error))
  {
    spdlog::error("Failed to write data.yaml: {}", yaml_error.toStdString());
    if (error != nullptr) *error = yaml_error;
    return false;
  }
  spdlog::info("Generated data.yaml with {} classes", project_config_->GetClasses().size());
  return true;
}

void AIPluginManager::RunTrainModel()
{
  if (!EnsurePluginAvailable())
  {
    return;
  }

  if (project_directory_.isEmpty())
  {
    QMessageBox::warning(nullptr, "No Project", "Please open a project first.");
    return;
  }
  // A running training is stopped only once the new one is ready to start, so a
  // failure below leaves it running.
  const bool restart = IsTrainingRunning();
  if (restart)
  {
    if (!Ask({"Training Running",
              "A training is running. Stop it and start a new one?\n\n"
              "The progress of the running training is lost.",
              "Stop and Start New", "Keep Running"}))
    {
      return;
    }
  }
  if (!ApprovePlugin())
  {
    return;
  }

  // The split files list the labeled images as they are on disk now, also those
  // labeled or deleted since the last scan.
  const QString images_dir = project_directory_ + "/images";
  const QStringList labeled_images =
      Labels().LabeledImages(rawdata::ListImages(project_directory_, *project_config_));
  project_config_->PruneImageSplits(images_dir);
  project_config_->UpdateImageSplits(labeled_images);
  ProjectConfig::SplitCounts split_counts;
  QString split_error;
  if (!project_config_->GenerateSplitFiles(project_directory_, labeled_images, &split_counts,
                                           &split_error))
  {
    QMessageBox::warning(nullptr, "Training Not Started",
                         "Could not write the dataset split files.\n\n" + split_error);
    return;
  }

  // A stale data.yaml (old classes) would train the wrong model.
  QString yaml_error;
  if (!WriteDataYaml(split_counts.val, split_counts.test, &yaml_error))
  {
    QMessageBox::warning(nullptr, "Training Not Started",
                         "Could not write data.yaml.\n\n" + yaml_error);
    return;
  }

  const PluginConfig& plugin = project_config_->GetPluginConfig();

  // Build variable substitutions
  QMap<QString, QString> vars;

  // Add all plugin settings as variables first
  for (auto it = plugin.settings.begin(); it != plugin.settings.end(); ++it)
  {
    vars[it.key()] = it.value();
  }

  // Override with system variables (these take precedence)
  vars["project"] = project_directory_;
  vars["dataset"] = project_directory_;  // Same as project for now
  vars["splits"] = project_directory_ + "/splits";
  vars["data_yaml"] = project_directory_ + "/data.yaml";
  vars["train_count"] = QString::number(split_counts.train);
  vars["val_count"] = QString::number(split_counts.val);
  vars["test_count"] = QString::number(split_counts.test);

  const plugincommand::Invocation invocation =
      BuildInvocation(plugin.train_args, QStringLiteral("train_args"), vars);
  if (!invocation.IsValid())
  {
    QMessageBox::critical(nullptr, "Plugin Error", invocation.error);
    return;
  }
  AnnounceIgnoredEnvSetup();

  if (!restart && !Ask({"Start Training",
                        "Training will run in the background; the status bar shows it while it "
                        "runs and AI Tools > Stop Training stops it.\n\n"
                        "Output is written to " +
                            TrainingRun::OutputLogPath(project_directory_ + "/tmp") +
                            ".\n\n"
                            "You will be prompted to register the model when training "
                            "completes.\n\n"
                            "Start training now?",
                        "Start Training", "Cancel"}))
  {
    return;
  }

  if (restart)
  {
    StopTraining();
  }

  // Remove old cache files to force plugin to rescan labels (after the old
  // training is stopped, so it cannot write them again)
  QStringList cache_files;
  cache_files << project_directory_ + "/images.cache" << project_directory_ + "/train.cache"
              << project_directory_ + "/val.cache" << project_directory_ + "/test.cache";

  for (const QString& cache_file : cache_files)
  {
    if (QFile::exists(cache_file))
    {
      if (QFile::remove(cache_file))
      {
        spdlog::info("Removed old cache: {}", cache_file.toStdString());
      }
    }
  }

  spdlog::info("Executing training: {}", plugincommand::FormatForLog(invocation).toStdString());
  training_project_ = project_directory_;
  training_->Start(invocation.program, invocation.arguments, project_directory_,
                   project_directory_ + "/tmp");
  // A program that cannot be started may already have ended the run.
  if (training_->IsRunning())
  {
    spdlog::info("=== Training started ===");
    emit TrainingRunning(true);
    emit StatusMessage("Training started", 5000);
  }
}

void AIPluginManager::StopTraining()
{
  training_->Stop();
}

void AIPluginManager::OnTrainingFinished(const TrainingRun::Result& result)
{
  emit TrainingRunning(false);
  switch (result.outcome)
  {
    case TrainingRun::Outcome::kSucceeded:
      spdlog::info("=== Training completed successfully ===");
      if (training_project_ == project_directory_)
      {
        PromptModelRegistration();
      }
      else
      {
        // The registration would use the project open now.
        ShowNonModalWarning("Training Complete",
                            "Training of " + training_project_ +
                                " completed. Open that project to register the model "
                                "(Project Settings > AI / Model).");
      }
      emit TrainingComplete(true);
      return;
    case TrainingRun::Outcome::kStopped:
      spdlog::info("=== Training stopped ===");
      emit StatusMessage("Training stopped", 5000);
      emit TrainingComplete(false);
      return;
    default:
      spdlog::error("=== Training failed ===");
      // Non-modal: the result arrives while the user may be drawing.
      ShowNonModalWarning("Training Failed", TrainingFailureMessage(result));
      emit TrainingComplete(false);
      return;
  }
}

void AIPluginManager::RunBatchDetect()
{
  if (IsBatchRunning())
  {
    emit StatusMessage(prompting_     ? QString("A mask is being computed; try again")
                       : auto_detect_ ? QString("Auto-detect is running; try Batch Detect again "
                                                "when it has finished")
                                      : QString("Batch detection is already running"),
                       5000);
    return;
  }
  if (!EnsurePluginAvailable())
  {
    return;
  }

  if (project_directory_.isEmpty() || image_list_ == nullptr || image_list_->isEmpty())
  {
    QMessageBox::warning(nullptr, "No Project", "Please open a project with images first.");
    return;
  }

  // The command and the argument template are the same for every image and
  // are split before substitution, so one check covers the whole batch.
  const PluginConfig& plugin = project_config_->GetPluginConfig();
  const bool serve = UsesServeMode(plugin);
  const plugincommand::Invocation probe =
      serve ? BuildInvocation(plugin.serve_args, QStringLiteral("serve_args"), {})
            : BuildInvocation(plugin.detect_args, QStringLiteral("detect_args"), {});
  if (!probe.IsValid())
  {
    QMessageBox::critical(nullptr, "Plugin Error", probe.error);
    return;
  }
  if (!ApprovePlugin())
  {
    return;
  }

  // Confirm batch operation
  int total_images = image_list_->size();
  int unreviewed = CountUnreviewedImages();

  QString message = QString(
                        "Run AI detection on all %1 images in this project?\n\n"
                        "Results will be saved as .meta files for review.\n"
                        "You can approve/reject each detection individually.\n\n"
                        "Images already reviewed: %2\n"
                        "Images to process: %3")
                        .arg(total_images)
                        .arg(total_images - unreviewed)
                        .arg(unreviewed);

  QMessageBox::StandardButton reply =
      QMessageBox::question(nullptr, "Batch Detection", message, QMessageBox::Yes | QMessageBox::No);

  if (reply != QMessageBox::Yes)
  {
    return;
  }

  // Images with approved annotations are skipped by the controller (hooks.skip)
  QStringList image_paths;
  batch_blocked_.clear();
  for (const QString& image_file : *image_list_)
  {
    const QString image_path = project_directory_ + "/images/" + image_file;
    if (LabelsBlocked(image_path, true))
    {
      batch_blocked_.append(image_file);
      spdlog::warn("Skipping (shared label file): {}", image_file.toStdString());
      continue;
    }
    image_paths.append(image_path);
  }

  emit StatusMessage("Batch detection in progress...");
  AnnounceIgnoredEnvSetup();

  BatchDetectController::Hooks hooks = SessionHooks(serve);
  hooks.handle_result =
      [this](const QString& image_path, const QJsonArray& detections, QString* error)
  {
    using Outcome = BatchDetectController::Outcome;
    if (!WriteDetectionsMeta(image_path, detections, error))
    {
      return Outcome::kFailed;
    }
    return Labels().HasMeta(image_path) ? Outcome::kDetected : Outcome::kNothingFound;
  };
  // Approved before or while the batch runs (the user keeps working): left alone, no .meta file
  hooks.skip = [this](const QString& image_path)
  {
    const bool approved = Labels().HasApprovedLabel(image_path);
    if (approved)
    {
      spdlog::info("Skipping (already approved): {}", image_path.toStdString());
    }
    return approved;
  };
  batch_->Start(serve ? serve_session_.get() : one_shot_session_.get(), image_paths,
                std::move(hooks));
}

void AIPluginManager::OnBatchFinished(const BatchDetectSummary& summary)
{
  if (plugin_config_changed_)
  {
    OnPluginConfigChanged();
  }
  if (auto_detect_)
  {
    OnServeAutoDetectFinished(summary);
    return;
  }
  if (prompting_)
  {
    OnPromptFinished(summary);
    return;
  }
  BatchDetectSummary finished = summary;
  finished.shared_label_images = batch_blocked_;
  emit StatusMessage(FormatBatchStatus(finished), 10000);
  // Once the plugin's signal handling has returned. The report is shown without blocking and
  // without leaving the image the user is working on.
  QTimer::singleShot(0, this,
                     [this, finished]()
                     {
                       if (!IsBatchRunning())
                       {
                         emit BatchFinished(finished);
                       }
                     });
}

QMap<QString, QString> AIPluginManager::PluginVariables() const
{
  const PluginConfig& plugin = project_config_->GetPluginConfig();
  QMap<QString, QString> vars;
  vars["project"] = project_directory_;
  // Add all plugin settings as variables
  for (auto it = plugin.settings.begin(); it != plugin.settings.end(); ++it)
  {
    vars[it.key()] = it.value();
  }
  return vars;
}

bool AIPluginManager::BuildDetectRequest(const QString& image_path, PluginRunRequest* request,
                                         QString* error) const
{
  QMap<QString, QString> vars = PluginVariables();
  vars["image"] = image_path;
  const plugincommand::Invocation invocation = BuildInvocation(
      project_config_->GetPluginConfig().detect_args, QStringLiteral("detect_args"), vars);
  if (!invocation.IsValid())
  {
    *error = invocation.error;
    return false;
  }
  spdlog::info("Batch detect: {}", plugincommand::FormatForLog(invocation).toStdString());
  *request = RunRequestFor(invocation, project_directory_);
  request->timeout_ms = project_config_->GetPluginConfig().image_timeout_s * 1000;
  return true;
}

bool AIPluginManager::SessionStart(bool serve, PluginServeStart* start, QString* error) const
{
  const PluginConfig& plugin = project_config_->GetPluginConfig();
  if (!plugin.enabled)
  {
    *error = "The plugin was disabled in the project settings";
    return false;
  }
  if (UsesServeMode(plugin) != serve)
  {
    // What was approved and started no longer matches the settings
    *error = QString("Serve Args was %1 in the plugin settings; start the detection again")
                 .arg(serve ? "cleared" : "set");
    return false;
  }
  *start = PluginServeStart();
  if (!serve)
  {
    return true;  // The one-shot session builds the command per image
  }
  // Settings are fixed at start through the placeholders; a change restarts the plugin
  const plugincommand::Invocation invocation =
      BuildInvocation(plugin.serve_args, QStringLiteral("serve_args"), PluginVariables());
  if (!invocation.IsValid())
  {
    *error = invocation.error;
    return false;
  }
  start->program = invocation.program;
  start->arguments = invocation.arguments;
  start->working_directory = project_directory_;
  start->startup_timeout_ms = plugin.startup_timeout_s * 1000;
  return true;
}

bool AIPluginManager::WriteDetectionsMeta(const QString& image_path, const QJsonArray& detections,
                                          QString* error)
{
  // A successful run with nothing to show replaces the detections of an earlier
  // run: the stale .meta is removed. Failed runs never get here and keep it.
  // A .meta that cannot be removed would keep the old detections up for review:
  // the image counts as failed.
  const auto remove_stale_meta = [this, &image_path, error]()
  {
    bool removed = false;
    QString remove_error;
    if (!Labels().RemoveMeta(image_path, &removed, &remove_error))
    {
      *error = "Failed to remove stale AI detections: " + remove_error;
      emit StatusMessage(*error, 5000);
      return false;
    }
    if (removed)
    {
      spdlog::info("Removed stale .meta (no detections now): {}", image_path.toStdString());
    }
    return true;
  };
  if (detections.isEmpty())
  {
    spdlog::info("No detections for: {}", image_path.toStdString());
    return remove_stale_meta();
  }
  if (LabelsBlocked(image_path, true))
  {
    *error = QFileInfo(image_path).fileName() +
             " shares its label file with another image: detections not saved";
    return false;
  }
  // Save detections to .meta file (temporary, unreviewed)
  QString meta_path = Labels().MetaPath(image_path);

  // The detections are formatted in memory and written atomically at the end, so
  // an error half way never leaves a truncated or empty .meta behind.
  // The image size places the normalized plugin points on the image (same rules
  // as interactive detection: clamped, non-finite or degenerate polygons dropped)
  const QSize size = rawdata::ImageSize(image_path, project_config_->GetRawDataConfig());
  if (size.isEmpty())
  {
    *error = "Failed to load image: " + image_path;
    return false;
  }
  const int width = size.width();
  const int height = size.height();

  std::vector<segcore::Segment> segments;
  for (const QJsonValue& det_val : detections)
  {
    QJsonObject det = det_val.toObject();
    QString class_name = det["class"].toString();
    const std::vector<segcore::Point2D> points = plugin_points::NormalizedToImagePolygon(
        plugin_points::ParseNormalizedPoints(det["points"].toArray()), width, height);
    if (points.empty())
    {
      continue;
    }

    const DetectionClass resolved =
        ResolveDetectionClass(*project_config_, class_name, DetectionClassId(det["class_id"]));
    if (resolved.created)
    {
      emit ClassesUpdated();
    }

    segcore::Segment segment;
    segment.class_id = resolved.id;
    segment.points = points;
    segments.push_back(std::move(segment));
  }
  if (segments.empty())
  {
    spdlog::info("No valid detections for: {}", image_path.toStdString());
    return remove_stale_meta();
  }
  // Native label format (6 decimals), like every other label file PolySeg writes
  const QByteArray meta_content =
      QByteArray::fromStdString(segcore::SegmentsToNormalizedFormat(segments, width, height));
  QString write_error;
  if (!atomicfile::WriteFile(meta_path, meta_content, atomicfile::Mode::kText, &write_error))
  {
    *error = "Failed to save AI detections: " + write_error;
    emit StatusMessage(*error, 5000);
    return false;
  }
  spdlog::info("Saved {} detections to: {}", segments.size(), meta_path.toStdString());
  return true;
}

bool AIPluginManager::SaveToMetaFile(const QString& image_path)
{
  if (LabelsBlocked(image_path))
    return false;
  QString meta_path = Labels().MetaPath(image_path);

  // Use existing ExportAnnotations logic but to .meta file
  QString error;
  if (!canvas_->ExportAnnotations(meta_path, 0, &error))
  {
    emit StatusMessage("Failed to save AI detections: " + error, 5000);
    return false;
  }
  spdlog::info("Saved to meta file: {}", meta_path.toStdString());
  return true;
}

void AIPluginManager::LoadFromMetaFile(const QString& image_path)
{
  // The shared .meta may hold the other image's detections
  if (LabelsBlocked(image_path, true))
    return;
  QString meta_path = Labels().ReadableMetaPath(image_path);

  if (!QFile::exists(meta_path))
  {
    return;
  }

  // .meta files store project class ids (see WriteDetectionsMeta), so colors are keyed by id
  canvas_->LoadAnnotations(meta_path, ClassColorTableById(project_config_->GetClasses()));
  spdlog::info("Loaded from meta file: {}", meta_path.toStdString());
}

bool AIPluginManager::PromoteMetaToApproved(const QString& image_path)
{
  if (LabelsBlocked(image_path))
    return false;
  const QString image_name = QFileInfo(image_path).fileName();
  QString error;
  switch (Labels().PromoteMetaToApproved(image_path, &error))
  {
    case LabelStore::PromoteResult::kNoMeta:
      break;
    case LabelStore::PromoteResult::kPromoted:
      spdlog::info("Approved: {}", image_name.toStdString());
      break;
    case LabelStore::PromoteResult::kFailed:
      spdlog::error("Failed to approve {}: {}", image_name.toStdString(), error.toStdString());
      emit StatusMessage("Failed to approve annotations: " + error, 5000);
      return false;
  }
  return true;
}

void AIPluginManager::DeleteMetaFile(const QString& image_path)
{
  // The .meta may hold the other image's detections
  if (LabelsBlocked(image_path))
    return;
  if (Labels().DeleteMeta(image_path))
  {
    spdlog::info("Rejected meta file: {}", QFileInfo(image_path).fileName().toStdString());
  }
}

int AIPluginManager::CountUnreviewedImages() const
{
  if (image_list_ == nullptr)
  {
    return 0;
  }

  // Unreviewed = no approved .txt yet, with or without AI detections in a .meta
  return Labels().CountUnreviewed(*image_list_);
}

void AIPluginManager::PromptModelRegistration()
{
  // Find the trained model - search recursively in runs directory
  QString trained_model_path;
  QString runs_dir = project_directory_ + "/runs";

  // Recursively search for best.pt files
  QDir runs(runs_dir);
  if (runs.exists())
  {
    QDirIterator it(runs_dir, QStringList() << "best.pt", QDir::Files,
                    QDirIterator::Subdirectories);

    QDateTime latest_time;

    while (it.hasNext())
    {
      QString file_path = it.next();
      QFileInfo file_info(file_path);

      // Find the most recently modified best.pt
      if (!latest_time.isValid() || file_info.lastModified() > latest_time)
      {
        latest_time = file_info.lastModified();
        trained_model_path = file_path;
      }
    }

    if (!trained_model_path.isEmpty())
    {
      spdlog::info("Found trained model: {}", trained_model_path.toStdString());
    }
    else
    {
      spdlog::info("No best.pt found in: {}", runs_dir.toStdString());
    }
  }

  // Copy to models/best.pt if found
  QString dest_path = project_directory_ + "/models/best.pt";
  if (!trained_model_path.isEmpty())
  {
    QDir().mkpath(project_directory_ + "/models");

    // Remove old best.pt if exists
    if (QFile::exists(dest_path))
    {
      QFile::remove(dest_path);
    }

    // Copy new model
    if (QFile::copy(trained_model_path, dest_path))
    {
      spdlog::info("Copied model to: {}", dest_path.toStdString());
    }
    else
    {
      spdlog::error("Failed to copy model to: {}", dest_path.toStdString());
    }
  }

  QMessageBox::StandardButton reply = QMessageBox::question(
      nullptr, "Training Complete",
      QString("Training completed successfully!%1\n\nRegister this model version?")
          .arg(trained_model_path.isEmpty() ? "" : "\n\nModel saved to: models/best.pt"),
      QMessageBox::Yes | QMessageBox::No);

  if (reply == QMessageBox::Yes)
  {
    RegisterModelManually();
  }
}

void AIPluginManager::RegisterModelManually()
{
  if (image_list_ == nullptr)
  {
    return;
  }

  // Count labeled images
  int labeled_count = Labels().CountLabeled(*image_list_);

  int model_count = project_config_->GetModelVersions().size() + 1;

  ModelRegistrationDialog dialog(project_directory_, model_count, labeled_count);

  if (dialog.exec() == QDialog::Accepted)
  {
    QString name = dialog.GetModelName();
    QString path = dialog.GetModelPath();
    QString notes = dialog.GetNotes();

    if (name.isEmpty())
    {
      QMessageBox::warning(nullptr, "Invalid Input", "Model name cannot be empty.");
      return;
    }

    // Create ModelVersion
    ModelVersion model;
    model.name = name;
    model.path = path;
    model.timestamp = QDateTime::currentDateTime();
    model.training_images_count = labeled_count;
    model.notes = notes;

    spdlog::info("=== Registering Model ===");
    spdlog::info("Name: {}", name.toStdString());
    spdlog::info("Path: {}", path.toStdString());
    spdlog::info("Training images: {}", labeled_count);
    spdlog::info("Notes: {}", notes.toStdString());

    // Add to config
    project_config_->AddModelVersion(model);
    spdlog::info("Total models after adding: {}",
                 project_config_->GetModelVersions().size());

    // Automatically update plugin settings to use this newly registered model for detection
    PluginConfig plugin = project_config_->GetPluginConfig();
    builtinplugins::UseTrainedModel(path, builtinplugins::ClassCount(project_config_->GetClasses()),
                                    &plugin);
    project_config_->SetPluginConfig(plugin);

    QMessageBox::information(nullptr, "Model Registered",
                             QString("Model '%1' registered successfully.\n\n"
                                     "It will be used for future detections.")
                                 .arg(name));
  }
}
