#include "settingsdialog.h"

#include <QAbstractSpinBox>
#include <QComboBox>
#include <QEvent>
#include <QMessageBox>
#include <QSlider>

#include "aimodelsettingstab.h"
#include "importexportsettingstab.h"
#include "projectsettingstab.h"
#include "shortcutssettingstab.h"
#include "ui_settingsdialog.h"

SettingsDialog::SettingsDialog(ProjectConfig& config, const QString& project_dir,
                               QWidget* parent)
    : QDialog(parent), ui_(new Ui::SettingsDialog), config_(config), original_config_(config), project_dir_(project_dir)
{
  ui_->setupUi(this);
  SetupTabs();
  ConnectSignals();
  LoadAllTabs();

  const QList<QWidget*> children = findChildren<QWidget*>();
  for (QWidget* child : children)
  {
    if (qobject_cast<QComboBox*>(child) != nullptr ||
        qobject_cast<QAbstractSpinBox*>(child) != nullptr ||
        qobject_cast<QSlider*>(child) != nullptr)
    {
      child->setFocusPolicy(Qt::StrongFocus);  // not by the wheel
      child->installEventFilter(this);
    }
  }
}

bool SettingsDialog::eventFilter(QObject* watched, QEvent* event)
{
  const auto* widget = qobject_cast<QWidget*>(watched);
  if (event->type() == QEvent::Wheel && widget != nullptr && !widget->hasFocus())
  {
    event->ignore();  // goes on to the scroll area
    return true;
  }
  return QDialog::eventFilter(watched, event);
}

SettingsDialog::~SettingsDialog()
{
  delete ui_;
}

void SettingsDialog::SetupTabs()
{
  // Create all tabs
  auto* projectTab = new ProjectSettingsTab(config_, project_dir_, this);
  project_tab_ = projectTab;
  auto* aiModelTab = new AIModelSettingsTab(config_, project_dir_, this);
  auto* importExportTab = new ImportExportSettingsTab(config_, this);
  shortcuts_tab_ = new ShortcutsSettingsTab(this);

  // Add tabs to list for polymorphic access
  tabs_ = {projectTab, aiModelTab, importExportTab, shortcuts_tab_};

  // Load shortcuts separately (uses QSettings, not ProjectConfig)
  shortcuts_tab_->LoadShortcuts();

  // Add tabs to tab widget
  ui_->tab_widget_->addTab(projectTab, "Project");
  ui_->tab_widget_->addTab(aiModelTab, "AI / Model");
  ui_->tab_widget_->addTab(importExportTab, "Import/Export");
  ui_->tab_widget_->addTab(shortcuts_tab_, "Shortcuts");

  // Connect signals from tabs
  connect(aiModelTab, &AIModelSettingsTab::requestModelRegistration, this,
          &SettingsDialog::RequestModelRegistration);
  connect(aiModelTab, &AIModelSettingsTab::requestPluginWizard, this,
          &SettingsDialog::RequestPluginWizard);
  connect(shortcuts_tab_, &ShortcutsSettingsTab::shortcutsChanged, this,
          &SettingsDialog::ShortcutsChanged);
}

void SettingsDialog::ConnectSignals()
{
  connect(ui_->apply_button_, &QPushButton::clicked, this, &SettingsDialog::OnApply);
  connect(ui_->save_button_, &QPushButton::clicked, this, &SettingsDialog::OnSave);
  // cancel_button_ connection is in .ui file
}

void SettingsDialog::LoadAllTabs()
{
  // Polymorphic call to load configuration into each tab
  for (auto* tab : tabs_)
  {
    tab->LoadFromConfig(config_);
  }
}

void SettingsDialog::SaveAllTabs()
{
  // Polymorphic call to save configuration from each tab
  for (auto* tab : tabs_)
  {
    tab->SaveToConfig(config_);
  }
}

void SettingsDialog::ShowSaveWarnings()
{
  QStringList warnings;
  for (const auto* tab : tabs_)
  {
    const QString warning = tab->SaveWarning();
    if (!warning.isEmpty()) warnings.append(warning);
  }
  if (!warnings.isEmpty())
  {
    QMessageBox::warning(this, "Settings Saved With Changes", warnings.join("\n\n"));
  }
}

void SettingsDialog::OnApply()
{
  SaveAllTabs();
  shortcuts_tab_->SaveShortcuts();
  ShowSaveWarnings();
  QMessageBox::information(this, "Settings Applied",
                           "Settings have been applied to the current session.");
}

void SettingsDialog::OnSave()
{
  SaveAllTabs();
  shortcuts_tab_->SaveShortcuts();
  ShowSaveWarnings();
  accept();
}

QMap<int, int> SettingsDialog::PendingClassRemap() const
{
  return project_tab_ != nullptr ? project_tab_->PendingClassRemap() : QMap<int, int>();
}

void SettingsDialog::SetCurrentTab(int index)
{
  if (index >= 0 && index < ui_->tab_widget_->count())
  {
    ui_->tab_widget_->setCurrentIndex(index);
  }
}

int SettingsDialog::GetShortcutsTabIndex() const
{
  return ui_->tab_widget_->indexOf(shortcuts_tab_);
}

void SettingsDialog::RefreshModelList()
{
  // Find the AI/Model tab and refresh it
  for (auto* tab : tabs_)
  {
    AIModelSettingsTab* aiTab = dynamic_cast<AIModelSettingsTab*>(tab);
    if (aiTab)
    {
      aiTab->RefreshModelList();
      break;
    }
  }
}
