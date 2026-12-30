#ifndef ATOMICFILE_H
#define ATOMICFILE_H

#include <QByteArray>
#include <QIODevice>
#include <QString>

#include <functional>

// Atomic replacement of user data files (labels, .meta, project config, ...).
//
// Every write goes through QSaveFile: the data is written to a temporary file
// next to the target and renamed over it only when everything was written.
// A crash, a full disk, a failed writer or a concurrent reader (auto-save,
// cloud sync) therefore sees either the complete old file or the complete new
// one, never a truncated file.
//
// The helpers only depend on QtCore. They never fall back to writing the target
// in place (QSaveFile::setDirectWriteFallback stays off): when the directory is
// not writable the write fails and the previous file is kept.
namespace atomicfile
{

// Kind of content. The bytes are written unchanged in both modes: text files
// (labels, project files, split lists) keep "\n" line endings on Windows too, so
// a project moved between systems does not change.
enum class Mode
{
  kBinary,
  kText
};

// Writes the content produced by `writer`. The writer gets the open device and
// returns false to abort; in that case, and when any write or the final commit
// fails, the target keeps its previous content (or keeps not existing) and the
// function returns false. `error`, when given, receives a human readable reason
// that includes the path.
bool WriteFile(const QString& path, const std::function<bool(QIODevice&)>& writer, Mode mode,
               QString* error = nullptr);

// Writes `data` as the complete new content of `path`.
bool WriteFile(const QString& path, const QByteArray& data, Mode mode, QString* error = nullptr);

}  // namespace atomicfile

#endif  // ATOMICFILE_H
