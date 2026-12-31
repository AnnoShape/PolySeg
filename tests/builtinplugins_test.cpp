#include "builtinplugins.h"

#include <gtest/gtest.h>

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTemporaryDir>

#include "plugincommand.h"

namespace
{

QJsonObject LoadFixture()
{
  QFile file(POLYSEG_EXAMPLE_PLUGIN_ARGS);
  EXPECT_TRUE(file.open(QIODevice::ReadOnly)) << POLYSEG_EXAMPLE_PLUGIN_ARGS;
  return QJsonDocument::fromJson(file.readAll()).object();
}

QByteArray ReadFile(const QString& path)
{
  QFile file(path);
  EXPECT_TRUE(file.open(QIODevice::ReadOnly)) << path.toStdString();
  return file.readAll();
}

bool ValueHasType(const QString& value, const QString& type)
{
  bool ok = false;
  if (type == "int_or_auto" && value == "auto")
  {
    return true;
  }
  if (type == "int" || type == "int_or_auto")
  {
    value.toInt(&ok);
    return ok;
  }
  if (type == "float")
  {
    value.toDouble(&ok);
    return ok;
  }
  if (type == "multiple_of_32")
  {
    const int size = value.toInt(&ok);
    return ok && size > 0 && size % 32 == 0;
  }
  return type == "str";
}

// The variables AIPluginManager provides besides the plugin settings.
QMap<QString, QString> SystemVariables(const QString& action)
{
  QMap<QString, QString> vars;
  vars["project"] = "/projects/p";
  if (action == "detect")
  {
    vars["image"] = "/projects/p/images/a.png";
  }
  else if (action == "train")
  {
    vars["dataset"] = "/projects/p";
    vars["splits"] = "/projects/p/splits";
    vars["data_yaml"] = "/projects/p/data.yaml";
    vars["train_count"] = "8";
    vars["val_count"] = "2";
    vars["test_count"] = "1";
  }
  return vars;
}

// Checks that `args_template` with the plugin settings is a command line the plugin's
// parser accepts for `action` (tests/plugins/example_plugin_args.json).
void ExpectAccepted(const PluginConfig& config, const QString& action, const QString& args_template)
{
  SCOPED_TRACE((config.plugin_id + " " + action).toStdString());
  const QJsonObject spec = LoadFixture()
                               .value(config.plugin_id)
                               .toObject()
                               .value("actions")
                               .toObject()
                               .value(action)
                               .toObject();
  ASSERT_FALSE(spec.isEmpty());
  const QJsonObject options = spec["options"].toObject();
  const QJsonObject choices = spec["choices"].toObject();

  QMap<QString, QString> vars = config.settings;
  const QMap<QString, QString> system = SystemVariables(action);
  for (auto it = system.begin(); it != system.end(); ++it)
  {
    vars[it.key()] = it.value();
  }

  // Every placeholder has a value.
  for (const QString& word : QProcess::splitCommand(args_template))
  {
    const QString expanded = plugincommand::SubstituteVariables(word, vars);
    EXPECT_FALSE(expanded.contains('{')) << word.toStdString();
  }

  const QStringList words = plugincommand::ExpandArguments(args_template, vars);
  ASSERT_FALSE(words.isEmpty());
  EXPECT_EQ(words.first(), action);

  QStringList given;
  for (qsizetype i = 1; i < words.size(); i += 2)
  {
    const QString& option = words[i];
    ASSERT_TRUE(options.contains(option)) << "unknown option " << option.toStdString();
    ASSERT_LT(i + 1, words.size()) << "no value for " << option.toStdString();
    const QString& value = words[i + 1];
    EXPECT_TRUE(ValueHasType(value, options[option].toString()))
        << option.toStdString() << " " << value.toStdString();
    if (choices.contains(option))
    {
      EXPECT_TRUE(choices[option].toArray().contains(value)) << value.toStdString();
    }
    EXPECT_FALSE(given.contains(option)) << "repeated " << option.toStdString();
    given.append(option);
  }
  for (const QJsonValue& required : spec["required"].toArray())
  {
    EXPECT_TRUE(given.contains(required.toString())) << required.toString().toStdString();
  }
}

// Runs `args_template` with the plugin settings through the parser of the example script
// itself (tests/plugins/check_plugin_args.py stubs its machine learning imports).
void ExpectScriptAccepts(const PluginConfig& config, const QString& action,
                         const QString& args_template)
{
  SCOPED_TRACE((config.plugin_id + " " + action).toStdString());
  const QString python = QStandardPaths::findExecutable(plugincommand::PythonCommands().first());
#ifdef Q_OS_WIN
  if (python.isEmpty())
  {
    GTEST_SKIP() << "no Python on this computer";
  }
#endif
  ASSERT_FALSE(python.isEmpty()) << "python3 is needed to check the example plugin scripts";

  QMap<QString, QString> vars = config.settings;
  const QMap<QString, QString> system = SystemVariables(action);
  for (auto it = system.begin(); it != system.end(); ++it)
  {
    vars[it.key()] = it.value();
  }
  const QString script = QString(POLYSEG_SOURCE_DIR "/examples/plugins/") +
                         builtinplugins::Find(config.plugin_id)->script_file;
  QProcess process;
  process.start(
      python, QStringList{"-I", POLYSEG_SOURCE_DIR "/tests/plugins/check_plugin_args.py", script} +
                  plugincommand::ExpandArguments(args_template, vars));
  ASSERT_TRUE(process.waitForFinished(30000)) << process.errorString().toStdString();
  EXPECT_EQ(process.exitStatus(), QProcess::NormalExit);
  EXPECT_EQ(process.exitCode(), 0) << process.readAllStandardError().toStdString();
}

void ExpectAllActionsAccepted(const PluginConfig& config)
{
  ExpectAccepted(config, "detect", config.detect_args);
  ExpectAccepted(config, "train", config.train_args);
  ExpectAccepted(config, "serve", config.serve_args);
}

PluginConfig Configured(const QString& plugin_id, const QString& model_source,
                        const builtinplugins::Selection& selection,
                        const QString& project_dir = "/projects/p")
{
  PluginConfig config;
  config.plugin_id = plugin_id;
  config.model_source = model_source;
  const builtinplugins::Spec* spec = builtinplugins::Find(plugin_id);
  EXPECT_NE(spec, nullptr);
  if (spec != nullptr)
  {
    builtinplugins::Configure(*spec, selection, project_dir, &config);
  }
  return config;
}

}  // namespace

TEST(BuiltinPluginsTest, FindsOnlyTheExamplePlugins)
{
  ASSERT_NE(builtinplugins::Find("smp"), nullptr);
  ASSERT_NE(builtinplugins::Find("detectron2"), nullptr);
  EXPECT_EQ(builtinplugins::Find("custom"), nullptr);
  EXPECT_EQ(builtinplugins::Find(""), nullptr);
  EXPECT_EQ(builtinplugins::ProjectScriptPath(*builtinplugins::Find("smp")),
            "plugin/smp_plugin.py");
  EXPECT_EQ(builtinplugins::ProjectRequirementsPath(*builtinplugins::Find("detectron2")),
            "plugin/requirements/detectron2.txt");
}

TEST(BuiltinPluginsTest, SmpArgumentsMatchTheScriptOptions)
{
  builtinplugins::Selection selection;
  selection.architecture = "UnetPlusPlus";
  selection.backbone = "efficientnet-b3";
  selection.confidence = 0.35;
  selection.image_size = 800;
  selection.class_count = 3;
  const PluginConfig config = Configured("smp", "imagenet", selection);

  EXPECT_EQ(config.command, plugincommand::PythonCommands().first());
  EXPECT_EQ(config.script_path, "plugin/smp_plugin.py");
  EXPECT_EQ(config.settings["architecture"], "UnetPlusPlus");
  EXPECT_EQ(config.settings["encoder"], "efficientnet-b3");
  EXPECT_EQ(config.settings["confidence"], "0.35");
  EXPECT_EQ(config.settings["img_size"], "800");
  EXPECT_EQ(config.settings["classes"], "3");
  // Detection uses the model training writes until another one is registered.
  EXPECT_EQ(config.settings["model"], config.settings["train_output"]);
  ExpectAllActionsAccepted(config);
}

TEST(BuiltinPluginsTest, SmpDefaultsWithoutSelection)
{
  const PluginConfig config = Configured("smp", "scratch", {});
  EXPECT_EQ(config.settings["architecture"], "Unet");
  EXPECT_EQ(config.settings["encoder"], "resnet34");
  EXPECT_EQ(config.settings["classes"], "1");
  ExpectAllActionsAccepted(config);
}

TEST(BuiltinPluginsTest, Detectron2TrainedModelsGetTheProjectClassCount)
{
  builtinplugins::Selection selection;
  selection.architecture = "mask_rcnn";
  selection.backbone = "R_101_FPN";
  selection.class_count = 2;

  const PluginConfig scratch = Configured("detectron2", "scratch", selection);
  EXPECT_EQ(scratch.settings["config"], "COCO-InstanceSegmentation/mask_rcnn_R_101_FPN_3x.yaml");
  EXPECT_EQ(scratch.settings["model"], "models/detectron2/model_final.pth");
  EXPECT_TRUE(scratch.detect_args.contains("--num-classes {num_classes}"));
  EXPECT_TRUE(scratch.serve_args.contains("--num-classes {num_classes}"));
  EXPECT_EQ(scratch.settings["num_classes"], "2");
  ExpectAllActionsAccepted(scratch);

  selection.model_path = "/projects/p/models/mine.pth";
  const PluginConfig existing = Configured("detectron2", "existing", selection);
  EXPECT_EQ(existing.settings["model"], "models/mine.pth");
  EXPECT_EQ(existing.settings["num_classes"], "2");
  ExpectAllActionsAccepted(existing);
}

TEST(BuiltinPluginsTest, Detectron2ZooWeightsKeepTheZooClasses)
{
  builtinplugins::Selection selection;
  selection.architecture = "cascade_mask_rcnn";
  selection.backbone = "R_50_FPN";
  selection.model_path = "/elsewhere/model_final_f10217.pkl";
  const PluginConfig config = Configured("detectron2", "downloaded", selection);

  EXPECT_EQ(config.settings["config"], "Misc/cascade_mask_rcnn_R_50_FPN_3x.yaml");
  EXPECT_EQ(config.settings["model"], "/elsewhere/model_final_f10217.pkl");
  // The argument is always there, so a model registered later can set the class count.
  EXPECT_TRUE(config.detect_args.contains("--num-classes {num_classes}"));
  EXPECT_TRUE(config.serve_args.contains("--num-classes {num_classes}"));
  EXPECT_EQ(config.settings["num_classes"], "auto");
  ExpectAllActionsAccepted(config);

  // No file: the script loads the zoo checkpoint of the config.
  selection.model_path.clear();
  EXPECT_TRUE(Configured("detectron2", "downloaded", selection).settings["model"].isEmpty());
}

TEST(BuiltinPluginsTest, RegisteredModelGetsTheProjectClassCount)
{
  builtinplugins::Selection selection;
  selection.architecture = "mask_rcnn";
  selection.backbone = "R_50_FPN";
  selection.class_count = 2;
  PluginConfig config = Configured("detectron2", "downloaded", selection);
  ASSERT_EQ(config.settings["num_classes"], "auto");

  // Trained after the wizard on a project that now has class ids 0..4.
  QVector<ProjectClass> classes(2);
  classes[0].id = 0;
  classes[1].id = 4;
  EXPECT_EQ(builtinplugins::ClassCount(classes), 5);
  EXPECT_EQ(builtinplugins::ClassCount({}), 1);
  builtinplugins::UseTrainedModel("models/v2/model_final.pth", builtinplugins::ClassCount(classes),
                                  &config);
  EXPECT_EQ(config.settings["model"], "models/v2/model_final.pth");
  EXPECT_EQ(config.settings["num_classes"], "5");
  const QStringList words = plugincommand::ExpandArguments(config.detect_args, config.settings);
  ASSERT_TRUE(words.contains("--num-classes"));
  EXPECT_EQ(words[words.indexOf("--num-classes") + 1], "5");
  ExpectAllActionsAccepted(config);

  // Plugins without the setting only get the model.
  PluginConfig custom;
  builtinplugins::UseTrainedModel("models/v2/best.pt", 5, &custom);
  EXPECT_EQ(custom.settings["model"], "models/v2/best.pt");
  EXPECT_FALSE(custom.settings.contains("num_classes"));
}

TEST(BuiltinPluginsTest, DetectAndServeArgumentsAreAcceptedByTheScripts)
{
  builtinplugins::Selection selection;
  selection.class_count = 3;
  selection.architecture = "UnetPlusPlus";
  selection.backbone = "efficientnet-b3";
  const PluginConfig smp = Configured("smp", "imagenet", selection);

  selection.architecture = "mask_rcnn";
  selection.backbone = "R_50_FPN";
  const PluginConfig scratch = Configured("detectron2", "scratch", selection);
  const PluginConfig zoo = Configured("detectron2", "downloaded", selection);  // no file
  PluginConfig registered = zoo;
  builtinplugins::UseTrainedModel("models/v1/model_final.pth", 3, &registered);

  for (const PluginConfig& config : {smp, scratch, zoo, registered})
  {
    ExpectScriptAccepts(config, "detect", config.detect_args);
    ExpectScriptAccepts(config, "serve", config.serve_args);
  }
}

TEST(BuiltinPluginsTest, TrainArgumentsAreAcceptedByTheScripts)
{
  for (const QString& id : {QStringLiteral("smp"), QStringLiteral("detectron2")})
  {
    builtinplugins::Selection selection;
    selection.architecture = id == "smp" ? "Unet" : "mask_rcnn";
    selection.backbone = id == "smp" ? "resnet34" : "R_50_FPN";
    const PluginConfig config = Configured(id, "scratch", selection);
    ExpectScriptAccepts(config, "train", config.train_args);
  }
}

TEST(BuiltinPluginsTest, Detectron2ConfigFileOnlyForZooCombinations)
{
  EXPECT_EQ(builtinplugins::Detectron2ConfigFile("mask_rcnn", "X_101_32x8d_FPN"),
            "COCO-InstanceSegmentation/mask_rcnn_X_101_32x8d_FPN_3x.yaml");
  EXPECT_TRUE(builtinplugins::Detectron2ConfigFile("cascade_mask_rcnn", "R_101_FPN").isEmpty());
  EXPECT_TRUE(builtinplugins::Detectron2ConfigFile("mask_rcnn", "").isEmpty());
}

TEST(BuiltinPluginsTest, InstallFilesCopiesTheBundledScriptAndRequirements)
{
  QTemporaryDir project;
  ASSERT_TRUE(project.isValid());
  for (const char* id : {"smp", "detectron2"})
  {
    const builtinplugins::Spec& spec = *builtinplugins::Find(id);
    QString error;
    ASSERT_TRUE(builtinplugins::InstallFiles(spec, project.path(), &error)) << error.toStdString();
    EXPECT_EQ(ReadFile(project.filePath(builtinplugins::ProjectScriptPath(spec))),
              ReadFile(QString(POLYSEG_SOURCE_DIR "/examples/plugins/") + spec.script_file));
    EXPECT_EQ(ReadFile(project.filePath(builtinplugins::ProjectRequirementsPath(spec))),
              ReadFile(QString(POLYSEG_SOURCE_DIR "/examples/plugins/requirements/") +
                       spec.requirements_file));
  }
}

TEST(BuiltinPluginsTest, InstallFilesKeepsAnEditedScriptAsBackup)
{
  QTemporaryDir project;
  ASSERT_TRUE(project.isValid());
  const builtinplugins::Spec& spec = *builtinplugins::Find("smp");
  const QString script = project.filePath(builtinplugins::ProjectScriptPath(spec));
  ASSERT_TRUE(builtinplugins::InstallFiles(spec, project.path(), nullptr));
  const QByteArray bundled = ReadFile(script);

  // Unchanged: nothing to back up.
  ASSERT_TRUE(builtinplugins::InstallFiles(spec, project.path(), nullptr));
  EXPECT_FALSE(QFile::exists(script + ".bak"));

  {
    QFile file(script);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write("# edited\n");
  }
  QStringList backups;
  ASSERT_TRUE(builtinplugins::InstallFiles(spec, project.path(), nullptr, &backups));
  EXPECT_EQ(ReadFile(script), bundled);
  EXPECT_EQ(ReadFile(script + ".bak"), QByteArray("# edited\n"));
  EXPECT_EQ(backups, QStringList{script + ".bak"});

  // Installing again over the bundled script keeps the backup and reports nothing.
  backups.clear();
  ASSERT_TRUE(builtinplugins::InstallFiles(spec, project.path(), nullptr, &backups));
  EXPECT_TRUE(backups.isEmpty());
  EXPECT_EQ(ReadFile(script + ".bak"), QByteArray("# edited\n"));
}

TEST(BuiltinPluginsTest, InstallFilesReportsAnUnwritableProject)
{
  QTemporaryDir project;
  ASSERT_TRUE(project.isValid());
  // A file where the plugin folder should be.
  QFile blocker(project.filePath("plugin"));
  ASSERT_TRUE(blocker.open(QIODevice::WriteOnly));
  blocker.close();

  QString error;
  EXPECT_FALSE(builtinplugins::InstallFiles(*builtinplugins::Find("smp"), project.path(), &error));
  EXPECT_FALSE(error.isEmpty());
}

TEST(BuiltinPluginsTest, PretrainedDownloadsHaveSha256)
{
  for (const char* id : {"coco_mask_rcnn_R_50_FPN", "coco_mask_rcnn_R_101_FPN"})
  {
    const ModelDownloadInfo info = builtinplugins::PretrainedDownload(id);
    EXPECT_TRUE(info.download_url.startsWith("https://dl.fbaipublicfiles.com/")) << id;
    EXPECT_TRUE(QRegularExpression("^[0-9a-f]{64}$").match(info.checksum_sha256).hasMatch()) << id;
    EXPECT_GT(info.size_bytes, 0);
  }
  // No verified file: the plugin loads the model zoo weights itself.
  EXPECT_TRUE(builtinplugins::PretrainedDownload("lvis_mask_rcnn_R_50_FPN").download_url.isEmpty());
  EXPECT_TRUE(builtinplugins::PretrainedDownload("imagenet_pretrained").download_url.isEmpty());
}
