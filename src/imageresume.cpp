#include "imageresume.h"

#include <QCryptographicHash>
#include <QFileInfo>
#include <QSettings>

namespace imageresume
{

QString SettingsKey(const QString& project_file)
{
  const QFileInfo info(project_file);
  const QString canonical = info.canonicalFilePath();
  const QString path = canonical.isEmpty() ? info.absoluteFilePath() : canonical;
  const QByteArray hash = QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha1);
  return QStringLiteral("LastImage/") + QString::fromLatin1(hash.toHex());
}

void Store(QSettings& settings, const QString& project_file, const QString& image_name)
{
  settings.setValue(SettingsKey(project_file), image_name);
}

int Restore(const QSettings& settings, const QString& project_file, const QStringList& images)
{
  const QString name = settings.value(SettingsKey(project_file)).toString();
  if (name.isEmpty())
    return 0;
  const int index = static_cast<int>(images.indexOf(name));
  return index >= 0 ? index : 0;
}

}  // namespace imageresume
