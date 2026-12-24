#include "edgeassist.h"

#include <QDir>
#include <QFileInfo>
#include <QLineF>
#include <QPainter>
#include <QRegularExpression>
#include <QSettings>

#include <algorithm>
#include <cmath>

#include <edgefit/temperature_file.h>

#include "logger.h"

namespace {

constexpr const char* kGroup = "EdgeAssist";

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

void EdgeAssist::SetSettings(const EdgeAssistSettings& settings)
{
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

void EdgeAssist::Clear()
{
  SetImage(QImage(), QString());
}

QStringList EdgeAssist::TemperatureFileCandidates(const QString& image_path,
                                                  const QString& extra_dir)
{
  QStringList out;
  if (image_path.isEmpty()) return out;
  const QFileInfo info(image_path);
  QStringList bases{info.completeBaseName()};
  // Images created by "Import Data as Image" are named metadata_<base>_<W>x<H>.png
  static const QRegularExpression kImported("^metadata_(.+)_\\d+x\\d+$");
  const auto m = kImported.match(info.completeBaseName());
  if (m.hasMatch()) bases << m.captured(1);

  QStringList dirs{info.absolutePath(), info.absolutePath() + "/../thermal",
                   info.absolutePath() + "/../temperature"};
  if (!extra_dir.isEmpty()) dirs.prepend(extra_dir);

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
    auto m = edgefit::LoadTemperatureFile(path.toStdString(), w, h, &err);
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
    else if (crop_offset_.has_value() && crop_offset_->x() >= 0 && crop_offset_->y() >= 0 &&
             crop_offset_->x() + w <= m.width && crop_offset_->y() + h <= m.height)
    {
      const QPoint offset = *crop_offset_;
      temperature_.resize(static_cast<size_t>(w) * h);
      for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
          temperature_[static_cast<size_t>(y) * w + x] =
              m.values[static_cast<size_t>(y + offset.y()) * m.width + x + offset.x()];
    }
    else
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

float EdgeAssist::SmoothingSigma() const
{
  if (settings_.smoothing_sigma <= 0.0) return 0.0f;
  return static_cast<float>(
      std::max(0.5, settings_.smoothing_sigma * settings_.PixelScale(gray_.width())));
}
