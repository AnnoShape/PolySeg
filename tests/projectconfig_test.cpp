#include <gtest/gtest.h>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QColor>
#include <QTemporaryDir>
#include <QString>
#include <QPoint>
#include <QVector>
#include <cmath>

#include "projectconfig.h"

class ProjectConfigTest : public ::testing::Test {
protected:
    void SetUp() override {
        argc_ = 1;
        argv_ = new char*[1];
        argv_[0] = const_cast<char*>("test");
        app_ = new QCoreApplication(argc_, argv_);
    }

    void TearDown() override {
        delete app_;
        delete[] argv_;
    }

    int argc_;
    char** argv_;
    QCoreApplication* app_;
};

TEST_F(ProjectConfigTest, BasicTest) {
    EXPECT_EQ(2 + 2, 4);
    EXPECT_TRUE(true);
}

TEST_F(ProjectConfigTest, ProjectConfigDefaultValues) {
    ProjectConfig config;

    EXPECT_FALSE(config.GetProjectName().isEmpty());
    EXPECT_FALSE(config.GetVersion().isEmpty());
    EXPECT_EQ(config.GetClasses().size(), 0);
    EXPECT_EQ(config.GetTotalImages(), 0);
    EXPECT_EQ(config.GetLabeledImages(), 0);
}

TEST_F(ProjectConfigTest, QtStringOperations) {
    QString testString = "PolySeg Test";
    EXPECT_EQ(testString.length(), 12);
    EXPECT_TRUE(testString.contains("Test"));
    EXPECT_TRUE(testString.startsWith("PolySeg"));
}

TEST_F(ProjectConfigTest, QPointOperations) {
    QPoint point1(10, 20);
    QPoint point2(30, 40);

    EXPECT_EQ(point1.x(), 10);
    EXPECT_EQ(point1.y(), 20);
    EXPECT_EQ(point2.x(), 30);
    EXPECT_EQ(point2.y(), 40);

    QVector<QPoint> points;
    points.append(point1);
    points.append(point2);

    EXPECT_EQ(points.size(), 2);
    EXPECT_EQ(points[0], point1);
    EXPECT_EQ(points[1], point2);
}

TEST_F(ProjectConfigTest, DistanceCalculation) {
    auto distance = [](const QPoint& p1, const QPoint& p2) -> double {
        int dx = p2.x() - p1.x();
        int dy = p2.y() - p1.y();
        return std::sqrt(dx * dx + dy * dy);
    };

    QPoint p1(0, 0);
    QPoint p2(3, 4);

    double dist = distance(p1, p2);
    EXPECT_NEAR(dist, 5.0, 0.001);  // 3-4-5 triangle
}

TEST_F(ProjectConfigTest, CoordinateNormalization) {
    auto normalize = [](int coord, int max_size) -> double {
        return static_cast<double>(coord) / static_cast<double>(max_size);
    };

    int imageWidth = 800;
    int imageHeight = 600;

    EXPECT_NEAR(normalize(0, imageWidth), 0.0, 0.001);
    EXPECT_NEAR(normalize(imageWidth, imageWidth), 1.0, 0.001);
    EXPECT_NEAR(normalize(400, imageWidth), 0.5, 0.001);

    EXPECT_NEAR(normalize(0, imageHeight), 0.0, 0.001);
    EXPECT_NEAR(normalize(imageHeight, imageHeight), 1.0, 0.001);
    EXPECT_NEAR(normalize(300, imageHeight), 0.5, 0.001);
}

namespace
{

QByteArray ReadAll(const QString& path)
{
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly)) return {};
  return f.readAll();
}

}  // namespace

TEST_F(ProjectConfigTest, SaveAndLoadRoundTrip)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = dir.filePath("project.polyseg");

  ProjectConfig config;
  config.SetProjectName("Thermal");
  config.AddClass("leg", QColor(10, 20, 30));
  QString error;
  ASSERT_TRUE(config.SaveToFile(path, &error)) << error.toStdString();
  EXPECT_TRUE(error.isEmpty());
  EXPECT_EQ(QDir(dir.path()).entryList(QDir::Files | QDir::Hidden), QStringList{"project.polyseg"});

  ProjectConfig loaded;
  ASSERT_TRUE(loaded.LoadFromFile(path));
  EXPECT_EQ(loaded.GetProjectName(), "Thermal");
  ASSERT_EQ(loaded.GetClasses().size(), 1);
  EXPECT_EQ(loaded.GetClasses().first().name, "leg");
}

TEST_F(ProjectConfigTest, FailedSaveKeepsPreviousFile)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = dir.filePath("project.polyseg");
  const QByteArray previous("{\n    \"project_name\": \"Old\"\n}\n");
  {
    QFile f(path);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write(previous);
  }

  // A read-only directory prevents QSaveFile from creating its temporary file.
  QFile::setPermissions(dir.path(), QFileDevice::ReadOwner | QFileDevice::ExeOwner);
  QFile probe(dir.filePath("probe"));
  const bool permissions_enforced = !probe.open(QIODevice::WriteOnly);

  ProjectConfig config;
  config.SetProjectName("New");
  QString error;
  const bool ok = config.SaveToFile(path, &error);
  QFile::setPermissions(dir.path(),
                        QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
  if (!permissions_enforced) GTEST_SKIP() << "directory permissions not enforced";

  EXPECT_FALSE(ok);
  EXPECT_TRUE(error.contains(path)) << error.toStdString();
  EXPECT_EQ(ReadAll(path), previous);
}

// Runs as root too: QSaveFile cannot replace a directory with the project file.
TEST_F(ProjectConfigTest, SaveOverDirectoryFailsAndReportsError)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = dir.filePath("project.polyseg");
  ASSERT_TRUE(QDir().mkpath(path));

  ProjectConfig config;
  QString error;
  EXPECT_FALSE(config.SaveToFile(path, &error));
  EXPECT_TRUE(error.contains(path)) << error.toStdString();
  EXPECT_TRUE(QFileInfo(path).isDir());
}

TEST_F(ProjectConfigTest, GenerateSplitFilesOverDirectoryFailsAndReportsError)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  ASSERT_TRUE(QDir().mkpath(dir.filePath("splits/val.txt")));

  ProjectConfig config;
  config.GetSplitConfig().enabled = true;
  config.SetImageSplit("a.png", "train");
  QString error;
  EXPECT_FALSE(config.GenerateSplitFiles(dir.path(), &error));
  EXPECT_TRUE(error.contains("val.txt")) << error.toStdString();
  EXPECT_TRUE(QFileInfo(dir.filePath("splits/val.txt")).isDir());
}

TEST_F(ProjectConfigTest, CreateProjectWritesLayoutAndProjectFile)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString project = dir.filePath("Thermal");

  ProjectConfig config;
  config.AddClass("leg", QColor(10, 20, 30));
  QString file;
  QString error;
  ASSERT_TRUE(config.CreateProject(project, "Thermal", &file, &error)) << error.toStdString();
  EXPECT_EQ(file, project + "/Thermal.polyseg");
  for (const char* sub : {"images", "labels", "models"})
    EXPECT_TRUE(QFileInfo(project + "/" + sub).isDir()) << sub;

  ProjectConfig loaded;
  ASSERT_TRUE(loaded.LoadFromFile(file));
  EXPECT_EQ(loaded.GetProjectName(), "Thermal");
  ASSERT_EQ(loaded.GetClasses().size(), 1);
}

// A failed project file write must not leave the folders behind: a retry with
// the same name would otherwise report "Project already exists".
TEST_F(ProjectConfigTest, CreateProjectFailureRemovesCreatedFolders)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  // A name with a path separator puts the project file into a folder that
  // does not exist (<loc>/a/b/a/b.polyseg); this fails as root too.
  const QString project = dir.filePath("a/b");

  ProjectConfig config;
  QString file = "unchanged";
  QString error;
  EXPECT_FALSE(config.CreateProject(project, "a/b", &file, &error));
  EXPECT_FALSE(error.isEmpty());
  EXPECT_EQ(file, "unchanged");
  EXPECT_FALSE(QFile::exists(project));
}

TEST_F(ProjectConfigTest, CreateProjectFailureKeepsForeignFiles)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString project = dir.filePath("P");
  ASSERT_TRUE(QDir().mkpath(project + "/images"));
  {
    QFile f(project + "/images/keep.png");
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
  }
  ASSERT_TRUE(QDir().mkpath(project + "/P.polyseg"));  // project file cannot be written

  ProjectConfig config;
  EXPECT_FALSE(config.CreateProject(project, "P", nullptr));
  EXPECT_TRUE(QFile::exists(project + "/images/keep.png"));
  EXPECT_FALSE(QFile::exists(project + "/labels"));
}

TEST_F(ProjectConfigTest, GenerateSplitFilesWritesOnePathPerLine)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());

  ProjectConfig config;
  QString error;
  EXPECT_FALSE(config.GenerateSplitFiles(dir.path(), &error));  // splits disabled
  EXPECT_FALSE(error.isEmpty());

  config.GetSplitConfig().enabled = true;
  config.SetImageSplit("a.png", "train");
  config.SetImageSplit("b.png", "train");
  config.SetImageSplit("c.png", "val");
  ASSERT_TRUE(config.GenerateSplitFiles(dir.path(), &error)) << error.toStdString();

  const QString images = dir.path() + "/images/";
  EXPECT_EQ(ReadAll(dir.filePath("splits/train.txt")),
            (images + "a.png\n" + images + "b.png\n").toUtf8());
  EXPECT_EQ(ReadAll(dir.filePath("splits/val.txt")), (images + "c.png\n").toUtf8());
  EXPECT_TRUE(QFile::exists(dir.filePath("splits/test.txt")));
  EXPECT_TRUE(ReadAll(dir.filePath("splits/test.txt")).isEmpty());
}

TEST_F(ProjectConfigTest, GenerateSplitFilesFailureKeepsPreviousFilesAndReportsError)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString splits = dir.filePath("splits");
  ASSERT_TRUE(QDir().mkpath(splits));
  const QByteArray previous("/old/train/image.png\n");
  {
    QFile f(splits + "/train.txt");
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write(previous);
  }

  QFile::setPermissions(splits, QFileDevice::ReadOwner | QFileDevice::ExeOwner);
  QFile probe(splits + "/probe");
  const bool permissions_enforced = !probe.open(QIODevice::WriteOnly);

  ProjectConfig config;
  config.GetSplitConfig().enabled = true;
  config.SetImageSplit("a.png", "train");
  QString error;
  const bool ok = config.GenerateSplitFiles(dir.path(), &error);
  QFile::setPermissions(splits,
                        QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
  if (!permissions_enforced) GTEST_SKIP() << "directory permissions not enforced";

  EXPECT_FALSE(ok);
  EXPECT_TRUE(error.contains("train.txt")) << error.toStdString();
  EXPECT_EQ(ReadAll(splits + "/train.txt"), previous);
}
