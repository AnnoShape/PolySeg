#ifndef CLASSLOOKUP_H
#define CLASSLOOKUP_H

#include <QColor>
#include <QString>
#include <QStringList>
#include <QVector>

#include "projectconfig.h"

// Lookups of project classes by ProjectClass::id, the class id stored in label
// files and segments. The id is not a list position: it stays fixed when classes
// are removed or reordered, while ProjectClass::index and the position in
// ProjectConfig::GetClasses() change. Everything keyed by class id (canvas colors,
// status bar, statistics) goes through these helpers.

// Class with `class_id`, or nullptr.
const ProjectClass* FindClassById(const QVector<ProjectClass>& classes, int class_id);

// Position of the class with `class_id` in `classes`, or -1.
int ClassPositionById(const QVector<ProjectClass>& classes, int class_id);

// table[class_id] is the color of that class; ids without a class get `fallback`.
QVector<QColor> ClassColorTableById(const QVector<ProjectClass>& classes,
                                    const QColor& fallback = Qt::red);

// names[class_id] is the name of that class; ids without a class stay empty.
QStringList ClassNamesById(const QVector<ProjectClass>& classes);

// "<name> [k/n]" with the 1-based list position k, or empty if no class has `class_id`.
QString ClassPositionText(const QVector<ProjectClass>& classes, int class_id);

#endif  // CLASSLOOKUP_H
