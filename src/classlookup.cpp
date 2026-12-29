#include "classlookup.h"

#include <limits>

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

namespace
{

const ProjectClass* FindClassByName(const QVector<ProjectClass>& classes, const QString& name)
{
  for (const ProjectClass& cls : classes)
  {
    if (cls.name == name)
      return &cls;
  }
  return nullptr;
}

}  // namespace

DetectionClass ResolveDetectionClass(ProjectConfig& config, const QString& name, int class_id)
{
  const QVector<ProjectClass>& classes = config.GetClasses();
  if (name.isEmpty() && class_id >= 0)
  {
    if (const ProjectClass* cls = FindClassById(classes, class_id))
      return {cls->id, cls->name, false};
  }
  const QString class_name = !name.isEmpty()  ? name
                             : class_id >= 0 ? QString("Class_%1").arg(class_id)
                                             : QString("Unnamed");
  if (const ProjectClass* cls = FindClassByName(classes, class_name))
    return {cls->id, cls->name, false};

  const QColor color = QColor::fromHsv((classes.size() * 137) % 360, 200, 200);
  config.AddClass(class_name, color);
  return {config.GetClasses().last().id, class_name, true};
}

int DetectionClassId(const QJsonValue& value)
{
  if (value.isDouble())
  {
    const double number = value.toDouble();
    if (number >= 0 && number <= std::numeric_limits<int>::max() &&
        number == static_cast<int>(number))
      return static_cast<int>(number);
    return -1;
  }
  if (value.isString())
  {
    const QString text = value.toString();
    for (const QChar c : text)
    {
      if (c < u'0' || c > u'9')
        return -1;
    }
    bool ok = false;
    const int id = text.toInt(&ok);  // fails on empty text and on overflow
    return ok ? id : -1;
  }
  return -1;
}

QString UnknownClassName(int class_id)
{
  return QString("unknown class %1").arg(class_id);
}

QList<int> UnknownClassIds(const QVector<ProjectClass>& classes,
                           const QMap<int, int>& polygon_counts)
{
  QList<int> unknown;
  for (auto it = polygon_counts.cbegin(); it != polygon_counts.cend(); ++it)
  {
    if (FindClassById(classes, it.key()) == nullptr)
      unknown.append(it.key());
  }
  return unknown;  // QMap keys are already sorted
}

QString UnknownClassSummary(const QVector<ProjectClass>& classes,
                            const QMap<int, int>& polygon_counts)
{
  QStringList parts;
  for (const int class_id : UnknownClassIds(classes, polygon_counts))
  {
    parts.append(
        QString("%1 x %2").arg(polygon_counts.value(class_id)).arg(UnknownClassName(class_id)));
  }
  return parts.join(", ");
}
