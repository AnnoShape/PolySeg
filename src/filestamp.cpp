#include "filestamp.h"

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QTimeZone>

FileStamp FileStamp::Capture(const QString& path)
{
  FileStamp stamp;
  const QFileInfo info(path);
  if (!info.isFile())
    return stamp;

  stamp.exists_ = true;
  stamp.size_ = info.size();
  stamp.modified_ = info.lastModified(QTimeZone::UTC);
  QFile file(path);
  if (file.open(QIODevice::ReadOnly))
  {
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (hash.addData(&file))
      stamp.hash_ = hash.result();
  }
  return stamp;
}

bool FileStamp::SameContentAs(const FileStamp& other) const
{
  if (exists_ != other.exists_)
    return false;
  if (!exists_)
    return true;
  // A file that could not be read has no hash: its content cannot be shown to be the
  // same, so it counts as changed and is never replaced without asking.
  if (hash_.isEmpty() || other.hash_.isEmpty())
    return false;
  return size_ == other.size_ && hash_ == other.hash_;
}

QString NextBackupPath(const QString& path)
{
  QString target = path + ".bak";
  for (int i = 1; QFile::exists(target); ++i)
  {
    target = QString("%1.bak.%2").arg(path).arg(i);
  }
  return target;
}
