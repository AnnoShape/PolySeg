#include "classlookup.h"

const ProjectClass* FindClassById(const QVector<ProjectClass>& classes, int class_id)
{
  const int position = ClassPositionById(classes, class_id);
  return position >= 0 ? &classes[position] : nullptr;
}

int ClassPositionById(const QVector<ProjectClass>& classes, int class_id)
{
  for (int i = 0; i < classes.size(); ++i)
  {
    if (classes[i].id == class_id)
      return i;
  }
  return -1;
}

QVector<QColor> ClassColorTableById(const QVector<ProjectClass>& classes, const QColor& fallback)
{
  QVector<QColor> colors;
  for (const ProjectClass& pc : classes)
  {
    if (pc.id < 0)
      continue;
    if (colors.size() <= pc.id)
      colors.resize(pc.id + 1, fallback);
    colors[pc.id] = pc.color;
  }
  return colors;
}

QStringList ClassNamesById(const QVector<ProjectClass>& classes)
{
  QStringList names;
  for (const ProjectClass& pc : classes)
  {
    if (pc.id < 0)
      continue;
    while (names.size() <= pc.id)
      names.append(QString());
    names[pc.id] = pc.name;
  }
  return names;
}

QString ClassPositionText(const QVector<ProjectClass>& classes, int class_id)
{
  const int position = ClassPositionById(classes, class_id);
  if (position < 0)
    return QString();
  return QString("%1 [%2/%3]").arg(classes[position].name).arg(position + 1).arg(classes.size());
}
