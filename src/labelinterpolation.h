#ifndef LABELINTERPOLATION_H
#define LABELINTERPOLATION_H

#include <QSet>
#include <QSize>
#include <QString>
#include <QStringList>

#include <functional>

#include "labelstore.h"

// Polygons for the frames of a sequence between annotated ones. In a range of the image list
// every image with a label file is a key frame; the images between two consecutive key frames get
// the polygons in between, as detections to review (.meta). Label files (.txt) are never written.
// No widgets.
namespace labelinterpolation
{

struct Request
{
  LabelStore labels;
  QStringList images;  // the image list of the project, in the order of the sequence
  int first = 0;       // range of `images`, both included
  int last = 0;
  QSet<QString> blocked_images;  // share a label file with another image; left out
  bool replace_pending = false;  // also images that have a .meta file already
  // Size in pixels of an image file; invalid when it cannot be read.
  std::function<QSize(const QString& image_path)> image_size;
};

struct Result
{
  int key_frames = 0;      // images of the range with a label file
  int written = 0;         // images that got polygons (Run) or would get them (Preview)
  int polygons = 0;        // in these images
  int kept_pending = 0;    // images left alone because of their .meta file
  int without_object = 0;  // images between key frames that have no object in common
  int unmatched = 0;       // polygons of key frames without a counterpart in the next one
  QStringList errors;
};

// What Run() would do; changes nothing.
Result Preview(const Request& request);
Result Run(const Request& request);

// The range to offer for the image at `current`: from the key frame before to the one after it.
// At a key frame the gap before it, otherwise the one after it. The whole list when there is no
// such gap.
struct Range
{
  int first = 0;
  int last = 0;
};
Range SuggestRange(const LabelStore& labels, const QStringList& images, int current);

}  // namespace labelinterpolation

#endif  // LABELINTERPOLATION_H
