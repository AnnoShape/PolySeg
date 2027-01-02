#ifndef PROJECTSETTINGSTAB_H
#define PROJECTSETTINGSTAB_H

#include <QMap>

#include <optional>

#include "classidrewrite.h"
#include "settingstabbase.h"

class ProjectConfig;
class QComboBox;
class QGroupBox;
class QListWidget;
class QPlainTextEdit;
class QPushButton;

namespace Ui
{
class ProjectSettingsTab;
}

/**
 * @brief Settings tab for project configuration
 *
 * Manages:
 * - Project name
 * - Annotation classes (add/edit/remove/reorder)
 * - Class guidelines (description and example images of the selected class)
 */
class ProjectSettingsTab : public BaseSettingsTab
{
  Q_OBJECT

 public:
  explicit ProjectSettingsTab(ProjectConfig& config, const QString& project_dir,
                             QWidget* parent = nullptr);
  ~ProjectSettingsTab() override;

  // BaseSettingsTab interface
  void LoadFromConfig(const ProjectConfig& config) override;
  void SaveToConfig(ProjectConfig& config) override;

  // Class guideline editing for the class in table row `row` (also used by
  // the buttons; public for tests). AddExampleImages copies the files into the
  // project (see classguidelines.h), skips duplicates, stops at the limit and
  // returns the reasons for files that were not added.
  void SelectClassRow(int row);
  QStringList AddExampleImages(const QStringList& paths);
  void RemoveExampleImage(int index);
  void SetGuidelineDescription(const QString& description);
  // Rich text guideline shown when hovering the class name in table row `row`.
  QString ClassTooltip(int row) const;

  // Polygons and images of class `class_id` in the label files, including the
  // polygons of classes already removed in this tab and reassigned to it.
  classids::ClassCount ClassUsageCount(int class_id);
  // Removes the class in table row `row`. When it has polygons, they go to class
  // `target_class_id`, or are deleted with classids::kDeletePolygons, once the
  // settings are saved (see PendingClassRemap). Returns false for an invalid row
  // or target. Public for tests; the Remove button asks the user first.
  bool RemoveClassAt(int row, int target_class_id);
  // Label file changes for the classes removed in this tab (old class id -> new
  // class id or classids::kDeletePolygons). Nothing is written by the tab: the
  // caller applies the mapping when the settings are saved, so cancelling the
  // dialog leaves every label file as it was.
  const QMap<int, int>& PendingClassRemap() const { return pending_class_remap_; }

 protected:
  bool eventFilter(QObject* obj, QEvent* event) override;

 signals:
  void classesChanged();

 private slots:
  void OnAddClass();
  void OnEditClass();
  void OnRemoveClass();
  void OnMoveClassUp();
  void OnMoveClassDown();
  void OnClassRowChanged();
  void OnAddExampleImages();
  void OnRemoveExampleImage();

 private:
  void SetupGuidelineGroup();
  void SetupColoursGroup();
  // Fills the palette list and selects `name` (empty = as chosen in View).
  void RefreshPalettes(const QString& name);
  void EditPalettes();
  // Class of the selected table row, or nullptr.
  ProjectClass* SelectedClass();
  // Shows the guideline of the selected class in the guideline widgets.
  void RefreshGuideline();

  Ui::ProjectSettingsTab* ui_;
  ProjectConfig& config_;
  QString project_dir_;
  // Old class id -> new class id or classids::kDeletePolygons; see PendingClassRemap().
  QMap<int, int> pending_class_remap_;
  // Label file usage, read on the first removal of a class.
  std::optional<classids::ClassUsage> label_usage_;

  QComboBox* palette_combo_ = nullptr;
  QGroupBox* guideline_group_ = nullptr;
  QPlainTextEdit* description_edit_ = nullptr;
  QListWidget* example_list_ = nullptr;
  QPushButton* add_example_button_ = nullptr;
  QPushButton* remove_example_button_ = nullptr;
};

#endif  // PROJECTSETTINGSTAB_H
