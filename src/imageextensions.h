#ifndef IMAGEEXTENSIONS_H
#define IMAGEEXTENSIONS_H

#include <QString>
#include <QStringList>

// Image file extensions of a project (Import/Export Settings > "Supported
// Image Extensions"): which files of images/ are listed and which files the
// Add Images dialog offers. Extensions are stored lower-case, without a dot,
// and matched case-insensitively ("PNG" matches photo.png and photo.PNG).
//
// QtCore only, so it can be tested without widgets.
namespace imageextensions
{

// Used by projects that have no list of their own.
QStringList DefaultExtensions();

// Parses a list typed by the user, separated by commas, semicolons or
// whitespace. Each entry is trimmed and lower-cased, and a leading "*." or "."
// is removed. Empty entries and duplicates are dropped; entries that are not
// letters and digits only are dropped and appended to `rejected` (as typed,
// trimmed) when it is given. An empty result yields DefaultExtensions().
QStringList Parse(const QString& text, QStringList* rejected = nullptr);

// Parse() without the fallback: empty when no entry is valid.
QStringList ParseList(const QString& text, QStringList* rejected = nullptr);

// Warning for the settings dialog about the entries of `text` that Parse()
// drops as invalid, listed as typed; also says when the defaults are used
// because no valid entry remains. Empty when every entry is valid.
QString RejectedEntriesWarning(const QString& text);

// Text shown in the settings field: "jpg, jpeg, png".
QString Format(const QStringList& extensions);

// True when the suffix of `file_name` is one of `extensions`, ignoring case.
bool Matches(const QString& file_name, const QStringList& extensions);

// Files (not folders) in `directory` that match `extensions`, sorted by name.
QStringList ListImageFiles(const QString& directory, const QStringList& extensions);

// QFileDialog filter: "Images (*.jpg *.JPG *.png *.PNG)". Both cases are listed
// because the dialog matches case-sensitively on some platforms.
QString FileDialogFilter(const QStringList& extensions);

}  // namespace imageextensions

#endif  // IMAGEEXTENSIONS_H
