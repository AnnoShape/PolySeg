#include "imagenavigator.h"

#include "unlabeledsearch.h"

ImageNavigator::ImageNavigator(const QStringList& images, int current)
    : images_(images), current_(current)
{
}

int ImageNavigator::First() const
{
  return IsEmpty() ? kNone : 0;
}

int ImageNavigator::Last() const
{
  return IsEmpty() ? kNone : static_cast<int>(images_.size()) - 1;
}

int ImageNavigator::Next() const
{
  if (IsEmpty()) return kNone;
  const int next = current_ + 1;
  return next >= images_.size() ? 0 : next;
}

int ImageNavigator::Previous() const
{
  if (IsEmpty()) return kNone;
  // A current index past the end (stale after a rescan) also falls back to the last image.
  const int previous = current_ - 1;
  return previous < 0 || previous >= images_.size() ? Last() : previous;
}

int ImageNavigator::NextUnlabeled(const std::function<bool(const QString&)>& is_labeled) const
{
  return FindUnlabeledImage(images_, is_labeled, current_, 1);
}

int ImageNavigator::PreviousUnlabeled(
    const std::function<bool(const QString&)>& is_labeled) const
{
  return FindUnlabeledImage(images_, is_labeled, current_, -1);
}
