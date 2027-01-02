#ifndef GRADIENTEDIT_H
#define GRADIENTEDIT_H

#include <QWidget>

#include <vector>

#include "thermalpalette.h"

// A colour gradient with its stops as handles under it: drag a handle to move it, double-click the
// bar to add one, double-click a handle to choose its colour, Delete removes the selected one.
class GradientEdit : public QWidget
{
  Q_OBJECT

 public:
  explicit GradientEdit(QWidget* parent = nullptr);

  // Stops at positions 0..1, at least 2, strictly increasing. Does not emit Changed().
  void SetStops(const std::vector<thermalpalette::Stop>& stops);
  const std::vector<thermalpalette::Stop>& Stops() const { return stops_; }
  int Selected() const { return selected_; }

  void Select(int index);
  // Moves the selected stop, but not past its neighbours.
  void MoveSelected(double at);
  void SetSelectedColor(QRgb color);
  // Adds a stop in the colour the gradient has there, and selects it.
  void AddStop(double at);
  // Adds a stop in the middle between the selected one and the next.
  void AddStopAfterSelected();
  bool CanRemove() const { return stops_.size() > 2; }
  void RemoveSelected();
  void Reverse();

  QSize sizeHint() const override;
  QSize minimumSizeHint() const override { return {120, sizeHint().height()}; }

 signals:
  void Changed();
  void SelectionChanged();
  void ColorRequested();  // for the selected stop

 protected:
  void paintEvent(QPaintEvent* event) override;
  void mousePressEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void mouseReleaseEvent(QMouseEvent* event) override;
  void mouseDoubleClickEvent(QMouseEvent* event) override;
  void keyPressEvent(QKeyEvent* event) override;

 private:
  QRect BarRect() const;
  double PositionAt(int x) const;
  int HandleX(double at) const;
  int HandleAt(const QPoint& pos) const;  // -1 = none

  std::vector<thermalpalette::Stop> stops_;
  int selected_ = 0;
  bool dragging_ = false;
};

#endif  // GRADIENTEDIT_H
