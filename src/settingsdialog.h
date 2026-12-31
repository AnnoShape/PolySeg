#ifndef SETTINGSDIALOG_H
#define SETTINGSDIALOG_H

#include <QDialog>
#include <QList>
#include <QMap>

#include "projectconfig.h"
#include "settingstabbase.h"

namespace Ui
{
class SettingsDialog;
}

class ProjectSettingsTab;
class ShortcutsSettingsTab;

class SettingsDialog : public QDialog
{
  Q_OBJECT

 public:
  explicit SettingsDialog(ProjectConfig& config, const QString& project_dir,
                         QWidget* parent = nullptr);
  ~SettingsDialog();

  ProjectConfig GetConfig() const { return config_; }
  // Label file changes for the classes removed in the Project tab (see
  // ProjectSettingsTab::PendingClassRemap); apply them when the dialog is accepted.
  QMap<int, int> PendingClassRemap() const;

  void SetCurrentTab(int index);
  int GetShortcutsTabIndex() const;

 signals:
  void RequestModelRegistration();
  void RequestPluginWizard();
  void ShortcutsChanged(const QMap<QString, QString>& shortcuts);

 public slots:
  void RefreshModelList();

 protected:
  // Scrolling a tab with the wheel must not change a value under the cursor.
  bool eventFilter(QObject* watched, QEvent* event) override;

 private slots:
  void OnApply();
  void OnSave();

 private:
  void SetupTabs();
  void LoadAllTabs();
  void SaveAllTabs();
  // Shows the tabs' SaveWarning() texts, if any, after the settings were saved.
  void ShowSaveWarnings();
  void ConnectSignals();

  Ui::SettingsDialog* ui_;
  ProjectConfig config_;
  ProjectConfig original_config_;
  QString project_dir_;

  QList<BaseSettingsTab*> tabs_;
  ProjectSettingsTab* project_tab_ = nullptr;
  ShortcutsSettingsTab* shortcuts_tab_;
};

#endif  // SETTINGSDIALOG_H
