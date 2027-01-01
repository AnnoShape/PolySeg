#include "edgelevelbar.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QSignalBlocker>
#include <QSlider>
#include <QToolButton>

#include <algorithm>
#include <cmath>

namespace
{

constexpr double kLowestThreshold = 0.01;  // lower bound of EdgeAssistSettings::canny_high
constexpr int kSettleMs = 400;

}  // namespace

EdgeLevelBar::EdgeLevelBar(QWidget* parent)
    : QWidget(parent), slider_(new QSlider(Qt::Horizontal, this)), automatic_(new QToolButton(this))
{
  setObjectName("edge_level_bar");
  slider_->setObjectName("edge_level_slider");
  slider_->setRange(0, kMaxLevel);
  slider_->setPageStep(10);
  slider_->setFixedWidth(140);
  // The keys of the canvas keep working after a move of the slider
  slider_->setFocusPolicy(Qt::NoFocus);
  automatic_->setObjectName("edge_level_automatic");
  automatic_->setText("Auto");
  automatic_->setCheckable(true);
  automatic_->setAutoRaise(true);
  automatic_->setFocusPolicy(Qt::NoFocus);
  automatic_->setToolTip("Level from the image itself (Otsu threshold of the gradients)");

  auto* layout = new QHBoxLayout(this);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->addWidget(new QLabel("Edges: fewer", this));
  layout->addWidget(slider_);
  layout->addWidget(new QLabel("more", this));
  layout->addWidget(automatic_);
  // The status bar would spread the parts over the free width
  setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);

  settle_timer_.setSingleShot(true);
  settle_timer_.setInterval(kSettleMs);
  connect(&settle_timer_, &QTimer::timeout, this, &EdgeLevelBar::Settled);
  connect(slider_, &QSlider::valueChanged, this,
          [this](int level)
          {
            automatic_->setChecked(false);
            emit ThresholdPicked(ThresholdForLevel(level));
            settle_timer_.start();
          });
  // clicked, not toggled: a second click leaves it on
  connect(automatic_, &QToolButton::clicked, this,
          [this]()
          {
            automatic_->setChecked(true);
            settle_timer_.stop();
            emit AutomaticPicked();
            emit Settled();
          });
}

void EdgeLevelBar::ShowThreshold(double high, bool automatic, bool available)
{
  const QSignalBlocker block(slider_);
  // The level being dragged has a rounded threshold: do not move the handle away from the mouse
  if (!slider_->isSliderDown())
    slider_->setValue(LevelForThreshold(high));
  automatic_->setChecked(automatic);
  setEnabled(available);
  slider_->setToolTip(
      available ? "Left: only strong edges. Right: weak ones too.\nSets what Show Edges and Edge "
                  "Map Only display and what Snap to Shown Edges moves points to."
                : "The Laplacian of Gaussian has no level. Choose Canny in Selection Assistant "
                  "Settings.");
}

double EdgeLevelBar::ThresholdForLevel(int level)
{
  const double part = static_cast<double>(std::clamp(level, 0, kMaxLevel)) / kMaxLevel;
  return std::pow(kLowestThreshold, part);
}

int EdgeLevelBar::LevelForThreshold(double high)
{
  const double bounded = std::clamp(high, kLowestThreshold, 1.0);
  return static_cast<int>(std::lround(kMaxLevel * std::log(bounded) / std::log(kLowestThreshold)));
}
