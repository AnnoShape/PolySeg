#include "atomicfile.h"

#include <QSaveFile>

namespace atomicfile
{

namespace
{

void SetError(QString* error, const QString& message)
{
  if (error != nullptr) *error = message;
}

}  // namespace

bool WriteFile(const QString& path, const std::function<bool(QIODevice&)>& writer, Mode /*mode*/,
               QString* error)
{
  QSaveFile file(path);
  // No QIODevice::Text in either mode, see Mode.
  if (!file.open(QIODevice::WriteOnly))
  {
    SetError(error, QString("Cannot open %1 for writing: %2").arg(path, file.errorString()));
    return false;
  }

  if (!writer(file))
  {
    // Discards the temporary file; the target is left untouched.
    file.cancelWriting();
    SetError(error, QString("Writing %1 was aborted: %2").arg(path, file.errorString()));
    return false;
  }

  // commit() also reports any earlier write error (QSaveFile remembers it).
  if (!file.commit())
  {
    SetError(error, QString("Cannot save %1: %2").arg(path, file.errorString()));
    return false;
  }
  return true;
}

bool WriteFile(const QString& path, const QByteArray& data, Mode mode, QString* error)
{
  return WriteFile(
      path, [&data](QIODevice& device) { return device.write(data) == data.size(); }, mode, error);
}

}  // namespace atomicfile
