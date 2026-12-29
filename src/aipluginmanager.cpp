#include "aipluginmanager.h"

#include <segcore/normalized_format_serializer.h>
#include <segcore/segment.h>

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QStatusBar>
#include <QTextStream>
#include <QTimer>

#include <vector>

#include "atomicfile.h"
#include "classlookup.h"
#include "logger.h"
#include "modelregistrationdialog.h"
#include "oneshotpluginsession.h"
#include "pluginpoints.h"
#include "pluginrunner.h"
#include "plugintrustdialog.h"
#include "polygoncanvas.h"
#include "projectconfig.h"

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
      training_process_(nullptr)
{
  SetServeSession(nullptr);
  SetOneShotSession(nullptr);
  connect(batch_, &BatchDetectController::Progress, this,
          [this](int done, int total, const QString& image_path)
          {
            if (!auto_detect_)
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
}

AIPluginManager::~AIPluginManager()
{
  if (training_process_ != nullptr)
  {
    training_process_->kill();
    training_process_->deleteLater();
  }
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

  QString output = QString::fromUtf8(result.output);
  int exitCode = result.exit_code;

  spdlog::info("Plugin exit code: {}", exitCode);
  spdlog::info("Plugin output:\n{}", output.toStdString());

  // The exit code is only meaningful after a normal exit.
  if (result.exit_status != QProcess::NormalExit)
  {
    QMessageBox::critical(nullptr, "Plugin Error", "Plugin crashed:\n\n" + output);
    return;
  }

  if (exitCode != 0)
  {
    QMessageBox::critical(
        nullptr, "Plugin Error",
        QString("Plugin exited with error code %1:\n\n%2").arg(exitCode).arg(output));
    return;
  }

  // Parse JSON output for detection results
  ParseDetectionResults(output);
}

void AIPluginManager::ParseDetectionResults(const QString& json_output, bool modal)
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
  // Try to parse the output directly first
  QJsonDocument doc = QJsonDocument::fromJson(json_output.toUtf8());

  // If parsing failed, try to find JSON object in output (skip warnings/logs)
  if (doc.isNull() || !doc.isObject())
  {
    int json_start = json_output.indexOf('{');
    if (json_start > 0)
    {
      QString json_str = json_output.mid(json_start);
      doc = QJsonDocument::fromJson(json_str.toUtf8());
    }
  }

  if (doc.isNull() || !doc.isObject())
  {
    warn("Parse Error", "Plugin did not return valid JSON output.");
    return;
  }

  QJsonObject root = doc.object();

  if (!root.contains("detections") || !root["detections"].isArray())
  {
    warn("Parse Error", "Plugin output missing 'detections' array.");
    return;
  }

  QJsonArray detections = root["detections"].toArray();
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
    int external_class_id = det["class_id"].toInt(-1);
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

    // Find or create class
    int class_id = -1;
    QString resolved_class_name;

    // First try to match by class name
    if (!class_name.isEmpty())
    {
      for (const auto& cls : project_config_->GetClasses())
      {
        if (cls.name == class_name)
        {
          class_id = cls.id;
          resolved_class_name = cls.name;
          break;
        }
      }
    }

    // No match by name: class_id is a project class id, as in label files and exported
    // datasets (not a list position); an unknown id is auto-created below
    if (class_id == -1 && external_class_id >= 0)
    {
      if (const ProjectClass* cls =
              FindClassById(project_config_->GetClasses(), external_class_id))
      {
        class_id = cls->id;
        resolved_class_name = cls->name;
        spdlog::info("Mapped external class_id {} to project class: {}", external_class_id,
                     cls->name.toStdString());
      }
    }

    if (class_id == -1)
    {
      // Auto-create class with random color
      QString new_class_name =
          class_name.isEmpty()
              ? QString("Class_%1")
                    .arg(external_class_id >= 0 ? external_class_id
                                                : project_config_->GetClasses().size())
              : class_name;

      QColor color =
          QColor::fromHsv((project_config_->GetClasses().size() * 137) % 360, 200, 200);
      project_config_->AddClass(new_class_name, color);
      class_id = project_config_->GetClasses().last().id;
      resolved_class_name = new_class_name;
      emit ClassesUpdated();
      spdlog::info("Auto-created class: {}", new_class_name.toStdString());
    }

    // The canvas scales the points to the image without rounding, clamps them to [0, 1] and
    // drops non-finite ones
    if (canvas_->AddPolygonFromNormalized(polygon_points, class_id))
    {
      added++;

      // Collect detection info for summary (points added, without the dropped non-finite ones)
      QString detail = QString("  #%1: class=\"%2\" (id=%3), confidence=%4%, points=%5")
                           .arg(added)
                           .arg(resolved_class_name)
                           .arg(external_class_id)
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
    emit StatusMessage(auto_detect_ ? QString("Auto-detect is already running")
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
  vars["image"] = current_image_path;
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
  hooks.image_timeout_ms = [this]()
  { return project_config_->GetPluginConfig().image_timeout_s * 1000; };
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
    return true;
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
  const QJsonDocument output(QJsonObject{{"detections", auto_detect_detections_}});
  const QString image = auto_detect_image_;
  QTimer::singleShot(0, this,
                     [this, output, image]()
                     {
                       // The path, not the pixmap: a reload of the same image (display mode)
                       // keeps the detections
                       if (current_image_source_ && current_image_source_() != image)
                       {
                         emit StatusMessage(kImageChangedMessage, 10000);
                         return;
                       }
                       ParseDetectionResults(QString::fromUtf8(output.toJson()), false);
                     });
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

bool AIPluginManager::WriteDataYaml(QString* error) const
{
  QString data_yaml_path = project_directory_ + "/data.yaml";
  QByteArray data_yaml;
  {
    QTextStream out(&data_yaml, QIODevice::WriteOnly);
    out << "# Dataset Configuration\n";
    out << "path: " << project_directory_ << "\n";
    out << "train: splits/train.txt\n";
    out << "val: splits/val.txt\n";
    out << "test: splits/test.txt\n\n";
    out << "# Classes\n";
    out << "names:\n";

    const auto& classes = project_config_->GetClasses();
    for (const auto& cls : classes)
    {
      out << "  " << cls.id << ": " << cls.name << "\n";
    }

    out << "\n# Number of classes\n";
    out << "nc: " << classes.size() << "\n";
  }  // QTextStream flushes into data_yaml here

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
  if (!ApprovePlugin())
  {
    return;
  }

  // Generate split files if enabled
  if (project_config_->IsSplitEnabled())
  {
    QString error;
    if (!project_config_->GenerateSplitFiles(project_directory_, &error))
    {
      QMessageBox::warning(nullptr, "Training Not Started",
                           "Could not write the dataset split files.\n\n" + error);
      return;
    }
  }

  // Remove old cache files to force plugin to rescan labels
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

  // A stale data.yaml (old classes) would train the wrong model.
  QString yaml_error;
  if (!WriteDataYaml(&yaml_error))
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
  vars["train_count"] = QString::number(project_config_->GetTrainCount());
  vars["val_count"] = QString::number(project_config_->GetValCount());
  vars["test_count"] = QString::number(project_config_->GetTestCount());

  const plugincommand::Invocation invocation =
      BuildInvocation(plugin.train_args, QStringLiteral("train_args"), vars);
  if (!invocation.IsValid())
  {
    QMessageBox::critical(nullptr, "Plugin Error", invocation.error);
    return;
  }
  AnnounceIgnoredEnvSetup();

  QMessageBox::StandardButton reply = QMessageBox::question(
      nullptr, "Start Training",
      "Training will run in the background.\n\n"
      "Check the terminal for progress.\n\n"
      "You will be prompted to register the model when training completes.\n\n"
      "Start training now?",
      QMessageBox::Ok | QMessageBox::Cancel, QMessageBox::Ok);

  if (reply == QMessageBox::Cancel)
  {
    return;
  }

  // Clean up any existing training process
  if (training_process_ != nullptr)
  {
    training_process_->kill();
    training_process_->deleteLater();
  }

  // Create tmp directory for logs
  QString tmp_dir = project_directory_ + "/tmp";
  QDir().mkpath(tmp_dir);

  // Create log file paths
  QString log_file_path = tmp_dir + "/training_output.log";
  QString err_file_path = tmp_dir + "/training_error.log";

  // Create process for async execution
  training_process_ = new QProcess(this);
  training_process_->setProcessChannelMode(QProcess::SeparateChannels);

  // Set working directory to project directory
  training_process_->setWorkingDirectory(project_directory_);
  spdlog::info("Training working directory: {}", project_directory_.toStdString());
  spdlog::info("Training logs: {}", log_file_path.toStdString());

  // Open log files for writing
  QFile* log_file = new QFile(log_file_path, training_process_);
  QFile* err_file = new QFile(err_file_path, training_process_);

  if (!log_file->open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Append))
  {
    spdlog::warn("Could not open log file for writing");
    delete log_file;
    log_file = nullptr;
  }

  if (!err_file->open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Append))
  {
    spdlog::warn("Could not open error log file for writing");
    delete err_file;
    err_file = nullptr;
  }

  // Connect to read output in real-time and write to both terminal and log file
  connect(training_process_, &QProcess::readyReadStandardOutput, this, [this, log_file]() {
    QString output = training_process_->readAllStandardOutput();
    spdlog::info("{}", output.toStdString());

    if (log_file && log_file->isOpen())
    {
      log_file->write(output.toUtf8());
      log_file->flush();
    }
  });

  connect(training_process_, &QProcess::readyReadStandardError, this, [this, err_file]() {
    QString error_output = training_process_->readAllStandardError();
    spdlog::error("{}", error_output.toStdString());

    if (err_file && err_file->isOpen())
    {
      err_file->write(error_output.toUtf8());
      err_file->flush();
    }
  });

  // Connect to finished signal for model registration
  connect(training_process_, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
          [this, log_file, err_file](int exitCode, QProcess::ExitStatus exitStatus) {
            // Close log files
            if (log_file && log_file->isOpen())
            {
              log_file->close();
            }
            if (err_file && err_file->isOpen())
            {
              err_file->close();
            }

            if (exitStatus == QProcess::NormalExit && exitCode == 0)
            {
              spdlog::info("=== Training completed successfully ===");
              // Training succeeded - prompt for model registration
              PromptModelRegistration();
              emit TrainingComplete(true);
            }
            else if (exitStatus == QProcess::CrashExit)
            {
              spdlog::error("=== Training process crashed ===");
              QMessageBox::critical(nullptr, "Training Failed", "Training process crashed.");
              emit TrainingComplete(false);
            }
            else
            {
              spdlog::error("=== Training failed with exit code {} ===", exitCode);
              QMessageBox::critical(
                  nullptr, "Training Failed",
                  QString("Training exited with error code %1\n\nCheck terminal for details.")
                      .arg(exitCode));
              emit TrainingComplete(false);
            }

            training_process_->deleteLater();
            training_process_ = nullptr;
          });

  // Start process
  spdlog::info("Executing training: {}", plugincommand::FormatForLog(invocation).toStdString());
  training_process_->start(invocation.program, invocation.arguments);

  if (!training_process_->waitForStarted())
  {
    QMessageBox::critical(nullptr, "Plugin Error",
                          "Failed to start training command:\n" + invocation.program + "\n\n" +
                              training_process_->errorString());
    training_process_->deleteLater();
    training_process_ = nullptr;
    return;
  }

  spdlog::info("=== Training started ===");
}

void AIPluginManager::RunBatchDetect()
{
  if (IsBatchRunning())
  {
    emit StatusMessage(auto_detect_ ? QString("Auto-detect is running; try Batch Detect again "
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

  // Images with approved annotations are skipped
  const LabelStore labels = Labels();
  QStringList image_paths;
  batch_skipped_ = 0;
  batch_detected_ = 0;
  for (const QString& image_file : *image_list_)
  {
    const QString image_path = project_directory_ + "/images/" + image_file;
    if (labels.HasApprovedLabel(image_path))
    {
      ++batch_skipped_;
      spdlog::info("Skipping (already approved): {}", image_file.toStdString());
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
    if (!WriteDetectionsMeta(image_path, detections, error))
    {
      return false;
    }
    if (Labels().HasMeta(image_path))
    {
      ++batch_detected_;
    }
    return true;
  };
  // Approved while the batch runs (the user keeps working): left alone, no .meta file
  hooks.skip = [this](const QString& image_path) { return Labels().HasApprovedLabel(image_path); };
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
  const int processed = summary.succeeded + summary.failed;
  const int skipped = batch_skipped_ + summary.skipped;
  const int total_images = summary.total + batch_skipped_;
  QString report;
  if (summary.cancelled)
  {
    emit StatusMessage(
        QString("Batch detection cancelled (%1 of %2 processed)").arg(processed).arg(total_images),
        10000);
  }
  else if (summary.stop_reason == BatchDetectController::kNotApproved)
  {
    emit StatusMessage(QString("Batch stopped: plugin not approved (%1 of %2 processed)")
                           .arg(processed)
                           .arg(total_images),
                       10000);
  }
  else
  {
    const bool stopped = !summary.stop_reason.isEmpty();
    report = QString(
                 "Batch detection %1\n\n"
                 "Processed: %2 images\n"
                 "Detections found: %3 images\n"
                 "Failed: %4 images\n"
                 "Skipped (approved): %5 images\n\n")
                 .arg(stopped ? "stopped." : "complete!")
                 .arg(processed)
                 .arg(batch_detected_)
                 .arg(summary.failed)
                 .arg(skipped);
    report += stopped ? summary.stop_reason
                      : QString("Use Tools -> Next Unreviewed to review detections.");
    emit StatusMessage(QString("Batch detection %1: %2 detected, %3 failed, %4 skipped")
                           .arg(stopped ? "stopped" : "complete")
                           .arg(batch_detected_)
                           .arg(summary.failed)
                           .arg(skipped),
                       10000);
  }
  // Once the plugin's signal handling has returned. The report is shown without blocking and
  // without leaving the image the user is working on.
  QTimer::singleShot(0, this,
                     [this, summary, report]()
                     {
                       if (!IsBatchRunning())
                       {
                         emit BatchFinished(summary, report);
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

void AIPluginManager::BatchDetectOnImage(const QString& image_path)
{
  PluginRunRequest request;
  QString error;
  if (!BuildDetectRequest(image_path, &request, &error))
  {
    spdlog::error("{}", error.toStdString());
    return;
  }

  // Also checked here so that no caller runs an unapproved plugin.
  if (!ApprovePlugin())
  {
    return;
  }

  const PluginRunResult result = plugin_runner_->Run(request);

  if (!result.started)
  {
    spdlog::error("Failed to start plugin for: {}", image_path.toStdString());
    return;
  }

  if (result.timed_out)
  {
    spdlog::warn("Plugin timeout for: {}", image_path.toStdString());
    return;
  }

  // The exit code is only meaningful after a normal exit.
  if (result.exit_status != QProcess::NormalExit)
  {
    spdlog::error("Plugin crashed for: {}", image_path.toStdString());
    return;
  }

  if (result.exit_code != 0)
  {
    spdlog::error("Plugin error for: {} (exit code: {})", image_path.toStdString(),
                  result.exit_code);
    return;
  }

  const PluginServeResult parsed = ParseOneShotOutput(result.output);
  if (!parsed.success)
  {
    spdlog::error("Plugin error for {}: {}", image_path.toStdString(), parsed.error.toStdString());
    return;
  }
  if (!WriteDetectionsMeta(image_path, parsed.detections, &error))
  {
    spdlog::error("{}", error.toStdString());
  }
}

bool AIPluginManager::WriteDetectionsMeta(const QString& image_path, const QJsonArray& detections,
                                          QString* error)
{
  if (detections.isEmpty())
  {
    spdlog::info("No detections for: {}", image_path.toStdString());
    return true;
  }
  // Save detections to .meta file (temporary, unreviewed)
  QString meta_path = Labels().MetaPath(image_path);

  // The detections are formatted in memory and written atomically at the end, so
  // an error half way never leaves a truncated or empty .meta behind.
  // The image size places the normalized plugin points on the image (same rules
  // as interactive detection: clamped, non-finite or degenerate polygons dropped)
  QPixmap pixmap(image_path);
  if (pixmap.isNull())
  {
    *error = "Failed to load image: " + image_path;
    return false;
  }
  const int width = pixmap.width();
  const int height = pixmap.height();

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

    // Find or create class
    int class_id = -1;
    for (const auto& cls : project_config_->GetClasses())
    {
      if (cls.name == class_name)
      {
        class_id = cls.id;
        break;
      }
    }

    if (class_id == -1)
    {
      // Auto-create class
      QColor color =
          QColor::fromHsv((project_config_->GetClasses().size() * 137) % 360, 200, 200);
      project_config_->AddClass(class_name, color);
      class_id = project_config_->GetClasses().last().id;
      emit ClassesUpdated();
    }

    segcore::Segment segment;
    segment.class_id = class_id;
    segment.points = points;
    segments.push_back(std::move(segment));
  }
  if (segments.empty())
  {
    spdlog::info("No valid detections for: {}", image_path.toStdString());
    return true;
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
  QString meta_path = Labels().ReadableMetaPath(image_path);

  if (!QFile::exists(meta_path))
  {
    return;
  }

  // .meta files store project class ids (see BatchDetectOnImage), so colors are keyed by id
  canvas_->LoadAnnotations(meta_path, ClassColorTableById(project_config_->GetClasses()));
  spdlog::info("Loaded from meta file: {}", meta_path.toStdString());
}

bool AIPluginManager::PromoteMetaToApproved(const QString& image_path)
{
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
    plugin.settings["model"] = path;  // Update detection model
    project_config_->SetPluginConfig(plugin);

    QMessageBox::information(nullptr, "Model Registered",
                             QString("Model '%1' registered successfully.\n\n"
                                     "It will be used for future detections.")
                                 .arg(name));
  }
}
