#ifndef UNLABELEDSEARCH_H
#define UNLABELEDSEARCH_H

#include <QString>
#include <QStringList>

#include <functional>

// Index of the nearest unlabeled image after (step > 0) or before (step < 0) current,
// wrapping around. The current image itself is never returned, so the search cannot
// reload the image being edited. current == -1 (no image shown) searches all images.
// Returns -1 if every other image is labeled. `is_labeled` decides per image entry (the
// application passes LabelStore::HasLabel, so the label naming rule lives in one place).
inline int FindUnlabeledImage(const QStringList& images,
                              const std::function<bool(const QString&)>& is_labeled, int current,
                              int step)
{
  const int n = static_cast<int>(images.size());
  if (n == 0 || step == 0) return -1;
  const int dir = step > 0 ? 1 : -1;
  for (int i = 1; i <= n; ++i)
  {
    const int idx = (((current + dir * i) % n) + n) % n;
    if (idx == current) continue;
    if (!is_labeled(images[idx])) return idx;
  }
  return -1;
}

#endif  // UNLABELEDSEARCH_H
