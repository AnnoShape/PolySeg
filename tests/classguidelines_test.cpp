#include "classguidelines.h"

#include <gtest/gtest.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#include "skiponwindows.h"

namespace cg = classguidelines;

namespace
{

bool WriteBytes(const QString& path, const QByteArray& data)
{
  QFile f(path);
  return f.open(QIODevice::WriteOnly) && f.write(data) == data.size();
}

QByteArray ReadAll(const QString& path)
{
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly))
    return {};
  return f.readAll();
}

class ClassGuidelinesTest : public ::testing::Test
{
 protected:
  void SetUp() override
  {
    ASSERT_TRUE(project_.isValid());
    ASSERT_TRUE(outside_.isValid());
  }

  QString ProjectPath(const QString& relative) const { return project_.filePath(relative); }

  QTemporaryDir project_;
  QTemporaryDir outside_;
};

}  // namespace

TEST_F(ClassGuidelinesTest, ClassFolderIsUnderGuidelines)
{
  EXPECT_EQ(cg::ClassFolder(0), "guidelines/class_0");
  EXPECT_EQ(cg::ClassFolder(12), "guidelines/class_12");
}

TEST_F(ClassGuidelinesTest, HasImageExtension)
{
  EXPECT_TRUE(cg::HasImageExtension("a.png"));
  EXPECT_TRUE(cg::HasImageExtension("dir/a.JPEG"));
  EXPECT_TRUE(cg::HasImageExtension("a.tiff"));
  EXPECT_FALSE(cg::HasImageExtension("a.txt"));
  EXPECT_FALSE(cg::HasImageExtension("png"));
  EXPECT_FALSE(cg::HasImageExtension(""));
}

TEST_F(ClassGuidelinesTest, AcceptsRelativePathsInsideProject)
{
  EXPECT_TRUE(cg::IsInsideProject(project_.path(), "guidelines/class_0/a.png"));
  EXPECT_TRUE(cg::IsInsideProject(project_.path(), "a.png"));
  EXPECT_TRUE(cg::IsInsideProject(project_.path(), "guidelines/../a.png"));
  EXPECT_TRUE(cg::IsInsideProject(project_.path(), "./guidelines/x/y.png"));
}

TEST_F(ClassGuidelinesTest, RejectsPathsEscapingProject)
{
  const QString dir = project_.path();
  EXPECT_FALSE(cg::IsInsideProject(dir, ""));
  EXPECT_FALSE(cg::IsInsideProject(dir, "."));
  EXPECT_FALSE(cg::IsInsideProject(dir, ".."));
  EXPECT_FALSE(cg::IsInsideProject(dir, "../a.png"));
  EXPECT_FALSE(cg::IsInsideProject(dir, "guidelines/../../a.png"));
  EXPECT_FALSE(cg::IsInsideProject(dir, "/etc/passwd"));
  EXPECT_FALSE(cg::IsInsideProject(dir, outside_.filePath("a.png")));
  EXPECT_FALSE(cg::IsInsideProject(dir, "..\\a.png"));
  EXPECT_FALSE(cg::IsInsideProject(dir, "C:/a.png"));
  EXPECT_FALSE(cg::IsInsideProject("", "a.png"));
  EXPECT_FALSE(cg::IsInsideProject(project_.filePath("missing"), "a.png"));
}

TEST_F(ClassGuidelinesTest, RejectsSymlinksPointingOutside)
{
  SKIP_ON_WINDOWS("needs symbolic links");
  ASSERT_TRUE(WriteBytes(outside_.filePath("secret.png"), "x"));
  if (!QFile::link(outside_.path(), ProjectPath("guidelines")))
  {
    GTEST_SKIP() << "symlinks not supported";
  }
  ASSERT_TRUE(QFile::link(outside_.filePath("secret.png"), ProjectPath("leak.png")));
  ASSERT_TRUE(QFile::link(outside_.filePath("missing.png"), ProjectPath("dangling.png")));

  EXPECT_FALSE(cg::IsInsideProject(project_.path(), "guidelines/secret.png"));
  EXPECT_FALSE(cg::IsInsideProject(project_.path(), "guidelines/class_0/new.png"));
  EXPECT_FALSE(cg::IsInsideProject(project_.path(), "leak.png"));
  EXPECT_FALSE(cg::IsInsideProject(project_.path(), "dangling.png"));
  EXPECT_TRUE(cg::ResolveExampleImage(project_.path(), "leak.png").isEmpty());
}

TEST_F(ClassGuidelinesTest, AcceptsSymlinksInsideProject)
{
  ASSERT_TRUE(QDir().mkpath(ProjectPath("images")));
  ASSERT_TRUE(WriteBytes(ProjectPath("images/a.png"), "x"));
  if (!QFile::link(ProjectPath("images/a.png"), ProjectPath("alias.png")))
  {
    GTEST_SKIP() << "symlinks not supported";
  }
  EXPECT_TRUE(cg::IsInsideProject(project_.path(), "alias.png"));
}

TEST_F(ClassGuidelinesTest, ResolveExampleImage)
{
  ASSERT_TRUE(QDir().mkpath(ProjectPath("guidelines/class_0")));
  ASSERT_TRUE(WriteBytes(ProjectPath("guidelines/class_0/a.png"), "x"));
  ASSERT_TRUE(WriteBytes(outside_.filePath("b.png"), "x"));

  const QString resolved = cg::ResolveExampleImage(project_.path(), "guidelines/class_0/a.png");
  EXPECT_EQ(resolved, QFileInfo(ProjectPath("guidelines/class_0/a.png")).canonicalFilePath());
  EXPECT_TRUE(cg::ResolveExampleImage(project_.path(), "guidelines/class_0/missing.png").isEmpty());
  EXPECT_TRUE(cg::ResolveExampleImage(project_.path(), "guidelines/class_0").isEmpty());
  const QString escape = QDir(project_.path()).relativeFilePath(outside_.filePath("b.png"));
  ASSERT_TRUE(escape.startsWith("../"));
  EXPECT_TRUE(cg::ResolveExampleImage(project_.path(), escape).isEmpty());
}

TEST_F(ClassGuidelinesTest, ImportCopiesIntoClassFolder)
{
  const QString source = outside_.filePath("Leg example.PNG");
  ASSERT_TRUE(WriteBytes(source, "image-bytes"));

  QString relative;
  QString error;
  ASSERT_TRUE(cg::ImportExampleImage(project_.path(), 3, source, &relative, &error))
      << error.toStdString();
  EXPECT_EQ(relative, "guidelines/class_3/Leg_example.png");
  EXPECT_EQ(ReadAll(ProjectPath(relative)), "image-bytes");
  EXPECT_TRUE(cg::IsInsideProject(project_.path(), relative));
  // The source is left alone.
  EXPECT_EQ(ReadAll(source), "image-bytes");
}

TEST_F(ClassGuidelinesTest, ImportHandlesNameCollisions)
{
  const QString first = outside_.filePath("a.png");
  ASSERT_TRUE(QDir().mkpath(outside_.filePath("other")));
  const QString second = outside_.filePath("other/a.png");
  ASSERT_TRUE(WriteBytes(first, "first"));
  ASSERT_TRUE(WriteBytes(second, "second"));

  QString rel1;
  QString rel2;
  QString rel3;
  ASSERT_TRUE(cg::ImportExampleImage(project_.path(), 0, first, &rel1));
  ASSERT_TRUE(cg::ImportExampleImage(project_.path(), 0, second, &rel2));
  ASSERT_TRUE(cg::ImportExampleImage(project_.path(), 0, first, &rel3));
  EXPECT_EQ(rel1, "guidelines/class_0/a.png");
  EXPECT_EQ(rel2, "guidelines/class_0/a_2.png");
  // Picking a byte-identical file again reuses the existing copy.
  EXPECT_EQ(rel3, rel1);
  EXPECT_EQ(QDir(ProjectPath("guidelines/class_0")).entryList(QDir::Files).size(), 2);
  EXPECT_EQ(ReadAll(ProjectPath(rel1)), "first");
  EXPECT_EQ(ReadAll(ProjectPath(rel2)), "second");
}

TEST_F(ClassGuidelinesTest, ImportSanitizesNames)
{
  const QString source = outside_.filePath(".. $weird;name.jpg");
  ASSERT_TRUE(WriteBytes(source, "x"));
  QString relative;
  ASSERT_TRUE(cg::ImportExampleImage(project_.path(), 1, source, &relative));
  EXPECT_EQ(relative, "guidelines/class_1/__weird_name.jpg");

  const QString dots = outside_.filePath("....png");
  ASSERT_TRUE(WriteBytes(dots, "dots"));
  ASSERT_TRUE(cg::ImportExampleImage(project_.path(), 1, dots, &relative));
  EXPECT_EQ(relative, "guidelines/class_1/example.png");
}

TEST_F(ClassGuidelinesTest, ImportReferencesFilesAlreadyInProject)
{
  ASSERT_TRUE(QDir().mkpath(ProjectPath("images")));
  ASSERT_TRUE(WriteBytes(ProjectPath("images/frame 1.png"), "x"));

  QString relative;
  ASSERT_TRUE(
      cg::ImportExampleImage(project_.path(), 0, ProjectPath("images/frame 1.png"), &relative));
  EXPECT_EQ(relative, "images/frame 1.png");
  EXPECT_FALSE(QFileInfo::exists(ProjectPath("guidelines")));
}

TEST_F(ClassGuidelinesTest, ImportRejectsInvalidSources)
{
  QString relative = "unchanged";
  QString error;
  EXPECT_FALSE(cg::ImportExampleImage(project_.path(), 0, outside_.filePath("missing.png"),
                                      &relative, &error));
  EXPECT_FALSE(error.isEmpty());

  ASSERT_TRUE(WriteBytes(outside_.filePath("notes.txt"), "x"));
  error.clear();
  EXPECT_FALSE(cg::ImportExampleImage(project_.path(), 0, outside_.filePath("notes.txt"), &relative,
                                      &error));
  EXPECT_TRUE(error.contains("image")) << error.toStdString();

  error.clear();
  EXPECT_FALSE(cg::ImportExampleImage(project_.path(), 0, outside_.path(), &relative, &error));
  EXPECT_FALSE(error.isEmpty());

  ASSERT_TRUE(WriteBytes(outside_.filePath("a.png"), "x"));
  error.clear();
  EXPECT_FALSE(cg::ImportExampleImage(project_.filePath("missing"), 0, outside_.filePath("a.png"),
                                      &relative, &error));
  EXPECT_FALSE(error.isEmpty());
  EXPECT_EQ(relative, "unchanged");
}

TEST_F(ClassGuidelinesTest, ImportRejectsTooLargeImages)
{
  const QString source = outside_.filePath("huge.png");
  {
    QFile f(source);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    ASSERT_TRUE(f.resize(cg::kMaxExampleImageBytes + 1));  // sparse file
  }
  QString relative;
  QString error;
  EXPECT_FALSE(cg::ImportExampleImage(project_.path(), 0, source, &relative, &error));
  EXPECT_TRUE(error.contains("larger")) << error.toStdString();
  EXPECT_FALSE(QFileInfo::exists(ProjectPath("guidelines")));
}

TEST_F(ClassGuidelinesTest, ImportRefusesGuidelinesSymlinkOutsideProject)
{
  if (!QFile::link(outside_.path(), ProjectPath("guidelines")))
  {
    GTEST_SKIP() << "symlinks not supported";
  }
  const QString source = outside_.filePath("a.png");
  ASSERT_TRUE(WriteBytes(source, "x"));

  QString relative;
  QString error;
  EXPECT_FALSE(cg::ImportExampleImage(project_.path(), 0, source, &relative, &error));
  EXPECT_TRUE(error.contains("guideline folder")) << error.toStdString();
  EXPECT_FALSE(QFileInfo::exists(outside_.filePath("class_0")));
}

TEST_F(ClassGuidelinesTest, BuildGuidelineHtmlEscapesText)
{
  const QString html =
      cg::BuildGuidelineHtml("leg <b>", "Line 1\nA & B <script>", {"/tmp/a b.png"}, 160);
  EXPECT_TRUE(html.contains("leg &lt;b&gt;"));
  EXPECT_TRUE(html.contains("Line 1<br/>A &amp; B &lt;script&gt;"));
  EXPECT_FALSE(html.contains("<script>"));
  EXPECT_TRUE(html.contains("src=\"file:///tmp/a%20b.png\""));
  EXPECT_TRUE(html.contains("width=\"160\""));
}

TEST_F(ClassGuidelinesTest, BuildGuidelineHtmlWithoutGuideline)
{
  const QString html = cg::BuildGuidelineHtml("leg", "", {}, 160);
  EXPECT_TRUE(html.contains("<b>leg</b>"));
  EXPECT_TRUE(html.contains("No guideline"));
  EXPECT_FALSE(html.contains("<img"));
}

TEST_F(ClassGuidelinesTest, RejectsUnresolvableSymlinks)
{
  SKIP_ON_WINDOWS("needs symbolic links");
  if (!QFile::link(ProjectPath("loop.png"), ProjectPath("loop.png")))
  {
    GTEST_SKIP() << "symlinks not supported";
  }
  // Target inside an unreadable directory outside the project.
  const QString locked = outside_.filePath("locked");
  ASSERT_TRUE(QDir().mkpath(locked));
  ASSERT_TRUE(WriteBytes(locked + "/a.png", "x"));
  ASSERT_TRUE(QFile::link(locked + "/a.png", ProjectPath("locked.png")));
  ASSERT_TRUE(QFile::link(outside_.filePath("nothing/here.png"), ProjectPath("nowhere.png")));
  QFile::setPermissions(locked, QFileDevice::Permissions());
  // Restored on every exit (also a failed ASSERT), so QTemporaryDir can clean up.
  struct PermissionRestorer
  {
    QString path;
    ~PermissionRestorer()
    {
      QFile::setPermissions(path,
                            QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    }
  } restore_permissions{locked};
  // Not enforced for root: the unreadable case is then not exercised.
  const bool permissions_enforced = !QFileInfo::exists(locked + "/a.png");

  EXPECT_FALSE(cg::IsInsideProject(project_.path(), "loop.png"));
  EXPECT_FALSE(cg::IsInsideProject(project_.path(), "loop.png/x.png"));
  EXPECT_FALSE(cg::IsInsideProject(project_.path(), "nowhere.png"));
  // Resolvable or not, the target is outside the project.
  EXPECT_FALSE(cg::IsInsideProject(project_.path(), "locked.png"));
  if (!permissions_enforced)
    GTEST_SKIP() << "directory permissions not enforced";
}

TEST_F(ClassGuidelinesTest, ProjectOpenedThroughSymlink)
{
  SKIP_ON_WINDOWS("needs symbolic links");
  const QString alias = outside_.filePath("project_alias");
  if (!QFile::link(project_.path(), alias))
  {
    GTEST_SKIP() << "symlinks not supported";
  }
  const QString source = outside_.filePath("a.png");
  ASSERT_TRUE(WriteBytes(source, "x"));

  QString relative;
  QString error;
  ASSERT_TRUE(cg::ImportExampleImage(alias, 0, source, &relative, &error)) << error.toStdString();
  EXPECT_EQ(relative, "guidelines/class_0/a.png");
  EXPECT_TRUE(cg::IsInsideProject(alias, relative));
  EXPECT_EQ(cg::ResolveExampleImage(alias, relative),
            QFileInfo(ProjectPath(relative)).canonicalFilePath());

  // A file picked through the alias is still recognized as a project file.
  ASSERT_TRUE(WriteBytes(ProjectPath("frame.png"), "y"));
  ASSERT_TRUE(cg::ImportExampleImage(alias, 0, alias + "/frame.png", &relative, &error));
  EXPECT_EQ(relative, "frame.png");
}

TEST_F(ClassGuidelinesTest, ImportCopiesSymlinkInProjectPointingOutside)
{
  SKIP_ON_WINDOWS("needs symbolic links");
  ASSERT_TRUE(WriteBytes(outside_.filePath("secret.png"), "outside"));
  if (!QFile::link(outside_.filePath("secret.png"), ProjectPath("link.png")))
  {
    GTEST_SKIP() << "symlinks not supported";
  }
  QString relative;
  ASSERT_TRUE(cg::ImportExampleImage(project_.path(), 0, ProjectPath("link.png"), &relative));
  EXPECT_EQ(relative, "guidelines/class_0/link.png");
  EXPECT_FALSE(QFileInfo(ProjectPath(relative)).isSymLink());
  EXPECT_EQ(ReadAll(ProjectPath(relative)), "outside");
}

TEST_F(ClassGuidelinesTest, ImportSkipsNameTakenByDanglingSymlink)
{
  ASSERT_TRUE(QDir().mkpath(ProjectPath("guidelines/class_0")));
  if (!QFile::link(outside_.filePath("gone.png"), ProjectPath("guidelines/class_0/a.png")))
  {
    GTEST_SKIP() << "symlinks not supported";
  }
  ASSERT_TRUE(WriteBytes(outside_.filePath("a.png"), "x"));
  QString relative;
  ASSERT_TRUE(cg::ImportExampleImage(project_.path(), 0, outside_.filePath("a.png"), &relative));
  EXPECT_EQ(relative, "guidelines/class_0/a_2.png");
  EXPECT_FALSE(QFileInfo::exists(outside_.filePath("gone.png")));
}

TEST_F(ClassGuidelinesTest, ImportFailsWhenClassFolderIsAFile)
{
  ASSERT_TRUE(QDir().mkpath(ProjectPath("guidelines")));
  ASSERT_TRUE(WriteBytes(ProjectPath("guidelines/class_0"), "not a folder"));
  ASSERT_TRUE(WriteBytes(outside_.filePath("a.png"), "x"));
  QString relative;
  QString error;
  EXPECT_FALSE(
      cg::ImportExampleImage(project_.path(), 0, outside_.filePath("a.png"), &relative, &error));
  EXPECT_TRUE(error.contains("guideline folder")) << error.toStdString();
  EXPECT_EQ(ReadAll(ProjectPath("guidelines/class_0")), "not a folder");
}

TEST_F(ClassGuidelinesTest, ImportShortensLongNames)
{
  // 120 two-byte characters = 240 UTF-8 bytes.
  const QString long_name = QString(120, QChar(0x00e9)) + ".png";
  const QString source = outside_.filePath(long_name);
  if (!WriteBytes(source, "x"))
    GTEST_SKIP() << "file system does not allow the long name";
  QString relative;
  ASSERT_TRUE(cg::ImportExampleImage(project_.path(), 0, source, &relative));
  const QString name = QFileInfo(relative).fileName();
  EXPECT_LE(QFileInfo(name).completeBaseName().toUtf8().size(), 200);
  EXPECT_TRUE(name.endsWith(".png"));
  EXPECT_TRUE(name.startsWith(QChar(0x00e9)));
}

TEST_F(ClassGuidelinesTest, ImportPrefixesWindowsDeviceNames)
{
  SKIP_ON_WINDOWS("such files cannot exist");
  QString relative;
  for (const QString& name : {"con.png", "NUL.png", "com1.png", "Lpt9.png", "aux.tar.png"})
  {
    ASSERT_TRUE(WriteBytes(outside_.filePath(name), name.toUtf8()));
    ASSERT_TRUE(cg::ImportExampleImage(project_.path(), 0, outside_.filePath(name), &relative));
    EXPECT_EQ(relative, "guidelines/class_0/_" + name.left(name.size() - 4) + ".png");
  }
  ASSERT_TRUE(WriteBytes(outside_.filePath("com10.png"), "c"));
  ASSERT_TRUE(
      cg::ImportExampleImage(project_.path(), 0, outside_.filePath("com10.png"), &relative));
  EXPECT_EQ(relative, "guidelines/class_0/com10.png");
}

TEST_F(ClassGuidelinesTest, ResolveExampleImagesSkipsUnsafeEntries)
{
  ASSERT_TRUE(WriteBytes(ProjectPath("a.png"), "x"));
  const QStringList paths =
      cg::ResolveExampleImages(project_.path(), {"a.png", "../a.png", "missing.png", "/a.png"});
  EXPECT_EQ(paths, QStringList{QFileInfo(ProjectPath("a.png")).canonicalFilePath()});
}

namespace
{

// Minimal stand-in for ProjectConfig: WithoutExampleImages is a template so
// that this library does not depend on ProjectConfig.
struct FakeClass
{
  int id = 0;
  QString name;
  QString description;
  QStringList example_images;
};

struct FakeConfig
{
  QList<FakeClass> classes;
  const QList<FakeClass>& GetClasses() const { return classes; }
  FakeClass* GetClass(int id)
  {
    for (FakeClass& c : classes)
    {
      if (c.id == id) return &c;
    }
    return nullptr;
  }
};

}  // namespace

TEST(ClassGuidelinesTemplateTest, WithoutExampleImagesClearsOnlyImages)
{
  FakeConfig config;
  config.classes = {{5, "leg", "Lower limb", {"guidelines/class_5/a.png"}},
                    {2, "arm", "", {"b.png", "c.png"}}};

  const FakeConfig stripped = cg::WithoutExampleImages(config);
  ASSERT_EQ(stripped.classes.size(), 2);
  EXPECT_EQ(stripped.classes[0].id, 5);
  EXPECT_EQ(stripped.classes[0].name, "leg");
  EXPECT_EQ(stripped.classes[0].description, "Lower limb");
  EXPECT_TRUE(stripped.classes[0].example_images.isEmpty());
  EXPECT_TRUE(stripped.classes[1].example_images.isEmpty());
  // Taken by value: the source keeps its images.
  EXPECT_EQ(config.classes[0].example_images.size(), 1);
  EXPECT_EQ(config.classes[1].example_images.size(), 2);
}
