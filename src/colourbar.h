#ifndef COLOURBAR_H
#define COLOURBAR_H

#include <QString>
#include <QWidget>

#include <vector>

#include "thermalpalette.h"

// The scale of the colours under a data image: the gradient with the values below it.
class ColourBar : public QWidget
{
  Q_OBJECT

 public:
  explicit ColourBar(QWidget* parent = nullptr);

  // `range` is ignored by an absolute palette, which has its own temperatures.
  void ShowScale(const thermalpalette::Palette& palette, const thermalpalette::Range& range,
                 const QString& unit);

  // First and last value of the scale.
  const thermalpalette::Range& Scale() const { return scale_; }
  // Round values inside `scale`, at most about `count` of them.
  static std::vector<double> Ticks(const thermalpalette::Range& scale, int count);

  QSize sizeHint() const override;
  QSize minimumSizeHint() const override;

 protected:
  void paintEvent(QPaintEvent* event) override;

 private:
  thermalpalette::Palette palette_;
  thermalpalette::Range scale_;
  QString unit_;
};

#endif  // COLOURBAR_H
