#include "importexportsettingstab.h"

#include <QFileDialog>
#include <QInputDialog>

#include <algorithm>

#include "imageextensions.h"
#include "projectconfig.h"
#include "ui_importexportsettingstab.h"

ImportExportSettingsTab::ImportExportSettingsTab(ProjectConfig& config, QWidget* parent)
    : BaseSettingsTab(parent), ui_(new Ui::ImportExportSettingsTab), config_(config)
{
  ui_->setupUi(this);

  connect(ui_->browse_import_base_path_button_, &QPushButton::clicked, this,
          &ImportExportSettingsTab::OnBrowseImportBasePath);

  connect(ui_->add_skip_folder_button_, &QPushButton::clicked, this,
          &ImportExportSettingsTab::OnAddSkipFolder);

  connect(ui_->remove_skip_folder_button_, &QPushButton::clicked, this,
          &ImportExportSettingsTab::OnRemoveSkipFolder);

  ui_->coord_precision_spinbox_->setRange(segcore::kMinNormalizedPrecision,
                                          segcore::kMaxNormalizedPrecision);
  // Each row carries its DatasetExportFormat, so the row order in the .ui file
  // does not matter.
  ui_->export_format_combo_->setItemData(0, static_cast<int>(DatasetExportFormat::kSegmentation));
  ui_->export_format_combo_->setItemData(1, static_cast<int>(DatasetExportFormat::kBoundingBox));
  ui_->export_format_combo_->setItemData(2, static_cast<int>(DatasetExportFormat::kCocoJson));
  connect(ui_->export_format_combo_, &QComboBox::currentIndexChanged, this,
          &ImportExportSettingsTab::UpdateExportControls);
  connect(ui_->raw_auto_range_checkbox_, &QCheckBox::toggled, ui_->raw_range_widget_,
          &QWidget::setDisabled);
}

ImportExportSettingsTab::~ImportExportSettingsTab()
{
  delete ui_;
}

void ImportExportSettingsTab::LoadFromConfig(const ProjectConfig& config)
{
  // Load export settings
  const DatasetExportOptions& export_options = config.GetExportOptions();
  ui_->export_format_combo_->setCurrentIndex(
      std::max(0, ui_->export_format_combo_->findData(static_cast<int>(export_options.format))));
  ui_->coord_precision_spinbox_->setValue(export_options.precision);
  UpdateExportControls();

  // Load crop configuration
  const CropConfig& crop_cfg = config.GetCropConfig();
  ui_->crop_enabled_checkbox_->setChecked(crop_cfg.enabled);
  ui_->crop_x_spinbox_->setValue(crop_cfg.x);
  ui_->crop_y_spinbox_->setValue(crop_cfg.y);
  ui_->crop_width_spinbox_->setValue(crop_cfg.width);
  ui_->crop_height_spinbox_->setValue(crop_cfg.height);

  // Load import path configuration
  const ImportPathConfig& import_path_cfg = config.GetImportPathConfig();
  ui_->import_base_path_edit_->setText(import_path_cfg.base_path);
  ui_->skip_folders_list_->clear();
  for (const QString& folder : import_path_cfg.skip_folders)
  {
    ui_->skip_folders_list_->addItem(folder);
  }

  ui_->image_extensions_edit_->setText(imageextensions::Format(config.GetImageExtensions()));

  const RawDataConfig& raw = config.GetRawDataConfig();
  ui_->raw_extensions_edit_->setText(imageextensions::Format(raw.extensions));
  ui_->raw_auto_range_checkbox_->setChecked(raw.auto_range);
  ui_->raw_min_spinbox_->setValue(raw.range_min);
  ui_->raw_max_spinbox_->setValue(raw.range_max);
  ui_->raw_range_widget_->setEnabled(!raw.auto_range);
}

QString ImportExportSettingsTab::SaveWarning() const
{
  QStringList warnings;
  const QString images =
      imageextensions::RejectedEntriesWarning(ui_->image_extensions_edit_->text());
  if (!images.isEmpty())
    warnings << images;
  QStringList rejected;
  imageextensions::ParseList(ui_->raw_extensions_edit_->text(), &rejected);
  if (!rejected.isEmpty())
    warnings << "These raw data extensions were ignored (only letters and digits are allowed): " +
                    rejected.join(", ") + ".";
  if (!ui_->raw_auto_range_checkbox_->isChecked() &&
      ui_->raw_min_spinbox_->value() >= ui_->raw_max_spinbox_->value())
    warnings << "The raw data range is empty, so the default range is used.";
  return warnings.join("\n");
}

void ImportExportSettingsTab::SaveToConfig(ProjectConfig& config)
{
  // Save crop configuration
  CropConfig crop_cfg;
  crop_cfg.enabled = ui_->crop_enabled_checkbox_->isChecked();
  crop_cfg.x = ui_->crop_x_spinbox_->value();
  crop_cfg.y = ui_->crop_y_spinbox_->value();
  crop_cfg.width = ui_->crop_width_spinbox_->value();
  crop_cfg.height = ui_->crop_height_spinbox_->value();
  config.SetCropConfig(crop_cfg);

  // Save import path configuration
  ImportPathConfig import_path_cfg;
  import_path_cfg.base_path = ui_->import_base_path_edit_->text();
  import_path_cfg.skip_folders.clear();
  for (int i = 0; i < ui_->skip_folders_list_->count(); ++i)
  {
    import_path_cfg.skip_folders.append(ui_->skip_folders_list_->item(i)->text());
  }
  config.SetImportPathConfig(import_path_cfg);
  // Invalid entries are dropped (see SaveWarning); an empty field restores the defaults.
  config.SetImageExtensions(imageextensions::Parse(ui_->image_extensions_edit_->text()));

  RawDataConfig raw;
  raw.extensions = imageextensions::ParseList(ui_->raw_extensions_edit_->text());
  raw.auto_range = ui_->raw_auto_range_checkbox_->isChecked();
  raw.range_min = ui_->raw_min_spinbox_->value();
  raw.range_max = ui_->raw_max_spinbox_->value();
  config.SetRawDataConfig(raw);

  // Save export settings
  DatasetExportOptions export_options;
  export_options.format = SelectedExportFormat();
  export_options.precision = ui_->coord_precision_spinbox_->value();
  config.SetExportOptions(export_options);
}

void ImportExportSettingsTab::UpdateExportControls()
{
  // COCO coordinates are integer pixels: the precision does not apply.
  const bool is_coco = SelectedExportFormat() == DatasetExportFormat::kCocoJson;
  ui_->coord_precision_label_->setEnabled(!is_coco);
  ui_->coord_precision_spinbox_->setEnabled(!is_coco);
}

DatasetExportFormat ImportExportSettingsTab::SelectedExportFormat() const
{
  const QVariant selected = ui_->export_format_combo_->currentData();
  return selected.isValid() ? static_cast<DatasetExportFormat>(selected.toInt())
                            : DatasetExportFormat::kSegmentation;
}

void ImportExportSettingsTab::OnBrowseImportBasePath()
{
  QString dir = QFileDialog::getExistingDirectory(this, "Select Base Path");
  if (!dir.isEmpty())
  {
    ui_->import_base_path_edit_->setText(dir);
  }
}

void ImportExportSettingsTab::OnAddSkipFolder()
{
  bool ok;
  QString folder =
      QInputDialog::getText(this, "Add Folder to Skip", "Folder name:", QLineEdit::Normal, "", &ok);
  if (ok && !folder.isEmpty())
  {
    ui_->skip_folders_list_->addItem(folder);
  }
}

void ImportExportSettingsTab::OnRemoveSkipFolder()
{
  QListWidgetItem* item = ui_->skip_folders_list_->currentItem();
  if (item)
  {
    delete item;
  }
}
