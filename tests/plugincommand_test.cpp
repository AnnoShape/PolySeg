#include "plugincommand.h"

#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <memory>

#include "projectconfig.h"

namespace
{

using plugincommand::Build;
using plugincommand::ExpandArguments;
using plugincommand::InterpreterFromEnvSetup;
using plugincommand::Invocation;
using plugincommand::SubstituteVariables;

// File names that broke the old "split on spaces + bash -c" command line.
const QString kHostilePaths[] = {
    "/data/my images/leg 01.png",    // space
    "/data/leg;rm -rf ~;.png",       // command separator
    "/data/$(touch pwned).png",      // command substitution
    "/data/`id`.png",                // backtick substitution
    "/data/it's \"quoted\".png",     // single and double quote
    "/data/back\\slash\\n.png",      // backslashes
    "/data/a && b | c > d.png",      // operators and redirection
    "/data/{model}.png",             // a placeholder inside a value
    " /data/leading and trailing ",  // surrounding spaces
};

PluginConfig MakePlugin()
{
  PluginConfig plugin;
  plugin.command = "python3";
  plugin.script_path = "plugins/detector.py";
  plugin.detect_args = "detect --image {image} --model {model}";
  return plugin;
}

}  // namespace

// --- Argument template -------------------------------------------------------

TEST(PluginCommandTest, HostileImagePathStaysOneArgument)
{
  for (const QString& path : kHostilePaths)
  {
    SCOPED_TRACE(path.toStdString());
    const QStringList args = ExpandArguments("detect --image {image} --model {model}",
                                             {{"image", path}, {"model", "best.pt"}});
    EXPECT_EQ(args, (QStringList{"detect", "--image", path, "--model", "best.pt"}));
  }
}

TEST(PluginCommandTest, TemplateIsSplitBeforeSubstitution)
{
  // Quotes in the template group words; the placeholder expands inside the word.
  const QStringList args = ExpandArguments(R"(run --title "{name} result" --out={project}/out)",
                                           {{"name", "a b"}, {"project", "/p q"}});
  EXPECT_EQ(args, (QStringList{"run", "--title", "a b result", "--out=/p q/out"}));
}

TEST(PluginCommandTest, ExtraSpacesInTemplateDoNotCreateEmptyArguments)
{
  EXPECT_EQ(ExpandArguments("  detect   --conf  0.5 ", {}),
            (QStringList{"detect", "--conf", "0.5"}));
  EXPECT_TRUE(ExpandArguments("", {}).isEmpty());
}

TEST(PluginCommandTest, EmptyValueIsPassedAsEmptyArgument)
{
  EXPECT_EQ(ExpandArguments("--model {model} --conf 0.5", {{"model", ""}}),
            (QStringList{"--model", "", "--conf", "0.5"}));
}

TEST(PluginCommandTest, SubstitutionIsSinglePass)
{
  const QMap<QString, QString> vars{{"image", "{model}"}, {"model", "best.pt"}};
  EXPECT_EQ(SubstituteVariables("{image}", vars), "{model}");
  EXPECT_EQ(SubstituteVariables("{image}:{model}", vars), "{model}:best.pt");
}

TEST(PluginCommandTest, UnknownPlaceholdersAndStrayBracesAreKept)
{
  const QMap<QString, QString> vars{{"image", "a.png"}};
  EXPECT_EQ(SubstituteVariables("{unknown}", vars), "{unknown}");
  EXPECT_EQ(SubstituteVariables("{{image}}", vars), "{a.png}");
  EXPECT_EQ(SubstituteVariables("{image", vars), "{image");
  EXPECT_EQ(SubstituteVariables("image}", vars), "image}");
  EXPECT_EQ(SubstituteVariables("{}", vars), "{}");
}

// --- Program and argument list -------------------------------------------------

TEST(PluginCommandTest, BuildsProgramScriptAndArguments)
{
  const Invocation inv = Build(MakePlugin(), MakePlugin().detect_args,
                               {{"image", "/data/my images/a;b.png"}, {"model", "m.pt"}}, "/proj");
  ASSERT_TRUE(inv.IsValid());
  EXPECT_EQ(inv.program, "python3");
  EXPECT_EQ(inv.arguments, (QStringList{"/proj/plugins/detector.py", "detect", "--image",
                                        "/data/my images/a;b.png", "--model", "m.pt"}));
}

TEST(PluginCommandTest, InterpreterReplacesFirstWordOfCommand)
{
  PluginConfig plugin = MakePlugin();
  plugin.command = "python3 -u";
  plugin.interpreter = "venv/bin/python";
  const Invocation inv = Build(plugin, "detect", {}, "/proj dir");
  ASSERT_TRUE(inv.IsValid());
  EXPECT_EQ(inv.program, "/proj dir/venv/bin/python");
  EXPECT_EQ(inv.arguments, (QStringList{"-u", "/proj dir/plugins/detector.py", "detect"}));
}

TEST(PluginCommandTest, BareInterpreterNameIsLookedUpInPath)
{
  PluginConfig plugin = MakePlugin();
  plugin.interpreter = "python3";
  EXPECT_EQ(Build(plugin, "", {}, "/proj").program, "python3");
  plugin.interpreter = "venv/bin/python";
  EXPECT_EQ(Build(plugin, "", {}, "/proj").program, "/proj/venv/bin/python");
  plugin.interpreter = "./python3";
  EXPECT_EQ(Build(plugin, "", {}, "/proj").program, "/proj/python3");
}

TEST(PluginCommandTest, InterpreterWithSpacesIsNotSplit)
{
  PluginConfig plugin = MakePlugin();
  plugin.interpreter = "  /opt/my envs/thermal/bin/python  ";
  plugin.script_path = "/abs/plugin.py";
  const Invocation inv = Build(plugin, "", {}, "/proj");
  EXPECT_EQ(inv.program, "/opt/my envs/thermal/bin/python");
  EXPECT_EQ(inv.arguments, QStringList{"/abs/plugin.py"});
}

TEST(PluginCommandTest, InterpreterWithoutCommandWorks)
{
  PluginConfig plugin = MakePlugin();
  plugin.command.clear();
  plugin.interpreter = "/usr/bin/python3";
  const Invocation inv = Build(plugin, "train", {}, "/proj");
  ASSERT_TRUE(inv.IsValid());
  EXPECT_EQ(inv.program, "/usr/bin/python3");
  EXPECT_EQ(inv.arguments, (QStringList{"/proj/plugins/detector.py", "train"}));
}

TEST(PluginCommandTest, CommandWordsArePassedBeforeScript)
{
  PluginConfig plugin = MakePlugin();
  plugin.command = R"(conda run -n "thermal env" python)";
  plugin.script_path.clear();
  const Invocation inv = Build(plugin, "detect --image {image}", {{"image", "x y.png"}}, "/p");
  EXPECT_EQ(inv.program, "conda");
  EXPECT_EQ(inv.arguments,
            (QStringList{"run", "-n", "thermal env", "python", "detect", "--image", "x y.png"}));
}

TEST(PluginCommandTest, RelativeProgramPathIsResolvedBareNameIsNot)
{
  PluginConfig plugin = MakePlugin();
  plugin.command = "tools/run.sh";
  EXPECT_EQ(Build(plugin, "", {}, "/proj").program, "/proj/tools/run.sh");
  plugin.command = "\"/opt/a b/run\"";
  EXPECT_EQ(Build(plugin, "", {}, "/proj").program, "/opt/a b/run");
  plugin.command = "python3";
  EXPECT_EQ(Build(plugin, "", {}, "/proj").program, "python3");
}

TEST(PluginCommandTest, ExistingProgramPathWithSpacesIsOneWord)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  ASSERT_TRUE(QDir(dir.path()).mkpath("my tools"));
  const QString program = dir.filePath("my tools/python3");
  QFile file(program);
  ASSERT_TRUE(file.open(QIODevice::WriteOnly));
  file.close();

  PluginConfig plugin = MakePlugin();
  plugin.command = program;
  Invocation inv = Build(plugin, "detect", {}, "/proj");
  ASSERT_TRUE(inv.IsValid());
  EXPECT_EQ(inv.program, program);
  EXPECT_EQ(inv.arguments, (QStringList{"/proj/plugins/detector.py", "detect"}));

  // Relative to the project directory.
  plugin.command = "my tools/python3";
  inv = Build(plugin, "", {}, dir.path());
  EXPECT_EQ(inv.program, program);
  EXPECT_EQ(inv.arguments, QStringList{dir.filePath("plugins/detector.py")});

  // Not an existing file: split into words as usual.
  plugin.command = dir.filePath("my tools/missing");
  inv = Build(plugin, "", {}, "/proj");
  EXPECT_EQ(inv.program, dir.filePath("my"));
  ASSERT_FALSE(inv.arguments.isEmpty());
  EXPECT_EQ(inv.arguments.first(), "tools/missing");
}

TEST(PluginCommandTest, UnbalancedQuoteIsAnErrorNamingTheField)
{
  PluginConfig plugin = MakePlugin();
  Invocation inv = Build(plugin, R"(detect --title "a b)", {}, "/proj", "detect_args");
  EXPECT_FALSE(inv.IsValid());
  EXPECT_TRUE(inv.error.contains("detect_args"));
  EXPECT_TRUE(inv.program.isEmpty());

  inv = Build(plugin, R"(detect --title a")", {}, "/proj", "train_args");
  EXPECT_FALSE(inv.IsValid());
  EXPECT_TRUE(inv.error.contains("train_args"));

  plugin.command = R"("/opt/a b/python)";
  inv = Build(plugin, "detect", {}, "/proj", "detect_args");
  EXPECT_FALSE(inv.IsValid());
  EXPECT_TRUE(inv.error.contains("command"));

  // Balanced quotes and the """ literal quote are fine.
  plugin = MakePlugin();
  inv = Build(plugin, R"(detect --title "a b" --q """)", {}, "/proj", "detect_args");
  ASSERT_TRUE(inv.IsValid());
  EXPECT_EQ(inv.arguments.mid(1), (QStringList{"detect", "--title", "a b", "--q", "\""}));
}

TEST(PluginCommandTest, ScriptPathIsResolvedAgainstProject)
{
  PluginConfig plugin = MakePlugin();
  plugin.script_path = "./plugins/../plugins/p.py";
  EXPECT_EQ(Build(plugin, "", {}, "/proj").arguments, QStringList{"/proj/plugins/p.py"});
  plugin.script_path = "/abs/p.py";
  EXPECT_EQ(Build(plugin, "", {}, "/proj").arguments, QStringList{"/abs/p.py"});
  plugin.script_path = "rel/p.py";
  EXPECT_EQ(Build(plugin, "", {}, "").arguments, QStringList{"rel/p.py"});
}

TEST(PluginCommandTest, ToProjectPathMakesScriptsInsideTheProjectRelative)
{
  using plugincommand::ResolveProjectPath;
  using plugincommand::ToProjectPath;
  EXPECT_EQ(ToProjectPath("/proj/plugins/p.py", "/proj"), "plugins/p.py");
  EXPECT_EQ(ToProjectPath("/proj/p.py", "/proj/"), "p.py");
  EXPECT_EQ(ToProjectPath("/other/p.py", "/proj"), "/other/p.py");
  EXPECT_EQ(ToProjectPath("/project2/p.py", "/proj"), "/project2/p.py");
  EXPECT_EQ(ToProjectPath("/proj", "/proj"), "/proj");
  EXPECT_EQ(ToProjectPath("/proj/p.py", ""), "/proj/p.py");
  EXPECT_EQ(ToProjectPath("rel/p.py", "/proj"), "rel/p.py");
  EXPECT_EQ(ToProjectPath("", "/proj"), "");

  // The relative path runs: the runner resolves it back against the project.
  QTemporaryDir project;
  ASSERT_TRUE(project.isValid());
  const QString script = QDir(project.path()).filePath("plugins/p.py");
  ASSERT_TRUE(QDir(project.path()).mkpath("plugins"));
  QFile file(script);
  ASSERT_TRUE(file.open(QIODevice::WriteOnly));
  file.close();
  PluginConfig plugin = MakePlugin();
  plugin.script_path = ToProjectPath(script, project.path());
  EXPECT_EQ(plugin.script_path, "plugins/p.py");
  EXPECT_EQ(ResolveProjectPath(plugin.script_path, project.path()), script);
  EXPECT_EQ(Build(plugin, "", {}, project.path()).arguments, QStringList{script});
}

TEST(PluginCommandTest, NoProgramIsAnError)
{
  PluginConfig plugin = MakePlugin();
  plugin.command = "   ";
  plugin.interpreter = " ";
  const Invocation inv = Build(plugin, "detect", {}, "/proj");
  EXPECT_FALSE(inv.IsValid());
  EXPECT_TRUE(inv.program.isEmpty());
}

TEST(PluginCommandTest, FormatForLogQuotesSpecialWords)
{
  Invocation inv;
  inv.program = "python3";
  inv.arguments = QStringList{"a b", "it's", "", "plain"};
  EXPECT_EQ(plugincommand::FormatForLog(inv), R"(python3 'a b' 'it'\''s' '' plain)");
}

// The arguments really reach the child process one by one: no shell runs, so
// nothing in the file names is interpreted.
TEST(PluginCommandTest, ProcessReceivesEachArgumentUnchanged)
{
  const QString printf_path = QStandardPaths::findExecutable("printf");
  if (printf_path.isEmpty())
  {
    GTEST_SKIP() << "printf not found";
  }

  int argc = 1;
  char arg0[] = "plugincommand_test";
  char* argv[] = {arg0, nullptr};
  std::unique_ptr<QCoreApplication> app;
  if (QCoreApplication::instance() == nullptr)
  {
    app = std::make_unique<QCoreApplication>(argc, argv);
  }

  PluginConfig plugin;
  plugin.command = printf_path;
  for (const QString& path : kHostilePaths)
  {
    SCOPED_TRACE(path.toStdString());
    // printf repeats the format for every argument; \0 separates them.
    const Invocation inv = Build(plugin, R"(%s\0 {image} {model})",
                                 {{"image", path}, {"model", "m.pt"}}, QDir::tempPath());
    ASSERT_TRUE(inv.IsValid());

    QProcess process;
    process.setWorkingDirectory(QDir::tempPath());
    process.start(inv.program, inv.arguments);
    ASSERT_TRUE(process.waitForFinished(10000));
    ASSERT_EQ(process.exitCode(), 0);
    const QList<QByteArray> received = process.readAllStandardOutput().split('\0');
    ASSERT_EQ(received.size(), 3);  // two arguments and the empty tail
    EXPECT_EQ(QString::fromUtf8(received[0]), path);
    EXPECT_EQ(QString::fromUtf8(received[1]), "m.pt");
  }
}

// --- env_setup migration -----------------------------------------------------

TEST(PluginCommandTest, ActivateEnvSetupMapsToVenvPython)
{
  EXPECT_EQ(InterpreterFromEnvSetup("source venv/bin/activate"), "venv/bin/python");
  EXPECT_EQ(InterpreterFromEnvSetup(". venv/bin/activate"), "venv/bin/python");
  EXPECT_EQ(InterpreterFromEnvSetup("  source  plugin/smp_venv/bin/activate  &&  "),
            "plugin/smp_venv/bin/python");
  EXPECT_EQ(InterpreterFromEnvSetup("source venv/bin/activate&&"), "venv/bin/python");
  EXPECT_EQ(InterpreterFromEnvSetup("source \"/home/u/my proj/.venv/bin/activate\""),
            "/home/u/my proj/.venv/bin/python");
  EXPECT_EQ(InterpreterFromEnvSetup("source '/opt/env/bin/activate' &&"), "/opt/env/bin/python");
  EXPECT_EQ(InterpreterFromEnvSetup("source ./venv/bin/activate"), "./venv/bin/python");
  EXPECT_EQ(InterpreterFromEnvSetup("source bin/activate"), "bin/python");
  EXPECT_EQ(InterpreterFromEnvSetup("source ~/venvs/a/bin/activate"),
            QDir::homePath() + "/venvs/a/bin/python");
  // Inside quotes bash does not expand ~, neither does the migration.
  EXPECT_EQ(InterpreterFromEnvSetup("source \"~/v/bin/activate\""), "~/v/bin/python");
}

TEST(PluginCommandTest, OtherEnvSetupIsNotMigrated)
{
  const char* inputs[] = {
      "",
      "   ",
      "conda activate thermal",
      "source venv/bin/activate && export X=1",
      "source venv/bin/activate; python -V",
      "source $HOME/venv/bin/activate",
      "source \"$VENV/bin/activate\"",
      "source `pwd`/venv/bin/activate",
      "source venv/bin/activate.fish",
      "source mybin/activate",
      "source venv/bin/activate extra",
      "export PYTHONPATH=/x",
      "sourcevenv/bin/activate",
  };
  for (const char* input : inputs)
  {
    EXPECT_TRUE(InterpreterFromEnvSetup(input).isEmpty()) << input;
  }
}

TEST(PluginCommandTest, IgnoredEnvSetupNoticeNamesTheValue)
{
  EXPECT_TRUE(plugincommand::IgnoredEnvSetupNotice("").isEmpty());
  EXPECT_TRUE(plugincommand::IgnoredEnvSetupNotice("  ").isEmpty());
  const QString notice = plugincommand::IgnoredEnvSetupNotice("conda activate x");
  EXPECT_TRUE(notice.contains("conda activate x"));
  EXPECT_TRUE(notice.contains("interpreter"));
}

TEST(PluginCommandTest, EnvSetupIsDroppedOnlyWhenInterpreterIsSet)
{
  using plugincommand::EnvSetupToSave;
  EXPECT_EQ(EnvSetupToSave("conda activate x", ""), "conda activate x");
  EXPECT_EQ(EnvSetupToSave("conda activate x", "  "), "conda activate x");
  EXPECT_EQ(EnvSetupToSave("conda activate x", "venv/bin/python"), "");
  EXPECT_EQ(EnvSetupToSave("", ""), "");
}
