#include "edgeassist.h"

#include <edgefit/temperature_file.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonValue>
#include <QLineF>
#include <QPainter>
#include <QSettings>
#include <QVariant>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <utility>

#include "atomicfile.h"
#include "importedimagename.h"
#include "logger.h"
#include "thermalpalette.h"

namespace {

constexpr const char* kGroup = "EdgeAssist";

// The edge field has one sample per pixel, located at the pixel centre: sample (i, j) is image
// position (i + 0.5, j + 0.5) in the pixel-edge convention.
constexpr double kSampleOffset = 0.5;

segcore::Point2D ImageToSample(const QPointF& p)
{
  return {p.x() - kSampleOffset, p.y() - kSampleOffset};
}

segcore::Point2D ImageToSample(segcore::Point2D p)
{
  return {p.x - kSampleOffset, p.y - kSampleOffset};
}

segcore::Point2D SampleToImage(segcore::Point2D p)
{
  return {p.x + kSampleOffset, p.y + kSampleOffset};
}

QPointF SampleToImageF(segcore::Point2D p)
{
  return {p.x + kSampleOffset, p.y + kSampleOffset};
}

// Single list of the parameters: Clamped / ToJson / FromJson / QSettings /
// operator== iterate these tables. [min, max] is the valid range (also the
// range of the settings dialog). kProject marks parameters that change Fit /
// statistics results and are stored in the project file; kUser the display options.
using S = EdgeAssistSettings;
enum class Scope
{
  kProject,
  kUser
};

struct DoubleField
{
  const char* key;
  double S::*member;
  double min;
  double max;
  Scope scope;
};

struct IntField
{
  const char* key;
  int S::*member;
  int min;
  int max;
  Scope scope;
};

struct BoolField
{
  const char* key;
  bool S::*member;
  Scope scope;
};

// Always user parameters (paths are machine-specific)
struct StringField
{
  const char* key;
  QString S::*member;
};

const DoubleField kDoubleFields[] = {
    {"isotherm_step", &S::isotherm_step, 0.05, 10.0, Scope::kUser},
    {"opacity", &S::opacity, 0.0, 1.0, Scope::kUser},
    {"smoothing_sigma", &S::smoothing_sigma, 0.0, 10.0, Scope::kProject},
    {"gray_t_min", &S::gray_t_min, -100.0, 500.0, Scope::kProject},
    {"gray_t_max", &S::gray_t_max, -100.0, 500.0, Scope::kProject},
    {"snap_radius", &S::snap_radius, 1.0, 50.0, Scope::kProject},
    {"livewire_epsilon", &S::livewire_epsilon, 0.001, 10.0, Scope::kProject},
    {"livewire_length_penalty", &S::livewire_length_penalty, 0.0, 10.0, Scope::kProject},
    {"livewire_margin", &S::livewire_margin, 2.0, 100.0, Scope::kProject},
    {"simplify_tolerance", &S::simplify_tolerance, 0.0, 5.0, Scope::kProject},
    {"fit_max_offset", &S::fit_max_offset, 1.0, 50.0, Scope::kProject},
    {"stats_ring_gap", &S::stats_ring_gap, 0.0, 50.0, Scope::kProject},
    {"stats_ring_width", &S::stats_ring_width, 0.0, 100.0, Scope::kProject},
    {"canny_sigma", &S::canny_sigma, 0.0, 10.0, Scope::kProject},
    {"canny_low", &S::canny_low, 0.0, 1.0, Scope::kProject},
    {"canny_high", &S::canny_high, 0.01, 1.0, Scope::kProject},
    {"wand_offset", &S::wand_offset, -100000.0, 100000.0, Scope::kProject},
};

const IntField kIntFields[] = {
    {"bold_every", &S::bold_every, 1, 100, Scope::kUser},
    {"reference_width", &S::reference_width, 16, 10000, Scope::kProject},
    {"edge_algorithm", &S::edge_algorithm, S::kEdgeLoG, S::kEdgeCanny, Scope::kProject},
};

const BoolField kBoolFields[] = {
    {"scale_with_image", &S::scale_with_image, Scope::kProject},
    {"export_stats_csv", &S::export_stats_csv, Scope::kProject},
    {"canny_auto_thresholds", &S::canny_auto_thresholds, Scope::kProject},
    {"edges_on_temperature", &S::edges_on_temperature, Scope::kProject},
};

const StringField kStringFields[] = {
    {"temperature_dir", &S::temperature_dir},
};

}  // namespace

EdgeAssistSettings EdgeAssistSettings::Load()
{
  // Every parameter of ToJson() is read; stored values are converted to the
  // JSON type of the default and validated by FromJson.
  const QJsonObject defaults = EdgeAssistSettings().ToJson();
  QJsonObject stored;
  QSettings q("PolySeg", "PolySeg");
  q.beginGroup(kGroup);
  for (auto it = defaults.begin(); it != defaults.end(); ++it)
  {
    if (!q.contains(it.key())) continue;
    const QVariant v = q.value(it.key());
    if (it.value().isBool())
      stored[it.key()] = v.toBool();
    else if (it.value().isDouble())
      stored[it.key()] = v.toDouble();
    else
      stored[it.key()] = v.toString();
  }
  q.endGroup();
  return FromJson(stored);
}

EdgeAssistSettings EdgeAssistSettings::Clamped() const
{
  const EdgeAssistSettings defaults;
  EdgeAssistSettings s = *this;
  for (const auto& f : kDoubleFields)
  {
    const double v = this->*f.member;
    s.*f.member = std::isfinite(v) ? std::clamp(v, f.min, f.max) : defaults.*f.member;
  }
  for (const auto& f : kIntFields) s.*f.member = std::clamp(this->*f.member, f.min, f.max);
  if (s.gray_t_min >= s.gray_t_max)
  {
    s.gray_t_min = defaults.gray_t_min;
    s.gray_t_max = defaults.gray_t_max;
  }
  s.canny_low = std::min(s.canny_low, s.canny_high);
  return s;
}

void EdgeAssistSettings::SaveKeys(bool user_local_only) const
{
  const QJsonObject values = ToJson();
  QSettings q("PolySeg", "PolySeg");
  q.beginGroup(kGroup);
  for (auto it = values.begin(); it != values.end(); ++it)
    if (!user_local_only || !IsProjectKey(it.key())) q.setValue(it.key(), it.value().toVariant());
  q.endGroup();
}

void EdgeAssistSettings::Save() const
{
  SaveKeys(false);
}

void EdgeAssistSettings::SaveUserLocal() const
{
  SaveKeys(true);
}

QJsonObject EdgeAssistSettings::ToJson() const
{
  QJsonObject o;
  for (const auto& f : kDoubleFields) o[f.key] = this->*f.member;
  for (const auto& f : kIntFields) o[f.key] = this->*f.member;
  for (const auto& f : kBoolFields) o[f.key] = this->*f.member;
  for (const auto& f : kStringFields) o[f.key] = this->*f.member;
  return o;
}

QJsonObject EdgeAssistSettings::ProjectJson() const
{
  const QJsonObject all = ToJson();
  QJsonObject o;
  for (auto it = all.begin(); it != all.end(); ++it)
    if (IsProjectKey(it.key())) o[it.key()] = it.value();
  return o;
}

EdgeAssistSettings EdgeAssistSettings::FromJson(const QJsonObject& o,
                                                const EdgeAssistSettings& base)
{
  EdgeAssistSettings s = base;
  for (const auto& f : kDoubleFields)
  {
    const QJsonValue v = o[f.key];
    if (v.isDouble() && std::isfinite(v.toDouble())) s.*f.member = v.toDouble();
  }
  for (const auto& f : kIntFields)
  {
    // Clamp before the conversion: a huge value must not overflow int
    const QJsonValue v = o[f.key];
    if (v.isDouble() && std::isfinite(v.toDouble()))
      s.*f.member = static_cast<int>(std::lround(
          std::clamp(v.toDouble(), static_cast<double>(f.min), static_cast<double>(f.max))));
  }
  for (const auto& f : kBoolFields)
    if (o[f.key].isBool()) s.*f.member = o[f.key].toBool();
  for (const auto& f : kStringFields)
    if (o[f.key].isString()) s.*f.member = o[f.key].toString();
  return s.Clamped();
}

EdgeAssistSettings EdgeAssistSettings::FromJson(const QJsonObject& o)
{
  return FromJson(o, EdgeAssistSettings());
}

EdgeAssistSettings EdgeAssistSettings::ForProject(const QJsonObject& project_block,
                                                  const EdgeAssistSettings& user_defaults)
{
  if (project_block.isEmpty()) return user_defaults;
  // Result-affecting parameters come from the project (defaults for keys the
  // block lacks, so every user gets the same values); display options and the
  // temperature folder stay the user's own.
  QJsonObject from_project;
  for (auto it = project_block.begin(); it != project_block.end(); ++it)
    if (IsProjectKey(it.key())) from_project[it.key()] = it.value();
  const EdgeAssistSettings base = FromJson(EdgeAssistSettings().ProjectJson(), user_defaults);
  return FromJson(from_project, base);
}

QJsonObject EdgeAssistSettings::MergeIntoProjectBlock(const QJsonObject& existing) const
{
  QJsonObject merged = existing;  // keeps keys written by newer versions
  const QJsonObject all = ToJson();
  for (auto it = all.begin(); it != all.end(); ++it)
    if (!IsProjectKey(it.key())) merged.remove(it.key());
  const QJsonObject project = ProjectJson();
  for (auto it = project.begin(); it != project.end(); ++it) merged[it.key()] = it.value();
  return merged;
}

bool EdgeAssistSettings::IsProjectKey(const QString& key)
{
  for (const auto& f : kDoubleFields)
    if (key == QLatin1String(f.key)) return f.scope == Scope::kProject;
  for (const auto& f : kIntFields)
    if (key == QLatin1String(f.key)) return f.scope == Scope::kProject;
  for (const auto& f : kBoolFields)
    if (key == QLatin1String(f.key)) return f.scope == Scope::kProject;
  return false;  // string fields (temperature folder) and unknown keys
}

std::pair<double, double> EdgeAssistSettings::Range(const char* key)
{
  for (const auto& f : kDoubleFields)
    if (std::strcmp(key, f.key) == 0) return {f.min, f.max};
  for (const auto& f : kIntFields)
    if (std::strcmp(key, f.key) == 0) return {f.min, f.max};
  return {0.0, 0.0};
}

bool EdgeAssistSettings::operator==(const EdgeAssistSettings& o) const
{
  return ToJson() == o.ToJson();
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
  const bool iso_changed = settings.isotherm_step != settings_.isotherm_step ||
                           settings.bold_every != settings_.bold_every;
  // The grey-level fallback depends on the grey mapping, so it must be reloaded as well
  if (settings.temperature_dir != settings_.temperature_dir ||
      settings.gray_t_min != settings_.gray_t_min || settings.gray_t_max != settings_.gray_t_max)
    ++temperature_generation_;
  settings_ = settings;
  // The old field (and its isolines) stays in use until the rebuilt one is adopted
  if (field_changed) ++generation_;
  if (iso_changed)
  {
    isolines_valid_ = false;
    overlay_scale_ = -1.0f;
  }
}

void EdgeAssist::SetImage(const QImage& image, const QString& source_path,
                          std::optional<QPoint> crop_offset,
                          std::shared_ptr<const PixelValues> pixel_values)
{
  grey_image_ = thermalpalette::IsGreyImage(image);
  gray_ = image.isNull() ? QImage() : image.convertToFormat(QImage::Format_Grayscale8);
  source_path_ = source_path;
  crop_offset_ = crop_offset;
  pixel_values_ = std::move(pixel_values);
  if (pixel_values_ != nullptr &&
      (pixel_values_->width != gray_.width() || pixel_values_->height != gray_.height()))
  {
    spdlog::warn("[EdgeAssist] pixel values {}x{} do not match image {}x{}", pixel_values_->width,
                 pixel_values_->height, gray_.width(), gray_.height());
    pixel_values_.reset();
  }
  ++generation_;
  ++temperature_generation_;
  uses_temperature_file_ = false;
  temperature_path_.clear();
  fallback_reason_.clear();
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

  // A raw data file shown as an image is its own temperature source
  if (!QImageReader::supportedImageFormats().contains(info.suffix().toLower().toLatin1()))
    out << QDir::cleanPath(info.absoluteFilePath());
  const QStringList exts{"txt", "TXT", "asc", "ASC"};
  for (const auto& dir : dirs)
    for (const auto& base : bases)
      for (const auto& ext : exts) out << QDir::cleanPath(dir + "/" + base + "." + ext);
  return out;
}

EdgeAssist::FieldInputs EdgeAssist::CurrentFieldInputs() const
{
  FieldInputs in;
  in.generation = generation_;
  in.temperature_generation = temperature_generation_;
  in.gray = gray_;
  in.grey_image = grey_image_;
  in.source_path = source_path_;
  in.crop_offset = crop_offset_;
  in.pixel_values = pixel_values_;
  in.settings = settings_;
  in.sigma = SmoothingSigma();
  return in;
}

void EdgeAssist::LoadTemperature(const FieldInputs& in, FieldResult* out)
{
  out->temperature_generation = in.temperature_generation;
  if (in.pixel_values != nullptr)
  {
    out->temperature = in.pixel_values->values;
    out->uses_temperature_file = true;
    out->temperature_path = in.source_path;
    return;
  }
  const QImage& gray = in.gray;
  const int w = gray.width();
  const int h = gray.height();
  QStringList rejected;  // existing candidates that could not be used, with the reason

  const QStringList candidates =
      TemperatureFileCandidates(in.source_path, in.settings.temperature_dir);
  for (const auto& path : candidates)
  {
    if (!QFileInfo::exists(path)) continue;
    std::string err;
    // With a crop the matrix is larger than the image, so its size cannot be enforced here
    auto m = in.crop_offset.has_value()
                 ? edgefit::LoadTemperatureFile(path.toStdString(), 0, 0, &err)
                 : edgefit::LoadTemperatureFile(path.toStdString(), w, h, &err);
    if (!m.IsValid())
    {
      spdlog::warn("[EdgeAssist] {}: cannot parse temperature matrix: {}", path.toStdString(),
                   err);
      rejected << QString("%1: cannot parse (%2)")
                      .arg(QFileInfo(path).fileName(), QString::fromStdString(err));
      continue;
    }
    if (m.width == w && m.height == h)
    {
      out->temperature = std::move(m.values);
    }
    else if (!in.crop_offset.has_value() ||
             !edgefit::CropTemperature(m, in.crop_offset->x(), in.crop_offset->y(), w, h,
                                       &out->temperature))
    {
      spdlog::warn("[EdgeAssist] {}: matrix {}x{} does not match image {}x{}",
                   path.toStdString(), m.width, m.height, w, h);
      rejected << QString("%1: matrix %2x%3 does not match image %4x%5")
                      .arg(QFileInfo(path).fileName())
                      .arg(m.width)
                      .arg(m.height)
                      .arg(w)
                      .arg(h);
      continue;
    }
    out->uses_temperature_file = true;
    out->temperature_path = path;
    spdlog::info("[EdgeAssist] temperature data: {}", path.toStdString());
    return;
  }

  // Fallback: grey level -> temperature (linear export mapping).
  if (!rejected.isEmpty())
    out->fallback_reason = rejected.join("; ");
  else if (in.source_path.isEmpty())
    out->fallback_reason = "image has no file path";
  else
    out->fallback_reason = QString("no temperature file found (looked for %1)")
                               .arg(candidates.isEmpty() ? QString() : candidates.first());
  if (!in.grey_image)
  {
    // Luminance of a palette image is not monotonic in temperature: grey levels would give
    // false edges, so there is no temperature data at all
    out->fallback_reason = "colour image without a temperature file, grey levels are not used (" +
                           out->fallback_reason + ")";
    spdlog::warn("[EdgeAssist] {}: {}", in.source_path.toStdString(),
                 out->fallback_reason.toStdString());
    return;
  }
  std::vector<unsigned char> g(static_cast<size_t>(w) * h);
  for (int y = 0; y < h; ++y)
  {
    const uchar* row = gray.constScanLine(y);
    std::copy(row, row + w, g.begin() + static_cast<std::ptrdiff_t>(y) * w);
  }
  out->temperature = edgefit::GrayToTemperature(g, static_cast<float>(in.settings.gray_t_min),
                                                static_cast<float>(in.settings.gray_t_max));
  spdlog::info("[EdgeAssist] no temperature file for {}, using grey levels",
               in.source_path.toStdString());
}

EdgeAssist::FieldResult EdgeAssist::BuildField(const FieldInputs& in)
{
  FieldResult out;
  out.generation = in.generation;
  if (in.gray.isNull()) return out;
  const auto t0 = std::chrono::steady_clock::now();
  const int w = in.gray.width();
  const int h = in.gray.height();
  LoadTemperature(in, &out);
  out.field = edgefit::BuildEdgeField(out.temperature, w, h, in.sigma);
  spdlog::debug("[EdgeAssist] {}x{} field built in {} ms", w, h,
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - t0)
                    .count());
  return out;
}

void EdgeAssist::AdoptTemperature(FieldResult* result)
{
  temperature_ = std::move(result->temperature);
  uses_temperature_file_ = result->uses_temperature_file;
  temperature_path_ = std::move(result->temperature_path);
  fallback_reason_ = std::move(result->fallback_reason);
  temperature_loaded_generation_ = result->temperature_generation;
}

bool EdgeAssist::AdoptField(FieldResult result)
{
  if (!HasImage() || result.generation != generation_ || FieldCurrent()) return false;
  AdoptTemperature(&result);
  field_ = std::move(result.field);
  field_generation_ = generation_;
  isolines_valid_ = false;
  overlay_scale_ = -1.0f;
  return true;
}

bool EdgeAssist::EnsureTemperature()
{
  if (gray_.isNull()) return false;
  if (temperature_loaded_generation_ != temperature_generation_)
  {
    // Only the raw matrix is needed (statistics, source): no field is built here
    FieldResult result;
    LoadTemperature(CurrentFieldInputs(), &result);
    AdoptTemperature(&result);
  }
  return temperature_.size() == static_cast<size_t>(gray_.width()) * gray_.height();
}

bool EdgeAssist::EnsureField()
{
  if (gray_.isNull()) return false;
  if (!FieldCurrent() && build_on_demand_) AdoptField(BuildField(CurrentFieldInputs()));
  return field_.IsValid();
}

QString EdgeAssist::FieldSourceDescription() const
{
  if (gray_.isNull()) return "no image";
  if (pixel_values_ != nullptr)
    return "pixel values: " + QFileInfo(source_path_).fileName();
  if (uses_temperature_file_) return "temperature: " + QFileInfo(temperature_path_).fileName();
  if (!grey_image_)
    return "none (colour image without a temperature file)";
  return QString("grey levels (%1..%2 C)").arg(settings_.gray_t_min).arg(settings_.gray_t_max);
}

double EdgeAssist::IsolineStep() const
{
  return pixel_values_ != nullptr ? pixel_values_->isoline_step : settings_.isotherm_step;
}

std::optional<float> EdgeAssist::TemperatureAt(const QPointF& p)
{
  if (pixel_values_ != nullptr)
  {
    if (!(p.x() >= 0.0 && p.y() >= 0.0 && p.x() < pixel_values_->width &&
          p.y() < pixel_values_->height))
      return std::nullopt;
    const float value = pixel_values_->At(static_cast<int>(p.x()), static_cast<int>(p.y()));
    return std::isnan(value) ? std::nullopt : std::optional<float>(value);
  }
  if (!EnsureField()) return std::nullopt;
  if (!(p.x() >= 0.0 && p.y() >= 0.0 && p.x() < gray_.width() && p.y() < gray_.height()))
    return std::nullopt;
  const int x = static_cast<int>(std::floor(p.x()));
  const int y = static_cast<int>(std::floor(p.y()));
  return temperature_[static_cast<size_t>(y) * gray_.width() + x];
}

bool EdgeAssist::EnsureIsolines()
{
  if (!EnsureField()) return false;
  if (!isolines_valid_)
  {
    isolines_ = edgefit::ComputeIsolines(field_.value, field_.width, field_.height,
                                         static_cast<float>(IsolineStep()), 0.0f,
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
  if (pixel_values_ != nullptr)
    return "Isolines incomplete: increase the isoline step (Project Settings > Import/Export)";
  return "Isotherms incomplete: increase the isotherm step";
}

QImage EdgeAssist::DrawIsolines(const QRect& roi, float scale) const
{
  const int w = static_cast<int>(std::lround(roi.width() * scale));
  const int h = static_cast<int>(std::lround(roi.height() * scale));
  if (w <= 0 || h <= 0) return QImage();
  QImage image(w, h, QImage::Format_ARGB32_Premultiplied);
  image.fill(Qt::transparent);

  // Isolines are computed on field samples; shift them to pixel centres (image coordinates).
  const QRectF bounds(roi);
  constexpr float kOffset = static_cast<float>(kSampleOffset);
  const float ox = static_cast<float>(roi.x()) - kOffset;
  const float oy = static_cast<float>(roi.y()) - kOffset;
  QVector<QLineF> thin;
  QVector<QLineF> bold;
  const int every = std::max(1, settings_.bold_every);
  for (const auto& s : isolines_)
  {
    if (!bounds.contains(s.x1 + kOffset, s.y1 + kOffset) &&
        !bounds.contains(s.x2 + kOffset, s.y2 + kOffset))
      continue;
    const QLineF line((s.x1 - ox) * scale, (s.y1 - oy) * scale, (s.x2 - ox) * scale,
                      (s.y2 - oy) * scale);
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

edgefit::RingParams EdgeAssist::StatsRing() const
{
  const double k = settings_.PixelScale(gray_.width());
  edgefit::RingParams ring;
  ring.gap = static_cast<float>(std::max(0.0, settings_.stats_ring_gap * k));
  ring.width = static_cast<float>(std::max(0.0, settings_.stats_ring_width * k));
  return ring;
}

EdgeAssist::TemperatureSource EdgeAssist::Source()
{
  if (!EnsureTemperature()) return TemperatureSource::kNone;
  return uses_temperature_file_ ? TemperatureSource::kFile : TemperatureSource::kGreyLevels;
}

const std::vector<float>* EdgeAssist::FileTemperatures()
{
  return Source() == TemperatureSource::kFile ? &temperature_ : nullptr;
}

std::optional<std::vector<edgefit::TemperatureStatsRow>> EdgeAssist::PolygonStats(
    const std::vector<segcore::Segment>& segments, const QStringList& class_names)
{
  if (!EnsureTemperature())
  {
    spdlog::warn("[EdgeAssist] temperature statistics: no image or no temperature data");
    return std::nullopt;
  }
  std::vector<edgefit::TemperatureStatsRow> rows;
  // Same polygons, in the same order, as the label file (fewer than 3 points are not written)
  std::vector<const segcore::Segment*> written;
  std::vector<std::vector<segcore::Point2D>> polygons;
  for (const auto& seg : segments)
  {
    if (seg.points.size() < 3) continue;
    written.push_back(&seg);
    polygons.push_back(seg.points);
  }
  const auto stats = edgefit::ComputeTemperatureStats(temperature_, gray_.width(),
                                                      gray_.height(), polygons, StatsRing());
  if (stats.size() != written.size())
  {
    spdlog::warn("[EdgeAssist] temperature statistics: {} results for {} polygons", stats.size(),
                 written.size());
    return std::nullopt;
  }
  rows.reserve(written.size());
  for (size_t i = 0; i < written.size(); ++i)
  {
    edgefit::TemperatureStatsRow row;
    row.polygon_index = static_cast<int>(i);
    row.segment_id = written[i]->id;
    row.class_id = written[i]->class_id;
    if (row.class_id >= 0 && row.class_id < class_names.size())
      row.class_name = class_names[row.class_id].toStdString();
    row.stats = stats[i];
    rows.push_back(std::move(row));
  }
  return rows;
}

QString EdgeAssist::StatsCsv(const std::vector<edgefit::TemperatureStatsRow>& rows)
{
  const edgefit::RingParams ring = StatsRing();
  edgefit::TemperatureStatsCsvContext context;
  context.image = QFileInfo(source_path_).fileName().toStdString();
  context.temperature_source = Source() == TemperatureSource::kFile ? "file" : "grey";
  context.ring_gap_px = ring.gap;
  context.ring_width_px = ring.width;
  if (pixel_values_ != nullptr)
    context.pixel_value_unit = pixel_values_->unit.toStdString();
  return QString::fromStdString(edgefit::FormatTemperatureStatsCsv(rows, context));
}

QString EdgeAssist::StatsRingDescription() const
{
  const edgefit::RingParams ring = StatsRing();
  if (ring.width <= 0.0f) return "none (ring width 0)";
  return QString("pixels at distance (%1, %2] px from the polygon, other polygons excluded")
      .arg(ring.gap, 0, 'f', 1)
      .arg(ring.gap + ring.width, 0, 'f', 1);
}

int EdgeAssist::RowOfSegment(const std::vector<edgefit::TemperatureStatsRow>& rows,
                             segcore::SegmentId id)
{
  if (id == segcore::kInvalidSegmentId) return -1;
  for (size_t i = 0; i < rows.size(); ++i)
    if (rows[i].segment_id == id) return static_cast<int>(i);
  return -1;
}

QString EdgeAssist::ManualStatsCsvPath(const QString& path, bool pixel_values)
{
  const QFileInfo info(path);
  return QDir(info.path())
      .filePath(info.completeBaseName() +
                (pixel_values ? ".value_stats.csv" : ".temperature_stats.csv"));
}

QString EdgeAssist::StatsCsvPathForLabel(const QString& label_path)
{
  const QFileInfo info(label_path);
  return QDir(info.path()).filePath(info.completeBaseName() + ".stats.csv");
}

bool EdgeAssist::WriteStatsCsv(const QString& path, const QString& csv, QString* error)
{
  QString reason;
  if (atomicfile::WriteFile(path, csv.toUtf8(), atomicfile::Mode::kBinary, &reason)) return true;
  spdlog::warn("[EdgeAssist] {}", reason.toStdString());
  if (error != nullptr) *error = reason;
  return false;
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

QPointF EdgeAssist::Snap(const QPointF& p, std::optional<QPointF> normal)
{
  if (!EnsureField()) return p;
  edgefit::SnapParams sp;
  sp.radius = SnapRadius();
  std::optional<edgefit::Vec2> n;
  if (normal.has_value())
    n = edgefit::Vec2{static_cast<float>(normal->x()), static_cast<float>(normal->y())};
  const segcore::Point2D in = ImageToSample(p);
  const segcore::Point2D out = edgefit::SnapToGradientMaximum(field_, in, sp, n);
  // No edge found: return the exact input (the half-pixel shift is not always exact near 0)
  if (out == in)
    return p;
  return SampleToImageF(out);
}

QVector<QPointF> EdgeAssist::LiveWire(const QPointF& a, const QPointF& b, double min_margin_share)
{
  QVector<QPointF> out;
  if (!EnsureField())
  {
    out << a << b;
    return out;
  }
  edgefit::LiveWireParams params = LiveWireParams();
  const int share = static_cast<int>(std::lround(min_margin_share * QLineF(a, b).length()));
  if (share > params.margin)
  {
    params.margin = share;
    if (params.max_offset > 0.0f)
      params.max_offset = static_cast<float>(share);
  }
  const auto path = edgefit::SimplifyDouglasPeucker(
      edgefit::LiveWirePath(field_, ImageToSample(a), ImageToSample(b), params),
      static_cast<float>(settings_.simplify_tolerance));
  for (const auto& p : path)
    out << SampleToImageF(p);
  // The endpoints are the exact inputs (edgefit keeps them; undo the shift without rounding).
  // Two different points that clamp to the same sample (outside the grid) still give a segment.
  if (out.size() == 1 && a != b)
    out << b;
  if (!out.isEmpty())
  {
    out.front() = a;
    if (out.size() > 1)
      out.back() = b;
  }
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
  std::vector<segcore::Point2D> samples;
  samples.reserve(polygon.size());
  for (const auto& p : polygon)
    samples.push_back(ImageToSample(p));
  const std::vector<segcore::Point2D> fitted = edgefit::FitPolygonToEdges(field_, samples, fp);
  // Vertices that edgefit kept are restored to their exact input value; everything else is a
  // whole sample and moves to the pixel centre.
  std::vector<segcore::Point2D> out;
  out.reserve(fitted.size());
  for (const auto& q : fitted)
  {
    const auto it = std::find(samples.begin(), samples.end(), q);
    out.push_back(it != samples.end() ? polygon[static_cast<size_t>(it - samples.begin())]
                                      : SampleToImage(q));
  }
  return out;
}

EdgeAssistStoragePlan PlanEdgeAssistStorage(const EdgeAssistSettings& original,
                                            const EdgeAssistSettings& edited, bool in_project,
                                            const QJsonObject& project_block,
                                            bool save_as_defaults)
{
  EdgeAssistStoragePlan plan;
  if (!in_project)
  {
    plan.save_all_to_user = true;
    return plan;
  }
  plan.write_project = edited.ProjectJson() != original.ProjectJson();
  if (plan.write_project) plan.project_block = edited.MergeIntoProjectBlock(project_block);
  plan.save_all_to_user = save_as_defaults;
  plan.save_user_local = !save_as_defaults;
  return plan;
}

StatsCsvAction DecideStatsCsvAction(bool label_write_ok, bool has_labels, bool export_enabled,
                                    bool real_temperatures)
{
  if (!label_write_ok) return StatsCsvAction::kKeep;
  if (!has_labels || !export_enabled || !real_temperatures) return StatsCsvAction::kRemove;
  return StatsCsvAction::kWrite;
}

bool ApplyStatsCsvAction(const QString& path, StatsCsvAction action,
                         const std::function<std::optional<QString>()>& make_csv, QString* error)
{
  switch (action)
  {
    case StatsCsvAction::kKeep:
      return true;
    case StatsCsvAction::kRemove:
      if (!QFile::exists(path) || QFile::remove(path)) return true;
      if (error != nullptr) *error = QString("Cannot remove %1").arg(path);
      return false;
    case StatsCsvAction::kWrite:
      break;
  }
  const std::optional<QString> csv = make_csv();
  if (!csv.has_value())
  {
    if (error != nullptr) *error = "Temperature statistics could not be computed";
    return false;
  }
  return EdgeAssist::WriteStatsCsv(path, *csv, error);
}
