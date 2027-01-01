#ifndef INTERPOLATIONDIALOG_H
#define INTERPOLATIONDIALOG_H

#include <QDialog>

#include "labelinterpolation.h"

class QCheckBox;
class QLabel;
class QPushButton;
class QSpinBox;

// Edit > Interpolate Between Images: the range of images and what the interpolation will do there.
class InterpolationDialog : public QDialog
{
  Q_OBJECT

 public:
  explicit InterpolationDialog(labelinterpolation::Request request, QWidget* parent = nullptr);

  // The request with the chosen range and options.
  const labelinterpolation::Request& GetRequest() const { return request_; }

 private:
  void UpdateSummary();

  labelinterpolation::Request request_;
  QSpinBox* first_;
  QSpinBox* last_;
  QLabel* first_name_;
  QLabel* last_name_;
  QCheckBox* replace_;
  QLabel* summary_;
  QPushButton* create_button_;
};

// "40 images get 80 polygons ..." of a preview or of a finished run.
QString DescribeInterpolation(const labelinterpolation::Result& result, bool finished);

#endif  // INTERPOLATIONDIALOG_H
