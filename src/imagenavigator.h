#ifndef IMAGENAVIGATOR_H
#define IMAGENAVIGATOR_H

#include <QString>
#include <QStringList>

#include <functional>

// Target index of each image navigation command, computed from the project's image list and
// the index of the image shown. No widgets and no file access: MainWindow loads the returned
// index. kNone means there is nowhere to go (empty list, or no unlabeled image left).
//
// Policy:
// - Next and Previous wrap around (after the last image comes the first and vice versa).
// - With no image shown (current == -1) Next goes to the first and Previous to the last image.
// - A current index past the end is treated like the end: Next gives the first, Previous the
//   last image, so the result is always a valid index of a non-empty list.
// - The unlabeled searches wrap too and never return the current image (see unlabeledsearch.h).
class ImageNavigator
{
 public:
  static constexpr int kNone = -1;

  ImageNavigator(const QStringList& images, int current);

  bool IsEmpty() const { return images_.isEmpty(); }
  int Current() const { return current_; }

  int First() const;
  int Last() const;
  int Next() const;
  int Previous() const;
  // `is_labeled` decides per image entry (MainWindow passes LabelStore::HasLabel).
  int NextUnlabeled(const std::function<bool(const QString&)>& is_labeled) const;
  int PreviousUnlabeled(const std::function<bool(const QString&)>& is_labeled) const;

 private:
  QStringList images_;
  int current_;
};

#endif  // IMAGENAVIGATOR_H
