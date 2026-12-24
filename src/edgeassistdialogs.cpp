#include "edgeassistdialogs.h"

#include <QApplication>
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
#include <QPainter>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <limits>

#include <edgefit/livewire.h>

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

double PolygonArea(const std::vector<segcore::Point2D>& pts)
{
  double a = 0.0;
  const size_t n = pts.size();
  for (size_t i = 0; i < n; ++i)
  {
    const auto& p = pts[i];
    const auto& q = pts[(i + 1) % n];
    a += static_cast<double>(p.x) * q.y - static_cast<double>(q.x) * p.y;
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
      x0 = std::min(x0, p.x);
      y0 = std::min(y0, p.y);
      x1 = std::max(x1, p.x);
      y1 = std::max(y1, p.y);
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

bool EdgeFitPreviewDialog::SnapVertices() const
{
  return snap_vertices_->isChecked();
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
