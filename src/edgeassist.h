#ifndef EDGEASSIST_H
#define EDGEASSIST_H

#include <QImage>
#include <QJsonObject>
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
#include <utility>
#include <vector>

// User-tunable parameters of the edge-assist tools (isotherms, gradient snap,
// livewire, polygon fitting). The owner loads them and passes them in, so
// EdgeAssist itself never touches QSettings or the project file.
// Two scopes (see the field table in edgeassist.cpp):
// - project parameters (everything that changes Fit results) are stored in the
//   project file (ProjectConfig "edge_assist" block, ProjectJson), so every user
//   of a project gets the same results;
// - user parameters (display options: isotherm step, bold lines, opacity; and
//   the machine-specific temperature folder) live only in QSettings.
// QSettings group "EdgeAssist" (Load / Save) holds the user's values for all
// parameters: the defaults without a project and for new projects, and the
// fallback for projects created before the parameters were stored in the project.
struct EdgeAssistSettings
{
  // Isotherm overlay (user)
  double isotherm_step = 0.5;  // degrees C
  int bold_every = 4;          // every N-th isotherm drawn bold
  double opacity = 0.6;        // 0..1
  // Field (project, except temperature_dir)
  double smoothing_sigma = 1.0;  // px (at reference width)
  double gray_t_min = 10.0;      // grey 0   -> t_min (fallback when no TXT/ASC)
  double gray_t_max = 35.0;      // grey 255 -> t_max
  QString temperature_dir;       // extra directory searched for <image>.txt / .asc (user)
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
  void Save() const;           // all parameters -> QSettings
  void SaveUserLocal() const;  // only the user parameters -> QSettings

  // Copy with every value forced into its valid range (stored settings may be
  // hand-edited or come from an older version). gray_t_min < gray_t_max holds.
  EdgeAssistSettings Clamped() const;

  // All parameters as JSON (also the QSettings key list and operator==).
  QJsonObject ToJson() const;
  // Only the project parameters (the "edge_assist" block of the project file).
  QJsonObject ProjectJson() const;
  // Reads the known keys of `json` over `base`; values of the wrong type or
  // non-finite are ignored, the result is Clamped().
  static EdgeAssistSettings FromJson(const QJsonObject& json, const EdgeAssistSettings& base);
  static EdgeAssistSettings FromJson(const QJsonObject& json);
  // `existing` with the project parameters replaced: unknown keys (written by
  // newer versions) are kept, user parameters are never stored in the project.
  QJsonObject MergeIntoProjectBlock(const QJsonObject& existing) const;

  // Effective settings of a project: project parameters from its "edge_assist"
  // block (defaults for missing keys), user parameters from `user_defaults`;
  // just `user_defaults` when the project file has no block (older projects).
  static EdgeAssistSettings ForProject(const QJsonObject& project_block,
                                       const EdgeAssistSettings& user_defaults);

  static bool IsProjectKey(const QString& key);
  // [min, max] of a numeric parameter, the range Clamped() enforces (used by the
  // settings dialog); {0, 0} for unknown keys.
  static std::pair<double, double> Range(const char* key);

  bool operator==(const EdgeAssistSettings& other) const;
  bool operator!=(const EdgeAssistSettings& other) const { return !(*this == other); }

  // Factor applied to pixel-valued parameters for an image of the given width.
  double PixelScale(int image_width) const;

 private:
  void SaveKeys(bool user_local_only) const;
};

// Where the result of the settings dialog is stored (PlanEdgeAssistStorage).
struct EdgeAssistStoragePlan
{
  bool write_project = false;     // store project_block in the project file
  QJsonObject project_block;      // the new "edge_assist" block (when write_project)
  bool save_all_to_user = false;  // Save(): every parameter becomes the user's default
  bool save_user_local = false;   // SaveUserLocal(): only the user parameters
};
// Without a project the dialog edits the user's defaults (all parameters). With
// a project the project block is written only when a project parameter differs
// from `original` (what the dialog was opened with), so confirming an older
// project's dialog without changes leaves its shared project file untouched;
// the user parameters always go to QSettings, all parameters with
// `save_as_defaults`.
EdgeAssistStoragePlan PlanEdgeAssistStorage(const EdgeAssistSettings& original,
                                            const EdgeAssistSettings& edited, bool in_project,
                                            const QJsonObject& project_block,
                                            bool save_as_defaults);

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
