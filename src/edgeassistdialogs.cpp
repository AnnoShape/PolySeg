#include "edgeassistdialogs.h"

#include <edgefit/livewire.h>

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

// Spin box with the valid range of parameter `key` (EdgeAssistSettings::Range);
// the value is set by EdgeAssistSettingsDialog::SetValues.
QDoubleSpinBox* MakeSpin(const char* key, double step, int decimals,
                         const QString& suffix = QString())
{
  const auto [min, max] = EdgeAssistSettings::Range(key);
  auto* box = new QDoubleSpinBox;
  box->setRange(min, max);
  box->setSingleStep(step);
  box->setDecimals(decimals);
  if (!suffix.isEmpty()) box->setSuffix(suffix);
  return box;
}

QSpinBox* MakeIntSpin(const char* key, const QString& suffix = QString())
{
  const auto [min, max] = EdgeAssistSettings::Range(key);
  auto* box = new QSpinBox;
  box->setRange(static_cast<int>(min), static_cast<int>(max));
  if (!suffix.isEmpty()) box->setSuffix(suffix);
  return box;
}

const QString kDegrees = QStringLiteral(" \u00B0C");

double PolygonArea(const std::vector<segcore::Point2D>& pts)
{
  double a = 0.0;
  const size_t n = pts.size();
  for (size_t i = 0; i < n; ++i)
  {
    const auto& p = pts[i];
    const auto& q = pts[(i + 1) % n];
    a += p.x * q.y - q.x * p.y;
  }
  return std::abs(a) * 0.5;
}

// Distance from p to the closed polygon outline.
float DistanceToOutline(segcore::Point2D p, const std::vector<segcore::Point2D>& poly)
{
  float best = std::numeric_limits<float>::max();
  const size_t n = poly.size();
  const edgefit::Vec2 fp{static_cast<float>(p.x), static_cast<float>(p.y)};
  for (size_t i = 0; i < n; ++i)
  {
    const auto& a = poly[i];
    const auto& b = poly[(i + 1) % n];
    best = std::min(best, edgefit::DistanceToSegment(
                              fp, {static_cast<float>(a.x), static_cast<float>(a.y)},
                              {static_cast<float>(b.x), static_cast<float>(b.y)}));
  }
  return best;
}

}  // namespace

// ---------------------------------------------------------------------------

EdgeAssistSettingsDialog::EdgeAssistSettingsDialog(const EdgeAssistSettings& s, int image_width,
                                                   QWidget* parent, const QString& storage_note,
                                                   bool offer_save_as_defaults)
    : QDialog(parent), image_width_(image_width), offer_save_as_defaults_(offer_save_as_defaults)
{
  setWindowTitle("Selection Assistant Settings");
  // Groups scroll on small screens; the storage note and the buttons stay visible
  auto* outer = new QVBoxLayout(this);
  auto* content = new QWidget;
  auto* layout = new QVBoxLayout(content);
  if (!storage_note.isEmpty())
  {
    auto* note = new QLabel(storage_note);
    note->setWordWrap(true);
    note->setObjectName("storage_note");
    outer->addWidget(note);
  }

  auto* iso_box = new QGroupBox("Isotherms (display, your settings)");
  auto* iso = new QFormLayout(iso_box);
  isotherm_step_ = MakeSpin("isotherm_step", 0.05, 2, kDegrees);
  isotherm_step_->setToolTip("Temperature difference between neighbouring isotherm lines");
  bold_every_ = MakeIntSpin("bold_every");
  bold_every_->setToolTip("Every N-th isotherm is drawn thicker, as a reference level");
  opacity_ = MakeSpin("opacity", 0.05, 2);
  opacity_->setToolTip("0 = invisible, 1 = fully opaque isotherm lines and Show Edges overlay");
  iso->addRow("Step:", isotherm_step_);
  iso->addRow("Bold every N-th line:", bold_every_);
  iso->addRow("Opacity:", opacity_);
  layout->addWidget(iso_box);

  auto* field_box = new QGroupBox("Temperature field (project)");
  auto* field = new QFormLayout(field_box);
  sigma_ = MakeSpin("smoothing_sigma", 0.1, 2, " px");
  sigma_->setToolTip("Smoothing before edges are computed. Higher = fewer, smoother edges; "
                     "0 = no smoothing");
  gray_t_min_ = MakeSpin("gray_t_min", 0.5, 2, kDegrees);
  gray_t_max_ = MakeSpin("gray_t_max", 0.5, 2, kDegrees);
  gray_t_min_->setToolTip("Used only without a temperature file: temperature of black pixels");
  gray_t_max_->setToolTip("Used only without a temperature file: temperature of white pixels");
  // Keep grey 0 below grey 255: each box limits the other
  connect(gray_t_min_, &QDoubleSpinBox::valueChanged, this, [this]() { OrderGrayRange(); });
  connect(gray_t_max_, &QDoubleSpinBox::valueChanged, this, [this]() { OrderGrayRange(); });
  temperature_dir_ = new QLineEdit;
  temperature_dir_->setToolTip("Searched after the image folder and ../thermal, ../temperature. "
                               "Machine-specific: stored in your settings, not in the project");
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
  field->addRow("Temperature folder (yours):", dir_row);
  field->addRow(QString(), folder_warning_);
  layout->addWidget(field_box);

  auto* tools_box = new QGroupBox("Snap / livewire / fit (project)");
  auto* tools = new QFormLayout(tools_box);
  snap_radius_ = MakeSpin("snap_radius", 0.5, 1, " px");
  lw_epsilon_ = MakeSpin("livewire_epsilon", 0.01, 3);
  lw_length_ = MakeSpin("livewire_length_penalty", 0.01, 3);
  lw_margin_ = MakeSpin("livewire_margin", 1.0, 1, " px");
  simplify_tol_ = MakeSpin("simplify_tolerance", 0.1, 2, " px");
  fit_offset_ = MakeSpin("fit_max_offset", 0.5, 1, " px");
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

  auto* wand_box = new QGroupBox("Value Wand (project)");
  auto* wand = new QFormLayout(wand_box);
  wand_offset_ = MakeSpin("wand_offset", 0.1, 4);
  wand_offset_->setToolTip(
      "Threshold = Otsu threshold of the image + this constant, in the unit of the values. "
      "Shift+wheel over the image changes it for the session");
  wand->addRow("Constant added to Otsu:", wand_offset_);
  layout->addWidget(wand_box);

  auto* edges_box =
      new QGroupBox("Edges: Show Edges / Snap to Shown Edges / Edge Map Only (project)");
  auto* edges = new QFormLayout(edges_box);
  edge_algorithm_ = new QComboBox;
  edge_algorithm_->addItem("Laplacian of Gaussian (Otsu threshold)", EdgeAssistSettings::kEdgeLoG);
  edge_algorithm_->addItem("Canny", EdgeAssistSettings::kEdgeCanny);
  edge_algorithm_->setToolTip("Detector of the edge map that Snap to Shown Edges moves points to");
  canny_sigma_ = MakeSpin("canny_sigma", 0.1, 2, " px");
  canny_sigma_->setToolTip(
      "Gaussian blur before the gradient, in image pixels (not scaled). "
      "Higher = fewer edges from noise; 0 = no blur");
  canny_auto_ = new QCheckBox("Automatic thresholds (from the image)");
  canny_auto_->setToolTip(
      "High = Otsu threshold of the thinned gradient magnitudes, "
      "low = 0.4 x high");
  canny_low_ = MakeSpin("canny_low", 0.01, 2);
  canny_high_ = MakeSpin("canny_high", 0.01, 2);
  canny_low_->setToolTip(
      "Weak edges (fraction of the strongest gradient) are kept only when "
      "connected to a strong edge; never above the high threshold");
  canny_high_->setToolTip("Strong edges: fraction of the strongest gradient of the image");
  edges_on_temperature_ = new QCheckBox("Use the temperature file when there is one");
  edges_on_temperature_->setToolTip(
      "Canny on the temperature matrix of a thermal image; "
      "without a file (or unchecked) on the grey levels");
  connect(edge_algorithm_, &QComboBox::currentIndexChanged, this,
          [this]() { UpdateEdgeControls(); });
  connect(canny_auto_, &QCheckBox::toggled, this, [this]() { UpdateEdgeControls(); });
  // Low never above high: each box limits the other
  connect(canny_low_, &QDoubleSpinBox::valueChanged, this,
          [this](double v)
          {
            if (v > canny_high_->value())
              canny_high_->setValue(v);
          });
  connect(canny_high_, &QDoubleSpinBox::valueChanged, this,
          [this](double v)
          {
            if (v < canny_low_->value())
              canny_low_->setValue(v);
          });
  edges->addRow("Algorithm:", edge_algorithm_);
  edges->addRow("Canny sigma:", canny_sigma_);
  edges->addRow(canny_auto_);
  edges->addRow("Canny low threshold:", canny_low_);
  edges->addRow("Canny high threshold:", canny_high_);
  edges->addRow(edges_on_temperature_);
  layout->addWidget(edges_box);

  auto* scale_box = new QGroupBox("Resolution (project)");
  auto* scale = new QFormLayout(scale_box);
  scale_with_image_ = new QCheckBox("Scale pixel parameters with image width");
  reference_width_ = MakeIntSpin("reference_width", " px");
  effective_ = new QLabel;
  effective_->setWordWrap(true);
  scale->addRow(scale_with_image_);
  scale->addRow("Values above are for width:", reference_width_);
  scale->addRow("Effective for current image:", effective_);
  layout->addWidget(scale_box);

  auto* stats_box = new QGroupBox("Temperature statistics");
  auto* stats = new QFormLayout(stats_box);
  stats_ring_gap_ = MakeSpin("stats_ring_gap", 0.5, 1, " px");
  stats_ring_width_ = MakeSpin("stats_ring_width", 0.5, 1, " px");
  stats_ring_gap_->setToolTip("Pixels next to the polygon left out of the background ring");
  stats_ring_width_->setToolTip("Width of the background ring used for delta-T (0 = no ring)");
  export_stats_csv_ = new QCheckBox("Write <label>.stats.csv next to each saved label file");
  export_stats_csv_->setToolTip(
      "Written on auto-save, only with a temperature file (not with grey levels). The CSV is a "
      "snapshot from the last save of that image; labels written by plugins or batch jobs get "
      "none. The file is removed when the labels become empty or the option is off.");
  stats->addRow("Background ring gap:", stats_ring_gap_);
  stats->addRow("Background ring width:", stats_ring_width_);
  stats->addRow(export_stats_csv_);
  layout->addWidget(stats_box);

  save_as_defaults_ = new QCheckBox("Also save as my defaults (used for new projects)");
  save_as_defaults_->setObjectName("save_as_defaults");
  save_as_defaults_->setVisible(offer_save_as_defaults);
  layout->addStretch(1);
  auto* scroll = new QScrollArea;
  scroll->setObjectName("settings_scroll");
  scroll->setWidget(content);
  scroll->setWidgetResizable(true);
  scroll->setFrameShape(QFrame::NoFrame);
  scroll->setMinimumWidth(content->sizeHint().width() + 24);
  outer->addWidget(scroll, 1);
  outer->addWidget(save_as_defaults_);

  SetValues(s);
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
  edge_algorithm_->setObjectName("edge_algorithm");
  wand_offset_->setObjectName("wand_offset");
  canny_sigma_->setObjectName("canny_sigma");
  canny_auto_->setObjectName("canny_auto");
  canny_low_->setObjectName("canny_low");
  canny_high_->setObjectName("canny_high");
  edges_on_temperature_->setObjectName("edges_on_temperature");

  auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Apply |
                                       QDialogButtonBox::Cancel |
                                       QDialogButtonBox::RestoreDefaults);
  connect(buttons->button(QDialogButtonBox::Apply), &QPushButton::clicked, this,
          [this]() { emit Applied(GetSettings()); });
  connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
  connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
  // Built-in values, not the user's saved defaults: a known reference point
  // even when the user's defaults are what is being edited
  QPushButton* restore = buttons->button(QDialogButtonBox::RestoreDefaults);
  restore->setText("Restore Built-in Defaults");
  restore->setToolTip("Built-in values for every parameter; the temperature folder is kept");
  connect(restore, &QPushButton::clicked, this,
          [this]()
          {
            EdgeAssistSettings d;
            d.temperature_dir = temperature_dir_->text();  // a folder, not a tuning parameter
            SetValues(d);
          });
  outer->addWidget(buttons);
}

bool EdgeAssistSettingsDialog::SaveAsUserDefaults() const
{
  return offer_save_as_defaults_ && save_as_defaults_->isChecked();
}

void EdgeAssistSettingsDialog::SetValues(const EdgeAssistSettings& s)
{
  isotherm_step_->setValue(s.isotherm_step);
  bold_every_->setValue(s.bold_every);
  opacity_->setValue(s.opacity);
  sigma_->setValue(s.smoothing_sigma);
  {
    // Lift the mutual grey limits first, so that any ordered pair can be set
    const QSignalBlocker block_min(gray_t_min_);
    const QSignalBlocker block_max(gray_t_max_);
    const auto [lo, hi] = EdgeAssistSettings::Range("gray_t_min");
    gray_t_min_->setRange(lo, hi);
    gray_t_max_->setRange(lo, hi);
    gray_t_min_->setValue(s.gray_t_min);
    gray_t_max_->setValue(s.gray_t_max);
  }
  OrderGrayRange();
  temperature_dir_->setText(s.temperature_dir);
  UpdateFolderWarning();
  snap_radius_->setValue(s.snap_radius);
  lw_epsilon_->setValue(s.livewire_epsilon);
  lw_length_->setValue(s.livewire_length_penalty);
  lw_margin_->setValue(s.livewire_margin);
  simplify_tol_->setValue(s.simplify_tolerance);
  fit_offset_->setValue(s.fit_max_offset);
  wand_offset_->setValue(s.wand_offset);
  scale_with_image_->setChecked(s.scale_with_image);
  reference_width_->setValue(s.reference_width);
  stats_ring_gap_->setValue(s.stats_ring_gap);
  stats_ring_width_->setValue(s.stats_ring_width);
  export_stats_csv_->setChecked(s.export_stats_csv);
  edge_algorithm_->setCurrentIndex(edge_algorithm_->findData(s.edge_algorithm));
  canny_sigma_->setValue(s.canny_sigma);
  canny_auto_->setChecked(s.canny_auto_thresholds);
  {
    // Set the pair without the mutual adjustment: a valid stored pair has low <= high
    const QSignalBlocker block_low(canny_low_);
    const QSignalBlocker block_high(canny_high_);
    canny_high_->setValue(s.canny_high);
    canny_low_->setValue(std::min(s.canny_low, s.canny_high));
  }
  edges_on_temperature_->setChecked(s.edges_on_temperature);
  UpdateEdgeControls();
}

void EdgeAssistSettingsDialog::UpdateEdgeControls()
{
  const bool canny = edge_algorithm_->currentData().toInt() == EdgeAssistSettings::kEdgeCanny;
  canny_sigma_->setEnabled(canny);
  canny_auto_->setEnabled(canny);
  canny_low_->setEnabled(canny && !canny_auto_->isChecked());
  canny_high_->setEnabled(canny && !canny_auto_->isChecked());
  edges_on_temperature_->setEnabled(canny);
}

void EdgeAssistSettingsDialog::OrderGrayRange()
{
  gray_t_max_->setMinimum(gray_t_min_->value() + MIN_GRAY_SPAN);
  gray_t_min_->setMaximum(gray_t_max_->value() - MIN_GRAY_SPAN);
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
  s.wand_offset = wand_offset_->value();
  s.scale_with_image = scale_with_image_->isChecked();
  s.reference_width = reference_width_->value();
  s.stats_ring_gap = stats_ring_gap_->value();
  s.stats_ring_width = stats_ring_width_->value();
  s.export_stats_csv = export_stats_csv_->isChecked();
  s.edge_algorithm = edge_algorithm_->currentData().toInt();
  s.canny_sigma = canny_sigma_->value();
  s.canny_auto_thresholds = canny_auto_->isChecked();
  s.canny_low = canny_low_->value();
  s.canny_high = canny_high_->value();
  s.edges_on_temperature = edges_on_temperature_->isChecked();
  return s;
}

// ---------------------------------------------------------------------------

EdgeFitPreviewDialog::EdgeFitPreviewDialog(const QImage& image, IsothermFn isotherms,
                                           const Polygons& before,
                                           const Polygons& initial_after, RecomputeFn recompute,
                                           const QString& target_file, QWidget* parent)
    : QDialog(parent),
      image_(image),
      isotherm_fn_(std::move(isotherms)),
      before_(before),
      recompute_(std::move(recompute))
{
  setWindowTitle("Fit Polygon to Edges - Preview");
  auto* layout = new QVBoxLayout(this);

  view_ = new QLabel;
  view_->setAlignment(Qt::AlignCenter);
  layout->addWidget(view_, 1);

  auto* legend = new QLabel(
      "<span style='color:#ff4040'>&#9632;</span> before &nbsp;&nbsp;"
      "<span style='color:#30ff30'>&#9632;</span> after");
  layout->addWidget(legend);

  auto* opts = new QHBoxLayout;
  show_before_ = new QRadioButton("Before");
  show_after_ = new QRadioButton("After");
  show_both_ = new QRadioButton("Both");
  show_both_->setChecked(true);
  show_isotherms_ = new QCheckBox("Isotherms");
  show_isotherms_->setChecked(true);
  snap_vertices_ = new QCheckBox("Snap original vertices first");
  snap_vertices_->setToolTip(
      "Also move the existing vertices to the nearest gradient maximum (along the normal) "
      "before tracing the edges between them");
  for (QWidget* w : std::initializer_list<QWidget*>{show_before_, show_after_, show_both_,
                                                    show_isotherms_, snap_vertices_})
    opts->addWidget(w);
  opts->addStretch();
  layout->addLayout(opts);

  stats_ = new QLabel;
  stats_->setWordWrap(true);
  layout->addWidget(stats_);

  auto* note = new QLabel(
      QString("Apply replaces the polygon vertices as one undoable step (Ctrl+Z). "
              "The label file %1 is updated by auto-save only after you click Apply.")
          .arg(target_file.isEmpty() ? QString("(none)") : target_file));
  note->setWordWrap(true);
  layout->addWidget(note);

  auto* buttons = new QDialogButtonBox;
  buttons->addButton("Apply", QDialogButtonBox::AcceptRole);
  buttons->addButton(QDialogButtonBox::Cancel);
  connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
  connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
  layout->addWidget(buttons);

  for (QRadioButton* r : {show_before_, show_after_, show_both_})
    connect(r, &QRadioButton::toggled, this, [this]() { Render(); });
  connect(show_isotherms_, &QCheckBox::toggled, this, [this]() { Render(); });
  connect(snap_vertices_, &QCheckBox::toggled, this, [this]() { Recompute(); });

  // Region of interest: bounding box of all polygons with a margin.
  int x0 = image_.width(), y0 = image_.height(), x1 = 0, y1 = 0;
  for (const auto& poly : before_)
    for (const auto& p : poly)
    {
      x0 = std::min(x0, static_cast<int>(std::floor(p.x)));
      y0 = std::min(y0, static_cast<int>(std::floor(p.y)));
      x1 = std::max(x1, static_cast<int>(std::ceil(p.x)));
      y1 = std::max(y1, static_cast<int>(std::ceil(p.y)));
    }
  const int margin = 12;
  x0 = std::max(0, x0 - margin);
  y0 = std::max(0, y0 - margin);
  x1 = std::min(image_.width() - 1, x1 + margin);
  y1 = std::min(image_.height() - 1, y1 + margin);
  if (x1 <= x0 || y1 <= y0) roi_ = image_.rect();
  else roi_ = QRect(QPoint(x0, y0), QPoint(x1, y1));
  // Whole-pixel zoom up to 8x for small regions; a fractional one keeps large regions on screen
  const double fit = std::min(static_cast<double>(MAX_VIEW_WIDTH) / std::max(1, roi_.width()),
                              static_cast<double>(MAX_VIEW_HEIGHT) / std::max(1, roi_.height()));
  zoom_ = fit >= 1.0 ? std::min(std::floor(fit), 8.0) : fit;
  if (isotherm_fn_) isotherms_ = isotherm_fn_(roi_, static_cast<float>(zoom_));

  after_ = initial_after.size() == before_.size() ? initial_after : before_;
  UpdateStats();
}

EdgeFitPreviewDialog::EdgeFitPreviewDialog(const QImage& image, const Polygons& before,
                                           SimplifyFn simplify, double tolerance,
                                           const QString& target_file, QWidget* parent)
    : EdgeFitPreviewDialog(image, nullptr, before, simplify(tolerance), nullptr, target_file,
                           parent)
{
  setWindowTitle("Simplify Polygons - Preview");
  show_isotherms_->hide();
  snap_vertices_->hide();

  constexpr int kStepsPerPixel = 10;
  constexpr int kLargestTolerance = 5;
  auto* value = new QLabel;
  auto* slider = new QSlider(Qt::Horizontal);
  slider->setObjectName("simplify_tolerance");
  slider->setRange(1, kLargestTolerance * kStepsPerPixel);
  slider->setPageStep(kStepsPerPixel / 2);
  slider->setValue(static_cast<int>(std::lround(tolerance * kStepsPerPixel)));
  slider->setToolTip("How far the outline may move from a point that is left out");
  const auto show_value = [value](int step)
  { value->setText(QString("%1 px").arg(static_cast<double>(step) / kStepsPerPixel, 0, 'f', 1)); };
  show_value(slider->value());
  auto* row = new QHBoxLayout;
  row->addWidget(new QLabel("Tolerance: more points"));
  row->addWidget(slider, 1);
  row->addWidget(new QLabel("fewer"));
  row->addWidget(value);
  qobject_cast<QVBoxLayout*>(layout())->insertLayout(1, row);
  connect(slider, &QSlider::valueChanged, this,
          [this, simplify, show_value](int step)
          {
            show_value(step);
            after_ = simplify(static_cast<double>(step) / kStepsPerPixel);
            UpdateStats();
          });
}

void EdgeFitPreviewDialog::Recompute()
{
  // Refitting every polygon can take a moment on large images
  QApplication::setOverrideCursor(Qt::WaitCursor);
  after_ = recompute_ ? recompute_(snap_vertices_->isChecked()) : before_;
  QApplication::restoreOverrideCursor();
  UpdateStats();
}

void EdgeFitPreviewDialog::UpdateStats()
{
  size_t v_before = 0, v_after = 0;
  double mean_shift = 0.0;
  float max_shift = 0.0f;
  size_t shift_count = 0;
  double area_before = 0.0, area_after = 0.0;
  for (size_t i = 0; i < before_.size() && i < after_.size(); ++i)
  {
    v_before += before_[i].size();
    v_after += after_[i].size();
    area_before += PolygonArea(before_[i]);
    area_after += PolygonArea(after_[i]);
    for (const auto& p : after_[i])
    {
      const float d = DistanceToOutline(p, before_[i]);
      mean_shift += static_cast<double>(d);
      max_shift = std::max(max_shift, d);
      ++shift_count;
    }
  }
  if (shift_count > 0) mean_shift /= static_cast<double>(shift_count);
  const double area_change =
      area_before > 0.0 ? 100.0 * (area_after - area_before) / area_before : 0.0;
  stats_->setText(QString("Polygons: %1 | vertices: %2 -> %3 | offset from original outline: "
                          "mean %4 px, max %5 px | area change: %6%")
                      .arg(before_.size())
                      .arg(v_before)
                      .arg(v_after)
                      .arg(mean_shift, 0, 'f', 2)
                      .arg(static_cast<double>(max_shift), 0, 'f', 2)
                      .arg(area_change, 0, 'f', 2));
  Render();
}

void EdgeFitPreviewDialog::Render()
{
  QImage base = image_.copy(roi_).convertToFormat(QImage::Format_RGB32);
  QImage canvas =
      base.scaled(static_cast<int>(std::lround(roi_.width() * zoom_)),
                  static_cast<int>(std::lround(roi_.height() * zoom_)), Qt::IgnoreAspectRatio,
                  zoom_ >= 1.0 ? Qt::FastTransformation : Qt::SmoothTransformation);
  QPainter p(&canvas);
  p.setRenderHint(QPainter::Antialiasing, true);
  if (show_isotherms_->isChecked() && !isotherms_.isNull())
  {
    p.setOpacity(0.5);
    p.drawImage(QPoint(0, 0), isotherms_);
    p.setOpacity(1.0);
  }
  auto draw = [&](const Polygons& polys, const QColor& color, int width)
  {
    p.setPen(QPen(color, width));
    for (const auto& poly : polys)
    {
      QPolygonF qp;
      for (const auto& pt : poly)
        qp << QPointF((pt.x - roi_.x()) * zoom_, (pt.y - roi_.y()) * zoom_);
      p.drawPolygon(qp);
      for (const auto& v : qp) p.fillRect(QRectF(v.x() - 1.5, v.y() - 1.5, 3, 3), color);
    }
  };
  if (show_before_->isChecked() || show_both_->isChecked()) draw(before_, QColor(255, 64, 64), 1);
  if (show_after_->isChecked() || show_both_->isChecked()) draw(after_, QColor(48, 255, 48), 1);
  p.end();
  view_->setPixmap(QPixmap::fromImage(canvas));
}

// ---------------------------------------------------------------------------

TemperatureStatsDialog::TemperatureStatsDialog(
    const std::vector<edgefit::TemperatureStatsRow>& rows, const TemperatureStatsView& view,
    QWidget* parent)
    : QDialog(parent), csv_(view.csv), csv_path_(view.csv_path)
{
  const bool pixel_values = view.pixel_value_unit.has_value();
  setWindowTitle(pixel_values ? "Pixel Value Statistics" : "Temperature Statistics");
  auto* layout = new QVBoxLayout(this);
  auto* info = new QLabel(QString("Source: %1\nBackground ring: %2").arg(view.source, view.ring));
  info->setWordWrap(true);
  layout->addWidget(info);
  if (!view.real_temperatures)
  {
    auto* warning = new QLabel(
        "No temperature file: the values below are derived from grey levels with the mapping "
        "set in Selection Assistant Settings and are NOT real temperatures.\nReason: " +
        view.fallback_reason);
    warning->setObjectName("grey_warning");
    warning->setWordWrap(true);
    warning->setStyleSheet("QLabel { color: #c62828; font-weight: bold; }");
    layout->addWidget(warning);
  }

  QString unit =
      view.real_temperatures ? " [" + kDegrees.trimmed() + "]" : QString(" (grey-derived)");
  if (pixel_values)
    unit = view.pixel_value_unit->isEmpty() ? QString() : " [" + *view.pixel_value_unit + "]";
  const QStringList headers{"#",
                            "Class",
                            "Covered px",
                            "Valid px",
                            (pixel_values ? "Min" : "T min") + unit,
                            (pixel_values ? "Max" : "T max") + unit,
                            (pixel_values ? "Mean" : "T mean") + unit,
                            "Std" + unit,
                            "Ring px",
                            "Ring mean" + unit,
                            (pixel_values ? "Delta" : "Delta-T") + unit};
  enum Column
  {
    kClass = 1,
    kValidPx = 3,
    kRingPx = 8,
    kDeltaT = 10
  };
  auto* table = new QTableWidget(static_cast<int>(rows.size()), static_cast<int>(headers.size()));
  table->setObjectName("stats_table");
  table->setHorizontalHeaderLabels(headers);
  table->horizontalHeaderItem(kValidPx)->setToolTip(
      QString("Covered pixels with a finite %1 value (used for the statistics). Boundary "
              "pixels of the polygon are included.")
          .arg(pixel_values ? "pixel" : "temperature"));
  table->horizontalHeaderItem(kRingPx)->setToolTip(
      "Valid pixels of the background ring (outside the polygon and all other polygons)");
  table->horizontalHeaderItem(kDeltaT)->setToolTip(
      QString("Mean inside the polygon minus mean of the background ring (positive = polygon "
              "%1). Blank when the ring has no valid pixels: ring width 0, or the ring lies "
              "outside the image or under other polygons.")
          .arg(pixel_values ? "higher" : "warmer"));
  table->verticalHeader()->setVisible(false);
  table->setEditTriggers(QAbstractItemView::NoEditTriggers);
  table->setSelectionBehavior(QAbstractItemView::SelectRows);
  const auto number = [pixel_values](double v)
  { return pixel_values ? PixelValues::Number(v) : QString::number(v, 'f', 2); };
  for (int r = 0; r < static_cast<int>(rows.size()); ++r)
  {
    const auto& row = rows[static_cast<size_t>(r)];
    const auto& in = row.stats.inside;
    const bool delta = row.stats.HasDeltaT();
    const bool ring = row.stats.ring.IsValid();
    QString class_text = QString::fromStdString(row.class_name);
    class_text = class_text.isEmpty() ? QString::number(row.class_id)
                                      : QString("%1 (%2)").arg(class_text).arg(row.class_id);
    const QStringList cells{QString::number(row.polygon_index),
                            class_text,
                            QString::number(row.stats.covered_pixels),
                            QString::number(in.count),
                            in.IsValid() ? number(in.min) : QString(),
                            in.IsValid() ? number(in.max) : QString(),
                            in.IsValid() ? number(in.mean) : QString(),
                            in.IsValid() ? number(in.stddev) : QString(),
                            QString::number(row.stats.ring.count),
                            ring ? number(row.stats.ring.mean) : QString(),
                            delta ? number(row.stats.DeltaT()) : QString()};
    for (int c = 0; c < static_cast<int>(cells.size()); ++c)
    {
      auto* item = new QTableWidgetItem(cells[c]);
      if (c != kClass) item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
      table->setItem(r, c, item);
    }
  }
  table->resizeColumnsToContents();
  // selectRow() would combine the row with the selection according to the keyboard modifiers
  // held right now (a held Ctrl toggles it off); the initial selection must not depend on them
  if (view.selected_row >= 0 && view.selected_row < table->rowCount())
    table->selectionModel()->setCurrentIndex(
        table->model()->index(view.selected_row, 0),
        QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
  layout->addWidget(table);

  auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
  auto* save = buttons->addButton("Save CSV...", QDialogButtonBox::ActionRole);
  connect(save, &QPushButton::clicked, this, &TemperatureStatsDialog::SaveCsv);
  connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
  layout->addWidget(buttons);
  resize(900, 380);
}

void TemperatureStatsDialog::SaveCsv()
{
  const QString path =
      QFileDialog::getSaveFileName(this, "Save " + windowTitle(), csv_path_, "CSV files (*.csv)");
  if (path.isEmpty()) return;
  QString error;
  if (!EdgeAssist::WriteStatsCsv(path, csv_, &error))
    QMessageBox::warning(this, "Save CSV", "Cannot write " + path + ":\n" + error);
}
