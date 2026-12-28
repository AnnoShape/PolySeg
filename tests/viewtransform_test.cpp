#include <gtest/gtest.h>

#include <cmath>
#include <limits>

#include "viewtransform.h"

TEST(ViewTransformTest, DefaultScaleIsIdentity)
{
  ViewTransform t;
  EXPECT_DOUBLE_EQ(t.Scale(), 1.0);
  EXPECT_EQ(t.ViewToImage(QPointF(17, 42)), QPoint(17, 42));
  EXPECT_EQ(t.ImageToView(QPoint(17, 42)), QPointF(17, 42));
}

TEST(ViewTransformTest, SetScaleClampsToRange)
{
  ViewTransform t;
  EXPECT_TRUE(t.SetScale(100.0));
  EXPECT_DOUBLE_EQ(t.Scale(), ViewTransform::MAX_SCALE);
  EXPECT_TRUE(t.SetScale(0.001));
  EXPECT_DOUBLE_EQ(t.Scale(), ViewTransform::MIN_SCALE);
  EXPECT_FALSE(t.SetScale(0.0001));
  EXPECT_TRUE(t.SetScale(std::numeric_limits<double>::quiet_NaN()));
  EXPECT_DOUBLE_EQ(t.Scale(), 1.0);
}

TEST(ViewTransformTest, ImageToViewScalesTopLeftCorner)
{
  ViewTransform t;
  t.SetScale(2.5);
  EXPECT_EQ(t.ImageToView(QPoint(4, 10)), QPointF(10.0, 25.0));
  EXPECT_EQ(t.ImageToView(QPointF(0.5, 1.0)), QPointF(1.25, 2.5));
}

TEST(ViewTransformTest, ViewToImageRoundsToNearestPoint)
{
  ViewTransform t;
  t.SetScale(4.0);
  EXPECT_EQ(t.ViewToImage(QPointF(8.0, 8.0)), QPoint(2, 2));
  EXPECT_EQ(t.ViewToImage(QPointF(9.9, 10.0)), QPoint(2, 3));  // 2.475 -> 2, 2.5 -> 3
  EXPECT_EQ(t.ViewToImage(QPointF(5.0, 7.0)), QPoint(1, 2));
}

TEST(ViewTransformTest, RoundTripIsExactForScalesAboveOne)
{
  // Regression guard against coordinate drift: a vertex that is clicked or dragged in place
  // must land on the same image point at any non-integer zoom.
  ViewTransform t;
  for (double scale = 1.0; scale <= ViewTransform::MAX_SCALE; scale *= ViewTransform::ZOOM_STEP)
  {
    t.SetScale(scale);
    for (int x = 0; x < 400; x += 7)
    {
      const QPoint p(x, 399 - x);
      // The widget delivers integer mouse positions; the drawn vertex is at the rounded position
      const QPointF view = t.ImageToView(p);
      const QPoint mouse(qRound(view.x()), qRound(view.y()));
      EXPECT_EQ(t.ViewToImage(mouse), p) << "scale " << scale << " x " << x;
    }
  }
}

TEST(ViewTransformTest, RoundTripStaysWithinHalfImagePixelBelowOne)
{
  ViewTransform t;
  for (double scale = ViewTransform::MIN_SCALE; scale < 1.0; scale *= ViewTransform::ZOOM_STEP)
  {
    t.SetScale(scale);
    // At zoom-out several image points share a view pixel: the error is bounded by the size
    // of half a view pixel in image units.
    const double bound = 0.5 / scale + 0.5;
    for (int x = 0; x < 1000; x += 13)
    {
      const QPointF view = t.ImageToView(QPoint(x, x));
      const QPoint mouse(qRound(view.x()), qRound(view.y()));
      EXPECT_LE(std::abs(t.ViewToImage(mouse).x() - x), bound) << "scale " << scale;
    }
  }
}

TEST(ViewTransformTest, ViewToImageDistanceDividesByScale)
{
  ViewTransform t;
  t.SetScale(4.0);
  EXPECT_DOUBLE_EQ(t.ViewToImageDistance(8.0), 2.0);
  t.SetScale(0.5);
  EXPECT_DOUBLE_EQ(t.ViewToImageDistance(8.0), 16.0);
}

TEST(ViewTransformTest, ViewSizeCoversWholeImage)
{
  ViewTransform t;
  t.SetScale(1.25);
  EXPECT_EQ(t.ViewSize(QSize(320, 240)), QSize(400, 300));
  t.SetScale(1.3);
  EXPECT_EQ(t.ViewSize(QSize(101, 7)), QSize(132, 10));  // 131.3 -> 132, 9.1 -> 10
  t.SetScale(0.1);
  EXPECT_EQ(t.ViewSize(QSize(320, 240)), QSize(32, 24));
  EXPECT_EQ(t.ImageRectInView(QSize(320, 240)), QRectF(0, 0, 32, 24));
}

TEST(ViewTransformTest, ScaleForWheelUsesSmoothFactor)
{
  EXPECT_DOUBLE_EQ(ViewTransform::ScaleForWheel(1.0, 120), 1.25);
  EXPECT_DOUBLE_EQ(ViewTransform::ScaleForWheel(1.25, -120), 1.0);
  EXPECT_NEAR(ViewTransform::ScaleForWheel(1.0, 60), std::sqrt(1.25), 1e-12);
  EXPECT_DOUBLE_EQ(ViewTransform::ScaleForWheel(30.0, 1200), ViewTransform::MAX_SCALE);
  EXPECT_DOUBLE_EQ(ViewTransform::ScaleForWheel(0.11, -1200), ViewTransform::MIN_SCALE);
}

TEST(ViewTransformTest, FitScaleUsesLimitingAxis)
{
  EXPECT_DOUBLE_EQ(ViewTransform::FitScale(QSize(320, 240), QSize(640, 960)), 2.0);
  EXPECT_DOUBLE_EQ(ViewTransform::FitScale(QSize(4000, 1000), QSize(800, 800)), 0.2);
  EXPECT_DOUBLE_EQ(ViewTransform::FitScale(QSize(10, 10), QSize(1000, 1000)),
                   ViewTransform::MAX_SCALE);
  EXPECT_DOUBLE_EQ(ViewTransform::FitScale(QSize(100000, 10), QSize(100, 100)),
                   ViewTransform::MIN_SCALE);
  EXPECT_DOUBLE_EQ(ViewTransform::FitScale(QSize(), QSize(100, 100)), 1.0);
}

TEST(ViewTransformTest, RescaleViewPointKeepsImagePointUnderCursor)
{
  ViewTransform t;
  t.SetScale(2.0);
  const QPointF cursor(130.0, 70.0);
  const QPointF image_point = cursor / t.Scale();
  const double new_scale = ViewTransform::ScaleForWheel(t.Scale(), 120);
  const QPointF moved = ViewTransform::RescaleViewPoint(cursor, t.Scale(), new_scale);
  t.SetScale(new_scale);
  EXPECT_NEAR(moved.x(), t.ImageToView(image_point).x(), 1e-9);
  EXPECT_NEAR(moved.y(), t.ImageToView(image_point).y(), 1e-9);
}

TEST(ViewTransformTest, ViewSizeIgnoresFloatingPointExcess)
{
  // 10 * 1.1 and 20 * 1.1 are slightly above 11 and 22 in binary floating point
  ViewTransform t;
  t.SetScale(1.1);
  EXPECT_EQ(t.ViewSize(QSize(10, 20)), QSize(11, 22));
}

TEST(ViewTransformTest, ViewToImageRoundsNegativeHalfAwayFromZero)
{
  ViewTransform t;
  t.SetScale(4.0);
  // -10 / 4 = -2.5 rounds to -3; -9.9 / 4 = -2.475 rounds to -2
  EXPECT_EQ(t.ViewToImage(QPointF(-10.0, -9.9)), QPoint(-3, -2));
}

TEST(ViewTransformTest, RescaleViewPointWithZeroOldScaleKeepsPoint)
{
  const QPointF p(12.5, -7.0);
  EXPECT_EQ(ViewTransform::RescaleViewPoint(p, 0.0, 2.0), p);
  EXPECT_EQ(ViewTransform::RescaleViewPoint(p, -1.0, 2.0), p);
}

TEST(ViewTransformTest, FitScaleWithEmptyAvailableSizeIsOne)
{
  EXPECT_DOUBLE_EQ(ViewTransform::FitScale(QSize(100, 50), QSize()), 1.0);
  EXPECT_DOUBLE_EQ(ViewTransform::FitScale(QSize(100, 50), QSize(0, 200)), 1.0);
}

TEST(ViewTransformTest, ViewToImageFIsExactInverse)
{
  // Continuous image coordinates (pixel-edge convention): no rounding to whole pixels
  ViewTransform t;
  t.SetScale(4.0);
  EXPECT_EQ(t.ViewToImageF(QPointF(9.9, 10.0)), QPointF(2.475, 2.5));
  EXPECT_EQ(t.ViewToImageF(QPointF(41.0, 83.0)), QPointF(10.25, 20.75));
  for (double scale : {0.1, 0.8, 1.0, 1.25, 3.3, 7.45, 32.0})
  {
    t.SetScale(scale);
    const QPointF p(13.37, 27.81);
    const QPointF back = t.ViewToImageF(t.ImageToView(p));
    EXPECT_NEAR(back.x(), p.x(), 1e-12) << scale;
    EXPECT_NEAR(back.y(), p.y(), 1e-12) << scale;
  }
}

TEST(ViewTransformTest, ImageEdgesMapToViewEdges)
{
  ViewTransform t;
  t.SetScale(2.5);
  const QRectF r = t.ImageRectInView(QSize(320, 240));
  EXPECT_EQ(t.ViewToImageF(r.topLeft()), QPointF(0.0, 0.0));
  EXPECT_EQ(t.ViewToImageF(r.bottomRight()), QPointF(320.0, 240.0));
}
