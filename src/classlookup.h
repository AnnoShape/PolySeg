#ifndef CLASSLOOKUP_H
#define CLASSLOOKUP_H

#include <QColor>
#include <QJsonValue>
#include <QList>
#include <QMap>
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

// Project class of one plugin detection (auto-detect and batch detect).
struct DetectionClass
{
  int id = -1;
  QString name;
  bool created = false;  // the class was added to the project
};

// The single rule both detection paths use:
// - a non-empty `name` is the class: the project class with exactly that name, created if
//   missing; `class_id` is then ignored, so a named detection is never relabelled;
// - without a name, `class_id` (when >= 0) is a project class id (ProjectClass::id);
// - without a name and with an unknown or missing id, the class is named "Class_<id>", or
//   "Unnamed" without an id, and is found by that name or created.
DetectionClass ResolveDetectionClass(ProjectConfig& config, const QString& name, int class_id);

// The `class_id` of a detection as ResolveDetectionClass() takes it: a non-negative whole
// number, or a string of decimal digits ("1"); -1 (no id) for anything else.
int DetectionClassId(const QJsonValue& value);

// "unknown class <id>": how a class id that no project class has is shown, e.g.
// polygons left in label files by a class removed in an older version (PS-901).
QString UnknownClassName(int class_id);

// Ids among the keys of `polygon_counts` (class id -> polygon count) that no class
// in `classes` has, in ascending order.
QList<int> UnknownClassIds(const QVector<ProjectClass>& classes,
                           const QMap<int, int>& polygon_counts);

// "2 x unknown class 4, 1 x unknown class 7" for the unknown ids in
// `polygon_counts`, or empty when every id belongs to a class.
QString UnknownClassSummary(const QVector<ProjectClass>& classes,
                            const QMap<int, int>& polygon_counts);

#endif  // CLASSLOOKUP_H
