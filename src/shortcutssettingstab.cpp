#include "shortcutssettingstab.h"

#include <QHeaderView>
#include <QMessageBox>
#include <QSettings>

#include "shortcuteditdialog.h"
#include "ui_shortcutssettingstab.h"

ShortcutsSettingsTab::ShortcutsSettingsTab(QWidget* parent)
    : BaseSettingsTab(parent), ui_(new Ui::ShortcutsSettingsTab)
{
  default_shortcuts_ = DefaultShortcuts();
  shortcuts_ = default_shortcuts_;

  ui_->setupUi(this);

  // Configure table headers
  ui_->table_->horizontalHeader()->setStretchLastSection(true);
  ui_->table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
  ui_->table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
  ui_->table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);

  connect(ui_->table_, &QTableWidget::cellClicked, this, &ShortcutsSettingsTab::OnCellClicked);
  connect(ui_->reset_button_, &QPushButton::clicked, this, &ShortcutsSettingsTab::OnResetDefaults);
}

ShortcutsSettingsTab::~ShortcutsSettingsTab()
{
  delete ui_;
}

QMap<QString, QString> ShortcutsSettingsTab::DefaultShortcuts()
{
  QMap<QString, QString> defaults;
  defaults["New Project"] = "Ctrl+N";
  defaults["Open Project"] = "Ctrl+O";
  defaults["Refresh Project"] = "F5";
  defaults["Save"] = "Ctrl+S";
  defaults["Undo"] = "Ctrl+Z";
  defaults["Redo"] = "Ctrl+Y";
  defaults["Copy Polygon"] = "Ctrl+C";
  defaults["Paste Polygon"] = "Ctrl+V";
  defaults["Delete Selected"] = "Del";
  defaults["Change Class of Selected"] = "Shift+C";
  defaults["Join With Polygon"] = "Ctrl+Shift+J";
  defaults["Split Into Polygons"] = "Ctrl+Shift+K";
  defaults["Simplify Polygon"] = "";
  defaults["Simplify All Polygons"] = "";
  for (const char* direction : {"Left", "Right", "Up", "Down"})
  {
    // The arrow keys alone change the image
    defaults[QStringLiteral("Move Polygon %1").arg(direction)] =
        QStringLiteral("Alt+%1").arg(direction);
    defaults[QStringLiteral("Move Polygon %1 10 px").arg(direction)] =
        QStringLiteral("Alt+Shift+%1").arg(direction);
  }
  defaults["Zoom In"] = "Ctrl+=";
  defaults["Zoom Out"] = "Ctrl+-";
  defaults["Reset Zoom"] = "Ctrl+0";
  defaults["Fit to Window"] = "F";
  defaults["Hide Polygons"] = "H";
  defaults["Fill Polygons"] = "Shift+F";
  defaults["Outlines Only"] = "O";
  defaults["Current Class Only"] = "C";
  defaults["Next Class"] = "Tab";
  defaults["Previous Class"] = "Shift+Tab";
  defaults["Next Image"] = "Right";
  defaults["Previous Image"] = "Left";
  defaults["First Image"] = "Home";
  defaults["Last Image"] = "End";
  // Ctrl+G is Snap to Thermal Edge
  defaults["Go to Image"] = "Ctrl+J";
  defaults["Next Unlabeled"] = "Ctrl+L";
  defaults["Previous Unlabeled"] = "Ctrl+Shift+L";
  defaults["Auto Detect"] = "Ctrl+D";
  defaults["Click to Mask"] = "M";
  defaults["Batch Detect"] = "Ctrl+Shift+D";
  defaults["Next Unreviewed"] = "Ctrl+U";
  defaults["Approve & Save"] = "Ctrl+Return";
  defaults["Reject & Clear"] = "Ctrl+Backspace";
  defaults["Keyboard Shortcuts"] = "F1";
  defaults["Show Isotherms"] = "Ctrl+I";
  defaults["Value Wand"] = "W";
  defaults["Show Edges"] = "Ctrl+Shift+I";
  defaults["Snap to Thermal Edge"] = "Ctrl+G";
  defaults["Snap to Polygons"] = "Ctrl+Shift+G";
  defaults["Move Shared Points"] = "";
  defaults["Livewire Edges"] = "Ctrl+W";
  defaults["Fit Polygon to Edges"] = "Ctrl+Shift+F";
  defaults["Fit All Polygons to Edges"] = "";
  defaults["Temperature Statistics"] = "";
  defaults["Class Guideline"] = "F2";
  return defaults;
}

void ShortcutsSettingsTab::LoadShortcuts()
{
  QSettings settings("PolySeg", "PolySeg");
  settings.beginGroup("Shortcuts");

  QStringList keys = settings.childKeys();
  if (keys.isEmpty())
  {
    // Use defaults
    shortcuts_ = default_shortcuts_;
  }
  else
  {
    // Merge with defaults - keep custom values, add new defaults
    for (auto it = default_shortcuts_.begin(); it != default_shortcuts_.end(); ++it)
    {
      if (settings.contains(it.key()))
      {
        shortcuts_[it.key()] = settings.value(it.key()).toString();
      }
      else
      {
        shortcuts_[it.key()] = it.value();
      }
    }
  }

  settings.endGroup();
  PopulateTable();
}

void ShortcutsSettingsTab::SaveShortcuts()
{
  QSettings settings("PolySeg", "PolySeg");
  settings.beginGroup("Shortcuts");

  for (auto it = shortcuts_.begin(); it != shortcuts_.end(); ++it)
  {
    settings.setValue(it.key(), it.value());
  }

  settings.endGroup();
  emit shortcutsChanged(shortcuts_);
}

void ShortcutsSettingsTab::PopulateTable()
{
  ui_->table_->setRowCount(shortcuts_.size());

  int row = 0;
  for (auto it = shortcuts_.begin(); it != shortcuts_.end(); ++it)
  {
    // Action name
    QTableWidgetItem* action_item = new QTableWidgetItem(it.key());
    ui_->table_->setItem(row, 0, action_item);

    // Current shortcut
    QTableWidgetItem* shortcut_item = new QTableWidgetItem(it.value());
    shortcut_item->setTextAlignment(Qt::AlignCenter);
    ui_->table_->setItem(row, 1, shortcut_item);

    // Default shortcut
    QString default_sc = default_shortcuts_.value(it.key(), "");
    QTableWidgetItem* default_item = new QTableWidgetItem(default_sc);
    default_item->setTextAlignment(Qt::AlignCenter);
    default_item->setFlags(default_item->flags() & ~Qt::ItemIsEditable);
    default_item->setForeground(QBrush(Qt::gray));
    ui_->table_->setItem(row, 2, default_item);

    row++;
  }
}

void ShortcutsSettingsTab::OnCellClicked(int row, int column)
{
  if (column != 1)
    return;  // Only edit shortcut column

  QString action = ui_->table_->item(row, 0)->text();
  QString current = shortcuts_.value(action);

  ShortcutEditDialog dialog(action, current, this);

  if (dialog.exec() == QDialog::Accepted)
  {
    QString new_shortcut = dialog.GetKeySequence();

    if (ValidateShortcut(new_shortcut, row))
    {
      shortcuts_[action] = new_shortcut;
      ui_->table_->item(row, 1)->setText(new_shortcut);
    }
  }
}

void ShortcutsSettingsTab::OnResetDefaults()
{
  QMessageBox::StandardButton reply =
      QMessageBox::question(this, "Reset Shortcuts", "Reset all shortcuts to default values?",
                            QMessageBox::Yes | QMessageBox::No);

  if (reply == QMessageBox::Yes)
  {
    shortcuts_ = default_shortcuts_;
    PopulateTable();
  }
}

bool ShortcutsSettingsTab::ValidateShortcut(const QString& shortcut, int current_row)
{
  if (shortcut.isEmpty())
    return true;  // Allow clearing shortcut

  // Check for conflicts
  int row = 0;
  for (auto it = shortcuts_.begin(); it != shortcuts_.end(); ++it)
  {
    if (row != current_row && it.value() == shortcut)
    {
      QMessageBox::warning(this, "Conflict",
                           QString("Shortcut '%1' is already assigned to '%2'")
                               .arg(shortcut)
                               .arg(it.key()));
      return false;
    }
    row++;
  }

  return true;
}
