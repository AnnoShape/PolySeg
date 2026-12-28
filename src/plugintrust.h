#ifndef PLUGINTRUST_H
#define PLUGINTRUST_H

#include <QByteArray>
#include <QMap>
#include <QString>

#include <functional>

class QSettings;
struct PluginConfig;

// Per-user trust for the plugin command of a project. Projects are shared, so
// opening someone else's project must not run its plugin without consent.
//
// The fingerprint is a SHA-256 over everything that decides what runs:
// - enabled flag, command, interpreter, detect and train argument templates
//   and the plugin settings (they are substituted into the arguments);
// - the program: a bare name as found in PATH, each symlink hop and the
//   canonical target; its content when the target lies inside the project,
//   and the pyvenv.cfg of a venv inside the project;
// - the resolved script path and the script content;
// - code files (.py, .so, .sh, ... and executables) under the script's folder,
//   recursively, skipping venv/.venv/__pycache__/.git/node_modules; capped at
//   2000 files / 256 MiB (beyond that the fingerprint marks it truncated).
// Not covered: site-packages of a venv, data files (models, configs).
// Only regular files are read (in chunks, max 256 MiB each), so a FIFO or
// device in place of the script cannot block.
// The trusted fingerprint is stored per project in the user's settings, never
// in the project file.
namespace plugintrust
{

enum class Decision
{
  kTrusted,  // The stored fingerprint for this project matches.
  kNew,      // No fingerprint is stored for this project.
  kChanged,  // A different fingerprint is stored: the plugin or script changed.
};

// Hex SHA-256 fingerprint of the plugin as configured for `project_dir`.
// A missing or unreadable script hashes differently from any readable one.
QByteArray Fingerprint(const PluginConfig& plugin, const QString& project_dir);

// Key under which the fingerprint of `project_dir` is stored.
QString ProjectKey(const QString& project_dir);

// Storage of trusted fingerprints, keyed by ProjectKey().
class TrustStore
{
 public:
  virtual ~TrustStore() = default;
  virtual QByteArray Get(const QString& key) const = 0;  // Empty when unknown.
  virtual void Set(const QString& key, const QByteArray& fingerprint) = 0;
};

// Trust store in QSettings (group "plugin_trust"). Does not own `settings`.
class SettingsTrustStore : public TrustStore
{
 public:
  explicit SettingsTrustStore(QSettings* settings);
  QByteArray Get(const QString& key) const override;
  void Set(const QString& key, const QByteArray& fingerprint) override;

 private:
  QSettings* settings_;
};

// In-memory trust store (tests, or a session that must not persist trust).
class MemoryTrustStore : public TrustStore
{
 public:
  QByteArray Get(const QString& key) const override { return entries_.value(key); }
  void Set(const QString& key, const QByteArray& fingerprint) override
  {
    entries_[key] = fingerprint;
  }

 private:
  QMap<QString, QByteArray> entries_;
};

Decision Decide(const TrustStore& store, const QString& key, const QByteArray& fingerprint);

// What the user is asked to trust.
struct PromptInfo
{
  Decision decision = Decision::kNew;
  // Full command lines with plugin settings substituted; per-run variables
  // such as {image} stay as placeholders.
  QString detect_command;
  QString train_command;
  QString serve_command;   // Empty without serve mode.
  QString script_path;     // Resolved script path.
};

// Returns true when the user chooses "Run and trust".
using PromptFn = std::function<bool(const PromptInfo&)>;

// True when the plugin may run. Trusted plugins run without a prompt; a new
// or changed plugin runs only after `prompt` agrees, and its fingerprint is
// then stored. A denial stores nothing, so the next run asks again.
bool EnsureTrusted(const PluginConfig& plugin, const QString& project_dir, TrustStore& store,
                   const PromptFn& prompt);

// True when PolySeg must refuse to start: effective uid 0 without the
// override POLYSEG_ALLOW_ROOT=1 (for CI containers that only run as root).
bool RefuseRoot(unsigned int effective_uid, const QByteArray& allow_root_env);

}  // namespace plugintrust

#endif  // PLUGINTRUST_H
