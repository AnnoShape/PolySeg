#include "projectcreator.h"

#include <gtest/gtest.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonObject>
#include <QTemporaryDir>

#include "skiponwindows.h"

namespace
{

QByteArray ReadAll(const QString& path)
{
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly))
    return {};
  return file.readAll();
}

// A config as a window with an open project holds it.
ProjectConfig OpenProjectConfig(const QString& directory)
{
  ProjectConfig config;
  config.SetProjectName("ProjectA");
  config.SetProjectDirectory(directory);
  config.AddClass("leg", QColor(10, 20, 30));
  config.AddClass("arm", QColor(40, 50, 60));
  config.UpdateStatistics(12, 5, 40);
  return config;
}

}  // namespace

TEST(ProjectCreatorTest, CreatesFolderStructureAndProjectFile)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());

  const projectcreator::NewProject created =
      projectcreator::CreateProject(root.path(), "ProjectB", ProjectConfig());

  ASSERT_EQ(created.status, projectcreator::Status::kOk) << created.error.toStdString();
  EXPECT_TRUE(created.error.isEmpty());
  EXPECT_EQ(created.directory, root.path() + "/ProjectB");
  EXPECT_EQ(created.project_file, root.path() + "/ProjectB/ProjectB.polyseg");
  EXPECT_TRUE(QFileInfo(created.directory + "/images").isDir());
  EXPECT_TRUE(QFileInfo(created.directory + "/labels").isDir());
  EXPECT_TRUE(QFileInfo(created.directory + "/models").isDir());
  EXPECT_TRUE(QFileInfo(created.project_file).isFile());
  EXPECT_EQ(created.config.GetProjectName(), "ProjectB");
  EXPECT_EQ(created.config.GetProjectDirectory(), created.directory);
}

// Round trip: the created project file opens with the config that was returned.
TEST(ProjectCreatorTest, CreatedProjectOpensWithSameConfig)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const ProjectConfig base = OpenProjectConfig(root.path() + "/ProjectA");

  const projectcreator::NewProject created =
      projectcreator::CreateProject(root.path(), "ProjectB", base);
  ASSERT_EQ(created.status, projectcreator::Status::kOk) << created.error.toStdString();

  ProjectConfig loaded;
  ASSERT_TRUE(loaded.LoadFromFile(created.project_file));
  EXPECT_EQ(loaded.GetProjectName(), "ProjectB");
  EXPECT_EQ(loaded.GetProjectName(), created.config.GetProjectName());
  EXPECT_EQ(loaded.GetTotalImages(), 0);
  EXPECT_EQ(loaded.GetLabeledImages(), 0);
  EXPECT_EQ(loaded.GetTotalPolygons(), 0);
  ASSERT_EQ(loaded.GetClasses().size(), created.config.GetClasses().size());
  for (int i = 0; i < loaded.GetClasses().size(); ++i)
  {
    EXPECT_EQ(loaded.GetClasses()[i].id, created.config.GetClasses()[i].id);
    EXPECT_EQ(loaded.GetClasses()[i].name, created.config.GetClasses()[i].name);
    EXPECT_EQ(loaded.GetClasses()[i].color, created.config.GetClasses()[i].color);
  }
}

// Regression: the config of the window that runs New Project
// (passed as `base`) and its project on disk are not changed.
TEST(ProjectCreatorTest, BaseConfigAndItsProjectStayUnchanged)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QString dir_a = root.path() + "/ProjectA";
  ASSERT_TRUE(QDir().mkpath(dir_a + "/labels"));
  ProjectConfig base = OpenProjectConfig(dir_a);
  const QString file_a = dir_a + "/ProjectA.polyseg";
  ASSERT_TRUE(base.SaveToFile(file_a));
  const QByteArray file_a_before = ReadAll(file_a);

  const projectcreator::NewProject created =
      projectcreator::CreateProject(root.path(), "ProjectB", base);
  ASSERT_EQ(created.status, projectcreator::Status::kOk) << created.error.toStdString();

  EXPECT_EQ(base.GetProjectName(), "ProjectA");
  EXPECT_EQ(base.GetProjectDirectory(), dir_a);
  EXPECT_EQ(base.GetTotalImages(), 12);
  EXPECT_EQ(base.GetLabeledImages(), 5);
  EXPECT_EQ(base.GetTotalPolygons(), 40);
  EXPECT_EQ(ReadAll(file_a), file_a_before);
  EXPECT_TRUE(QDir(dir_a + "/labels").isEmpty());
  // The new project starts with the base settings (classes).
  EXPECT_EQ(created.config.GetClasses().size(), 2);
}

TEST(ProjectCreatorTest, ExistingDirectoryIsNotTouched)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QString existing = root.path() + "/ProjectB";
  ASSERT_TRUE(QDir().mkpath(existing));
  {
    QFile marker(existing + "/keep.txt");
    ASSERT_TRUE(marker.open(QIODevice::WriteOnly));
    marker.write("data");
  }

  const projectcreator::NewProject created =
      projectcreator::CreateProject(root.path(), "ProjectB", ProjectConfig());

  EXPECT_EQ(created.status, projectcreator::Status::kAlreadyExists);
  EXPECT_FALSE(created.error.isEmpty());
  EXPECT_EQ(QDir(existing).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden),
            QStringList{"keep.txt"});
  EXPECT_EQ(ReadAll(existing + "/keep.txt"), QByteArray("data"));
}

TEST(ProjectCreatorTest, RejectsInvalidNames)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QStringList names = {QString(),
                             QString("a/b"),
                             QString("a\\b"),
                             QString("."),
                             QString(".."),
                             QString(" ProjectB"),
                             QString("ProjectB "),
                             QString("   "),
                             QString("Project\tB"),
                             QString::fromUtf8("Project\0B", 9)};
  for (const QString& name : names)
  {
    const projectcreator::NewProject created =
        projectcreator::CreateProject(root.path(), name, ProjectConfig());
    EXPECT_EQ(created.status, projectcreator::Status::kInvalidInput) << name.toStdString();
    EXPECT_FALSE(created.error.isEmpty());
  }
  EXPECT_TRUE(QDir(root.path()).isEmpty());
}

TEST(ProjectCreatorTest, RejectsEmptyOrMissingLocation)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  EXPECT_EQ(projectcreator::CreateProject(QString(), "ProjectB", ProjectConfig()).status,
            projectcreator::Status::kInvalidInput);

  // No parent chain is created for a location that does not exist.
  const QString missing = root.path() + "/missing/deeper";
  const projectcreator::NewProject created =
      projectcreator::CreateProject(missing, "ProjectB", ProjectConfig());
  EXPECT_EQ(created.status, projectcreator::Status::kInvalidInput);
  EXPECT_TRUE(created.error.contains(missing)) << created.error.toStdString();
  EXPECT_TRUE(QDir(root.path()).isEmpty());
}

TEST(ProjectCreatorTest, TrailingSlashGivesCleanPaths)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());

  const projectcreator::NewProject created =
      projectcreator::CreateProject(root.path() + "/", "ProjectB", ProjectConfig());

  ASSERT_EQ(created.status, projectcreator::Status::kOk) << created.error.toStdString();
  const QString expected = QDir::cleanPath(root.path() + "/ProjectB");
  EXPECT_EQ(created.directory, expected);
  EXPECT_EQ(created.project_file, expected + "/ProjectB.polyseg");
  EXPECT_EQ(created.config.GetProjectDirectory(), expected);
}

TEST(ProjectCreatorTest, RelativeLocationGivesAbsolutePaths)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QString saved = QDir::currentPath();
  ASSERT_TRUE(QDir::setCurrent(root.path()));

  const projectcreator::NewProject created =
      projectcreator::CreateProject(".", "ProjectB", ProjectConfig());
  const projectcreator::NewProject again =
      projectcreator::CreateProject("./", "ProjectB", ProjectConfig());
  QDir::setCurrent(saved);

  ASSERT_EQ(created.status, projectcreator::Status::kOk) << created.error.toStdString();
  const QString expected = QDir::cleanPath(QDir(root.path()).absoluteFilePath("ProjectB"));
  EXPECT_TRUE(QDir::isAbsolutePath(created.directory));
  EXPECT_EQ(created.directory, expected);
  EXPECT_EQ(created.project_file, expected + "/ProjectB.polyseg");
  EXPECT_TRUE(QFileInfo(created.project_file).isFile());
  // The same folder written differently is recognised as existing.
  EXPECT_EQ(again.status, projectcreator::Status::kAlreadyExists);
}

TEST(ProjectCreatorTest, UnwritableLocationReportsErrorAndLeavesNothing)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  QFile::setPermissions(root.path(), QFileDevice::ReadOwner | QFileDevice::ExeOwner);
  QFile probe(root.filePath("probe"));
  const bool permissions_enforced = !probe.open(QIODevice::WriteOnly);

  const projectcreator::NewProject created =
      projectcreator::CreateProject(root.path(), "ProjectB", ProjectConfig());
  QFile::setPermissions(root.path(),
                        QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
  if (!permissions_enforced)
    GTEST_SKIP() << "directory permissions not enforced";

  EXPECT_EQ(created.status, projectcreator::Status::kCreateFailed);
  EXPECT_TRUE(created.error.contains("ProjectB")) << created.error.toStdString();
  EXPECT_FALSE(QFileInfo::exists(root.path() + "/ProjectB"));
}

// The project folder is created, then writing <name>.polyseg fails (the file
// name exceeds the 255 byte name limit while the folder name does not). The
// folder this call created is removed, so the same name can be retried.
TEST(ProjectCreatorTest, FailureAfterFolderCreationRemovesTheFolder)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  const QString name(250, QChar('p'));

  const projectcreator::NewProject created =
      projectcreator::CreateProject(root.path(), name, ProjectConfig());
  if (created.status == projectcreator::Status::kOk)
    GTEST_SKIP() << "file system accepts names longer than 255 bytes";

  EXPECT_EQ(created.status, projectcreator::Status::kCreateFailed);
  EXPECT_FALSE(created.error.isEmpty());
  EXPECT_TRUE(QDir(root.path()).isEmpty());
}

namespace
{

// Project A with settings and per-project data, opened from `directory`.
ProjectConfig ProjectWithData(const QString& directory)
{
  ProjectConfig config = OpenProjectConfig(directory);
  config.GetClass(config.GetClasses()[0].id)->description = "Lower limb";
  config.GetClass(config.GetClasses()[0].id)->example_images = {"guidelines/class_0/a.png"};

  PluginConfig plugin;
  plugin.enabled = true;
  plugin.command = "python3";
  plugin.interpreter = "venv/bin/python";
  plugin.script_path = "plugins/detector.py";
  plugin.detect_args = "detect --model {model} --image {image}";
  plugin.train_args = "train --data {dataset}";
  plugin.settings["confidence"] = "0.5";
  plugin.settings["model_path"] = directory + "/models/best.pth";
  plugin.settings["project_root"] = directory;
  plugin.settings["shared_model"] = "/opt/models/shared.pth";
  plugin.settings["relative_model"] = "models/best.pth";
  plugin.settings["sibling"] = directory + "Other/model.pth";
  config.SetPluginConfig(plugin);

  CropConfig crop;
  crop.enabled = true;
  crop.x = 4;
  crop.width = 320;
  config.SetCropConfig(crop);
  ImportPathConfig import_paths;
  import_paths.base_path = "/data/thermo";
  import_paths.skip_folders = {"BMP"};
  config.SetImportPathConfig(import_paths);
  config.SetEdgeAssistSettings(QJsonObject{{"snap_radius", 6.5}});

  SplitConfig split;
  split.enabled = true;
  split.target_train_ratio = 0.8;
  split.hash_salt = "salt-of-a";
  config.SetSplitConfig(split);
  config.SetImageSplit("frame.png", "train");
  ModelVersion model;
  model.name = "v1";
  model.path = directory + "/models/v1.pth";
  config.AddModelVersion(model);
  return config;
}

}  // namespace

// A new project takes over the settings of the current one.
TEST(ProjectCreatorTemplateTest, KeepsSettings)
{
  const QString dir_a = "/work/ProjectA";
  const ProjectConfig current = ProjectWithData(dir_a);

  const ProjectConfig base = projectcreator::TemplateFrom(current, dir_a);

  ASSERT_EQ(base.GetClasses().size(), 2);
  EXPECT_EQ(base.GetClasses()[0].name, "leg");
  EXPECT_EQ(base.GetClasses()[0].description, "Lower limb");
  EXPECT_EQ(base.GetClasses()[1].color, QColor(40, 50, 60));
  const PluginConfig& plugin = base.GetPluginConfig();
  EXPECT_TRUE(plugin.enabled);
  EXPECT_EQ(plugin.command, "python3");
  EXPECT_EQ(plugin.interpreter, "venv/bin/python");
  EXPECT_EQ(plugin.script_path, "plugins/detector.py");
  EXPECT_EQ(plugin.detect_args, "detect --model {model} --image {image}");
  EXPECT_EQ(plugin.train_args, "train --data {dataset}");
  EXPECT_TRUE(base.GetCropConfig().enabled);
  EXPECT_EQ(base.GetCropConfig().x, 4);
  EXPECT_EQ(base.GetCropConfig().width, 320);
  EXPECT_EQ(base.GetImportPathConfig().base_path, "/data/thermo");
  EXPECT_EQ(base.GetImportPathConfig().skip_folders, QStringList{"BMP"});
  EXPECT_EQ(base.GetEdgeAssistSettings(), current.GetEdgeAssistSettings());
  EXPECT_TRUE(base.GetSplitConfig().enabled);
  EXPECT_DOUBLE_EQ(base.GetSplitConfig().target_train_ratio, 0.8);
}

TEST(ProjectCreatorTemplateTest, DropsExampleImages)
{
  const ProjectConfig base =
      projectcreator::TemplateFrom(ProjectWithData("/work/ProjectA"), "/work/ProjectA");

  for (const ProjectClass& project_class : base.GetClasses())
  {
    EXPECT_TRUE(project_class.example_images.isEmpty()) << project_class.name.toStdString();
  }
}

TEST(ProjectCreatorTemplateTest, ResetsImageSplitsAndModelVersions)
{
  const ProjectConfig base =
      projectcreator::TemplateFrom(ProjectWithData("/work/ProjectA"), "/work/ProjectA");

  EXPECT_TRUE(base.GetImageSplits().isEmpty());
  EXPECT_TRUE(base.GetModelVersions().isEmpty());
}

TEST(ProjectCreatorTemplateTest, GeneratesFreshHashSalt)
{
  const ProjectConfig current = ProjectWithData("/work/ProjectA");

  const ProjectConfig first = projectcreator::TemplateFrom(current, "/work/ProjectA");
  EXPECT_FALSE(first.GetRawDataConfig().flir_jpeg);
  EXPECT_FALSE(first.GetRawDataConfig().png16);
  EXPECT_FALSE(first.GetRawDataConfig().extensions.contains("npy"));
  const ProjectConfig second = projectcreator::TemplateFrom(current, "/work/ProjectA");

  EXPECT_FALSE(first.GetSplitConfig().hash_salt.isEmpty());
  EXPECT_NE(first.GetSplitConfig().hash_salt, "salt-of-a");
  EXPECT_NE(first.GetSplitConfig().hash_salt, second.GetSplitConfig().hash_salt);
}

TEST(ProjectCreatorTemplateTest, DropsPluginSettingsInsideOldProject)
{
  const QString dir_a = "/work/ProjectA";

  const QMap<QString, QString> settings =
      projectcreator::TemplateFrom(ProjectWithData(dir_a), dir_a).GetPluginConfig().settings;

  EXPECT_FALSE(settings.contains("model_path"));
  EXPECT_FALSE(settings.contains("project_root"));
  EXPECT_EQ(settings.value("confidence"), "0.5");
  EXPECT_EQ(settings.value("shared_model"), "/opt/models/shared.pth");
  // Relative paths resolve against the new project; a sibling folder is outside A.
  EXPECT_EQ(settings.value("relative_model"), "models/best.pth");
  EXPECT_EQ(settings.value("sibling"), dir_a + "Other/model.pth");
}

TEST(ProjectCreatorTemplateTest, UncleanOldProjectPathStillMatches)
{
  SKIP_ON_WINDOWS("uses absolute paths without a drive");
  const QMap<QString, QString> settings =
      projectcreator::TemplateFrom(ProjectWithData("/work/ProjectA"), "/work/./ProjectA/")
          .GetPluginConfig()
          .settings;

  EXPECT_FALSE(settings.contains("model_path"));
  EXPECT_TRUE(settings.contains("confidence"));
}

// Without an open project nothing is a path inside it.
TEST(ProjectCreatorTemplateTest, EmptyOldProjectDirKeepsAllPluginSettings)
{
  const ProjectConfig current = ProjectWithData("/work/ProjectA");

  const ProjectConfig base = projectcreator::TemplateFrom(current, QString());
  // Without an open project the new one starts with these settings on
  EXPECT_TRUE(base.GetRawDataConfig().flir_jpeg);
  EXPECT_TRUE(base.GetRawDataConfig().png16);
  EXPECT_EQ(base.GetRawDataConfig().extensions, (QStringList{"txt", "tif", "tiff", "npy"}));

  EXPECT_EQ(base.GetPluginConfig().settings, current.GetPluginConfig().settings);
}

TEST(ProjectCreatorTemplateTest, CurrentConfigIsNotModified)
{
  const ProjectConfig current = ProjectWithData("/work/ProjectA");

  projectcreator::TemplateFrom(current, "/work/ProjectA");

  EXPECT_EQ(current.GetImageSplits().size(), 1);
  EXPECT_EQ(current.GetModelVersions().size(), 1);
  EXPECT_EQ(current.GetSplitConfig().hash_salt, "salt-of-a");
  EXPECT_EQ(current.GetPluginConfig().settings.size(), 6);
  EXPECT_EQ(current.GetClasses()[0].example_images.size(), 1);
}

// The checks the New Project dialog runs before it closes.
TEST(ProjectCreatorCheckInputTest, AcceptsValidInput)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());

  const projectcreator::InputCheck check = projectcreator::CheckInput(root.path(), "ProjectB");

  EXPECT_TRUE(check.Ok());
  EXPECT_TRUE(check.error.isEmpty());
  EXPECT_TRUE(check.name_error.isEmpty());
  EXPECT_TRUE(check.location_error.isEmpty());
  EXPECT_FALSE(QFileInfo::exists(root.path() + "/ProjectB"));  // nothing created
}

TEST(ProjectCreatorCheckInputTest, NameErrorsBelongToNameField)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());

  for (const QString& name : {QString(), QString("a/b"), QString(".."), QString(" a"),
                              QString("a\tb")})
  {
    const projectcreator::InputCheck check = projectcreator::CheckInput(root.path(), name);
    EXPECT_EQ(check.status, projectcreator::Status::kInvalidInput) << name.toStdString();
    EXPECT_FALSE(check.name_error.isEmpty()) << name.toStdString();
    EXPECT_TRUE(check.location_error.isEmpty()) << name.toStdString();
    EXPECT_EQ(check.error, check.name_error) << name.toStdString();
  }
}

TEST(ProjectCreatorCheckInputTest, WindowsFileNameRules)
{
  for (const QString& name : {QString("Project B"), QString("a.b"), QString("console"),
                              QString("COM10"), QString::fromUtf8("\xc5\x81\xc3\xb3")})
  {
    EXPECT_TRUE(projectcreator::IsValidWindowsFileName(name)) << name.toStdString();
  }
  for (const QString& name :
       {QString(), QString("a:b"), QString("what?"), QString("a\"b"), QString("a|b"), QString("a*"),
        QString("<a>"), QString("a."), QString("a "), QString("NUL"), QString("com1.txt")})
  {
    EXPECT_FALSE(projectcreator::IsValidWindowsFileName(name)) << name.toStdString();
  }
}

TEST(ProjectCreatorCheckInputTest, LocationErrorsBelongToLocationField)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());

  for (const QString& location : {QString(), root.path() + "/missing"})
  {
    const projectcreator::InputCheck check = projectcreator::CheckInput(location, "ProjectB");
    EXPECT_EQ(check.status, projectcreator::Status::kInvalidInput) << location.toStdString();
    EXPECT_FALSE(check.location_error.isEmpty()) << location.toStdString();
    EXPECT_TRUE(check.name_error.isEmpty()) << location.toStdString();
    EXPECT_EQ(check.error, check.location_error) << location.toStdString();
  }
  EXPECT_FALSE(QFileInfo::exists(root.path() + "/missing"));
}

TEST(ProjectCreatorCheckInputTest, ExistingProjectFolderIsANameError)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());
  ASSERT_TRUE(QDir().mkpath(root.path() + "/ProjectB"));

  const projectcreator::InputCheck check = projectcreator::CheckInput(root.path(), "ProjectB");

  EXPECT_EQ(check.status, projectcreator::Status::kAlreadyExists);
  EXPECT_FALSE(check.name_error.isEmpty());
  EXPECT_TRUE(check.location_error.isEmpty());
}

TEST(ProjectCreatorCheckInputTest, ReportsNameAndLocationErrorsTogether)
{
  QTemporaryDir root;
  ASSERT_TRUE(root.isValid());

  const projectcreator::InputCheck check =
      projectcreator::CheckInput(root.path() + "/missing", "a/b");

  EXPECT_EQ(check.status, projectcreator::Status::kInvalidInput);
  EXPECT_TRUE(check.name_error.contains("path separators"));
  EXPECT_TRUE(check.location_error.contains("does not exist"));
  EXPECT_EQ(check.error, check.name_error);  // CreateProject reports the name first
}
