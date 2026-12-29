#include "metadataimportsettingsdialog.h"

#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QUrl>
#include <QVBoxLayout>

#include "ui_metadataimportsettingsdialog.h"

MetadataImportSettingsDialog::MetadataImportSettingsDialog(const QString& filepath,
                                                         int width, int height,
                                                         QWidget* parent)
    : QDialog(parent),
      ui_(new Ui::MetadataImportSettingsDialog),
      filepath_(filepath),
      file_width_(width),
      file_height_(height)
{
  ui_->setupUi(this);

  // Initialize controls with file information and default values
  InitializeControls();
  AddPaletteControls();
  SetPaletteSources(thermalpalette::DefaultSources(QString()));

  // Set up signal connections
  connect(ui_->crop_enabled_checkbox_, &QCheckBox::toggled,
          this, &MetadataImportSettingsDialog::OnCropEnabledChanged);
  connect(ui_->import_button_, &QPushButton::clicked,
          this, &MetadataImportSettingsDialog::ValidateSettings);

  // Update crop control limits
  UpdateCropLimits();

  // Initially disable crop controls if cropping is not enabled
  OnCropEnabledChanged(ui_->crop_enabled_checkbox_->isChecked());
}

MetadataImportSettingsDialog::~MetadataImportSettingsDialog()
{
  delete ui_;
}

void MetadataImportSettingsDialog::InitializeControls()
{
  // Set file information display
  QFileInfo file_info(filepath_);
  ui_->file_path_value_->setText(file_info.fileName());
  ui_->file_path_value_->setToolTip(filepath_);  // Show full path on hover
  ui_->dimensions_value_->setText(QString("%1 x %2").arg(file_width_).arg(file_height_));

  // Set default range values
  ui_->range_min_spinbox_->setValue(0.0);
  ui_->range_max_spinbox_->setValue(100.0);

  // Set default out-of-range handling (clamp is already checked by default in UI)
  ui_->clamp_radio_->setChecked(true);

  // Set default crop settings
  ui_->crop_enabled_checkbox_->setChecked(false);
  ui_->crop_start_x_spinbox_->setValue(0);
  ui_->crop_start_y_spinbox_->setValue(0);
  ui_->crop_end_x_spinbox_->setValue(file_width_);
  ui_->crop_end_y_spinbox_->setValue(file_height_);
}

void MetadataImportSettingsDialog::UpdateCropLimits()
{
  // Update maximum values for crop controls based on file dimensions
  ui_->crop_start_x_spinbox_->setMaximum(file_width_ - 1);
  ui_->crop_start_y_spinbox_->setMaximum(file_height_ - 1);
  ui_->crop_end_x_spinbox_->setMaximum(file_width_);
  ui_->crop_end_y_spinbox_->setMaximum(file_height_);

  // Set default end values to full dimensions
  ui_->crop_end_x_spinbox_->setValue(file_width_);
  ui_->crop_end_y_spinbox_->setValue(file_height_);
}

void MetadataImportSettingsDialog::AddPaletteControls()
{
  auto* group = new QGroupBox("Colours", this);
  group->setObjectName("palette_group_");
  auto* form = new QFormLayout(group);

  auto* palette_row = new QHBoxLayout();
  palette_combo_ = new QComboBox(group);
  palette_combo_->setObjectName("palette_combo_");
  palette_combo_->setToolTip(
      "None writes a greyscale image (as before). A palette from a palette file writes a "
      "colour image; the temperature copy in thermal/ is the same either way.");
  palette_row->addWidget(palette_combo_, 1);
  auto* reload_button = new QPushButton("Reload", group);
  reload_button->setObjectName("palette_reload_button_");
  reload_button->setToolTip("Read the palette files again");
  palette_row->addWidget(reload_button);
  auto* folder_button = new QPushButton("Open Folder", group);
  folder_button->setObjectName("palette_folder_button_");
  folder_button->setToolTip(
      "Open the folder for your own palette files (palettes/ of the project when one is "
      "open). A palette there replaces a built-in one with the same name.");
  palette_row->addWidget(folder_button);
  form->addRow("Palette:", palette_row);

  palette_preview_ = new QLabel(group);
  palette_preview_->setObjectName("palette_preview_");
  form->addRow("", palette_preview_);
  palette_info_ = new QLabel(group);
  palette_info_->setObjectName("palette_info_");
  palette_info_->setWordWrap(true);
  form->addRow("", palette_info_);
  palette_errors_ = new QLabel(group);
  palette_errors_->setObjectName("palette_errors_");
  palette_errors_->setWordWrap(true);
  palette_errors_->setStyleSheet("QLabel { color: #c00000; }");
  palette_errors_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  form->addRow("", palette_errors_);

  auto_range_checkbox_ =
      new QCheckBox(QString("Automatic range (%1st..%2th percentile of each file)")
                        .arg(thermalpalette::kAutoLowPercentile)
                        .arg(thermalpalette::kAutoHighPercentile),
                    group);
  auto_range_checkbox_->setObjectName("auto_range_checkbox_");
  auto_range_checkbox_->setToolTip(
      "The range is taken from each file's values (after the data crop) instead of the "
      "minimum and maximum above.");
  form->addRow(auto_range_checkbox_);

  connect(palette_combo_, &QComboBox::currentIndexChanged, this,
          &MetadataImportSettingsDialog::UpdatePaletteControls);
  connect(auto_range_checkbox_, &QCheckBox::toggled, this,
          &MetadataImportSettingsDialog::UpdatePaletteControls);
  connect(reload_button, &QPushButton::clicked, this,
          &MetadataImportSettingsDialog::ReloadPalettes);
  connect(folder_button, &QPushButton::clicked, this,
          &MetadataImportSettingsDialog::OpenPaletteFolder);

  auto* main_layout = qobject_cast<QVBoxLayout*>(layout());
  main_layout->insertWidget(main_layout->indexOf(ui_->range_group_) + 1, group);
}

void MetadataImportSettingsDialog::SetPaletteSources(const QList<thermalpalette::Source>& sources)
{
  palette_sources_ = sources;
  palette_library_ = thermalpalette::LoadPalettes(palette_sources_);
  FillPaletteCombo(QSettings("PolySeg", "PolySeg").value(kLastPaletteKey).toString());
}

void MetadataImportSettingsDialog::SetInitialSettings(
    const MetadataImporter::ImportSettings& settings)
{
  ui_->range_min_spinbox_->setValue(settings.range_min);
  ui_->range_max_spinbox_->setValue(settings.range_max);
  switch (settings.out_of_range_handling)
  {
    case MetadataImporter::ImportSettings::CLAMP_TO_BOUNDS:
      ui_->clamp_radio_->setChecked(true);
      break;
    case MetadataImporter::ImportSettings::SET_TO_ZERO:
      ui_->zero_radio_->setChecked(true);
      break;
    case MetadataImporter::ImportSettings::SET_TO_MAX:
      ui_->max_radio_->setChecked(true);
      break;
  }
  {
    const QSignalBlocker blocker(auto_range_checkbox_);
    auto_range_checkbox_->setChecked(settings.auto_range);
  }
  FillPaletteCombo(settings.palette.has_value() ? settings.palette->name : QString());

  const bool crop_fits =
      settings.enable_cropping && settings.crop_start_x >= 0 && settings.crop_start_y >= 0 &&
      settings.crop_end_x <= file_width_ && settings.crop_end_y <= file_height_ &&
      settings.crop_start_x < settings.crop_end_x && settings.crop_start_y < settings.crop_end_y;
  if (crop_fits)
  {
    ui_->crop_start_x_spinbox_->setValue(settings.crop_start_x);
    ui_->crop_start_y_spinbox_->setValue(settings.crop_start_y);
    ui_->crop_end_x_spinbox_->setValue(settings.crop_end_x);
    ui_->crop_end_y_spinbox_->setValue(settings.crop_end_y);
  }
  ui_->crop_enabled_checkbox_->setChecked(crop_fits);
}

void MetadataImportSettingsDialog::ReloadPalettes()
{
  const thermalpalette::Palette* selected = SelectedPalette();
  const QString name = selected != nullptr ? selected->name : QString();
  palette_library_ = thermalpalette::LoadPalettes(palette_sources_);
  FillPaletteCombo(name);
}

void MetadataImportSettingsDialog::OpenPaletteFolder()
{
  QString dir = thermalpalette::UserPaletteDirectory();
  for (const thermalpalette::Source& source : palette_sources_)
  {
    if (source.origin == "project")
      dir = source.directory;
  }
  QDir().mkpath(dir);
  QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
}

void MetadataImportSettingsDialog::FillPaletteCombo(const QString& name)
{
  const QSignalBlocker blocker(palette_combo_);
  palette_combo_->clear();
  palette_combo_->addItem("None (greyscale)", -1);
  for (int i = 0; i < palette_library_.palettes.size(); ++i)
  {
    const thermalpalette::Palette& palette = palette_library_.palettes[i];
    palette_combo_->addItem(QString("%1 (%2)").arg(palette.name, palette.origin), i);
    palette_combo_->setItemData(palette_combo_->count() - 1, QDir::toNativeSeparators(palette.path),
                                Qt::ToolTipRole);
  }
  int index = 0;
  if (const thermalpalette::Palette* palette = palette_library_.Find(name))
  {
    index = static_cast<int>(palette - palette_library_.palettes.constData()) + 1;
  }
  palette_combo_->setCurrentIndex(index);

  const QStringList& errors = palette_library_.errors;
  palette_errors_->setVisible(!errors.isEmpty());
  palette_errors_->setText(
      errors.isEmpty()
          ? QString()
          : QString("%1 palette file(s) skipped:\n%2").arg(errors.size()).arg(errors.join("\n")));
  UpdatePaletteControls();
}

const thermalpalette::Palette* MetadataImportSettingsDialog::SelectedPalette() const
{
  const int i = palette_combo_->currentData().toInt();
  if (i < 0 || i >= palette_library_.palettes.size())
    return nullptr;
  return &palette_library_.palettes[i];
}

void MetadataImportSettingsDialog::UpdatePaletteControls()
{
  const thermalpalette::Palette* palette = SelectedPalette();
  const bool absolute =
      palette != nullptr && palette->mode == thermalpalette::Palette::Mode::kAbsolute;
  // An absolute palette maps temperatures itself; a palette's below/above settings replace
  // the out-of-range handling
  auto_range_checkbox_->setEnabled(!absolute);
  const bool manual_range = !absolute && !auto_range_checkbox_->isChecked();
  ui_->range_min_spinbox_->setEnabled(manual_range);
  ui_->range_max_spinbox_->setEnabled(manual_range);
  ui_->range_min_label_->setEnabled(manual_range);
  ui_->range_max_label_->setEnabled(manual_range);
  for (QWidget* widget :
       {static_cast<QWidget*>(ui_->out_of_range_label_), static_cast<QWidget*>(ui_->clamp_radio_),
        static_cast<QWidget*>(ui_->zero_radio_), static_cast<QWidget*>(ui_->max_radio_)})
  {
    widget->setEnabled(palette == nullptr);
  }

  if (palette == nullptr)
  {
    palette_preview_->setPixmap(QPixmap());
    palette_preview_->hide();
    palette_info_->setText("Greyscale image: the minimum is black, the maximum white.");
    return;
  }
  palette_preview_->setPixmap(QPixmap::fromImage(palette->ColorBar(240, 14)));
  palette_preview_->show();
  const auto color_name = [](QRgb color) { return QColor(color).name(); };
  QStringList info;
  if (absolute)
    info << QString("Absolute: %1 to %2 C, the data range is not used.")
                .arg(palette->stops.front().at)
                .arg(palette->stops.back().at);
  else
    info << "Relative: the bar spans the data range.";
  if (palette->min_temperature.has_value())
    info << QString("Below %1 C: %2.")
                .arg(*palette->min_temperature)
                .arg(color_name(palette->below.value_or(palette->stops.front().color)));
  if (palette->max_temperature.has_value())
    info << QString("Above %1 C: %2.")
                .arg(*palette->max_temperature)
                .arg(color_name(palette->above.value_or(palette->stops.back().color)));
  if (!palette->description.isEmpty())
    info << palette->description;
  palette_info_->setText(info.join(" "));
}

void MetadataImportSettingsDialog::OnCropEnabledChanged(bool enabled)
{
  // Enable/disable crop controls based on checkbox state
  ui_->crop_start_x_spinbox_->setEnabled(enabled);
  ui_->crop_start_y_spinbox_->setEnabled(enabled);
  ui_->crop_end_x_spinbox_->setEnabled(enabled);
  ui_->crop_end_y_spinbox_->setEnabled(enabled);
  ui_->crop_start_x_label_->setEnabled(enabled);
  ui_->crop_start_y_label_->setEnabled(enabled);
  ui_->crop_end_x_label_->setEnabled(enabled);
  ui_->crop_end_y_label_->setEnabled(enabled);
  ui_->crop_start_label_->setEnabled(enabled);
  ui_->crop_end_label_->setEnabled(enabled);
}

void MetadataImportSettingsDialog::ValidateSettings()
{
  // Validate range settings
  double range_min = ui_->range_min_spinbox_->value();
  double range_max = ui_->range_max_spinbox_->value();

  const thermalpalette::Palette* palette = SelectedPalette();
  const bool absolute =
      palette != nullptr && palette->mode == thermalpalette::Palette::Mode::kAbsolute;
  if (!absolute && !auto_range_checkbox_->isChecked() && range_min >= range_max)
  {
    QMessageBox::warning(this, "Invalid Range",
                        "Maximum value must be greater than minimum value.\n\n"
                        "Please adjust the range values.");
    ui_->range_max_spinbox_->setFocus();
    ui_->range_max_spinbox_->selectAll();
    return;
  }

  // Validate crop settings if enabled
  if (ui_->crop_enabled_checkbox_->isChecked())
  {
    int start_x = ui_->crop_start_x_spinbox_->value();
    int start_y = ui_->crop_start_y_spinbox_->value();
    int end_x = ui_->crop_end_x_spinbox_->value();
    int end_y = ui_->crop_end_y_spinbox_->value();

    if (start_x >= end_x || start_y >= end_y)
    {
      QMessageBox::warning(this, "Invalid Crop Region",
                          "End coordinates must be greater than start coordinates.\n\n"
                          "Please adjust the crop region.");
      return;
    }

    if (end_x > file_width_ || end_y > file_height_)
    {
      QMessageBox::warning(this, "Invalid Crop Region",
                          QString("Crop region extends outside data boundaries.\n\n"
                                  "Data size: %1 x %2\n"
                                  "Crop region: (%3,%4) to (%5,%6)")
                                  .arg(file_width_).arg(file_height_)
                                  .arg(start_x).arg(start_y)
                                  .arg(end_x).arg(end_y));
      return;
    }

    // Check for minimum crop size
    if ((end_x - start_x) < 2 || (end_y - start_y) < 2)
    {
      QMessageBox::warning(this, "Invalid Crop Region",
                          "Crop region must be at least 2x2 pixels.\n\n"
                          "Please adjust the crop region.");
      return;
    }
  }

  // All validations passed: remember the palette for the next import, accept the dialog
  QSettings("PolySeg", "PolySeg")
      .setValue(kLastPaletteKey, palette != nullptr ? palette->name : QString());
  accept();
}

MetadataImporter::ImportSettings MetadataImportSettingsDialog::GetSettings() const
{
  MetadataImporter::ImportSettings settings;

  // Range settings
  settings.range_min = ui_->range_min_spinbox_->value();
  settings.range_max = ui_->range_max_spinbox_->value();
  if (const thermalpalette::Palette* palette = SelectedPalette())
    settings.palette = *palette;
  settings.auto_range = auto_range_checkbox_->isChecked() &&
                        !(settings.palette.has_value() &&
                          settings.palette->mode == thermalpalette::Palette::Mode::kAbsolute);

  // Out-of-range handling
  if (ui_->clamp_radio_->isChecked())
  {
    settings.out_of_range_handling = MetadataImporter::ImportSettings::CLAMP_TO_BOUNDS;
  }
  else if (ui_->zero_radio_->isChecked())
  {
    settings.out_of_range_handling = MetadataImporter::ImportSettings::SET_TO_ZERO;
  }
  else if (ui_->max_radio_->isChecked())
  {
    settings.out_of_range_handling = MetadataImporter::ImportSettings::SET_TO_MAX;
  }
  else
  {
    // Default fallback
    settings.out_of_range_handling = MetadataImporter::ImportSettings::CLAMP_TO_BOUNDS;
  }

  // Crop settings
  settings.enable_cropping = ui_->crop_enabled_checkbox_->isChecked();
  if (settings.enable_cropping)
  {
    settings.crop_start_x = ui_->crop_start_x_spinbox_->value();
    settings.crop_start_y = ui_->crop_start_y_spinbox_->value();
    settings.crop_end_x = ui_->crop_end_x_spinbox_->value();
    settings.crop_end_y = ui_->crop_end_y_spinbox_->value();
  }
  else
  {
    // Set to full dimensions when cropping is disabled
    settings.crop_start_x = 0;
    settings.crop_start_y = 0;
    settings.crop_end_x = file_width_;
    settings.crop_end_y = file_height_;
  }

  return settings;
}

void MetadataImportSettingsDialog::ShowBatchOptions(int file_count, bool has_project)
{
  if (file_count <= 1 && !has_project)
  {
    return;
  }
  auto* group = new QGroupBox(
      file_count > 1 ? QString("Import (%1 files)").arg(file_count) : QString("Import"), this);
  group->setObjectName("batch_group_");
  auto* layout = new QVBoxLayout(group);
  if (file_count > 1)
  {
    same_settings_checkbox_ = new QCheckBox("Use these settings for all files", group);
    same_settings_checkbox_->setObjectName("same_settings_checkbox_");
    same_settings_checkbox_->setChecked(true);
    same_settings_checkbox_->setToolTip(
        "Off: this dialog opens again for every file (Cancel there stops the import).");
    layout->addWidget(same_settings_checkbox_);
  }
  if (has_project)
  {
    copy_source_checkbox_ =
        new QCheckBox("Copy the temperature files into the project (thermal/)", group);
    copy_source_checkbox_->setObjectName("copy_source_checkbox_");
    copy_source_checkbox_->setChecked(true);
    copy_source_checkbox_->setToolTip(
        "Edge assist and temperature statistics then work after the project is moved.");
    layout->addWidget(copy_source_checkbox_);

    replace_existing_checkbox_ = new QCheckBox("Replace images already in the project", group);
    replace_existing_checkbox_->setObjectName("replace_existing_checkbox_");
    replace_existing_checkbox_->setToolTip(
        "Off: files whose image already exists are skipped. Labels are kept either way.");
    layout->addWidget(replace_existing_checkbox_);
  }
  // Above the vertical spacer and the buttons
  auto* main_layout = qobject_cast<QVBoxLayout*>(this->layout());
  main_layout->insertWidget(main_layout->count() - 2, group);
}

bool MetadataImportSettingsDialog::UseSettingsForAllFiles() const
{
  return same_settings_checkbox_ == nullptr || same_settings_checkbox_->isChecked();
}

bool MetadataImportSettingsDialog::CopySourceFiles() const
{
  return copy_source_checkbox_ == nullptr || copy_source_checkbox_->isChecked();
}

bool MetadataImportSettingsDialog::ReplaceExistingImages() const
{
  return replace_existing_checkbox_ != nullptr && replace_existing_checkbox_->isChecked();
}
