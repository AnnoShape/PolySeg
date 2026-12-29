#ifndef FILESTAMP_H
#define FILESTAMP_H

#include <QByteArray>
#include <QDateTime>
#include <QString>

// What a file looked like at one moment: whether it existed, its size, its
// modification time and a hash of its content. The editor captures a stamp
// when it loads a file (a label file, the .polyseg) and after each of its own
// writes, and compares it with a fresh stamp before the next write: when they
// differ, another program (a sync or backup tool, git, a script) changed the
// file in between, and the write must not silently replace that version
// (PS-982).
//
// Two stamps describe the same content when both files are missing, or when
// both exist with the same size and the same content hash. The modification
// time alone does not count: `touch`, or a checkout that rewrites identical
// bytes, is not a change, and a rewrite within the file system's time
// resolution still is one. A file that exists but could not be read (no hash)
// never matches: the editor did not see its content, so it must not replace it
// without asking.
//
// QtCore only, so it is unit tested without widgets.
class FileStamp
{
 public:
  // A stamp of a missing file.
  FileStamp() = default;

  // Reads `path` now. A missing path gives a stamp equal to FileStamp().
  static FileStamp Capture(const QString& path);

  bool Exists() const { return exists_; }
  qint64 Size() const { return size_; }
  const QDateTime& Modified() const { return modified_; }
  // SHA-256 of the content; empty when the file is missing or unreadable.
  const QByteArray& Hash() const { return hash_; }

  // True when both stamps describe the same file content (see the class comment).
  bool SameContentAs(const FileStamp& other) const;

 private:
  bool exists_ = false;
  qint64 size_ = 0;
  QDateTime modified_;
  QByteArray hash_;
};

// The first free backup name of `path`: "<path>.bak", then "<path>.bak.1",
// "<path>.bak.2", ... An existing backup is never chosen, so a backup is never
// overwritten.
QString NextBackupPath(const QString& path);

#endif  // FILESTAMP_H
