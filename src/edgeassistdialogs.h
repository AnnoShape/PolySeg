#ifndef EDGEASSISTDIALOGS_H
#define EDGEASSISTDIALOGS_H

#include <QDialog>

#include "edgeassist.h"

class QCheckBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QSpinBox;

class EdgeAssistSettingsDialog : public QDialog
{
  Q_OBJECT

 public:
  EdgeAssistSettingsDialog(const EdgeAssistSettings& settings, int image_width,
                           QWidget* parent = nullptr);
  EdgeAssistSettings GetSettings() const;

 signals:
  // Apply pressed: the owner previews the settings; it restores its own copy if
  // the dialog is cancelled afterwards.
  void Applied(const EdgeAssistSettings& settings);

 private:
  void UpdateEffectiveLabel();
  void UpdateFolderWarning();
  // Smallest gap kept between the grey 0 and grey 255 temperatures
  static constexpr double MIN_GRAY_SPAN = 0.5;

  int image_width_;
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
  QLabel* effective_;
};

#endif  // EDGEASSISTDIALOGS_H
