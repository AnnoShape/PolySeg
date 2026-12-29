#include "classidrewrite.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <cctype>
#include <charconv>

#include "atomicfile.h"

namespace classids
{
namespace
{

bool IsBlank(char c)
{
  return std::isspace(static_cast<unsigned char>(c)) != 0;
}

// Byte range [begin, end) of the first token of `line`; begin == end when the
// line is blank.
void FirstToken(const QByteArray& line, qsizetype* begin, qsizetype* end)
{
  qsizetype i = 0;
  while (i < line.size() && IsBlank(line[i]))
    ++i;
  qsizetype j = i;
  while (j < line.size() && !IsBlank(line[j]))
    ++j;
  *begin = i;
  *end = j;
}

// Same rule as the segcore reader: an optional '+' and a whole integer token.
int ParseClassId(const char* begin, const char* end)
{
  if (begin != end && *begin == '+')
    ++begin;
  int value = -1;
  const auto [ptr, ec] = std::from_chars(begin, end, value);
  if (ec != std::errc() || ptr != end || value < 0)
    return -1;
  return value;
}

// Label files to read. A dangling symbolic link is listed as well, so that it is
// reported as unreadable instead of being skipped without a word.
QStringList LabelFiles(const QString& labels_directory)
{
  QStringList names;
  const QFileInfoList entries = QDir(labels_directory)
                                    .entryInfoList(QStringList{"*.txt", "*.meta"},
                                                   QDir::Files | QDir::System, QDir::Name);
  for (const QFileInfo& info : entries)
  {
    if (info.isFile() || (info.isSymLink() && !info.exists()))
      names.append(info.fileName());
  }
  return names;
}

bool IsMetaFile(const QString& name)
{
  return name.endsWith(".meta");
}

bool HasNonBlank(const QByteArray& text)
{
  for (const char c : text)
  {
    if (!IsBlank(c))
      return true;
  }
  return false;
}

}  // namespace

int LineClassId(const QByteArray& line)
{
  qsizetype begin = 0;
  qsizetype end = 0;
  FirstToken(line, &begin, &end);
  if (begin == end)
    return -1;
  return ParseClassId(line.constData() + begin, line.constData() + end);
}

ClassUsage CountClassUsage(const QString& labels_directory)
{
  ClassUsage usage;
  const QDir dir(labels_directory);
  for (const QString& name : LabelFiles(labels_directory))
  {
    QFile file(dir.filePath(name));
    if (!file.open(QIODevice::ReadOnly))
      continue;
    const bool meta = IsMetaFile(name);
    const QString stem = QFileInfo(name).completeBaseName();
    for (const QByteArray& line : file.readAll().split('\n'))
    {
      const int class_id = LineClassId(line);
      if (class_id < 0)
        continue;
      if (meta)
      {
        usage.meta_polygons[class_id]++;
        usage.meta_files[class_id].insert(stem);
      }
      else
      {
        usage.label_polygons[class_id]++;
        usage.label_files[class_id].insert(stem);
      }
    }
  }
  return usage;
}

int ResolveClassId(const QMap<int, int>& mapping, int class_id)
{
  return mapping.value(class_id, class_id);
}

ClassCount CountFor(const ClassUsage& usage, int class_id, const QMap<int, int>& mapping)
{
  QSet<int> sources;
  const auto add_sources = [&](const QMap<int, int>& polygons)
  {
    for (auto it = polygons.cbegin(); it != polygons.cend(); ++it)
    {
      if (ResolveClassId(mapping, it.key()) == class_id)
        sources.insert(it.key());
    }
  };
  add_sources(usage.label_polygons);
  add_sources(usage.meta_polygons);

  ClassCount count;
  QSet<QString> label_files;
  QSet<QString> meta_files;
  for (const int source : sources)
  {
    count.label_polygons += usage.label_polygons.value(source, 0);
    count.meta_polygons += usage.meta_polygons.value(source, 0);
    label_files.unite(usage.label_files.value(source));
    meta_files.unite(usage.meta_files.value(source));
  }
  count.label_files = static_cast<int>(label_files.size());
  count.meta_files = static_cast<int>(meta_files.size());
  return count;
}

QMap<int, int> ComposeRemoval(QMap<int, int> mapping, int removed_id, int target_id)
{
  for (auto it = mapping.begin(); it != mapping.end(); ++it)
  {
    if (it.value() == removed_id)
      it.value() = target_id;
  }
  mapping[removed_id] = target_id;
  return mapping;
}

QByteArray RewriteText(const QByteArray& text, const QMap<int, int>& mapping, int* reassigned,
                       int* deleted)
{
  if (mapping.isEmpty())
    return text;
  QByteArray out;
  out.reserve(text.size());
  qsizetype start = 0;
  while (start < text.size())
  {
    const qsizetype newline = text.indexOf('\n', start);
    // The line includes its '\n' (and a '\r' before it), so the line endings stay as they were.
    const qsizetype stop = newline < 0 ? text.size() : newline + 1;
    const QByteArray line = text.mid(start, stop - start);
    start = stop;

    qsizetype begin = 0;
    qsizetype end = 0;
    FirstToken(line, &begin, &end);
    const int class_id =
        begin == end ? -1 : ParseClassId(line.constData() + begin, line.constData() + end);
    if (class_id < 0 || !mapping.contains(class_id))
    {
      out += line;
      continue;
    }
    const int target = mapping.value(class_id);
    if (target == kDeletePolygons)
    {
      if (deleted != nullptr)
        ++*deleted;
      continue;
    }
    out += line.left(begin);
    out += QByteArray::number(target);
    out += line.mid(end);
    if (reassigned != nullptr)
      ++*reassigned;
  }
  return out;
}

RewriteResult RewriteClassIds(const QString& labels_directory, const QMap<int, int>& mapping)
{
  RewriteResult result;
  if (mapping.isEmpty())
    return result;
  const QDir dir(labels_directory);
  for (const QString& name : LabelFiles(labels_directory))
  {
    const QString path = dir.filePath(name);
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
      result.errors.append(QString("Cannot read %1: %2").arg(path, file.errorString()));
      continue;
    }
    const QByteArray text = file.readAll();
    file.close();

    int reassigned = 0;
    int deleted = 0;
    const QByteArray rewritten = RewriteText(text, mapping, &reassigned, &deleted);
    if (rewritten == text)
      continue;
    // Binary mode: every byte outside the rewritten class ids stays as it was.
    QString error;
    if (IsMetaFile(name) && !HasNonBlank(rewritten))
    {
      // No detection left to review: an empty .meta would still mark the image as
      // waiting for review, and approving it would mark the image reviewed.
      if (!file.remove())
      {
        result.errors.append(QString("Cannot remove %1: %2").arg(path, file.errorString()));
        continue;
      }
    }
    else if (!atomicfile::WriteFile(path, rewritten, atomicfile::Mode::kBinary, &error))
    {
      result.errors.append(error);
      continue;
    }
    result.files_changed++;
    result.polygons_reassigned += reassigned;
    result.polygons_deleted += deleted;
  }
  return result;
}

}  // namespace classids
