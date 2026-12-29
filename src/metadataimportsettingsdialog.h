#ifndef METADATAIMPORTSETTINGSDIALOG_H
#define METADATAIMPORTSETTINGSDIALOG_H

#include <QDialog>
#include "metadataimporter.h"

class QCheckBox;

namespace Ui
{
class MetadataImportSettingsDialog;
}

/**
 * @brief Dialog for configuring metadata import settings
 *
 * Allows users to configure data range, out-of-range handling, and
 * optional crop region before importing numerical metadata files
 * as grayscale images.
 */
class MetadataImportSettingsDialog : public QDialog
{
  Q_OBJECT

 public:
  explicit MetadataImportSettingsDialog(const QString& filepath,
                                       int width, int height,
                                       QWidget* parent = nullptr);
  ~MetadataImportSettingsDialog();

  /**
   * @brief Get configured import settings
   * @return ImportSettings configured by user
   */
  MetadataImporter::ImportSettings GetSettings() const;

  /**
   * @brief Add the batch options of File > Import Data as Image
   * @param file_count Number of selected files ("same settings for all" shown when > 1)
   * @param has_project Whether a project is open (copy/replace options shown only then)
   */
  void ShowBatchOptions(int file_count, bool has_project);

  // Batch options; the defaults apply when ShowBatchOptions() did not add the control.
  bool UseSettingsForAllFiles() const;  // default true
  bool CopySourceFiles() const;         // default true
  bool ReplaceExistingImages() const;   // default false

 private slots:
  /**
   * @brief Handle crop enabled/disabled state change
   * @param enabled Whether cropping is enabled
   */
  void OnCropEnabledChanged(bool enabled);

  /**
   * @brief Validate user settings before accepting dialog
   */
  void ValidateSettings();

 private:
  /**
   * @brief Initialize UI controls with default values
   */
  void InitializeControls();

  /**
   * @brief Update crop control maximum values based on file dimensions
   */
  void UpdateCropLimits();

  Ui::MetadataImportSettingsDialog* ui_;
  QString filepath_;
  int file_width_;
  int file_height_;
  QCheckBox* same_settings_checkbox_ = nullptr;
  QCheckBox* copy_source_checkbox_ = nullptr;
  QCheckBox* replace_existing_checkbox_ = nullptr;
};

#endif  // METADATAIMPORTSETTINGSDIALOG_H