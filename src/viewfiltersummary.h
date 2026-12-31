#ifndef VIEWFILTERSUMMARY_H
#define VIEWFILTERSUMMARY_H

#include <QCoreApplication>
#include <QString>
#include <QStringList>

// Text of the permanent status bar indicator for the polygon display filters
// that hide annotations (Hide Polygons, Current Class Only, Outlines Only,
// single objects unchecked in the object list).
// Empty when every polygon is drawn normally, so the indicator disappears.
inline QString ViewFilterSummary(bool polygons_hidden, bool current_class_only, bool outlines_only,
                                 int hidden_objects = 0)
{
  if (polygons_hidden)
  {
    return QCoreApplication::translate("ViewFilter", "Polygons hidden (H)");
  }
  QStringList parts;
  if (current_class_only)
  {
    parts << QCoreApplication::translate("ViewFilter", "Current class only (C)");
  }
  if (outlines_only)
  {
    parts << QCoreApplication::translate("ViewFilter", "Outlines only (O)");
  }
  if (hidden_objects > 0)
  {
    parts << QCoreApplication::translate("ViewFilter", "Hidden objects: %1").arg(hidden_objects);
  }
  return parts.join(QStringLiteral(" | "));
}

#endif  // VIEWFILTERSUMMARY_H
