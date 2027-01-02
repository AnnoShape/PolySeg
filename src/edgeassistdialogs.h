#ifndef EDGEASSISTDIALOGS_H
#define EDGEASSISTDIALOGS_H

#include <edgefit/temperature_stats.h>
#include <segcore/types.h>

#include <QDialog>
#include <QImage>

#include <functional>
#include <optional>
#include <vector>

#include "edgeassist.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QRadioButton;
class QSpinBox;

class EdgeAssistSettingsDialog : public QDialog
{
  Q_OBJECT

 public:
  // storage_note: where the settings are stored (shown at the top), may be empty.
  // offer_save_as_defaults: show "Also save as my defaults" (when a project is open).
  EdgeAssistSettingsDialog(const EdgeAssistSettings& settings, int image_width,
                           QWidget* parent = nullptr, const QString& storage_note = QString(),
                           bool offer_save_as_defaults = false);
  EdgeAssistSettings GetSettings() const;
  // True when the user asked to store the settings as their defaults as well.
  bool SaveAsUserDefaults() const;

 signals:
  // Apply pressed: the owner previews the settings; it restores its own copy if
  // the dialog is cancelled afterwards.
  void Applied(const EdgeAssistSettings& settings);

 private:
  void SetValues(const EdgeAssistSettings& s);
  void OrderGrayRange();
  void UpdateEffectiveLabel();
  void UpdateFolderWarning();
  // Enables the Canny parameters that apply to the chosen algorithm and threshold mode
  void UpdateEdgeControls();
  // Smallest gap kept between the grey 0 and grey 255 temperatures
  static constexpr double MIN_GRAY_SPAN = 0.5;

  int image_width_;
  bool offer_save_as_defaults_;
  QDoubleSpinBox* isotherm_step_;
  QSpinBox* bold_every_;
  QDoubleSpinBox* opacity_;
  QDoubleSpinBox* sigma_;
  QDoubleSpinBox* gray_t_min_;
  QDoubleSpinBox* gray_t_max_;
  QLineEdit* temperature_dir_;
  QLabel* folder_warning_;
  QDoubleSpinBox* snap_radius_;
  QDoubleSpinBox* lw_epsilon_;
  QDoubleSpinBox* lw_length_;
  QDoubleSpinBox* lw_margin_;
  QDoubleSpinBox* simplify_tol_;
  QDoubleSpinBox* fit_offset_;
  QCheckBox* scale_with_image_;
  QSpinBox* reference_width_;
  QDoubleSpinBox* stats_ring_gap_;
  QDoubleSpinBox* stats_ring_width_;
  QCheckBox* export_stats_csv_;
  QComboBox* edge_algorithm_;
  QDoubleSpinBox* wand_offset_;
  QDoubleSpinBox* canny_sigma_;
  QCheckBox* canny_auto_;
  QDoubleSpinBox* canny_low_;
  QDoubleSpinBox* canny_high_;
  QCheckBox* edges_on_temperature_;
  QCheckBox* save_as_defaults_;
  QLabel* effective_;
};

// Before/after preview for "Fit polygon to edges". The caller supplies a
// function that recomputes the proposal (e.g. when "snap vertices" is toggled).
class EdgeFitPreviewDialog : public QDialog
{
  Q_OBJECT

 public:
  using Polygons = std::vector<std::vector<segcore::Point2D>>;
  using RecomputeFn = std::function<Polygons(bool snap_vertices)>;
  using SimplifyFn = std::function<Polygons(double tolerance)>;
  // Renders the isotherms of an image region at the given zoom (region top-left at 0, 0).
  using IsothermFn = std::function<QImage(const QRect& roi, float scale)>;

  // initial_after is the proposal already computed by the caller (snap off), so
  // opening the dialog does not run the fit a second time.
  EdgeFitPreviewDialog(const QImage& image, IsothermFn isotherms, const Polygons& before,
                       const Polygons& initial_after, RecomputeFn recompute,
                       const QString& target_file, QWidget* parent = nullptr);
  // Preview of a simplification: a slider for the tolerance takes the place of the fit options.
  EdgeFitPreviewDialog(const QImage& image, const Polygons& before, SimplifyFn simplify,
                       double tolerance, const QString& target_file, QWidget* parent = nullptr);
  const Polygons& GetAfter() const { return after_; }

 private:
  void Recompute();
  void UpdateStats();
  void Render();
  // Largest preview size; larger regions are shown scaled down
  static constexpr int MAX_VIEW_WIDTH = 900;
  static constexpr int MAX_VIEW_HEIGHT = 650;

  QImage image_;
  IsothermFn isotherm_fn_;
  QImage isotherms_;
  Polygons before_;
  Polygons after_;
  RecomputeFn recompute_;
  QRect roi_;
  double zoom_ = 1.0;  // integer >= 1 for small regions, below 1 for large ones

  QLabel* view_;
  QLabel* stats_;
  QRadioButton* show_before_;
  QRadioButton* show_after_;
  QRadioButton* show_both_;
  QCheckBox* show_isotherms_;
  QCheckBox* snap_vertices_;
};

// What the temperature statistics dialog shows besides the rows.
struct TemperatureStatsView
{
  bool real_temperatures = false;  // false: grey-level fallback, values are not degrees C
  // Unit of the values of a numeric TIFF (may be empty); std::nullopt for temperatures
  std::optional<QString> pixel_value_unit;
  QString source;                  // EdgeAssist::FieldSourceDescription()
  QString fallback_reason;         // EdgeAssist::FallbackReason()
  QString ring;                    // EdgeAssist::StatsRingDescription()
  int selected_row = -1;           // row to highlight (-1 = none)
  QString csv;                     // EdgeAssist::StatsCsv(rows)
  QString csv_path;                // suggested file name for Save CSV
};

// Per-polygon temperature statistics of the current image (T_min, T_max,
// T_mean, std inside the polygon, background ring mean and delta-T), with
// export of the same table as CSV.
class TemperatureStatsDialog : public QDialog
{
  Q_OBJECT

 public:
  TemperatureStatsDialog(const std::vector<edgefit::TemperatureStatsRow>& rows,
                         const TemperatureStatsView& view, QWidget* parent = nullptr);

 private:
  void SaveCsv();

  QString csv_;
  QString csv_path_;
};

#endif  // EDGEASSISTDIALOGS_H
