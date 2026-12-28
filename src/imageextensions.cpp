#include "imageextensions.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>

namespace imageextensions
{

QStringList DefaultExtensions()
{
  return {"jpg", "jpeg", "png", "bmp"};
}

namespace
{

// Parse() without the fallback to the defaults: empty when no entry is valid.
QStringList ParseEntries(const QString& text, QStringList* rejected)
{
  static const QRegularExpression kSeparators("[,;\\s]+");
  static const QRegularExpression kValid("^[a-z0-9]+$");

  QStringList extensions;
  for (const QString& entry : text.split(kSeparators, Qt::SkipEmptyParts))
  {
    QString extension = entry.trimmed().toLower();
    if (extension.startsWith("*.")) extension.remove(0, 2);
    if (extension.startsWith('.')) extension.remove(0, 1);
    if (extension.isEmpty()) continue;
    if (!kValid.match(extension).hasMatch())
    {
      if (rejected != nullptr) rejected->append(entry.trimmed());
      continue;
    }
    if (!extensions.contains(extension)) extensions.append(extension);
  }
  return extensions;
}

}  // namespace

QStringList Parse(const QString& text, QStringList* rejected)
{
  const QStringList extensions = ParseEntries(text, rejected);
  return extensions.isEmpty() ? DefaultExtensions() : extensions;
}

QString RejectedEntriesWarning(const QString& text)
{
  QStringList rejected;
  const QStringList extensions = ParseEntries(text, &rejected);
  if (rejected.isEmpty()) return {};

  QString warning =
      "These image extensions were ignored (only letters and digits are allowed): " +
      rejected.join(", ") + ".";
  if (extensions.isEmpty())
  {
    warning += "\nNo valid extension is left, so the defaults are used: " +
               Format(DefaultExtensions()) + ".";
  }
  return warning;
}

QString Format(const QStringList& extensions)
{
  return extensions.join(", ");
}

bool Matches(const QString& file_name, const QStringList& extensions)
{
  return extensions.contains(QFileInfo(file_name).suffix(), Qt::CaseInsensitive);
}

QStringList ListImageFiles(const QString& directory, const QStringList& extensions)
{
  QStringList images;
  for (const QString& name : QDir(directory).entryList(QDir::Files, QDir::Name))
  {
    if (Matches(name, extensions)) images.append(name);
  }
  return images;
}

QString FileDialogFilter(const QStringList& extensions)
{
  QStringList patterns;
  for (const QString& extension : extensions)
  {
    patterns << "*." + extension.toLower() << "*." + extension.toUpper();
  }
  patterns.removeDuplicates();
  return "Images (" + patterns.join(' ') + ")";
}

}  // namespace imageextensions
