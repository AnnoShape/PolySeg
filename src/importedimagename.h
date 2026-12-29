#ifndef IMPORTEDIMAGENAME_H
#define IMPORTEDIMAGENAME_H

#include <QFileInfo>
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

// Project subfolder that receives a copy of each imported temperature file. Edge assist and the
// thermal plugins search <project>/thermal/ already (EdgeAssist::TemperatureFileCandidates).
inline constexpr char kImportedTemperatureDir[] = "thermal";

// Source base name used for an imported data file: the file name without its last extension,
// so "frame.0001.txt" -> "frame.0001" (a sequence keeps one image per frame).
inline QString ImportedSourceBase(const QString& source_path)
{
  return QFileInfo(source_path).completeBaseName();
}

// Name of the temperature file copy of `source_path` imported as `source_base` (the source
// base, with the folder prefix when one is used): <source base>.asc for ASC exports,
// <source base>.txt for everything else (edge assist looks for these two extensions).
inline QString ImportedTemperatureFileName(const QString& source_base, const QString& source_path)
{
  const bool asc = QFileInfo(source_path).suffix().compare("asc", Qt::CaseInsensitive) == 0;
  return source_base + (asc ? ".asc" : ".txt");
}

#endif  // IMPORTEDIMAGENAME_H
