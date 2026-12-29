#include "trainingdataset.h"

#include <QMap>

#include <algorithm>

#include "projectconfig.h"

namespace trainingdataset
{

namespace
{

// Escape sequence for a character a double-quoted YAML scalar cannot contain
// as is; empty when it can.
QString Escape(char16_t c)
{
  switch (c)
  {
    case u'\\':
      return QStringLiteral("\\\\");
    case u'"':
      return QStringLiteral("\\\"");
    case u'\0':
      return QStringLiteral("\\0");
    case u'\t':
      return QStringLiteral("\\t");
    case u'\n':
      return QStringLiteral("\\n");
    case u'\r':
      return QStringLiteral("\\r");
    case 0x85:
      return QStringLiteral("\\N");
    case 0x2028:
      return QStringLiteral("\\L");
    case 0x2029:
      return QStringLiteral("\\P");
    default:
      break;
  }
  // Outside the YAML printable set (c-printable), or the BOM a parser may strip.
  if (c < 0x20 || (c >= 0x7F && c <= 0x9F))
  {
    return QStringLiteral("\\x%1").arg(static_cast<int>(c), 2, 16, QLatin1Char('0'));
  }
  if (c == 0xFEFF || c == 0xFFFE || c == 0xFFFF)
  {
    return QStringLiteral("\\u%1").arg(static_cast<int>(c), 4, 16, QLatin1Char('0'));
  }
  return QString();
}

}  // namespace

QString YamlQuote(const QString& text)
{
  QString quoted = QStringLiteral("\"");
  for (const QChar ch : text)
  {
    const QString escape = Escape(ch.unicode());
    if (escape.isEmpty())
    {
      quoted += ch;
    }
    else
    {
      quoted += escape;
    }
  }
  quoted += QLatin1Char('"');
  return quoted;
}

QByteArray DataYaml(const QString& project_dir, const QVector<ProjectClass>& classes,
                    const SplitPresence& splits)
{
  QMap<int, QString> names;
  int nc = 0;
  for (const ProjectClass& cls : classes)
  {
    if (cls.id < 0) continue;  // not written to label files
    names.insert(cls.id, cls.name);
    nc = std::max(nc, cls.id + 1);
  }

  QString yaml;
  yaml += "# Dataset Configuration\n";
  yaml += "path: " + YamlQuote(project_dir) + "\n";
  yaml += "train: splits/train.txt\n";
  // An empty val split would stop the trainer: validate on the training images instead.
  yaml += splits.val ? QStringLiteral("val: splits/val.txt\n")
                     : QStringLiteral("val: splits/train.txt  # no validation images\n");
  if (splits.test)
  {
    yaml += "test: splits/test.txt\n";
  }
  yaml += "\n";
  yaml += "# Classes (label class ids; ids without a class are named _unused_<id>)\n";
  yaml += nc == 0 ? QStringLiteral("names: {}\n") : QStringLiteral("names:\n");
  for (int id = 0; id < nc; ++id)
  {
    const QString name = names.value(id, QStringLiteral("_unused_%1").arg(id));
    yaml += QStringLiteral("  %1: %2\n").arg(QString::number(id), YamlQuote(name));
  }
  yaml += "\n# Number of classes (highest class id + 1)\n";
  yaml += QStringLiteral("nc: %1\n").arg(nc);
  return yaml.toUtf8();
}

}  // namespace trainingdataset
