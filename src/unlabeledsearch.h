#ifndef UNLABELEDSEARCH_H
#define UNLABELEDSEARCH_H

#include <QDir>
#include <QFileInfo>
#include <QStringList>

// An image counts as labeled when labels/<base>.txt exists. An empty file means
// "reviewed, no objects" (PS-002), so it counts as labeled too.
inline bool HasLabelFile(const QString& labels_dir, const QString& image_path)
{
  return QFileInfo::exists(
      QDir(labels_dir).filePath(QFileInfo(image_path).completeBaseName() + ".txt"));
}

// Index of the nearest unlabeled image after (step > 0) or before (step < 0) current,
// wrapping around. The current image itself is never returned, so the search cannot
// reload the image being edited. current == -1 (no image shown) searches all images.
// Returns -1 if every other image is labeled.
inline int FindUnlabeledImage(const QStringList& images, const QString& labels_dir, int current,
                              int step)
{
  const int n = static_cast<int>(images.size());
  if (n == 0 || step == 0) return -1;
  const int dir = step > 0 ? 1 : -1;
  for (int i = 1; i <= n; ++i)
  {
    const int idx = (((current + dir * i) % n) + n) % n;
    if (idx == current) continue;
    if (!HasLabelFile(labels_dir, images[idx])) return idx;
  }
  return -1;
}

#endif  // UNLABELEDSEARCH_H
