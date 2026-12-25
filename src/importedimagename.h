#ifndef IMPORTEDIMAGENAME_H
#define IMPORTEDIMAGENAME_H

#include <QRegularExpression>
#include <QString>

// Naming of images created by "Import Data as Image": metadata_<source base>_<W>x<H>.png.
// Both the importer and the temperature-file lookup use these helpers, so the format is defined
// in one place.

inline QString ImportedImageFileName(const QString& source_base, int width, int height)
{
  return QString("metadata_%1_%2x%3.png").arg(source_base).arg(width).arg(height);
}

// Source base name encoded in an imported image's base name (without extension), or an empty
// string if the name does not follow the import format.
inline QString ImportedSourceBaseName(const QString& image_base_name)
{
  static const QRegularExpression kImported("^metadata_(.+)_\\d+x\\d+$");
  const auto match = kImported.match(image_base_name);
  return match.hasMatch() ? match.captured(1) : QString();
}

#endif  // IMPORTEDIMAGENAME_H
