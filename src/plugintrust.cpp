#include "plugintrust.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>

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

constexpr qint64 kMaxFileBytes = 256LL * 1024 * 1024;
constexpr qint64 kMaxFolderBytes = 256LL * 1024 * 1024;
constexpr int kMaxFolderFiles = 2000;
constexpr int kMaxFolderEntries = 50000;
constexpr int kMaxLinkHops = 40;

// Digest of a regular file's content, streamed in chunks. Anything else (a
// FIFO, a device, a directory) is never opened, so it cannot block. The
// prefixes keep missing, special, unreadable and oversized files distinct.
QByteArray ContentDigest(const QString& path)
{
  const QFileInfo info(path);
  if (path.isEmpty() || !info.exists())
  {
    return QByteArrayLiteral("<missing>");
  }
  if (!info.isFile())
  {
    return QByteArrayLiteral("<not a regular file>");
  }
  if (info.size() > kMaxFileBytes)
  {
    return QByteArrayLiteral("<too large>") + QByteArray::number(info.size());
  }
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly))
  {
    return QByteArrayLiteral("<unreadable>");
  }
  QCryptographicHash content(QCryptographicHash::Sha256);
  qint64 total = 0;
  while (!file.atEnd() && total <= kMaxFileBytes)
  {
    const QByteArray chunk = file.read(1024 * 1024);
    if (chunk.isEmpty())
    {
      break;
    }
    total += chunk.size();
    content.addData(chunk);
  }
  if (total > kMaxFileBytes)
  {
    return QByteArrayLiteral("<too large>");
  }
  return QByteArrayLiteral("<file>") + content.result().toHex();
}

bool IsInside(const QString& path, const QString& project_dir)
{
  if (project_dir.isEmpty())
  {
    return false;
  }
  // Both spellings of the root: the path may or may not be canonical.
  const QString canonical_root = QFileInfo(project_dir).canonicalFilePath();
  const QString clean_root = QDir::cleanPath(QFileInfo(project_dir).absoluteFilePath());
  const QString clean = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
  return (!canonical_root.isEmpty() && clean.startsWith(canonical_root + '/')) ||
         clean.startsWith(clean_root + '/');
}

// What actually runs for `program`: a bare name as found in PATH, every
// symlink hop, the canonical target, and the target's content when it lies
// inside the project (whoever shares the project can replace it). A venv
// inside the project also contributes its pyvenv.cfg.
void AddProgramIdentity(QCryptographicHash& hash, const QString& program,
                        const QString& project_dir)
{
  QString path = program;
  if (!program.contains('/') && !program.contains('\\'))
  {
    path = QStandardPaths::findExecutable(program);
    AddField(hash, path.toUtf8());
  }
  if (path.isEmpty())
  {
    return;
  }

  QFileInfo hop(path);
  for (int i = 0; i < kMaxLinkHops && hop.isSymLink(); ++i)
  {
    AddField(hash, QByteArrayLiteral("<link>") + hop.symLinkTarget().toUtf8());
    hop = QFileInfo(hop.symLinkTarget());
  }
  const QString canonical = QFileInfo(path).canonicalFilePath();
  AddField(hash, canonical.toUtf8());
  if (IsInside(canonical, project_dir))
  {
    AddField(hash, ContentDigest(canonical));
  }
  if (IsInside(path, project_dir))
  {
    QDir venv = QFileInfo(path).absoluteDir();
    venv.cdUp();
    AddField(hash, ContentDigest(venv.filePath(QStringLiteral("pyvenv.cfg"))));
  }
}

bool IsCodeFile(const QFileInfo& info)
{
  static const QStringList kSuffixes = {
      "py",  "pyw", "pyc", "pyx", "pyd", "so", "dylib", "dll", "exe", "sh",  "bash", "zsh",
      "pth", "js",  "mjs", "rb",  "pl",  "pm", "r",     "jl",  "lua", "bat", "cmd",  "ps1"};
  return kSuffixes.contains(info.suffix().toLower()) ||
         (info.permissions() & (QFileDevice::ExeOwner | QFileDevice::ExeUser)) != 0;
}

struct FolderBudget
{
  int entries = 0;
  int files = 0;
  qint64 bytes = 0;
  bool exceeded = false;
};

// Code files under `dir` in sorted path order, relative to `root`. Skips
// symlinked directories and virtual environment, cache and VCS folders.
void AddFolder(QCryptographicHash& hash, const QDir& dir, const QDir& root, FolderBudget& budget)
{
  static const QStringList kSkippedDirs = {"venv", ".venv", "__pycache__", ".git",
                                           "node_modules"};
  const QFileInfoList entries = dir.entryInfoList(
      QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden, QDir::Name);
  for (const QFileInfo& entry : entries)
  {
    if (budget.exceeded || ++budget.entries > kMaxFolderEntries)
    {
      budget.exceeded = true;
      return;
    }
    if (entry.isDir())
    {
      if (!entry.isSymLink() && !kSkippedDirs.contains(entry.fileName()))
      {
        AddFolder(hash, QDir(entry.filePath()), root, budget);
      }
      continue;
    }
    if (!entry.isFile() || !IsCodeFile(entry))
    {
      continue;
    }
    budget.bytes += entry.size();
    if (++budget.files > kMaxFolderFiles || budget.bytes > kMaxFolderBytes)
    {
      budget.exceeded = true;
      return;
    }
    AddField(hash, root.relativeFilePath(entry.filePath()).toUtf8());
    AddField(hash, ContentDigest(entry.filePath()));
  }
}

QString ExpandedCommand(const PluginConfig& plugin, const QString& args_template,
                        const QString& project_dir)
{
  return plugincommand::FormatForLog(
      plugincommand::Build(plugin, args_template, plugin.settings, project_dir));
}

}  // namespace

QByteArray Fingerprint(const PluginConfig& plugin, const QString& project_dir)
{
  const QString script = plugincommand::ResolveProjectPath(plugin.script_path, project_dir);
  const QString program = plugincommand::Build(plugin, QString(), {}, project_dir).program;

  QCryptographicHash hash(QCryptographicHash::Sha256);
  AddField(hash, QByteArrayLiteral("polyseg-plugin-trust-v2"));
  AddField(hash, plugin.enabled ? QByteArrayLiteral("enabled") : QByteArrayLiteral("disabled"));
  AddField(hash, plugin.command.toUtf8());
  AddField(hash, plugin.interpreter.toUtf8());
  AddField(hash, program.toUtf8());
  AddProgramIdentity(hash, program, project_dir);
  AddField(hash, plugin.detect_args.toUtf8());
  AddField(hash, plugin.train_args.toUtf8());
  // Settings are substituted into the arguments (QMap iterates sorted by key).
  AddField(hash, QByteArray::number(plugin.settings.size()));
  for (auto it = plugin.settings.cbegin(); it != plugin.settings.cend(); ++it)
  {
    AddField(hash, it.key().toUtf8());
    AddField(hash, it.value().toUtf8());
  }
  AddField(hash, script.toUtf8());
  AddField(hash, ContentDigest(script));
  if (!script.isEmpty())
  {
    const QDir folder = QFileInfo(script).absoluteDir();
    FolderBudget budget;
    AddFolder(hash, folder, folder, budget);
    AddField(hash, budget.exceeded ? QByteArrayLiteral("<folder truncated>") : QByteArray());
  }
  // Only when set, so plugins trusted before serve mode existed stay trusted.
  if (!plugin.serve_args.isEmpty())
  {
    AddField(hash, QByteArrayLiteral("serve_args"));
    AddField(hash, plugin.serve_args.toUtf8());
  }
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
  info.detect_command = ExpandedCommand(plugin, plugin.detect_args, project_dir);
  info.train_command = ExpandedCommand(plugin, plugin.train_args, project_dir);
  if (!plugin.serve_args.isEmpty())
  {
    info.serve_command = ExpandedCommand(plugin, plugin.serve_args, project_dir);
  }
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
