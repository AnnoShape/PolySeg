#include "classguidelines.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QUrl>

#include "atomicfile.h"

namespace classguidelines
{

namespace
{

// Canonical (symlink free, absolute) project directory, or empty when it does
// not exist.
QString CanonicalRoot(const QString& project_dir)
{
  if (project_dir.isEmpty())
    return {};
  const QFileInfo info(project_dir);
  if (!info.isDir())
    return {};
  return info.canonicalFilePath();
}

bool IsUnderRoot(const QString& root, const QString& canonical_path)
{
  return !canonical_path.isEmpty() &&
         (canonical_path == root || canonical_path.startsWith(root + QLatin1Char('/')));
}

// Path check against an already canonical root.
bool IsInsideRoot(const QString& root, const QString& relative_path)
{
  if (root.isEmpty() || relative_path.isEmpty())
    return false;
  // Backslashes and drive letters are rejected so that a project file written
  // on one platform cannot point outside the project on another.
  if (relative_path.contains(QLatin1Char('\\')) || relative_path.contains(QLatin1Char(':')))
  {
    return false;
  }
  if (QDir::isAbsolutePath(relative_path))
    return false;

  const QString clean = QDir::cleanPath(relative_path);
  if (clean == QLatin1String(".") || clean == QLatin1String("..") ||
      clean.startsWith(QLatin1String("../")))
  {
    return false;
  }

  // Resolve the deepest component that exists. A symlink whose target cannot
  // be resolved (dangling, a loop, no permission) is rejected: Qt then returns
  // the unresolved input path from canonicalFilePath().
  QString probe = root + QLatin1Char('/') + clean;
  while (probe.size() > root.size())
  {
    const QFileInfo info(probe);
    if (info.isSymLink() && !info.exists())
      return false;
    if (info.exists())
      return IsUnderRoot(root, info.canonicalFilePath());
    probe = info.path();
  }
  return true;  // Nothing below the root exists yet.
}

// Longest base name in UTF-8 bytes: leaves room for the collision suffix, the
// extension and the QSaveFile temporary name within the usual 255 byte limit.
constexpr int kMaxBaseNameBytes = 200;

bool IsWindowsDeviceName(const QString& name)
{
  static const QStringList kNames = {"CON", "PRN", "AUX", "NUL"};
  const QString upper = name.toUpper();
  if (kNames.contains(upper))
    return true;
  return upper.size() == 4 && (upper.startsWith("COM") || upper.startsWith("LPT")) &&
         upper[3] >= QLatin1Char('1') && upper[3] <= QLatin1Char('9');
}

// Keeps letters, digits, '-', '_' and '.'; everything else becomes '_'.
// Shortened to kMaxBaseNameBytes; Windows device names get a '_' prefix.
QString SanitizeBaseName(const QString& base_name)
{
  QString result;
  result.reserve(base_name.size());
  for (const QChar c : base_name)
  {
    const bool safe = c.isLetterOrNumber() || c == QLatin1Char('-') || c == QLatin1Char('_') ||
                      c == QLatin1Char('.');
    result.append(safe ? c : QLatin1Char('_'));
  }
  while (result.startsWith(QLatin1Char('.')))
    result.remove(0, 1);
  while (result.toUtf8().size() > kMaxBaseNameBytes)
    result.chop(1);
  if (!result.isEmpty() && result.back().isHighSurrogate())
    result.chop(1);
  if (result.isEmpty())
    result = QStringLiteral("example");
  // "con.tar" is reserved on Windows too: check the part before the first dot.
  if (IsWindowsDeviceName(result.section(QLatin1Char('.'), 0, 0)))
    result.prepend(QLatin1Char('_'));
  return result;
}

QByteArray Sha256(const QByteArray& data)
{
  return QCryptographicHash::hash(data, QCryptographicHash::Sha256);
}

// Name of a regular file in `folder_abs` with exactly `data`, or empty.
QString FindIdenticalFile(const QString& folder_abs, const QByteArray& data)
{
  const QByteArray hash = Sha256(data);
  QDirIterator it(folder_abs, QDir::Files | QDir::Hidden | QDir::NoSymLinks);
  while (it.hasNext())
  {
    const QFileInfo info(it.next());
    if (info.size() != data.size())
      continue;
    QFile file(info.filePath());
    if (file.open(QIODevice::ReadOnly) && Sha256(file.readAll()) == hash)
      return info.fileName();
  }
  return {};
}

void SetError(QString* error, const QString& message)
{
  if (error != nullptr)
    *error = message;
}

}  // namespace

QString ClassFolder(int class_id)
{
  return QStringLiteral("%1/class_%2").arg(QLatin1String(kGuidelinesFolder)).arg(class_id);
}

bool HasImageExtension(const QString& file_name)
{
  static const QStringList kExtensions = {"png", "jpg", "jpeg", "bmp",
                                          "gif", "tif", "tiff", "webp"};
  return kExtensions.contains(QFileInfo(file_name).suffix().toLower());
}

bool IsInsideProject(const QString& project_dir, const QString& relative_path)
{
  return IsInsideRoot(CanonicalRoot(project_dir), relative_path);
}

QStringList ResolveExampleImages(const QString& project_dir, const QStringList& relative_paths)
{
  QStringList paths;
  for (const QString& relative : relative_paths)
  {
    const QString path = ResolveExampleImage(project_dir, relative);
    if (!path.isEmpty())
      paths.append(path);
  }
  return paths;
}

QString ResolveExampleImage(const QString& project_dir, const QString& relative_path)
{
  const QString root = CanonicalRoot(project_dir);
  if (!IsInsideRoot(root, relative_path))
    return {};
  const QFileInfo info(root + QLatin1Char('/') + QDir::cleanPath(relative_path));
  if (!info.isFile())
    return {};
  return info.canonicalFilePath();
}

bool ImportExampleImage(const QString& project_dir, int class_id, const QString& source_path,
                        QString* relative_path, QString* error)
{
  const QString root = CanonicalRoot(project_dir);
  if (root.isEmpty())
  {
    SetError(error, QStringLiteral("Project directory does not exist: %1").arg(project_dir));
    return false;
  }

  const QFileInfo source(source_path);
  if (!source.isFile() || !source.isReadable())
  {
    SetError(error, QStringLiteral("Not a readable file: %1").arg(source_path));
    return false;
  }
  if (!HasImageExtension(source.fileName()))
  {
    SetError(error, QStringLiteral("Not a supported image file: %1").arg(source_path));
    return false;
  }
  if (source.size() > kMaxExampleImageBytes)
  {
    SetError(error, QStringLiteral("Image is larger than %1 MB: %2")
                        .arg(kMaxExampleImageBytes / (1024 * 1024))
                        .arg(source_path));
    return false;
  }

  // Files already inside the project are referenced in place, not duplicated.
  const QString source_canonical = source.canonicalFilePath();
  if (IsUnderRoot(root, source_canonical) && source_canonical != root)
  {
    const QString relative = QDir(root).relativeFilePath(source_canonical);
    if (IsInsideRoot(root, relative))
    {
      if (relative_path != nullptr)
        *relative_path = relative;
      return true;
    }
  }

  QFile input(source_path);
  if (!input.open(QIODevice::ReadOnly))
  {
    SetError(error, QStringLiteral("Cannot read %1: %2").arg(source_path, input.errorString()));
    return false;
  }
  const QByteArray data = input.readAll();
  if (data.size() != source.size())
  {
    SetError(error, QStringLiteral("Cannot read %1 completely").arg(source_path));
    return false;
  }

  // Check the folder before and after creating it: an existing `guidelines`
  // symlink that points outside the project must not receive any file.
  const QString folder = ClassFolder(class_id);
  const QString folder_abs = root + QLatin1Char('/') + folder;
  if (!IsInsideRoot(root, folder) || !QDir().mkpath(folder_abs) || !IsInsideRoot(root, folder))
  {
    SetError(error, QStringLiteral("Cannot create the guideline folder inside the project: %1")
                        .arg(folder_abs));
    return false;
  }

  // Picking the same outside file again must not use another slot.
  const QString identical = FindIdenticalFile(folder_abs, data);
  if (!identical.isEmpty())
  {
    if (relative_path != nullptr)
      *relative_path = folder + QLatin1Char('/') + identical;
    return true;
  }

  const QString base = SanitizeBaseName(source.completeBaseName());
  const QString suffix = source.suffix().toLower();
  QString name = base + QLatin1Char('.') + suffix;
  for (int n = 2; QFileInfo::exists(folder_abs + QLatin1Char('/') + name) ||
                  QFileInfo(folder_abs + QLatin1Char('/') + name).isSymLink();
       ++n)
  {
    name = QStringLiteral("%1_%2.%3").arg(base).arg(n).arg(suffix);
  }

  const QString target = folder_abs + QLatin1Char('/') + name;
  if (!atomicfile::WriteFile(target, data, atomicfile::Mode::kBinary, error))
    return false;

  if (relative_path != nullptr)
    *relative_path = folder + QLatin1Char('/') + name;
  return true;
}

QString BuildGuidelineHtml(const QString& class_name, const QString& description,
                           const QStringList& image_paths, int image_width)
{
  QString html = QStringLiteral("<b>%1</b>").arg(class_name.toHtmlEscaped());
  if (description.isEmpty() && image_paths.isEmpty())
  {
    html += QStringLiteral(
        "<p><i>No guideline for this class yet. Add a description and example images in "
        "Project Settings.</i></p>");
    return html;
  }
  if (!description.isEmpty())
  {
    QString text = description.toHtmlEscaped();
    text.replace(QLatin1Char('\n'), QLatin1String("<br/>"));
    html += QStringLiteral("<p>%1</p>").arg(text);
  }
  if (!image_paths.isEmpty())
  {
    html += QStringLiteral("<p>");
    for (const QString& path : image_paths)
    {
      html += QStringLiteral("<img src=\"%1\" width=\"%2\"/> ")
                  .arg(QUrl::fromLocalFile(path).toString(QUrl::FullyEncoded).toHtmlEscaped())
                  .arg(image_width);
    }
    html += QStringLiteral("</p>");
  }
  return html;
}

}  // namespace classguidelines
