#include "plugincommand.h"

#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>

#include "projectconfig.h"

namespace plugincommand
{

namespace
{

bool HasDirectorySeparator(const QString& path)
{
  return path.contains('/') || path.contains('\\');
}

bool NeedsQuotingForLog(const QString& word)
{
  if (word.isEmpty())
  {
    return true;
  }
  static const QRegularExpression kSpecial(QStringLiteral("[\\s\"'\\\\$`;&|<>(){}*?!#~]"));
  return word.contains(kSpecial);
}

// True when `text` ends inside a double-quoted group, following the quoting
// rules of QProcess::splitCommand (`"""` is a literal quote).
bool HasUnbalancedQuote(const QString& text)
{
  bool in_quote = false;
  int quote_count = 0;
  for (const QChar c : text)
  {
    if (c == '"')
    {
      ++quote_count;
      if (quote_count == 3)
      {
        quote_count = 0;
      }
      continue;
    }
    if (quote_count == 1)
    {
      in_quote = !in_quote;
    }
    quote_count = 0;
  }
  if (quote_count == 1)
  {
    in_quote = !in_quote;
  }
  return in_quote;
}

QString UnbalancedQuoteError(const QString& field, const QString& value)
{
  return QStringLiteral("The plugin setting %1 has an unbalanced double quote: %2")
      .arg(field, value);
}

// Words of `command`. An unquoted command naming an existing file is one word
// even when it contains spaces ("/opt/my tools/python3").
QStringList SplitCommand(const QString& command, const QString& project_dir)
{
  const QString trimmed = command.trimmed();
  if (!trimmed.contains('"') && HasDirectorySeparator(trimmed) &&
      QFileInfo(ResolveProjectPath(trimmed, project_dir)).isFile())
  {
    return QStringList{trimmed};
  }
  return QProcess::splitCommand(command);
}

}  // namespace

QStringList PythonCommands()
{
#ifdef Q_OS_WIN
  return {QStringLiteral("python"), QStringLiteral("py")};
#else
  return {QStringLiteral("python3")};
#endif
}

QString ResolveProjectPath(const QString& path, const QString& project_dir)
{
  if (path.isEmpty() || project_dir.isEmpty() || !QDir::isRelativePath(path))
  {
    return path;
  }
  return QDir::cleanPath(QDir(project_dir).filePath(path));
}

QString ToProjectPath(const QString& path, const QString& project_dir)
{
  if (path.isEmpty() || project_dir.isEmpty() || QDir::isRelativePath(path))
  {
    return path;
  }
  const QString relative = QDir(project_dir).relativeFilePath(path);
  if (relative.isEmpty() || relative == QStringLiteral(".") || relative == QStringLiteral("..") ||
      relative.startsWith(QStringLiteral("../")) || !QDir::isRelativePath(relative))
  {
    return path;  // outside the project, the project itself, or another drive
  }
  return relative;
}

QString SubstituteVariables(const QString& word, const QMap<QString, QString>& variables)
{
  QString result;
  qsizetype pos = 0;
  while (pos < word.size())
  {
    const qsizetype open = word.indexOf('{', pos);
    const qsizetype close = open < 0 ? -1 : word.indexOf('}', open + 1);
    if (close < 0)
    {
      result += word.mid(pos);
      break;
    }

    const QString name = word.mid(open + 1, close - open - 1);
    auto it = variables.constFind(name);
    if (it != variables.constEnd())
    {
      result += word.mid(pos, open - pos);
      result += it.value();
      pos = close + 1;
    }
    else
    {
      // Not a known placeholder: keep the brace and continue right after it,
      // so "{{image}}" still expands the inner placeholder.
      result += word.mid(pos, open - pos + 1);
      pos = open + 1;
    }
  }
  return result;
}

QStringList ExpandArguments(const QString& args_template, const QMap<QString, QString>& variables)
{
  QStringList arguments;
  for (const QString& word : QProcess::splitCommand(args_template))
  {
    arguments.append(SubstituteVariables(word, variables));
  }
  return arguments;
}

Invocation Build(const PluginConfig& plugin, const QString& args_template,
                 const QMap<QString, QString>& variables, const QString& project_dir,
                 const QString& args_field)
{
  Invocation invocation;
  if (HasUnbalancedQuote(plugin.command))
  {
    invocation.error = UnbalancedQuoteError(QStringLiteral("command"), plugin.command);
    return invocation;
  }
  if (HasUnbalancedQuote(args_template))
  {
    invocation.error = UnbalancedQuoteError(args_field, args_template);
    return invocation;
  }

  QStringList command_words = SplitCommand(plugin.command, project_dir);
  const QString interpreter = plugin.interpreter.trimmed();

  if (!interpreter.isEmpty())
  {
    // Like the program in `command`: a bare name is looked up in PATH.
    invocation.program =
        HasDirectorySeparator(interpreter) ? ResolveProjectPath(interpreter, project_dir)
                                           : interpreter;
  }
  else if (!command_words.isEmpty())
  {
    const QString& program = command_words.first();
    invocation.program =
        HasDirectorySeparator(program) ? ResolveProjectPath(program, project_dir) : program;
  }
  else
  {
    invocation.error = QStringLiteral("No plugin command or interpreter is configured.");
    return invocation;
  }

  if (!command_words.isEmpty())
  {
    command_words.removeFirst();
  }
  invocation.arguments = command_words;

  if (!plugin.script_path.isEmpty())
  {
    invocation.arguments.append(ResolveProjectPath(plugin.script_path, project_dir));
  }
  invocation.arguments.append(ExpandArguments(args_template, variables));
  return invocation;
}

QString FormatForLog(const Invocation& invocation)
{
  QStringList words;
  words.reserve(invocation.arguments.size() + 1);
  for (const QString& word : QStringList{invocation.program} + invocation.arguments)
  {
    if (NeedsQuotingForLog(word))
    {
      QString escaped = word;
      escaped.replace('\'', QStringLiteral("'\\''"));
      words.append('\'' + escaped + '\'');
    }
    else
    {
      words.append(word);
    }
  }
  return words.join(' ');
}

QString InterpreterFromEnvSetup(const QString& env_setup)
{
  // source|. followed by one path (double-quoted, single-quoted or bare) and an
  // optional trailing "&&". Paths using shell expansion ($, backticks) or
  // escapes are not migrated.
  static const QRegularExpression kActivate(
      QStringLiteral("^\\s*(?:source|\\.)\\s+"
                     "(?:\"([^\"$`\\\\]*)\"|'([^']*)'|([^\\s\"'$`\\\\;&|<>()]+))"
                     "\\s*(?:&&\\s*)?$"));
  const QRegularExpressionMatch match = kActivate.match(env_setup);
  if (!match.hasMatch())
  {
    return QString();
  }

  QString path = match.captured(1);
  if (path.isEmpty())
  {
    path = match.captured(2);
  }
  if (path.isEmpty())
  {
    path = match.captured(3);
    // bash expands a leading ~ only outside quotes.
    if (path.startsWith(QStringLiteral("~/")))
    {
      path = QDir::homePath() + path.mid(1);
    }
  }

  static const QString kSuffix = QStringLiteral("bin/activate");
  if (!path.endsWith(kSuffix))
  {
    return QString();
  }
  if (path.size() > kSuffix.size() && path.at(path.size() - kSuffix.size() - 1) != '/')
  {
    return QString();  // e.g. "mybin/activate"
  }
  path.chop(QStringLiteral("activate").size());
  return path + QStringLiteral("python");
}

QString IgnoredEnvSetupNotice(const QString& env_setup)
{
  if (env_setup.trimmed().isEmpty())
  {
    return QString();
  }
  return QStringLiteral(
             "The plugin setting env_setup (\"%1\") is no longer supported and is ignored: "
             "plugins are started without a shell. Set an interpreter (for example "
             "venv/bin/python) instead; the plugin now runs with the plain command.")
      .arg(env_setup.trimmed());
}

QString EnvSetupToSave(const QString& env_setup, const QString& interpreter)
{
  return interpreter.trimmed().isEmpty() ? env_setup : QString();
}

}  // namespace plugincommand
