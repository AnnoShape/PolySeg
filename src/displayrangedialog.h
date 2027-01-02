#ifndef DISPLAYRANGEDIALOG_H
#define DISPLAYRANGEDIALOG_H

#include <QDialog>

#include "displaypalette.h"

class QDialogButtonBox;
class QDoubleSpinBox;
class QRadioButton;

// View > Colours > Range...: the values between which the colours are spread.
class DisplayRangeDialog : public QDialog
{
  Q_OBJECT

 public:
  // `shown` is the range in use, offered as From and To; `note` is shown when not empty.
  DisplayRangeDialog(const displaypalette::RangeChoice& choice, const thermalpalette::Range& shown,
                     const QString& unit, const QString& note, QWidget* parent = nullptr);

  displaypalette::RangeChoice Choice() const;

 signals:
  void Changed();  // at once, for a preview; only with a usable choice

 private:
  bool Valid() const;
  void OnEdited();

  QRadioButton* project_;
  QRadioButton* automatic_;
  QRadioButton* fixed_;
  QDoubleSpinBox* from_;
  QDoubleSpinBox* to_;
  QDialogButtonBox* buttons_;
};

#endif  // DISPLAYRANGEDIALOG_H
