#ifndef IMAGERESUME_H
#define IMAGERESUME_H

#include <QString>
#include <QStringList>

class QSettings;

// The image shown last in each project, so that opening the project resumes there (PS-906).
//
// Stored in the user's settings, not in the project file: it is a per-user view state, and
// writing the project file on every image switch would make shared projects change constantly.
// Key: "LastImage/<SHA-1 of the project file path>" (canonical when the file exists, otherwise
// absolute), value: the image file name. The name, not the index, is stored because adding
// images shifts the indices of the sorted list.
namespace imageresume
{

QString SettingsKey(const QString& project_file);
void Store(QSettings& settings, const QString& project_file, const QString& image_name);
// Index of the stored image in `images`; 0 when nothing is stored or the image is gone.
int Restore(const QSettings& settings, const QString& project_file, const QStringList& images);

}  // namespace imageresume

#endif  // IMAGERESUME_H
