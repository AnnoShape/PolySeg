#include "plugintrust.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>

#include "plugincommand.h"
#include "projectconfig.h"

namespace plugintrust
{

namespace
{

const QString kSettingsGroup = QStringLiteral("plugin_trust");

// Length-prefixed, so ("ab", "c") and ("a", "bc") hash differently.
void AddField(QCryptographicHash& hash, const QByteArray& value)
{
  hash.addData(QByteArray::number(value.size()) + ':');
  hash.addData(value);
}

// Content of a file; the prefixes keep an unreadable file distinct from any
// readable one.
QByteArray FileContent(const QString& path)
{
  QFile file(path);
  if (path.isEmpty() || !file.open(QIODevice::ReadOnly))
  {
    return QByteArrayLiteral("<unreadable>");
  }
  return QByteArrayLiteral("<file>") + file.readAll();
}

// A program shipped inside the project (e.g. venv/bin/python) can be replaced
// by whoever shares the project, so it is identified by more than its path:
// a symlink by its target, a regular file by its content.
QByteArray ProgramIdentity(const QString& program, const QString& project_dir)
{
  const QFileInfo info(program);
  const QString project = QDir::cleanPath(QDir(project_dir).absolutePath()) + '/';
  if (project_dir.isEmpty() || !info.isAbsolute() ||
      !QDir::cleanPath(info.absoluteFilePath()).startsWith(project))
  {
    return QByteArray();
  }
  if (info.isSymLink())
  {
    return QByteArrayLiteral("<link>") + info.symLinkTarget().toUtf8();
  }
  return FileContent(program);
}

}  // namespace

QByteArray Fingerprint(const PluginConfig& plugin, const QString& project_dir)
{
  const QString script = plugincommand::ResolveProjectPath(plugin.script_path, project_dir);
  const QString program = plugincommand::Build(plugin, QString(), {}, project_dir).program;

  QCryptographicHash hash(QCryptographicHash::Sha256);
  AddField(hash, QByteArrayLiteral("polyseg-plugin-trust-v1"));
  AddField(hash, plugin.command.toUtf8());
  AddField(hash, plugin.interpreter.toUtf8());
  AddField(hash, program.toUtf8());
  AddField(hash, ProgramIdentity(program, project_dir));
  AddField(hash, plugin.detect_args.toUtf8());
  AddField(hash, plugin.train_args.toUtf8());
  AddField(hash, script.toUtf8());
  AddField(hash, FileContent(script));
  return hash.result().toHex();
}

QString ProjectKey(const QString& project_dir)
{
  // QSettings treats '/' in keys as groups, so the path itself is hashed.
  const QString path = QDir::cleanPath(QFileInfo(project_dir).absoluteFilePath());
  return QString::fromLatin1(
      QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha256).toHex());
}

SettingsTrustStore::SettingsTrustStore(QSettings* settings) : settings_(settings) {}

QByteArray SettingsTrustStore::Get(const QString& key) const
{
  return settings_->value(kSettingsGroup + '/' + key).toByteArray();
}

void SettingsTrustStore::Set(const QString& key, const QByteArray& fingerprint)
{
  settings_->setValue(kSettingsGroup + '/' + key, fingerprint);
  settings_->sync();
}

Decision Decide(const TrustStore& store, const QString& key, const QByteArray& fingerprint)
{
  const QByteArray stored = store.Get(key);
  if (stored.isEmpty())
  {
    return Decision::kNew;
  }
  return stored == fingerprint ? Decision::kTrusted : Decision::kChanged;
}

bool EnsureTrusted(const PluginConfig& plugin, const QString& project_dir, TrustStore& store,
                   const PromptFn& prompt)
{
  const QString key = ProjectKey(project_dir);
  const QByteArray fingerprint = Fingerprint(plugin, project_dir);
  const Decision decision = Decide(store, key, fingerprint);
  if (decision == Decision::kTrusted)
  {
    return true;
  }

  PromptInfo info;
  info.decision = decision;
  info.detect_command = plugincommand::FormatForLog(
      plugincommand::Build(plugin, plugin.detect_args, {}, project_dir));
  info.train_command = plugincommand::FormatForLog(
      plugincommand::Build(plugin, plugin.train_args, {}, project_dir));
  info.script_path = plugincommand::ResolveProjectPath(plugin.script_path, project_dir);
  if (!prompt || !prompt(info))
  {
    return false;
  }
  store.Set(key, fingerprint);
  return true;
}

bool RefuseRoot(unsigned int effective_uid, const QByteArray& allow_root_env)
{
  return effective_uid == 0 && allow_root_env != "1";
}

}  // namespace plugintrust
