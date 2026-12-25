#include "projectcreator.h"

#include <gtest/gtest.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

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

// Regression for PS-521: the config of the window that runs New Project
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
