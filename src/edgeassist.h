#ifndef EDGEASSIST_H
#define EDGEASSIST_H

#include <QImage>
#include <QPoint>
#include <QPointF>
#include <QRect>
#include <QString>
#include <QVector>

#include <edgefit/edge_field.h>
#include <edgefit/isolines.h>
#include <segcore/types.h>

#include <optional>
#include <vector>

// User-tunable parameters of the edge-assist tools (isotherms, gradient snap,
// livewire, polygon fitting). Persisted in QSettings group "EdgeAssist".
struct EdgeAssistSettings
{
  // Isotherm overlay
  double isotherm_step = 0.5;  // degrees C
  int bold_every = 4;          // every N-th isotherm drawn bold
  double opacity = 0.6;        // 0..1
  // Field
  double smoothing_sigma = 1.0;  // px (at reference width)
  double gray_t_min = 10.0;      // grey 0   -> t_min (fallback when no TXT/ASC)
  double gray_t_max = 35.0;      // grey 255 -> t_max
  QString temperature_dir;       // extra directory searched for <image>.txt / .asc
  // Snap
  double snap_radius = 4.0;  // px
  // Livewire
  double livewire_epsilon = 0.05;
  double livewire_length_penalty = 0.05;
  double livewire_margin = 10.0;  // px, ROI margin / corridor half-width while drawing
  double simplify_tolerance = 0.5;  // px, Douglas-Peucker
  // Fit existing polygon
  double fit_max_offset = 6.0;  // px
  // Pixel parameter scaling
  bool scale_with_image = true;
  int reference_width = 320;  // pixel parameters are given for this image width

  static EdgeAssistSettings Load();
  void Save() const;

  // Factor applied to pixel-valued parameters for an image of the given width.
  double PixelScale(int image_width) const;
};

class EdgeAssist
{
 public:
  void SetSettings(const EdgeAssistSettings& settings);
  const EdgeAssistSettings& Settings() const { return settings_; }

  // New image: grey pixels (for fallback) + the image path used to look up a
  // temperature file. crop_offset: offset of the image inside the temperature
  // matrix when the project crops imported images; nullopt = no cropping, so a
  // matrix of a different size is rejected instead of being cut at (0, 0).
  void SetImage(const QImage& image, const QString& source_path,
                std::optional<QPoint> crop_offset = std::nullopt);
  void Clear();

  bool HasImage() const { return !gray_.isNull(); }
  // Builds the smoothed field lazily; returns false if no image is loaded.
  bool EnsureField();
  const edgefit::EdgeField& Field() const { return field_; }
  bool UsesTemperatureFile() const { return uses_temperature_file_; }
  QString TemperatureFilePath() const { return temperature_path_; }
  QString FieldSourceDescription() const;
  std::optional<float> TemperatureAt(const QPoint& p);

  // Isotherm overlay rendered for the given display scale (cached).
  const QImage& IsothermOverlay(float scale);
  // What the last isoline computation left out (truncated output, skipped cells).
  const edgefit::IsolineStats& IsolineStatistics() const { return isoline_stats_; }
  // A user-facing warning when the last computation was incomplete; returned once
  // per computation, empty otherwise.
  QString TakeIsothermWarning();

  // Effective (scaled) pixel parameters for the current image.
  float SmoothingSigma() const;

  // Candidate temperature files for an image path (first existing one is used).
  static QStringList TemperatureFileCandidates(const QString& image_path,
                                               const QString& extra_dir);

 private:
  void LoadTemperature();
  bool EnsureIsolines();
  QImage DrawIsolines(const QRect& roi, float scale) const;

  EdgeAssistSettings settings_ = EdgeAssistSettings::Load();
  QImage gray_;
  QString source_path_;
  std::optional<QPoint> crop_offset_;

  bool field_valid_ = false;
  bool temperature_loaded_ = false;
  bool uses_temperature_file_ = false;
  QString temperature_path_;
  std::vector<float> temperature_;  // raw (unsmoothed) field, degrees C
  edgefit::EdgeField field_;

  std::vector<edgefit::IsoSegment> isolines_;
  bool isolines_valid_ = false;
  edgefit::IsolineStats isoline_stats_;
  bool isotherm_warning_pending_ = false;
  QImage overlay_;
  float overlay_scale_ = -1.0f;
};

#endif  // EDGEASSIST_H
