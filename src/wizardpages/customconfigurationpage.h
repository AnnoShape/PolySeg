#ifndef CUSTOMCONFIGURATIONPAGE_H
#define CUSTOMCONFIGURATIONPAGE_H

#include <QFutureWatcher>
#include <QMap>
#include <QWizardPage>

#include <memory>

#include "../pluginrunner.h"

namespace Ui
{
class CustomConfigurationPage;
}

class PluginWizard;

/**
 * @brief Custom plugin configuration page
 *
 * Allows user to configure:
 * - Detection arguments with placeholders
 * - Training arguments (optional)
 * - Custom settings (key-value pairs)
 * - Plugin test button: runs the detect invocation (plugincommand::Build)
 *   with `--help` as its only arguments, in the background
 */
class CustomConfigurationPage : public QWizardPage
{
  Q_OBJECT

 public:
  explicit CustomConfigurationPage(PluginWizard* wizard);
  ~CustomConfigurationPage() override;

  void initializePage() override;
  bool validatePage() override;

  // Runs the test process; the default is a QProcessPluginRunner. Run() is
  // called on a worker thread.
  void SetPluginRunner(std::shared_ptr<IPluginRunner> runner);

 private slots:
  void OnAddSetting();
  void OnRemoveSetting();
  void OnTestPlugin();
  void OnTestFinished();

 private:
  void PopulateSettingsTable();
  QMap<QString, QString> GetSettingsFromTable() const;

  Ui::CustomConfigurationPage* ui_;
  PluginWizard* wizard_;
  // Shared with the running test, which may outlive the page.
  std::shared_ptr<IPluginRunner> runner_;
  QFutureWatcher<PluginRunResult>* test_watcher_;
};

#endif  // CUSTOMCONFIGURATIONPAGE_H
