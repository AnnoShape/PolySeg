#include "environmentpage.h"

#include <QCheckBox>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QVBoxLayout>

#include "../builtinplugins.h"
#include "../pluginwizard.h"

namespace
{

QCheckBox* StatusCheckBox(const QString& text, const char* name, QWidget* parent)
{
  auto* box = new QCheckBox(text, parent);
  box->setObjectName(name);
  box->setEnabled(false);  // Shows results; not a choice
  return box;
}

}  // namespace

EnvironmentPage::EnvironmentPage(PluginWizard* wizard)
    : QWizardPage(wizard), wizard_(wizard), manager_(new PythonEnvironmentManager(this))
{
  setTitle(tr("Python Environment"));
  setSubTitle(tr("Install the Python packages the plugin needs."));

  info_label_ = new QLabel(this);
  info_label_->setObjectName("info_label_");
  info_label_->setWordWrap(true);
  skip_checkbox_ = new QCheckBox(tr("Skip: I will set up the Python environment myself"), this);
  skip_checkbox_->setObjectName("skip_checkbox_");
  setup_button_ = new QPushButton(tr("Set Up Environment"), this);
  setup_button_->setObjectName("setup_button_");
  cancel_button_ = new QPushButton(tr("Cancel"), this);
  cancel_button_->setObjectName("cancel_button_");
  progress_bar_ = new QProgressBar(this);
  status_label_ = new QLabel(this);
  status_label_->setObjectName("status_label_");
  status_label_->setWordWrap(true);
  status_label_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  log_ = new QPlainTextEdit(this);
  log_->setObjectName("log_");
  log_->setReadOnly(true);
  log_->setMaximumBlockCount(5000);
  venv_checkbox_ = StatusCheckBox(tr("Virtual environment created"), "venv_checkbox_", this);
  deps_checkbox_ = StatusCheckBox(tr("Requirements installed"), "deps_checkbox_", this);
  verify_checkbox_ = StatusCheckBox(tr("Plugin modules import"), "verify_checkbox_", this);

  auto* buttons = new QHBoxLayout;
  buttons->addWidget(setup_button_);
  buttons->addWidget(cancel_button_);
  buttons->addStretch();

  auto* layout = new QVBoxLayout(this);
  layout->addWidget(info_label_);
  layout->addWidget(skip_checkbox_);
  layout->addLayout(buttons);
  layout->addWidget(progress_bar_);
  layout->addWidget(status_label_);
  layout->addWidget(log_, 1);
  layout->addWidget(venv_checkbox_);
  layout->addWidget(deps_checkbox_);
  layout->addWidget(verify_checkbox_);

  connect(setup_button_, &QPushButton::clicked, this, &EnvironmentPage::StartSetup);
  connect(cancel_button_, &QPushButton::clicked, this, &EnvironmentPage::CancelSetup);
  connect(skip_checkbox_, &QCheckBox::toggled, this,
          [this](bool skip)
          {
            setup_button_->setEnabled(!skip && !IsRunning());
            emit completeChanged();
          });
  connect(manager_, &PythonEnvironmentManager::venvCreationProgress, this,
          &EnvironmentPage::AppendLog);
  connect(manager_, &PythonEnvironmentManager::installationProgress, this,
          [this](const QString& message, int) { AppendLog(message); });
  connect(manager_, &PythonEnvironmentManager::venvCreationFinished, this,
          &EnvironmentPage::OnVenvCreated);
  connect(manager_, &PythonEnvironmentManager::installationFinished, this,
          &EnvironmentPage::OnInstalled);
  connect(manager_, &PythonEnvironmentManager::verificationFinished, this,
          &EnvironmentPage::OnVerified);
}

void EnvironmentPage::initializePage()
{
  const builtinplugins::Spec* spec = PluginSpec();
  const QString plugin_dir =
      spec != nullptr
          ? QFileInfo(
                QDir(wizard_->GetProjectDir()).filePath(builtinplugins::ProjectScriptPath(*spec)))
                .absolutePath()
          : wizard_->GetProjectDir();
  info_label_->setText(
      tr("PolySeg creates a Python virtual environment in %1 and installs %2 with pip. "
         "This downloads PyTorch and other packages (several GB) and can take a long time.\n"
         "Set Up copies the plugin script and requirements into %3 right away; they and the "
         "environment stay in the project if you cancel the wizard afterwards.")
          .arg(QDir::toNativeSeparators(VenvPath()),
               spec != nullptr ? builtinplugins::ProjectRequirementsPath(*spec) : QString(),
               QDir::toNativeSeparators(plugin_dir)));
  ResetResults();
  SetStep(Step::kIdle);
}

void EnvironmentPage::ResetResults()
{
  done_ = false;
  venv_checkbox_->setChecked(false);
  deps_checkbox_->setChecked(false);
  verify_checkbox_->setChecked(false);
  log_->clear();
  status_label_->clear();
  status_label_->setStyleSheet(QString());
  progress_bar_->setValue(0);
}

void EnvironmentPage::cleanupPage()
{
  CancelSetup();
}

bool EnvironmentPage::isComplete() const
{
  return !IsRunning() && (done_ || skip_checkbox_->isChecked());
}

bool EnvironmentPage::validatePage()
{
  // An environment from an earlier setup is used even when this one was skipped.
  wizard_->SetUseProjectVenv(PythonEnvironmentManager::HasProjectVenv(wizard_->GetProjectDir()));
  return true;
}

void EnvironmentPage::StartSetup()
{
  const builtinplugins::Spec* spec = PluginSpec();
  if (spec == nullptr || IsRunning())
  {
    return;
  }
  ResetResults();

  // pip reads the requirements from the project copy.
  QString error;
  QStringList backups;
  if (!builtinplugins::InstallFiles(*spec, wizard_->GetProjectDir(), &error, &backups))
  {
    Fail(tr("Copying the plugin files"), error);
    return;
  }
  // The wizard's accept() finds the bundled files in place: only this log names the copies.
  for (const QString& backup : backups)
  {
    AppendLog(tr("Changed plugin file kept as %1").arg(QDir::toNativeSeparators(backup)));
  }
  SetStep(Step::kVenv);
  manager_->CreateProjectVenv(wizard_->GetProjectDir(), wizard_->GetPythonInfo().path);
}

void EnvironmentPage::CancelSetup()
{
  if (!IsRunning())
  {
    return;
  }
  manager_->Cancel();
  SetStep(Step::kIdle);
  status_label_->setText(tr("Cancelled."));
}

void EnvironmentPage::OnVenvCreated(bool success, const QString& venv_path, const QString& error)
{
  (void)venv_path;
  if (step_ != Step::kVenv)
  {
    return;
  }
  if (!success)
  {
    Fail(tr("Creating the virtual environment"), error);
    return;
  }
  venv_checkbox_->setChecked(true);
  const builtinplugins::Spec* spec = PluginSpec();
  if (!spec->pip_preinstall.isEmpty())
  {
    SetStep(Step::kPreinstall);
    manager_->InstallPackages(spec->pip_preinstall, VenvPath());
    return;
  }
  InstallRequirements();
}

void EnvironmentPage::InstallRequirements()
{
  const builtinplugins::Spec* spec = PluginSpec();
  SetStep(Step::kRequirements);
  manager_->InstallRequirements(
      QDir(wizard_->GetProjectDir()).filePath(builtinplugins::ProjectRequirementsPath(*spec)),
      VenvPath(), spec->pip_args);
}

void EnvironmentPage::OnInstalled(const InstallationResult& result)
{
  if (step_ != Step::kPreinstall && step_ != Step::kRequirements)
  {
    return;
  }
  if (!result.success)
  {
    Fail(tr("Installing the requirements"), result.error_message);
    return;
  }
  if (step_ == Step::kPreinstall)
  {
    InstallRequirements();
    return;
  }
  deps_checkbox_->setChecked(true);
  SetStep(Step::kVerify);
  AppendLog(tr("Importing %1").arg(PluginSpec()->verify_modules.join(", ")));
  manager_->VerifyImports(PluginSpec()->verify_modules, VenvPath());
}

void EnvironmentPage::OnVerified(bool success, const QString& error)
{
  if (step_ != Step::kVerify)
  {
    return;
  }
  if (!success)
  {
    Fail(tr("Importing the plugin modules"), error);
    return;
  }
  verify_checkbox_->setChecked(true);
  done_ = true;
  SetStep(Step::kIdle);
  progress_bar_->setValue(progress_bar_->maximum());
  status_label_->setText(tr("The environment is ready."));
}

void EnvironmentPage::SetStep(Step step)
{
  step_ = step;
  const bool running = IsRunning();
  progress_bar_->setRange(0, running ? 0 : 1);  // Busy indicator: pip gives no percentage
  if (running)
  {
    const QString texts[] = {QString(), tr("Creating the virtual environment..."),
                             tr("Installing build dependencies..."),
                             tr("Installing the requirements..."),
                             tr("Importing the plugin modules...")};
    status_label_->setText(texts[static_cast<int>(step)]);
  }
  setup_button_->setEnabled(!running && !skip_checkbox_->isChecked());
  cancel_button_->setEnabled(running);
  skip_checkbox_->setEnabled(!running);
  emit completeChanged();
}

void EnvironmentPage::Fail(const QString& what, const QString& error)
{
  SetStep(Step::kIdle);
  AppendLog(error);
  const QString last_line = error.trimmed().section('\n', -1);
  status_label_->setStyleSheet("color: #b00020;");
  status_label_->setText(tr("%1 failed: %2").arg(what, last_line));
}

void EnvironmentPage::AppendLog(const QString& text)
{
  if (!text.isEmpty())
  {
    log_->appendPlainText(text);
  }
}

const builtinplugins::Spec* EnvironmentPage::PluginSpec() const
{
  return builtinplugins::Find(wizard_->GetSelectedPluginId());
}

QString EnvironmentPage::VenvPath() const
{
  return PythonEnvironmentManager::GetVenvPath(wizard_->GetProjectDir());
}
