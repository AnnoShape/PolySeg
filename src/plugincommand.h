#ifndef PLUGINCOMMAND_H
#define PLUGINCOMMAND_H

#include <QMap>
#include <QString>
#include <QStringList>

struct PluginConfig;

// Builds the program and argument list of an AI plugin call. No shell is
// involved: the result goes to QProcess::start(program, arguments) as is, so
// every argument reaches the plugin unchanged, whatever characters it holds.
//
// Rules:
// - `command` and the argument template are split into words with
//   QProcess::splitCommand (double quotes group words, `"""` is a literal
//   quote) BEFORE any {variable} is substituted. A substituted value always
//   stays inside the word it was placed in: spaces, quotes, `;`, `$()` and
//   backslashes in an image path never create or join arguments.
// - Substitution is a single pass per word: a value that itself contains
//   `{name}` is not expanded again. Unknown placeholders are left as they are.
// - Exception: an unquoted `command` that names an existing file (absolute,
//   or relative to the project and containing a directory separator) is one
//   word even when it contains spaces, e.g. `/opt/my tools/python3`.
// - An unbalanced double quote in `command` or in the template is an error.
// - The first word of `command` is the program, the remaining words are
//   passed before the script. When `interpreter` is set it replaces that
//   program (the other words of `command` are kept). `interpreter` is a single
//   path and is never split, so it may contain spaces.
// - Relative paths (an interpreter or program containing a directory
//   separator, the script) are resolved against the project directory, which
//   is also the working directory of the plugin process. A bare interpreter or
//   program name such as `python3` is looked up in PATH.
// - Argument order: [words of command after the first] [script] [template].
namespace plugincommand
{

// Program names under which Python 3 is looked up in PATH, preferred first:
// `python3`, or `python` and the launcher `py` on Windows, where installers
// provide no `python3`.
QStringList PythonCommands();

struct Invocation
{
  QString program;
  QStringList arguments;
  QString error;  // Set when nothing can be run (e.g. no program configured).

  bool IsValid() const { return error.isEmpty(); }
};

// Resolves `path` against `project_dir` when it is relative. Empty stays empty.
QString ResolveProjectPath(const QString& path, const QString& project_dir);

// Inverse of ResolveProjectPath for paths picked in a file dialog: a path
// inside `project_dir` becomes relative to it, so the project stays
// relocatable. Paths outside the project (or with no project) are unchanged.
QString ToProjectPath(const QString& path, const QString& project_dir);

// Replaces every `{name}` in `word` whose name is a key of `variables`.
QString SubstituteVariables(const QString& word, const QMap<QString, QString>& variables);

// Splits `args_template` into words, then substitutes variables in each word.
QStringList ExpandArguments(const QString& args_template, const QMap<QString, QString>& variables);

// Builds the plugin invocation for detect, batch detect or train.
// `args_field` names the setting `args_template` comes from in error messages.
Invocation Build(const PluginConfig& plugin, const QString& args_template,
                 const QMap<QString, QString>& variables, const QString& project_dir,
                 const QString& args_field = QStringLiteral("arguments"));

// Human-readable command line for logs (words with special characters quoted).
QString FormatForLog(const Invocation& invocation);

// Migration of the legacy "env_setup" field (a shell snippet run before the
// plugin in `bash -c`). `source X/bin/activate` or `. X/bin/activate`, with X
// optionally quoted and an optional trailing `&&`, maps to `X/bin/python`.
// Returns an empty string when `env_setup` has any other form.
QString InterpreterFromEnvSetup(const QString& env_setup);

// User-facing notice for an env_setup value that could not be migrated and is
// therefore ignored. Empty when `env_setup` is empty.
QString IgnoredEnvSetupNotice(const QString& env_setup);

// The env_setup value to keep when plugin settings are saved with
// `interpreter`. A legacy value is dropped only once an interpreter replaces
// it; otherwise it is kept, so saving unrelated settings loses nothing.
QString EnvSetupToSave(const QString& env_setup, const QString& interpreter);

}  // namespace plugincommand

#endif  // PLUGINCOMMAND_H
