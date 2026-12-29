#ifndef ENVIRONMENTPAGE_H
#define ENVIRONMENTPAGE_H

#include <QWizardPage>

#include "../pythonenvironmentmanager.h"

class PluginWizard;
class QCheckBox;
class QLabel;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;

namespace builtinplugins
{
struct Spec;
}

/**
 * @brief Sets up the Python environment of a built-in plugin
 *
 * Creates the project virtual environment and installs the plugin requirements with pip
 * (PythonEnvironmentManager), then imports the plugin modules. Everything runs in the
 * background with its output shown; Cancel stops it. The status checkboxes are ticked only by
 * steps that succeeded. The user may skip the setup and prepare the environment manually.
 */
class EnvironmentPage : public QWizardPage
{
  Q_OBJECT

 public:
  explicit EnvironmentPage(PluginWizard* wizard);

  void initializePage() override;
  void cleanupPage() override;
  bool isComplete() const override;
  bool validatePage() override;

  bool IsRunning() const { return step_ != Step::kIdle; }

 private:
  enum class Step
  {
    kIdle,
    kVenv,
    kPreinstall,
    kRequirements,
    kVerify
  };

  void ResetResults();
  void StartSetup();
  void CancelSetup();
  void InstallRequirements();
  void OnVenvCreated(bool success, const QString& venv_path, const QString& error);
  void OnInstalled(const InstallationResult& result);
  void OnVerified(bool success, const QString& error);
  void SetStep(Step step);
  void Fail(const QString& what, const QString& error);
  void AppendLog(const QString& text);
  const builtinplugins::Spec* PluginSpec() const;
  QString VenvPath() const;

  PluginWizard* wizard_;
  PythonEnvironmentManager* manager_;
  Step step_ = Step::kIdle;
  bool done_ = false;

  QLabel* info_label_;
  QCheckBox* skip_checkbox_;
  QPushButton* setup_button_;
  QPushButton* cancel_button_;
  QProgressBar* progress_bar_;
  QLabel* status_label_;
  QPlainTextEdit* log_;
  QCheckBox* venv_checkbox_;
  QCheckBox* deps_checkbox_;
  QCheckBox* verify_checkbox_;
};

#endif  // ENVIRONMENTPAGE_H
