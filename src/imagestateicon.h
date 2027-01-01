#ifndef IMAGESTATEICON_H
#define IMAGESTATEICON_H

#include <QIcon>

#include "imagelistmodel.h"

// Round icon of a review state for the image list and its filter. Every state has its own sign as
// well as its own colour: an empty ring (untouched), a star (AI detections to review), a bar
// (reviewed, no objects), a tick (annotated), an exclamation mark (cannot be read).
// Drawn once per state and kept. GUI thread only.
QIcon ImageStateIcon(ImageState state);

#endif  // IMAGESTATEICON_H
