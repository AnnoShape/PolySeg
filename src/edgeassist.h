#ifndef EDGEASSIST_H
#define EDGEASSIST_H

#include <QImage>
#include <QPoint>
#include <QPointF>
#include <QRect>
#include <QSize>
#include <QString>
#include <QVector>

#include <edgefit/edge_field.h>
#include <edgefit/isolines.h>
#include <edgefit/livewire.h>
#include <segcore/types.h>

#include <optional>
#include <vector>

// User-tunable parameters of the edge-assist tools (isotherms, gradient snap,
// livewire, polygon fitting). Persisted in QSettings group "EdgeAssist"; the owner
// loads them and passes them in, so EdgeAssist itself never touches QSettings.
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

  // Copy with every value forced into its valid range (stored settings may be
  // hand-edited or come from an older version). gray_t_min < gray_t_max holds.
  EdgeAssistSettings Clamped() const;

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
  // Isotherms of the image region `roi` rendered at `scale` (not cached); the result is
  // roi.size() * scale pixels with roi.topLeft() at (0, 0).
  QImage RenderIsotherms(const QRect& roi, float scale);
  // Scale at which the isotherm overlay of an image is rendered for display zoom `zoom`: the
  // zoom itself, capped so that the overlay's long side stays within `max_long_side` pixels.
  static float OverlayRenderScale(const QSize& image_size, float zoom, int max_long_side);

  // Effective (scaled) pixel parameters for the current image. The smoothing
  // sigma is capped at MAX_EFFECTIVE_SIGMA so a large image cannot make the blur
  // run for seconds on the GUI thread.
  float SnapRadius() const;
  float LiveWireMargin() const;
  float FitMaxOffset() const;
  float SmoothingSigma() const;
  static constexpr double MAX_EFFECTIVE_SIGMA = 20.0;

  QPoint Snap(const QPoint& p, std::optional<QPointF> normal);
  // Livewire path from a to b, simplified; includes both endpoints.
  QVector<QPoint> LiveWire(const QPoint& a, const QPoint& b);
  std::vector<segcore::Point2D> FitPolygon(const std::vector<segcore::Point2D>& polygon,
                                           bool snap_vertices);

  // Candidate temperature files for an image path (first existing one is used).
  // Files next to the image and in ../thermal, ../temperature win over extra_dir,
  // so a shared extra directory cannot shadow the project's own matrix.
  static QStringList TemperatureFileCandidates(const QString& image_path,
                                               const QString& extra_dir);

 private:
  void LoadTemperature();
  bool EnsureIsolines();
  QImage DrawIsolines(const QRect& roi, float scale) const;
  edgefit::LiveWireParams LiveWireParams() const;

  EdgeAssistSettings settings_;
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
