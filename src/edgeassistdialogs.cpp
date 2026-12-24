#include "edgeassistdialogs.h"

#include <QCheckBox>
#include <QDir>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>

namespace {

QDoubleSpinBox* MakeSpin(double min, double max, double step, int decimals, double value,
                         const QString& suffix = QString())
{
  auto* box = new QDoubleSpinBox;
  box->setRange(min, max);
  box->setSingleStep(step);
  box->setDecimals(decimals);
  box->setValue(value);
  if (!suffix.isEmpty()) box->setSuffix(suffix);
  return box;
}

const QString kDegrees = QStringLiteral(" \u00B0C");

}  // namespace

// ---------------------------------------------------------------------------

EdgeAssistSettingsDialog::EdgeAssistSettingsDialog(const EdgeAssistSettings& s, int image_width,
                                                   QWidget* parent)
    : QDialog(parent), image_width_(image_width)
{
  setWindowTitle("Edge Assist Settings");
  auto* layout = new QVBoxLayout(this);

  auto* iso_box = new QGroupBox("Isotherms");
  auto* iso = new QFormLayout(iso_box);
  isotherm_step_ = MakeSpin(0.05, 10.0, 0.05, 2, s.isotherm_step, kDegrees);
  isotherm_step_->setToolTip("Temperature difference between neighbouring isotherm lines");
  bold_every_ = new QSpinBox;
  bold_every_->setRange(1, 100);
  bold_every_->setValue(s.bold_every);
  bold_every_->setToolTip("Every N-th isotherm is drawn thicker, as a reference level");
  opacity_ = MakeSpin(0.0, 1.0, 0.05, 2, s.opacity);
  opacity_->setToolTip("0 = invisible, 1 = fully opaque isotherm lines");
  iso->addRow("Step:", isotherm_step_);
  iso->addRow("Bold every N-th line:", bold_every_);
  iso->addRow("Opacity:", opacity_);
  layout->addWidget(iso_box);

  auto* field_box = new QGroupBox("Temperature field");
  auto* field = new QFormLayout(field_box);
  sigma_ = MakeSpin(0.0, 10.0, 0.1, 2, s.smoothing_sigma, " px");
  sigma_->setToolTip("Smoothing before edges are computed. Higher = fewer, smoother edges; "
                     "0 = no smoothing");
  gray_t_min_ = MakeSpin(-100.0, 500.0, 0.5, 2, s.gray_t_min, kDegrees);
  gray_t_max_ = MakeSpin(-100.0, 500.0, 0.5, 2, s.gray_t_max, kDegrees);
  gray_t_min_->setToolTip("Used only without a temperature file: temperature of black pixels");
  gray_t_max_->setToolTip("Used only without a temperature file: temperature of white pixels");
  // Keep grey 0 below grey 255: each box limits the other
  auto order_gray_range = [this]()
  {
    gray_t_max_->setMinimum(gray_t_min_->value() + MIN_GRAY_SPAN);
    gray_t_min_->setMaximum(gray_t_max_->value() - MIN_GRAY_SPAN);
  };
  connect(gray_t_min_, &QDoubleSpinBox::valueChanged, this, order_gray_range);
  connect(gray_t_max_, &QDoubleSpinBox::valueChanged, this, order_gray_range);
  order_gray_range();
  temperature_dir_ = new QLineEdit(s.temperature_dir);
  temperature_dir_->setToolTip("Searched after the image folder and ../thermal, ../temperature");
  folder_warning_ = new QLabel("Folder does not exist; grey levels will be used");
  folder_warning_->setStyleSheet("color: #c62828;");
  connect(temperature_dir_, &QLineEdit::textChanged, this, [this]() { UpdateFolderWarning(); });
  temperature_dir_->setPlaceholderText("(optional) folder with <image>.txt / <image>.asc");
  auto* browse = new QPushButton("Browse...");
  connect(browse, &QPushButton::clicked, this,
          [this]()
          {
            const QString dir = QFileDialog::getExistingDirectory(
                this, "Temperature data folder", temperature_dir_->text());
            if (!dir.isEmpty()) temperature_dir_->setText(dir);
          });
  auto* dir_row = new QHBoxLayout;
  dir_row->addWidget(temperature_dir_);
  dir_row->addWidget(browse);
  field->addRow("Gaussian sigma:", sigma_);
  field->addRow("Grey 0 maps to:", gray_t_min_);
  field->addRow("Grey 255 maps to:", gray_t_max_);
  field->addRow("Temperature folder:", dir_row);
  field->addRow(QString(), folder_warning_);
  UpdateFolderWarning();
  layout->addWidget(field_box);

  auto* tools_box = new QGroupBox("Snap / livewire / fit");
  auto* tools = new QFormLayout(tools_box);
  snap_radius_ = MakeSpin(1.0, 50.0, 0.5, 1, s.snap_radius, " px");
  lw_epsilon_ = MakeSpin(0.001, 10.0, 0.01, 3, s.livewire_epsilon);
  lw_length_ = MakeSpin(0.0, 10.0, 0.01, 3, s.livewire_length_penalty);
  lw_margin_ = MakeSpin(2.0, 100.0, 1.0, 1, s.livewire_margin, " px");
  simplify_tol_ = MakeSpin(0.0, 5.0, 0.1, 2, s.simplify_tolerance, " px");
  fit_offset_ = MakeSpin(1.0, 50.0, 0.5, 1, s.fit_max_offset, " px");
  snap_radius_->setToolTip("How far a clicked point may move to reach the strongest edge");
  lw_epsilon_->setToolTip("Higher = livewire follows weak edges less eagerly. "
                          "Cost per pixel = 1 / (epsilon + |grad T| / ref) + length penalty");
  lw_length_->setToolTip("Higher = shorter, straighter livewire paths that cut corners");
  lw_margin_->setToolTip("Search corridor around the straight segment while drawing");
  simplify_tol_->setToolTip("Livewire paths are simplified: points closer than this to the "
                            "simplified line are dropped. 0 keeps every pixel");
  fit_offset_->setToolTip("Fit to edges: how far a vertex may move to reach an edge");
  tools->addRow("Snap radius R:", snap_radius_);
  tools->addRow("Livewire epsilon:", lw_epsilon_);
  tools->addRow("Livewire length penalty:", lw_length_);
  tools->addRow("Livewire corridor:", lw_margin_);
  tools->addRow("Simplify tolerance (DP):", simplify_tol_);
  tools->addRow("Fit: max offset:", fit_offset_);
  layout->addWidget(tools_box);

  auto* scale_box = new QGroupBox("Resolution");
  auto* scale = new QFormLayout(scale_box);
  scale_with_image_ = new QCheckBox("Scale pixel parameters with image width");
  scale_with_image_->setChecked(s.scale_with_image);
  reference_width_ = new QSpinBox;
  reference_width_->setRange(16, 10000);
  reference_width_->setValue(s.reference_width);
  reference_width_->setSuffix(" px");
  effective_ = new QLabel;
  effective_->setWordWrap(true);
  scale->addRow(scale_with_image_);
  scale->addRow("Values above are for width:", reference_width_);
  scale->addRow("Effective for current image:", effective_);
  layout->addWidget(scale_box);

  for (auto* box : {snap_radius_, lw_margin_, fit_offset_, sigma_})
    connect(box, &QDoubleSpinBox::valueChanged, this, [this]() { UpdateEffectiveLabel(); });
  connect(scale_with_image_, &QCheckBox::toggled, this, [this]() { UpdateEffectiveLabel(); });
  connect(reference_width_, &QSpinBox::valueChanged, this, [this]() { UpdateEffectiveLabel(); });
  UpdateEffectiveLabel();

  // Names used by tests and accessibility tools
  gray_t_min_->setObjectName("gray_t_min");
  gray_t_max_->setObjectName("gray_t_max");
  sigma_->setObjectName("sigma");
  temperature_dir_->setObjectName("temperature_dir");
  folder_warning_->setObjectName("folder_warning");
  effective_->setObjectName("effective");

  auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Apply |
                                       QDialogButtonBox::Cancel |
                                       QDialogButtonBox::RestoreDefaults);
  connect(buttons->button(QDialogButtonBox::Apply), &QPushButton::clicked, this,
          [this]() { emit Applied(GetSettings()); });
  connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
  connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
  connect(buttons->button(QDialogButtonBox::RestoreDefaults), &QPushButton::clicked, this,
          [this]()
          {
            const EdgeAssistSettings d;
            isotherm_step_->setValue(d.isotherm_step);
            bold_every_->setValue(d.bold_every);
            opacity_->setValue(d.opacity);
            sigma_->setValue(d.smoothing_sigma);
            gray_t_min_->setValue(d.gray_t_min);
            gray_t_max_->setValue(d.gray_t_max);
            snap_radius_->setValue(d.snap_radius);
            lw_epsilon_->setValue(d.livewire_epsilon);
            lw_length_->setValue(d.livewire_length_penalty);
            lw_margin_->setValue(d.livewire_margin);
            simplify_tol_->setValue(d.simplify_tolerance);
            fit_offset_->setValue(d.fit_max_offset);
            scale_with_image_->setChecked(d.scale_with_image);
            reference_width_->setValue(d.reference_width);
          });
  layout->addWidget(buttons);
}

void EdgeAssistSettingsDialog::UpdateEffectiveLabel()
{
  const EdgeAssistSettings s = GetSettings();
  if (image_width_ <= 0)
  {
    effective_->setText("(no image loaded)");
    return;
  }
  const double k = s.PixelScale(image_width_);
  const double sigma = s.smoothing_sigma * k;
  const bool capped = sigma > EdgeAssist::MAX_EFFECTIVE_SIGMA;
  const double effective_sigma =
      s.smoothing_sigma <= 0 ? 0.0 : std::clamp(sigma, 0.5, EdgeAssist::MAX_EFFECTIVE_SIGMA);
  effective_->setText(
      QString("width %1 px: x%2 -> R=%3, corridor=%4, max offset=%5, sigma=%6%7")
          .arg(image_width_)
          .arg(k, 0, 'f', 2)
          .arg(std::max(1.0, s.snap_radius * k), 0, 'f', 1)
          .arg(std::max(2.0, s.livewire_margin * k), 0, 'f', 1)
          .arg(std::max(1.0, s.fit_max_offset * k), 0, 'f', 1)
          .arg(effective_sigma, 0, 'f', 2)
          .arg(capped ? " (capped)" : ""));
}

void EdgeAssistSettingsDialog::UpdateFolderWarning()
{
  const QString dir = temperature_dir_->text().trimmed();
  folder_warning_->setVisible(!dir.isEmpty() && !QDir(dir).exists());
}

EdgeAssistSettings EdgeAssistSettingsDialog::GetSettings() const
{
  EdgeAssistSettings s;
  s.isotherm_step = isotherm_step_->value();
  s.bold_every = bold_every_->value();
  s.opacity = opacity_->value();
  s.smoothing_sigma = sigma_->value();
  s.gray_t_min = gray_t_min_->value();
  s.gray_t_max = gray_t_max_->value();
  s.temperature_dir = temperature_dir_->text().trimmed();
  s.snap_radius = snap_radius_->value();
  s.livewire_epsilon = lw_epsilon_->value();
  s.livewire_length_penalty = lw_length_->value();
  s.livewire_margin = lw_margin_->value();
  s.simplify_tolerance = simplify_tol_->value();
  s.fit_max_offset = fit_offset_->value();
  s.scale_with_image = scale_with_image_->isChecked();
  s.reference_width = reference_width_->value();
  return s;
}
