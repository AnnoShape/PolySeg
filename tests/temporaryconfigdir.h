#ifndef TEMPORARYCONFIGDIR_H
#define TEMPORARYCONFIGDIR_H

#include <QByteArray>
#include <QStandardPaths>
#include <QString>
#include <QTemporaryDir>

// While it lives, QStandardPaths::GenericConfigLocation is a temporary folder, so that tests can
// write own palettes without touching the ones of the user. QSettings::setPath() does not do that.
class TemporaryConfigDir
{
 public:
  TemporaryConfigDir()
      : had_value_(qEnvironmentVariableIsSet(kVariable)), old_value_(qgetenv(kVariable))
  {
    qputenv(kVariable, dir_.path().toLocal8Bit());
  }
  ~TemporaryConfigDir()
  {
    if (had_value_)
      qputenv(kVariable, old_value_);
    else
      qunsetenv(kVariable);
  }
  TemporaryConfigDir(const TemporaryConfigDir&) = delete;
  TemporaryConfigDir& operator=(const TemporaryConfigDir&) = delete;

  // False where the variable has no effect (not Linux): the test must not write then.
  bool IsActive() const
  {
    return dir_.isValid() &&
           QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) == dir_.path();
  }

 private:
  static constexpr char kVariable[] = "XDG_CONFIG_HOME";
  QTemporaryDir dir_;
  bool had_value_;
  QByteArray old_value_;
};

#endif  // TEMPORARYCONFIGDIR_H
