#ifndef EDGEASSIST_H
#define EDGEASSIST_H

#include <edgefit/edge_field.h>
#include <edgefit/isolines.h>
#include <edgefit/livewire.h>
#include <edgefit/temperature_stats.h>
#include <segcore/segment.h>
#include <segcore/types.h>

#include <QImage>
#include <QJsonObject>
#include <QPoint>
#include <QPointF>
#include <QRect>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QVector>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "pixelvalues.h"

// User-tunable parameters of the edge-assist tools (isotherms, gradient snap,
// livewire, polygon fitting, temperature statistics). The owner loads them and passes them in, so
// EdgeAssist itself never touches QSettings or the project file.
// Two scopes (see the field table in edgeassist.cpp):
// - project parameters (everything that changes Fit / statistics results) are stored in the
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
  // px, Douglas-Peucker. A path of pixels is a staircase: at 0.5 most steps stay as points, at 1
  // a third to a seventh of them, with nearly the same deviation from the edge.
  double simplify_tolerance = 1.0;
  // Fit existing polygon
  double fit_max_offset = 6.0;  // px
  // Pixel parameter scaling
  bool scale_with_image = true;
  int reference_width = 320;  // pixel parameters are given for this image width
  // Temperature statistics: background ring around each polygon (pixel values,
  // scaled like the other pixel parameters). The inside statistics include the
  // boundary pixels of the polygon.
  double stats_ring_gap = 2.0;    // px left out next to the polygon (blurred edge)
  double stats_ring_width = 5.0;  // px
  // Write <label>.stats.csv next to each label file saved by auto-save, only
  // with real temperatures (not grey levels). The CSV is a snapshot from the
  // last save of that image; labels written by plugins / batch jobs get none.
  bool export_stats_csv = false;
  // Edge detector of Show Edges, Snap to Shown Edges and Edge Map Only (project: it moves snapped
  // points). Canny thresholds are fractions of the strongest gradient of the image.
  static constexpr int kEdgeLoG = 0;    // Laplacian of Gaussian with an Otsu threshold
  static constexpr int kEdgeCanny = 1;  // Canny (edgefit::Canny)
  int edge_algorithm = kEdgeCanny;
  double canny_sigma = 1.4;  // px, Gaussian blur before the gradient (0 = none)
  bool canny_auto_thresholds = true;
  double canny_low = 0.1;  // used when not automatic; never above canny_high
  double canny_high = 0.3;
  // Canny on the temperature matrix when the image has a temperature file, else on grey levels
  bool edges_on_temperature = true;
  // Value Wand: the threshold is that of Otsu's method plus this, in the unit of the values
  double wand_offset = 0.0;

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

// Lifecycle of the optional <label>.stats.csv, an app-owned file next to the label file.
enum class StatsCsvAction
{
  kKeep,    // leave the file alone (the label write failed)
  kWrite,   // (re)write it
  kRemove,  // delete it if present
};
// Decision after an auto-save of the labels: remove the CSV when the labels are
// empty, when the export is off, or without real temperatures (grey levels);
// write it only after a successful label write.
StatsCsvAction DecideStatsCsvAction(bool label_write_ok, bool has_labels, bool export_enabled,
                                    bool real_temperatures);
// Carries out `action` on the app-owned CSV at `path`. `make_csv` is called only
// for kWrite, so no statistics are computed otherwise; std::nullopt from it
// leaves the file alone. Returns false (and sets *error) when the CSV could not
// be computed, written or removed.
bool ApplyStatsCsvAction(const QString& path, StatsCsvAction action,
                         const std::function<std::optional<QString>()>& make_csv,
                         QString* error = nullptr);

class EdgeAssist
{
 public:
  // Everything BuildField() needs, copied on the GUI thread so the build can run in a worker.
  struct FieldInputs
  {
    uint64_t generation = 0;
    uint64_t temperature_generation = 0;
    QImage gray;
    // False for a colour image (IsGreyImage): its grey levels are not used as temperatures
    bool grey_image = true;
    QString source_path;
    std::optional<QPoint> crop_offset;
    std::shared_ptr<const PixelValues> pixel_values;
    EdgeAssistSettings settings;
    float sigma = 0.0f;
  };
  // Result of BuildField(), handed back to AdoptField() on the GUI thread.
  struct FieldResult
  {
    uint64_t generation = 0;
    uint64_t temperature_generation = 0;
    std::vector<float> temperature;  // raw (unsmoothed) field, degrees C
    bool uses_temperature_file = false;
    QString temperature_path;
    // Why the grey-level fallback is used, or why there is no temperature data (colour image
    // without a file); empty with a file
    QString fallback_reason;
    edgefit::EdgeField field;
  };

  void SetSettings(const EdgeAssistSettings& settings);
  const EdgeAssistSettings& Settings() const { return settings_; }

  // New image: grey pixels (for fallback) + the image path used to look up a
  // temperature file. Without a temperature file only a grey image (IsGreyImage) falls back to
  // its grey levels: in a colour (palette) image luminance does not follow the temperature, so
  // a colour image without a file has no temperature data and no edge field. crop_offset: offset of
  // the image inside the temperature matrix when the project crops imported images; nullopt = no
  // cropping, so a matrix of a different size is rejected instead of being cut at (0, 0).
  // pixel_values: the numbers of a numeric TIFF, of the size of the image. They take the place
  // of the temperatures everywhere below, and no temperature file is looked up.
  void SetImage(const QImage& image, const QString& source_path,
                std::optional<QPoint> crop_offset = std::nullopt,
                std::shared_ptr<const PixelValues> pixel_values = nullptr);

  bool HasImage() const { return !gray_.isNull(); }
  // Whether the current image is greyscale (true without an image).
  bool IsGreyImage() const { return grey_image_; }
  // Builds the smoothed field lazily; returns false if no image is loaded. With on-demand
  // building off, it never builds: it reports whether a field (possibly one built for older
  // settings of the same image) is available, and the owner builds it with BuildField().
  bool EnsureField();

  // On by default. The canvas turns it off and builds the field in a worker, so that a large
  // image does not freeze the GUI thread.
  void SetBuildFieldOnDemand(bool on) { build_on_demand_ = on; }
  // Bumped by every change of the image or of a setting the field depends on.
  uint64_t Generation() const { return generation_; }
  // True when the field matches the current image and settings.
  bool FieldCurrent() const { return HasImage() && field_generation_ == generation_; }
  FieldInputs CurrentFieldInputs() const;
  // Pure and thread-safe: loads the temperature matrix (or maps grey levels) and smooths it.
  static FieldResult BuildField(const FieldInputs& inputs);
  // Takes a built field if it belongs to the current generation; a result for an older image
  // or older settings is dropped and false returned.
  bool AdoptField(FieldResult result);
  const edgefit::EdgeField& Field() const { return field_; }
  bool UsesTemperatureFile() const { return uses_temperature_file_; }
  QString TemperatureFilePath() const { return temperature_path_; }
  QString FieldSourceDescription() const;
  // The numbers of a numeric TIFF; nullptr for every other image.
  const PixelValues* ImagePixelValues() const { return pixel_values_.get(); }
  // Distance between isolines: the isotherm step, or the step of the pixel values.
  double IsolineStep() const;
  // Temperature of the pixel containing image position p (pixel-edge convention), if inside.
  // With pixel values: the value, nothing for a NoData pixel; needs no edge field.
  std::optional<float> TemperatureAt(const QPointF& p);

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
  edgefit::RingParams StatsRing() const;
  // True when the image has a readable temperature file, loading it if needed. Grey levels are
  // not enough.
  bool HasTemperatureFile() { return EnsureTemperature() && uses_temperature_file_; }
  // Changes whenever the temperatures of the image may have changed.
  uint64_t TemperatureGeneration() const { return temperature_generation_; }

  // Snap, LiveWire and FitPolygon take and return image coordinates in the pixel-edge convention
  // (see segcore::Point2D). The edge field holds one sample per pixel at the pixel centre, so
  // positions are shifted by half a pixel on the way to and from edgefit: found edges lie on
  // pixel centres (i + 0.5), while positions that edgefit returns unchanged keep their exact
  // input value.
  QPointF Snap(const QPointF& p, std::optional<QPointF> normal);
  // Livewire path from a to b, simplified; includes both endpoints (exactly a and b).
  // The search corridor is at least `min_margin_share` of the distance wide to each side: 0.3
  // holds the arc of a quarter of a circle.
  QVector<QPointF> LiveWire(const QPointF& a, const QPointF& b, double min_margin_share = 0.0);
  std::vector<segcore::Point2D> FitPolygon(const std::vector<segcore::Point2D>& polygon,
                                           bool snap_vertices);

  // Where the temperatures come from. kGreyLevels: no usable temperature file
  // (see FallbackReason()), values are derived from grey levels and are not
  // real temperatures.
  enum class TemperatureSource
  {
    kNone,  // no image, or a colour image without a temperature file
    kFile,  // also the pixel values of a numeric TIFF
    kGreyLevels,
  };
  // Loads the temperature data if needed.
  TemperatureSource Source();
  // Raw temperature matrix (image size, degrees C) when it comes from a temperature file;
  // nullptr with the grey-level fallback or without data. Loads the data if needed; use the
  // pointer at once (a new image, settings change or adopted field replaces the data).
  const std::vector<float>* FileTemperatures();
  // The same matrix, also with the values of the grey-level fallback; nullptr without data.
  const std::vector<float>* RawValues() { return EnsureTemperature() ? &temperature_ : nullptr; }
  // Why the grey-level fallback is used, or why there is no temperature data
  // (empty with a temperature file or before the temperature data is loaded).
  QString FallbackReason() const { return fallback_reason_; }

  // Temperature statistics of each polygon (inside it and in its background
  // ring; the other polygons are left out of the ring), computed on the raw
  // (unsmoothed) temperature data. Segments with fewer than 3 points are
  // skipped like in the label file, so polygon_index is the label line index.
  // Empty without polygons; std::nullopt (logged) when the statistics cannot be
  // computed: no image loaded, or no temperature data matching the image.
  // class_names[class_id] names the classes (missing entries stay empty).
  std::optional<std::vector<edgefit::TemperatureStatsRow>> PolygonStats(
      const std::vector<segcore::Segment>& segments, const QStringList& class_names = {});
  // CSV export of rows from PolygonStats() for the current image.
  QString StatsCsv(const std::vector<edgefit::TemperatureStatsRow>& rows);
  // Human-readable description of the effective background ring.
  QString StatsRingDescription() const;
  // Index of the row of segment `id` in `rows`, or -1.
  static int RowOfSegment(const std::vector<edgefit::TemperatureStatsRow>& rows,
                          segcore::SegmentId id);
  // <dir>/<base>.stats.csv for the label file <dir>/<base>.txt: the file owned
  // by the auto-save export, which also deletes it (see DecideStatsCsvAction).
  static QString StatsCsvPathForLabel(const QString& label_path);
  // <dir>/<base>.temperature_stats.csv, or .value_stats.csv for pixel values: suggested name for
  // a manual export, so that a file saved by hand is never the one the auto-save export removes.
  static QString ManualStatsCsvPath(const QString& path, bool pixel_values = false);
  // Writes the CSV atomically (atomicfile.h); on failure returns false and sets *error.
  static bool WriteStatsCsv(const QString& path, const QString& csv, QString* error = nullptr);

  // Candidate temperature files for an image path (first existing one is used).
  // Files next to the image and in ../thermal, ../temperature win over extra_dir,
  // so a shared extra directory cannot shadow the project's own matrix.
  static QStringList TemperatureFileCandidates(const QString& image_path,
                                               const QString& extra_dir);

 private:
  // Pure: fills the temperature fields of *out (matrix or grey fallback, with the reason).
  static void LoadTemperature(const FieldInputs& inputs, FieldResult* out);
  void AdoptTemperature(FieldResult* result);
  // Loads only the raw temperature data (no field) for the current image and settings.
  bool EnsureTemperature();
  bool EnsureIsolines();
  QImage DrawIsolines(const QRect& roi, float scale) const;
  edgefit::LiveWireParams LiveWireParams() const;

  EdgeAssistSettings settings_;
  QImage gray_;
  bool grey_image_ = true;
  QString source_path_;
  std::optional<QPoint> crop_offset_;
  std::shared_ptr<const PixelValues> pixel_values_;

  bool build_on_demand_ = true;
  uint64_t generation_ = 0;
  uint64_t field_generation_ = 0;
  // Bumped by a new image or a change of temperature_dir / grey mapping
  uint64_t temperature_generation_ = 0;
  uint64_t temperature_loaded_generation_ = 0;
  bool uses_temperature_file_ = false;
  QString temperature_path_;
  QString fallback_reason_;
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
