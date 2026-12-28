#ifndef IMPORTEXPORTSETTINGSTAB_H
#define IMPORTEXPORTSETTINGSTAB_H

#include "datasetexportoptions.h"
#include "settingstabbase.h"

class ProjectConfig;

namespace Ui
{
class ImportExportSettingsTab;
}

/**
 * @brief Settings tab for Import/Export configuration
 *
 * Handles:
 * - Image crop preprocessing settings
 * - Import path configuration (base path, skip folders)
 * - Image extensions
 * - Dataset export format and coordinate precision (File > Export Dataset)
 */
class ImportExportSettingsTab : public BaseSettingsTab
{
  Q_OBJECT

 public:
  explicit ImportExportSettingsTab(ProjectConfig& config, QWidget* parent = nullptr);
  ~ImportExportSettingsTab() override;

  void LoadFromConfig(const ProjectConfig& config) override;
  void SaveToConfig(ProjectConfig& config) override;
  // Lists the invalid entries of the image extensions field (dropped on save).
  QString SaveWarning() const override;

 private slots:
  void OnBrowseImportBasePath();
  void OnAddSkipFolder();
  void OnRemoveSkipFolder();
  void UpdateExportControls();

 private:
  DatasetExportFormat SelectedExportFormat() const;

  Ui::ImportExportSettingsTab* ui_;
  ProjectConfig& config_;
};

#endif  // IMPORTEXPORTSETTINGSTAB_H
