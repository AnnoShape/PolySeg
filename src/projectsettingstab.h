#ifndef PROJECTSETTINGSTAB_H
#define PROJECTSETTINGSTAB_H

#include "settingstabbase.h"

class ProjectConfig;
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
 * - Project name and annotation type
 * - Auto-save settings
 * - Annotation classes (add/edit/remove/reorder)
 * - Class guidelines (description and example images of the selected class)
 * - Custom folder paths (images, labels)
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
  void OnBrowseImagesFolder();
  void OnBrowseLabelsFolder();
  void OnClassRowChanged();
  void OnAddExampleImages();
  void OnRemoveExampleImage();

 private:
  void SetupGuidelineGroup();
  // Class of the selected table row, or nullptr.
  ProjectClass* SelectedClass();
  // Shows the guideline of the selected class in the guideline widgets.
  void RefreshGuideline();

  Ui::ProjectSettingsTab* ui_;
  ProjectConfig& config_;
  QString project_dir_;

  QGroupBox* guideline_group_ = nullptr;
  QPlainTextEdit* description_edit_ = nullptr;
  QListWidget* example_list_ = nullptr;
  QPushButton* add_example_button_ = nullptr;
  QPushButton* remove_example_button_ = nullptr;
};

#endif  // PROJECTSETTINGSTAB_H
