#ifndef METADATAIMPORTSETTINGSDIALOG_H
#define METADATAIMPORTSETTINGSDIALOG_H

#include <QDialog>
#include "metadataimporter.h"

class QCheckBox;
class QComboBox;
class QLabel;

namespace Ui
{
class MetadataImportSettingsDialog;
}

/**
 * @brief Dialog for configuring metadata import settings
 *
 * Allows users to configure data range (manual or automatic), out-of-range
 * handling, the colour palette and an optional crop region before importing
 * numerical metadata files as images.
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

  /**
   * @brief Folders the palette files are read from (thermalpalette::DefaultSources); the
   * constructor uses the built-in palettes and the user's folder
   */
  void SetPaletteSources(const QList<thermalpalette::Source>& sources);
  const thermalpalette::Library& GetPaletteLibrary() const { return palette_library_; }

  /**
   * @brief Start from earlier settings (the previous file of a batch): range, out-of-range
   * handling, palette (by name, None when absent or not found), automatic range and the crop
   * (kept only when it fits this file). Call after SetPaletteSources().
   */
  void SetInitialSettings(const MetadataImporter::ImportSettings& settings);

  // QSettings key of the last palette chosen (its name; empty for None).
  static constexpr char kLastPaletteKey[] = "ImportDataAsImage/palette";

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

  // Adds the palette combo, its preview, reload/open folder buttons and the auto range box.
  void AddPaletteControls();
  // Fills the palette combo from palette_library_, selecting `name` (empty: None).
  void FillPaletteCombo(const QString& name);
  void ReloadPalettes();
  void OpenPaletteFolder();
  // Palette preview and which range / out-of-range controls apply to the selection.
  void UpdatePaletteControls();
  // Palette selected in the combo, nullptr for None.
  const thermalpalette::Palette* SelectedPalette() const;

  Ui::MetadataImportSettingsDialog* ui_;
  QString filepath_;
  int file_width_;
  int file_height_;
  QCheckBox* same_settings_checkbox_ = nullptr;
  QCheckBox* copy_source_checkbox_ = nullptr;
  QCheckBox* replace_existing_checkbox_ = nullptr;
  QList<thermalpalette::Source> palette_sources_;
  thermalpalette::Library palette_library_;
  QComboBox* palette_combo_ = nullptr;
  QCheckBox* auto_range_checkbox_ = nullptr;
  QLabel* palette_preview_ = nullptr;
  QLabel* palette_info_ = nullptr;
  QLabel* palette_errors_ = nullptr;
};

#endif  // METADATAIMPORTSETTINGSDIALOG_H