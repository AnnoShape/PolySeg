#include "pluginwizard.h"

#include <QDir>
#include <QMessageBox>
#include <QVBoxLayout>

#include "builtinplugins.h"
#include "plugincommand.h"
#include "pythonenvironmentmanager.h"
#include "wizardpages/configurationpage.h"
#include "wizardpages/customconfigurationpage.h"
#include "wizardpages/custompluginpage.h"
#include "wizardpages/downloadpage.h"
#include "wizardpages/environmentpage.h"
#include "wizardpages/modelselectionpage.h"
#include "wizardpages/pluginselectionpage.h"
#include "wizardpages/pretrainedmodelpage.h"
#include "wizardpages/summarypage.h"
#include "wizardpages/welcomepage.h"

PluginWizard::PluginWizard(QWidget* parent, const QString& project_dir,
                           WizardContext context)
    : QWizard(parent), context_(context), project_dir_(project_dir)
{
  setWindowTitle(tr("Plugin Installation Wizard"));
  setWizardStyle(QWizard::ModernStyle);
  setMinimumSize(700, 550);

  // Set options
  setOption(QWizard::NoBackButtonOnStartPage, true);
  setOption(QWizard::HaveHelpButton, false);

  SetupPages();
}

void PluginWizard::SetupPages()
{
  // Create all pages
  welcome_page_ = new WelcomePage(this);
  plugin_selection_page_ = new PluginSelectionPage(this);
  custom_plugin_page_ = new CustomPluginPage(this);
  model_selection_page_ = new ModelSelectionPage(this);
  pretrained_model_page_ = new PretrainedModelPage(this);
  download_page_ = new DownloadPage(this);
  configuration_page_ = new ConfigurationPage(this);
  custom_configuration_page_ = new CustomConfigurationPage(this);
  summary_page_ = new SummaryPage(this);
  environment_page_ = new EnvironmentPage(this);

  // Add pages with IDs
  setPage(Page_Welcome, welcome_page_);
  setPage(Page_PluginSelection, plugin_selection_page_);
  setPage(Page_CustomPlugin, custom_plugin_page_);
  setPage(Page_ModelSelection, model_selection_page_);
  setPage(Page_PretrainedModel, pretrained_model_page_);
  setPage(Page_Download, download_page_);
  setPage(Page_Configuration, configuration_page_);
  setPage(Page_CustomConfiguration, custom_configuration_page_);
  setPage(Page_Summary, summary_page_);
  setPage(Page_Environment, environment_page_);

  setStartId(Page_Welcome);
}

int PluginWizard::nextId() const
{
  switch (currentId())
  {
    case Page_Welcome:
      return Page_PluginSelection;

    case Page_PluginSelection:
      // If custom plugin selected, go to custom plugin page
      if (selected_plugin_id_ == "custom")
      {
        return Page_CustomPlugin;
      }
      // Otherwise go to model selection
      return Page_ModelSelection;

    case Page_CustomPlugin:
      // Custom plugins skip model selection and go to custom configuration
      return Page_CustomConfiguration;

    case Page_ModelSelection:
      return Page_PretrainedModel;

    case Page_PretrainedModel:
      // If downloading a model, go to download page
      if (!selected_model_id_.isEmpty() && selected_model_id_ != "scratch" &&
          selected_model_id_ != "existing")
      {
        return Page_Download;
      }
      // Otherwise skip download and go to configuration
      return Page_Configuration;

    case Page_Download:
      return Page_Configuration;

    case Page_Configuration:
      return Page_Environment;

    case Page_Environment:
      return Page_Summary;

    case Page_CustomConfiguration:
      return Page_Summary;

    case Page_Summary:
      return -1;  // End of wizard

    default:
      return -1;
  }
}

PluginConfig PluginWizard::BuildPluginConfig() const
{
  PluginConfig config;
  config.enabled = true;
  config.plugin_id = selected_plugin_id_;
  config.architecture = selected_architecture_;
  config.backbone = selected_backbone_;
  config.pretrained_model_id = selected_model_id_;
  config.use_project_venv =
      selected_plugin_id_ == "custom" ? custom_plugin_config_.use_project_venv : use_project_venv_;

  // Determine model source
  if (selected_model_id_.isEmpty() || selected_model_id_ == "scratch")
  {
    config.model_source = "scratch";
  }
  else if (selected_model_id_ == "existing")
  {
    config.model_source = "existing";
  }
  else if (selected_model_id_ == "imagenet_pretrained")
  {
    config.model_source = "imagenet";
  }
  else
  {
    config.model_source = "downloaded";
  }

  if (selected_plugin_id_ == "custom")
  {
    // Custom plugin configuration
    config.name = custom_plugin_config_.name.isEmpty() ? "Custom Plugin" : custom_plugin_config_.name;
    config.command = custom_plugin_config_.command;
    config.interpreter = custom_plugin_config_.interpreter;
    config.script_path = custom_plugin_config_.script_path;
    config.detect_args = detect_args_;
    config.train_args = train_args_;

    // Copy custom settings
    config.settings = custom_settings_;
  }
  else if (const builtinplugins::Spec* spec = builtinplugins::Find(selected_plugin_id_))
  {
    // Settings of the configuration page (e.g. image_size); the plugin's own keys win.
    config.settings = custom_settings_;
    config.settings["nms_iou"] = QString::number(nms_iou_threshold_, 'f', 2);
    config.settings["device"] = device_mode_;

    builtinplugins::Selection selection;
    selection.architecture = selected_architecture_;
    selection.backbone = selected_backbone_;
    selection.model_path = model_path_;
    selection.confidence = confidence_threshold_;
    selection.image_size = custom_settings_.value("image_size", "512").toInt();
    selection.class_count = class_count_;
    builtinplugins::Configure(*spec, selection, project_dir_, &config);
  }

  // The project venv runs the plugin through its own interpreter (no shell
  // activation). An interpreter entered explicitly for a custom plugin wins.
  if (config.use_project_venv && config.interpreter.isEmpty())
  {
    // Relative to the project, so that a moved or copied project uses its own environment.
    config.interpreter =
        plugincommand::ToProjectPath(PythonEnvironmentManager::GetVenvPythonPath(
                                         PythonEnvironmentManager::GetVenvPath(project_dir_)),
                                     project_dir_);
  }

  return config;
}

void PluginWizard::accept()
{
  // The plugin is available as soon as the wizard closes: its script is in the project.
  if (const builtinplugins::Spec* spec = builtinplugins::Find(selected_plugin_id_))
  {
    QString error;
    QStringList backups;
    if (!builtinplugins::InstallFiles(*spec, project_dir_, &error, &backups))
    {
      QMessageBox::critical(
          this, tr("Plugin Not Installed"),
          tr("Could not copy the %1 plugin into the project:\n%2").arg(spec->name, error));
      return;
    }
    if (!backups.isEmpty())
    {
      QStringList paths;
      for (const QString& backup : backups)
      {
        paths.append(QDir::toNativeSeparators(backup));
      }
      QMessageBox::information(
          this, tr("Previous Plugin Files Kept"),
          tr("The project had changed copies of the %1 plugin files. They were replaced with "
             "the bundled ones and kept as:\n%2")
              .arg(spec->name, paths.join('\n')));
    }
  }
  QWizard::accept();
}
