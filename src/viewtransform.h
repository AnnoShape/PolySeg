#ifndef VIEWTRANSFORM_H
#define VIEWTRANSFORM_H

#include <QPoint>
#include <QPointF>
#include <QRectF>
#include <QSize>

// Maps between image coordinates and canvas (view) coordinates for a given zoom factor.
//
// Image coordinates are continuous and follow the pixel-edge convention of segcore::Point2D:
// pixel (i, j) covers [i, i + 1) x [j, j + 1), so an image point p is displayed at view position
// p * scale and the image spans [0, w * scale] x [0, h * scale] in the view. ViewToImageF() is the
// exact inverse (sub-pixel positions when zoomed in). ViewToImage() rounds to the nearest whole
// image point; for every scale >= 1 its round trip image -> view -> image is exact.
class ViewTransform
{
 public:
  static constexpr double MIN_SCALE = 0.1;
  static constexpr double MAX_SCALE = 32.0;
  // Zoom factor of one mouse wheel notch (120 angle-delta units) and of the zoom actions.
  static constexpr double ZOOM_STEP = 1.25;

  double Scale() const { return scale_; }
  // Sets the scale, clamped to [MIN_SCALE, MAX_SCALE]. Returns true if the scale changed.
  bool SetScale(double scale);

  static double ClampScale(double scale);
  // New scale after a wheel rotation of `angle_delta` units (120 per notch, smaller steps on
  // high-resolution wheels and touchpads), clamped to the allowed range.
  static double ScaleForWheel(double scale, int angle_delta);
  // Largest scale at which an image of `image_size` fits into `available` (clamped).
  static double FitScale(const QSize& image_size, const QSize& available);

  QPointF ImageToView(const QPointF& image_point) const;
  QPointF ImageToView(const QPoint& image_point) const;
  // Nearest image point for a view position (rounded half away from zero on each axis).
  QPoint ViewToImage(const QPointF& view_point) const;
  // Exact (continuous) image position for a view position: view_point / scale.
  QPointF ViewToImageF(const QPointF& view_point) const;
  // Converts a distance in view pixels (e.g. a pick tolerance) to image pixels.
  double ViewToImageDistance(double view_distance) const;

  // Area covered by an image of `image_size` in view coordinates.
  QRectF ImageRectInView(const QSize& image_size) const;
  // Integer widget size that contains the whole scaled image (rounded up).
  QSize ViewSize(const QSize& image_size) const;

  // Where `view_point` (a canvas position at scale `old_scale`) lies at `new_scale`. Used to keep
  // the image point under the cursor fixed while zooming.
  static QPointF RescaleViewPoint(const QPointF& view_point, double old_scale, double new_scale);

 private:
  double scale_ = 1.0;
};

#endif  // VIEWTRANSFORM_H
