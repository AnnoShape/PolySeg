#ifndef EDGEDETECTOR_H
#define EDGEDETECTOR_H

#include <edgefit/canny.h>

#include <QImage>
#include <QPoint>

#include <cstdint>
#include <vector>

#include "edgeassist.h"

// Edge map of an image for Show Edges, Snap to Shown Edges and Edge Map Only: Laplacian of Gaussian
// with an Otsu threshold, or Canny (edgefit::Canny) on the grey levels or the temperatures.
class EdgeDetector
{
 public:
  struct Params
  {
    int algorithm = EdgeAssistSettings::kEdgeCanny;
    edgefit::CannyParams canny;
    bool use_temperature = true;  // Canny on the temperatures when they are given
    // The matrix holds the numbers the image was rendered from (numeric TIFF): both algorithms
    // use it, whatever use_temperature says, never the 8-bit image
    bool pixel_values = false;

    static Params FromSettings(const EdgeAssistSettings& settings);
    bool operator==(const Params& other) const;
    bool operator!=(const Params& other) const { return !(*this == other); }
  };

  struct Result
  {
    QImage overlay;    // edge pixels in OVERLAY_COLOR, transparent elsewhere
    QImage map_image;  // edge pixels white on black (Edge Map Only)
    std::vector<uint8_t> edge_map;
    int width = 0;
    int height = 0;
    double high_threshold = 0.0;    // used by Canny, fraction of the strongest gradient; 0 = none
    bool from_temperature = false;  // Canny ran on the temperature matrix
    bool isValid() const { return !edge_map.empty(); }
  };

  static constexpr QRgb OVERLAY_COLOR = 0xffff00ff;  // opaque magenta

  // Laplacian of Gaussian (the older detector).
  static Result Detect(const QImage& image);
  // temperatures: optional matrix of the image size; Canny uses it with use_temperature, both
  // algorithms with pixel_values, otherwise (and for a matrix of another size) the grey levels
  // of the image. NaN = missing: no edge there and none at its border.
  static Result Detect(const QImage& image, const Params& params,
                       const std::vector<float>* temperatures = nullptr);
  static QPoint SnapToEdge(const QPoint& img_pos, const Result& edges, int radius = 15);
};

#endif  // EDGEDETECTOR_H
