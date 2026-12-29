#include "imagenavigator.h"

#include <QFileInfo>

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

int ImageNavigator::Find(const QString& input) const
{
  const QString wanted = input.trimmed();
  if (wanted.isEmpty())
    return kNone;

  // QString::toInt is locale independent; it rejects "1.5", "1e3" and "12a".
  bool is_number = false;
  const int number = wanted.toInt(&is_number);
  if (is_number && number >= 1 && number <= images_.size())
    return number - 1;

  const int exact = static_cast<int>(images_.indexOf(wanted));
  if (exact >= 0)
    return exact;
  for (int i = 0; i < images_.size(); ++i)
  {
    if (images_[i].compare(wanted, Qt::CaseInsensitive) == 0)
      return i;
  }
  for (int i = 0; i < images_.size(); ++i)
  {
    if (QFileInfo(images_[i]).completeBaseName().compare(wanted, Qt::CaseInsensitive) == 0)
    {
      return i;
    }
  }
  return kNone;
}
