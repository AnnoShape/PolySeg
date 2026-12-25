#include "edgeassist.h"

#include <QDir>
#include <QFileInfo>
#include <QLineF>
#include <QPainter>
#include <QSettings>

#include <algorithm>
#include <cmath>

#include <edgefit/temperature_file.h>

#include "importedimagename.h"
#include "logger.h"

namespace {

constexpr const char* kGroup = "EdgeAssist";

QPoint ToQPoint(segcore::Point2D p)
{
  return {p.x, p.y};
}

segcore::Point2D ToPoint2D(const QPoint& p)
{
  return {p.x(), p.y()};
}

}  // namespace

EdgeAssistSettings EdgeAssistSettings::Load()
{
  EdgeAssistSettings s;
  QSettings q("PolySeg", "PolySeg");
  q.beginGroup(kGroup);
  s.isotherm_step = q.value("isotherm_step", s.isotherm_step).toDouble();
  s.bold_every = q.value("bold_every", s.bold_every).toInt();
  s.opacity = q.value("opacity", s.opacity).toDouble();
  s.smoothing_sigma = q.value("smoothing_sigma", s.smoothing_sigma).toDouble();
  s.gray_t_min = q.value("gray_t_min", s.gray_t_min).toDouble();
  s.gray_t_max = q.value("gray_t_max", s.gray_t_max).toDouble();
  s.temperature_dir = q.value("temperature_dir", s.temperature_dir).toString();
  s.snap_radius = q.value("snap_radius", s.snap_radius).toDouble();
  s.livewire_epsilon = q.value("livewire_epsilon", s.livewire_epsilon).toDouble();
  s.livewire_length_penalty =
      q.value("livewire_length_penalty", s.livewire_length_penalty).toDouble();
  s.livewire_margin = q.value("livewire_margin", s.livewire_margin).toDouble();
  s.simplify_tolerance = q.value("simplify_tolerance", s.simplify_tolerance).toDouble();
  s.fit_max_offset = q.value("fit_max_offset", s.fit_max_offset).toDouble();
  s.scale_with_image = q.value("scale_with_image", s.scale_with_image).toBool();
  s.reference_width = q.value("reference_width", s.reference_width).toInt();
  q.endGroup();
  return s.Clamped();
}

EdgeAssistSettings EdgeAssistSettings::Clamped() const
{
  // Ranges match the settings dialog
  const EdgeAssistSettings defaults;
  auto clamp = [](double v, double lo, double hi, double fallback)
  { return std::isfinite(v) ? std::clamp(v, lo, hi) : fallback; };
  EdgeAssistSettings s = *this;
  s.isotherm_step = clamp(isotherm_step, 0.05, 10.0, defaults.isotherm_step);
  s.bold_every = std::clamp(bold_every, 1, 100);
  s.opacity = clamp(opacity, 0.0, 1.0, defaults.opacity);
  s.smoothing_sigma = clamp(smoothing_sigma, 0.0, 10.0, defaults.smoothing_sigma);
  s.gray_t_min = clamp(gray_t_min, -100.0, 500.0, defaults.gray_t_min);
  s.gray_t_max = clamp(gray_t_max, -100.0, 500.0, defaults.gray_t_max);
  if (s.gray_t_min >= s.gray_t_max)
  {
    s.gray_t_min = defaults.gray_t_min;
    s.gray_t_max = defaults.gray_t_max;
  }
  s.snap_radius = clamp(snap_radius, 1.0, 50.0, defaults.snap_radius);
  s.livewire_epsilon = clamp(livewire_epsilon, 0.001, 10.0, defaults.livewire_epsilon);
  s.livewire_length_penalty =
      clamp(livewire_length_penalty, 0.0, 10.0, defaults.livewire_length_penalty);
  s.livewire_margin = clamp(livewire_margin, 2.0, 100.0, defaults.livewire_margin);
  s.simplify_tolerance = clamp(simplify_tolerance, 0.0, 5.0, defaults.simplify_tolerance);
  s.fit_max_offset = clamp(fit_max_offset, 1.0, 50.0, defaults.fit_max_offset);
  s.reference_width = std::clamp(reference_width, 16, 10000);
  return s;
}

void EdgeAssistSettings::Save() const
{
  QSettings q("PolySeg", "PolySeg");
  q.beginGroup(kGroup);
  q.setValue("isotherm_step", isotherm_step);
  q.setValue("bold_every", bold_every);
  q.setValue("opacity", opacity);
  q.setValue("smoothing_sigma", smoothing_sigma);
  q.setValue("gray_t_min", gray_t_min);
  q.setValue("gray_t_max", gray_t_max);
  q.setValue("temperature_dir", temperature_dir);
  q.setValue("snap_radius", snap_radius);
  q.setValue("livewire_epsilon", livewire_epsilon);
  q.setValue("livewire_length_penalty", livewire_length_penalty);
  q.setValue("livewire_margin", livewire_margin);
  q.setValue("simplify_tolerance", simplify_tolerance);
  q.setValue("fit_max_offset", fit_max_offset);
  q.setValue("scale_with_image", scale_with_image);
  q.setValue("reference_width", reference_width);
  q.endGroup();
}

double EdgeAssistSettings::PixelScale(int image_width) const
{
  if (!scale_with_image || reference_width <= 0 || image_width <= 0) return 1.0;
  return static_cast<double>(image_width) / reference_width;
}

void EdgeAssist::SetSettings(const EdgeAssistSettings& requested)
{
  const EdgeAssistSettings settings = requested.Clamped();
  const bool field_changed = settings.smoothing_sigma != settings_.smoothing_sigma ||
                             settings.gray_t_min != settings_.gray_t_min ||
                             settings.gray_t_max != settings_.gray_t_max ||
                             settings.temperature_dir != settings_.temperature_dir ||
                             settings.scale_with_image != settings_.scale_with_image ||
                             settings.reference_width != settings_.reference_width;
  const bool iso_changed =
      field_changed || settings.isotherm_step != settings_.isotherm_step ||
      settings.bold_every != settings_.bold_every;
  // The grey-level fallback depends on the grey mapping, so it must be rebuilt as well
  if (settings.temperature_dir != settings_.temperature_dir ||
      settings.gray_t_min != settings_.gray_t_min || settings.gray_t_max != settings_.gray_t_max)
    temperature_loaded_ = false;
  settings_ = settings;
  if (field_changed) field_valid_ = false;
  if (iso_changed)
  {
    isolines_valid_ = false;
    overlay_scale_ = -1.0f;
  }
}

void EdgeAssist::SetImage(const QImage& image, const QString& source_path,
                          std::optional<QPoint> crop_offset)
{
  gray_ = image.isNull() ? QImage() : image.convertToFormat(QImage::Format_Grayscale8);
  source_path_ = source_path;
  crop_offset_ = crop_offset;
  field_valid_ = false;
  temperature_loaded_ = false;
  uses_temperature_file_ = false;
  temperature_path_.clear();
  temperature_.clear();
  field_ = edgefit::EdgeField{};
  isolines_.clear();
  isolines_valid_ = false;
  isoline_stats_ = edgefit::IsolineStats{};
  isotherm_warning_pending_ = false;
  overlay_ = QImage();
  overlay_scale_ = -1.0f;
}

QStringList EdgeAssist::TemperatureFileCandidates(const QString& image_path,
                                                  const QString& extra_dir)
{
  QStringList out;
  if (image_path.isEmpty()) return out;
  const QFileInfo info(image_path);
  QStringList bases{info.completeBaseName()};
  const QString source_base = ImportedSourceBaseName(info.completeBaseName());
  if (!source_base.isEmpty()) bases << source_base;

  QStringList dirs{info.absolutePath(), info.absolutePath() + "/../thermal",
                   info.absolutePath() + "/../temperature"};
  if (!extra_dir.isEmpty()) dirs.append(extra_dir);

  const QStringList exts{"txt", "TXT", "asc", "ASC"};
  for (const auto& dir : dirs)
    for (const auto& base : bases)
      for (const auto& ext : exts) out << QDir::cleanPath(dir + "/" + base + "." + ext);
  return out;
}

void EdgeAssist::LoadTemperature()
{
  temperature_loaded_ = true;
  uses_temperature_file_ = false;
  temperature_path_.clear();
  const int w = gray_.width();
  const int h = gray_.height();

  for (const auto& path : TemperatureFileCandidates(source_path_, settings_.temperature_dir))
  {
    if (!QFileInfo::exists(path)) continue;
    std::string err;
    // With a crop the matrix is larger than the image, so its size cannot be enforced here
    auto m = crop_offset_.has_value()
                 ? edgefit::LoadTemperatureFile(path.toStdString(), 0, 0, &err)
                 : edgefit::LoadTemperatureFile(path.toStdString(), w, h, &err);
    if (!m.IsValid())
    {
      spdlog::warn("[EdgeAssist] {}: cannot parse temperature matrix: {}", path.toStdString(),
                   err);
      continue;
    }
    if (m.width == w && m.height == h)
    {
      temperature_ = std::move(m.values);
    }
    else if (!crop_offset_.has_value() ||
             !edgefit::CropTemperature(m, crop_offset_->x(), crop_offset_->y(), w, h,
                                       &temperature_))
    {
      spdlog::warn("[EdgeAssist] {}: matrix {}x{} does not match image {}x{}",
                   path.toStdString(), m.width, m.height, w, h);
      continue;
    }
    uses_temperature_file_ = true;
    temperature_path_ = path;
    spdlog::info("[EdgeAssist] temperature data: {}", path.toStdString());
    return;
  }

  // Fallback: grey level -> temperature (linear export mapping).
  std::vector<unsigned char> g(static_cast<size_t>(w) * h);
  for (int y = 0; y < h; ++y)
  {
    const uchar* row = gray_.constScanLine(y);
    std::copy(row, row + w, g.begin() + static_cast<std::ptrdiff_t>(y) * w);
  }
  temperature_ = edgefit::GrayToTemperature(g, static_cast<float>(settings_.gray_t_min),
                                            static_cast<float>(settings_.gray_t_max));
  spdlog::info("[EdgeAssist] no temperature file for {}, using grey levels",
               source_path_.toStdString());
}

bool EdgeAssist::EnsureField()
{
  if (gray_.isNull()) return false;
  if (field_valid_) return true;
  if (!temperature_loaded_) LoadTemperature();
  field_ = edgefit::BuildEdgeField(temperature_, gray_.width(), gray_.height(), SmoothingSigma());
  field_valid_ = field_.IsValid();
  isolines_valid_ = false;
  overlay_scale_ = -1.0f;
  return field_valid_;
}

QString EdgeAssist::FieldSourceDescription() const
{
  if (gray_.isNull()) return "no image";
  if (uses_temperature_file_) return "temperature: " + QFileInfo(temperature_path_).fileName();
  return QString("grey levels (%1..%2 C)").arg(settings_.gray_t_min).arg(settings_.gray_t_max);
}

std::optional<float> EdgeAssist::TemperatureAt(const QPoint& p)
{
  if (!EnsureField()) return std::nullopt;
  if (p.x() < 0 || p.y() < 0 || p.x() >= gray_.width() || p.y() >= gray_.height())
    return std::nullopt;
  return temperature_[static_cast<size_t>(p.y()) * gray_.width() + p.x()];
}

bool EdgeAssist::EnsureIsolines()
{
  if (!EnsureField()) return false;
  if (!isolines_valid_)
  {
    isolines_ = edgefit::ComputeIsolines(field_.value, field_.width, field_.height,
                                         static_cast<float>(settings_.isotherm_step), 0.0f,
                                         edgefit::kMaxIsoSegments, &isoline_stats_);
    isolines_valid_ = true;
    isotherm_warning_pending_ = isoline_stats_.truncated || isoline_stats_.skipped_cells > 0;
    if (isotherm_warning_pending_)
      spdlog::warn("[EdgeAssist] isotherms incomplete: truncated={}, skipped cells={}",
                   isoline_stats_.truncated, isoline_stats_.skipped_cells);
    overlay_scale_ = -1.0f;
  }
  return true;
}

QString EdgeAssist::TakeIsothermWarning()
{
  if (!isotherm_warning_pending_) return QString();
  isotherm_warning_pending_ = false;
  return "Isotherms incomplete: increase the isotherm step";
}

QImage EdgeAssist::DrawIsolines(const QRect& roi, float scale) const
{
  const int w = static_cast<int>(std::lround(roi.width() * scale));
  const int h = static_cast<int>(std::lround(roi.height() * scale));
  if (w <= 0 || h <= 0) return QImage();
  QImage image(w, h, QImage::Format_ARGB32_Premultiplied);
  image.fill(Qt::transparent);

  const QRectF bounds(roi);
  QVector<QLineF> thin;
  QVector<QLineF> bold;
  const int every = std::max(1, settings_.bold_every);
  for (const auto& s : isolines_)
  {
    if (!bounds.contains(s.x1, s.y1) && !bounds.contains(s.x2, s.y2)) continue;
    const QLineF line((s.x1 - roi.x()) * scale, (s.y1 - roi.y()) * scale,
                      (s.x2 - roi.x()) * scale, (s.y2 - roi.y()) * scale);
    if (s.level_index % every == 0)
      bold.append(line);
    else
      thin.append(line);
  }
  QPainter p(&image);
  p.setRenderHint(QPainter::Antialiasing, true);
  p.setPen(QPen(QColor(0, 220, 255), 1.0));
  p.drawLines(thin);
  p.setPen(QPen(QColor(255, 170, 0), 2.0));
  p.drawLines(bold);
  p.end();
  return image;
}

const QImage& EdgeAssist::IsothermOverlay(float scale)
{
  if (!EnsureIsolines())
  {
    overlay_ = QImage();
    return overlay_;
  }
  if (overlay_scale_ == scale && !overlay_.isNull()) return overlay_;
  overlay_ = DrawIsolines(QRect(0, 0, field_.width, field_.height), scale);
  overlay_scale_ = scale;
  return overlay_;
}

QImage EdgeAssist::RenderIsotherms(const QRect& roi, float scale)
{
  if (!EnsureIsolines()) return QImage();
  return DrawIsolines(roi.intersected(QRect(0, 0, field_.width, field_.height)), scale);
}

float EdgeAssist::OverlayRenderScale(const QSize& image_size, float zoom, int max_long_side)
{
  const int long_side = std::max(image_size.width(), image_size.height());
  if (long_side <= 0)
    return zoom;
  return std::min(zoom, static_cast<float>(max_long_side) / static_cast<float>(long_side));
}

float EdgeAssist::SnapRadius() const
{
  return static_cast<float>(
      std::max(1.0, settings_.snap_radius * settings_.PixelScale(gray_.width())));
}

float EdgeAssist::LiveWireMargin() const
{
  return static_cast<float>(
      std::max(2.0, settings_.livewire_margin * settings_.PixelScale(gray_.width())));
}

float EdgeAssist::FitMaxOffset() const
{
  return static_cast<float>(
      std::max(1.0, settings_.fit_max_offset * settings_.PixelScale(gray_.width())));
}

float EdgeAssist::SmoothingSigma() const
{
  if (settings_.smoothing_sigma <= 0.0) return 0.0f;
  return static_cast<float>(std::clamp(
      settings_.smoothing_sigma * settings_.PixelScale(gray_.width()), 0.5, MAX_EFFECTIVE_SIGMA));
}

edgefit::LiveWireParams EdgeAssist::LiveWireParams() const
{
  edgefit::LiveWireParams p;
  p.epsilon = static_cast<float>(settings_.livewire_epsilon);
  p.length_penalty = static_cast<float>(settings_.livewire_length_penalty);
  p.margin = static_cast<int>(std::ceil(LiveWireMargin()));
  p.max_offset = LiveWireMargin();
  return p;
}

QPoint EdgeAssist::Snap(const QPoint& p, std::optional<QPointF> normal)
{
  if (!EnsureField()) return p;
  edgefit::SnapParams sp;
  sp.radius = SnapRadius();
  std::optional<edgefit::Vec2> n;
  if (normal.has_value())
    n = edgefit::Vec2{static_cast<float>(normal->x()), static_cast<float>(normal->y())};
  return ToQPoint(edgefit::SnapToGradientMaximum(field_, ToPoint2D(p), sp, n));
}

QVector<QPoint> EdgeAssist::LiveWire(const QPoint& a, const QPoint& b)
{
  QVector<QPoint> out;
  if (!EnsureField())
  {
    out << a << b;
    return out;
  }
  const auto path = edgefit::SimplifyDouglasPeucker(
      edgefit::LiveWirePath(field_, ToPoint2D(a), ToPoint2D(b), LiveWireParams()),
      static_cast<float>(settings_.simplify_tolerance));
  for (const auto& p : path) out << ToQPoint(p);
  return out;
}

std::vector<segcore::Point2D> EdgeAssist::FitPolygon(const std::vector<segcore::Point2D>& polygon,
                                                     bool snap_vertices)
{
  if (!EnsureField()) return polygon;
  edgefit::FitParams fp;
  fp.livewire = LiveWireParams();
  fp.simplify_tolerance = static_cast<float>(settings_.simplify_tolerance);
  fp.max_offset = FitMaxOffset();
  fp.snap_vertices = snap_vertices;
  fp.snap.radius = SnapRadius();
  return edgefit::FitPolygonToEdges(field_, polygon, fp);
}
