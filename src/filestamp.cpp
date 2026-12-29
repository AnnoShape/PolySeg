#include "filestamp.h"

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QTimeZone>

FileStamp FileStamp::Capture(const QString& path)
{
  FileStamp stamp;
  const QFileInfo info(path);
  if (!info.isFile()) return stamp;

  stamp.exists_ = true;
  stamp.size_ = info.size();
  stamp.modified_ = info.lastModified(QTimeZone::UTC);
  QFile file(path);
  if (file.open(QIODevice::ReadOnly))
  {
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (hash.addData(&file)) stamp.hash_ = hash.result();
  }
  return stamp;
}

bool FileStamp::SameContentAs(const FileStamp& other) const
{
  if (exists_ != other.exists_) return false;
  if (!exists_) return true;
  if (size_ != other.size_) return false;
  if (hash_.isEmpty() || other.hash_.isEmpty()) return modified_ == other.modified_;
  return hash_ == other.hash_;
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
