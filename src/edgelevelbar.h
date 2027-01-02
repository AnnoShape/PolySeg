#ifndef EDGELEVELBAR_H
#define EDGELEVELBAR_H

#include <QTimer>
#include <QWidget>

class QSlider;
class QToolButton;

// How many edges the edge map shows: a slider over the strong Canny threshold, for the status bar.
class EdgeLevelBar : public QWidget
{
  Q_OBJECT

 public:
  explicit EdgeLevelBar(QWidget* parent = nullptr);

  // Shows a threshold (fraction of the strongest gradient) without reporting it. `available` is
  // false for a detector without thresholds.
  void ShowThreshold(double high, bool automatic, bool available);

  static constexpr int kMaxLevel = 100;
  // Level 0 keeps only the strongest edge, kMaxLevel nearly all; equal steps change the threshold
  // by equal factors, because most gradients of an image are weak.
  static double ThresholdForLevel(int level);
  static int LevelForThreshold(double high);

 signals:
  void ThresholdPicked(double high);  // at once, while the slider moves
  void AutomaticPicked();
  void Settled();  // the slider was released or has not moved for a moment

 private:
  QSlider* slider_;
  QToolButton* automatic_;
  QTimer settle_timer_;
};

#endif  // EDGELEVELBAR_H
