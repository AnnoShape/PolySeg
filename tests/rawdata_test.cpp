#include "rawdata.h"

#include <gtest/gtest.h>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QImageReader>
#include <QTemporaryDir>

#include "datasetexporter.h"
#include "datasetexportrequest.h"
#include "edgeassist.h"

// Raw data files as project images (PS-981), without widgets.

namespace
{

constexpr char kFrame[] = "3 2\n10 20 30\n20 30 40\n";

class RawDataTest : public ::testing::Test
{
 protected:
  void SetUp() override
  {
    ASSERT_TRUE(dir_.isValid());
    ASSERT_TRUE(QDir(Project()).mkpath("images"));
    ASSERT_TRUE(QDir(Project()).mkpath("labels"));
  }

  QString Project() const { return dir_.path(); }
  QString ImagePath(const QString& name) const { return Project() + "/images/" + name; }

  void Write(const QString& relative, const QByteArray& bytes)
  {
    QFile file(dir_.filePath(relative));
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(bytes);
  }

  void WriteImage(const QString& name)
  {
    QImage image(3, 2, QImage::Format_Grayscale8);
    image.fill(0);
    ASSERT_TRUE(image.save(ImagePath(name)));
  }

  QTemporaryDir dir_;
  ProjectConfig config_;
  RawDataConfig raw_;
  QString error_;
};

}  // namespace

TEST_F(RawDataTest, ListsDataFilesButNotTemperatureSources)
{
  WriteImage("b.png");
  WriteImage("metadata_c.1_3x2.png");
  for (const char* name : {"a.txt", "b.txt", "c.1.txt", "D.TXT", "notes.md"})
    Write(QString("images/") + name, kFrame);

  EXPECT_EQ(rawdata::ListImages(Project(), config_),
            (QStringList{"D.TXT", "a.txt", "b.png", "metadata_c.1_3x2.png"}));

  raw_.extensions.clear();
  config_.SetRawDataConfig(raw_);
  EXPECT_EQ(rawdata::ListImages(Project(), config_),
            (QStringList{"b.png", "metadata_c.1_3x2.png"}));
}

// Saving labels/a.txt would replace the data file images/a.txt.
TEST_F(RawDataTest, NoDataFilesWhenLabelsAreInTheImageFolder)
{
  Write("images/a.txt", kFrame);
  ASSERT_TRUE(QDir(Project()).rmdir("labels"));
  ASSERT_TRUE(QFile::link("images", Project() + "/labels"));
  EXPECT_TRUE(rawdata::ListImages(Project(), config_).isEmpty());
}

TEST_F(RawDataTest, RendersWithTheConfiguredRange)
{
  Write("images/a.txt", kFrame);
  raw_.auto_range = false;
  raw_.range_min = 10.0;
  raw_.range_max = 40.0;
  const QImage image = rawdata::LoadImage(ImagePath("a.txt"), raw_, &error_);
  ASSERT_EQ(image.size(), QSize(3, 2)) << error_.toStdString();
  EXPECT_EQ(qGray(image.pixel(0, 0)), 0);
  EXPECT_NEAR(qGray(image.pixel(1, 0)), 85, 1);
  EXPECT_EQ(qGray(image.pixel(2, 1)), 255);
  EXPECT_EQ(rawdata::ImageSize(ImagePath("a.txt"), raw_), QSize(3, 2));

  WriteImage("b.png");
  EXPECT_EQ(rawdata::LoadImage(ImagePath("b.png"), raw_, &error_).size(), QSize(3, 2));
  EXPECT_EQ(rawdata::ImageSize(ImagePath("b.png"), raw_), QSize(3, 2));
}

TEST_F(RawDataTest, InvalidFilesAreReported)
{
  Write("images/names.txt", "leg\nfoot\n");
  Write("images/short.txt", "3 2\n10 20 30\n");
  Write("images/empty.txt", "");
  Write("images/ok.txt", kFrame);
  EXPECT_FALSE(rawdata::HeaderProblem(ImagePath("names.txt"), raw_).isEmpty());
  EXPECT_FALSE(rawdata::HeaderProblem(ImagePath("empty.txt"), raw_).isEmpty());
  EXPECT_FALSE(rawdata::HeaderProblem(ImagePath("missing.txt"), raw_).isEmpty());
  EXPECT_TRUE(rawdata::HeaderProblem(ImagePath("ok.txt"), raw_).isEmpty());
  EXPECT_TRUE(rawdata::HeaderProblem(ImagePath("any.png"), raw_).isEmpty());

  for (const char* name : {"names.txt", "short.txt", "empty.txt"})
  {
    error_.clear();
    EXPECT_TRUE(rawdata::LoadImage(ImagePath(name), raw_, &error_).isNull()) << name;
    EXPECT_FALSE(error_.isEmpty()) << name;
  }
}

TEST_F(RawDataTest, PluginsGetARenderedPng)
{
  WriteImage("b.png");
  EXPECT_EQ(rawdata::PluginImagePath(Project(), ImagePath("b.png"), raw_, &error_),
            ImagePath("b.png"));

  Write("images/a.1.txt", kFrame);
  const QString path = rawdata::PluginImagePath(Project(), ImagePath("a.1.txt"), raw_, &error_);
  EXPECT_EQ(path, rawdata::RenderedDirectory(Project()) + "/a.1.png") << error_.toStdString();
  EXPECT_EQ(QImageReader(path).size(), QSize(3, 2));

  // Unchanged source and settings: the file is reused
  ASSERT_TRUE(QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner));
  const QDateTime old = QDateTime::currentDateTime().addDays(-1);
  const auto set_time = [&path, &old]()
  {
    QFile file(path);
    return file.open(QIODevice::ReadWrite) &&
           file.setFileTime(old, QFileDevice::FileModificationTime);
  };
  ASSERT_TRUE(set_time());
  rawdata::PluginImagePath(Project(), ImagePath("a.1.txt"), raw_, &error_);
  EXPECT_LT(QFileInfo(path).lastModified(), QDateTime::currentDateTime().addSecs(-3600));

  // Another range or another file content renders it again
  raw_.auto_range = false;
  rawdata::PluginImagePath(Project(), ImagePath("a.1.txt"), raw_, &error_);
  EXPECT_GT(QFileInfo(path).lastModified(), QDateTime::currentDateTime().addSecs(-3600));
  Write("images/a.1.txt", "2 2\n10 20\n30 40\n");
  rawdata::PluginImagePath(Project(), ImagePath("a.1.txt"), raw_, &error_);
  EXPECT_EQ(QImageReader(path).size(), QSize(2, 2));

  Write("images/bad.txt", "x");
  EXPECT_TRUE(rawdata::PluginImagePath(Project(), ImagePath("bad.txt"), raw_, &error_).isEmpty());
  EXPECT_FALSE(error_.isEmpty());
}

// Training tools replace "/images/" by "/labels/" and the extension by ".txt".
TEST_F(RawDataTest, SplitFilesListRenderedImagesWithReachableLabels)
{
  Write("images/a.txt", kFrame);
  WriteImage("b.png");
  Write("labels/a.txt", "0 0.1 0.1 0.9 0.1 0.9 0.9\n");
  ProjectConfig::SplitCounts counts;
  for (int run = 0; run < 2; ++run)  // the link exists in the second run
  {
    ASSERT_TRUE(config_.GenerateSplitFiles(Project(), {"a.txt", "b.png"}, &counts, &error_))
        << error_.toStdString();
  }
  QFile train(Project() + "/splits/train.txt");
  ASSERT_TRUE(train.open(QIODevice::ReadOnly));
  const QStringList lines = QString::fromUtf8(train.readAll()).split('\n', Qt::SkipEmptyParts);
  ASSERT_EQ(lines, (QStringList{Project() + "/rendered/images/a.png", ImagePath("b.png")}));
  QFile label(Project() + "/rendered/labels/a.txt");
  ASSERT_TRUE(label.open(QIODevice::ReadOnly));
  EXPECT_TRUE(label.readAll().startsWith("0 0.1"));

  Write("images/bad.txt", "x");
  EXPECT_FALSE(config_.GenerateSplitFiles(Project(), {"bad.txt"}, &counts, &error_));
  EXPECT_TRUE(error_.startsWith("bad.txt: ")) << error_.toStdString();
}

TEST_F(RawDataTest, ExportKnowsTheSize)
{
  Write("images/a.txt", kFrame);
  Write("labels/a.txt", "0 0.1 0.1 0.9 0.1 0.9 0.9\n");
  DatasetExportOptions options;
  options.format = DatasetExportFormat::kCocoJson;
  config_.SetExportOptions(options);
  const DatasetExportResult result = ExportDataset(
      BuildDatasetExportRequest(config_, Project(), {"a.txt"}, Project() + "-export"));
  EXPECT_TRUE(result.ok) << result.error.toStdString();
  EXPECT_EQ(result.exported_images, 1);
  EXPECT_TRUE(result.skipped_images.isEmpty());
  QDir(Project() + "-export").removeRecursively();
}

TEST_F(RawDataTest, EdgeAssistReadsTheFileItself)
{
  EXPECT_EQ(EdgeAssist::TemperatureFileCandidates("/p/images/a.dat", "").first(),
            "/p/images/a.dat");
  EXPECT_EQ(EdgeAssist::TemperatureFileCandidates("/p/images/a.png", "").first(),
            "/p/images/a.txt");
}

TEST_F(RawDataTest, ConfigRoundTrip)
{
  const QString file = dir_.filePath("p.polyseg");
  ASSERT_TRUE(config_.SaveToFile(file));
  QFile saved(file);
  ASSERT_TRUE(saved.open(QIODevice::ReadOnly));
  EXPECT_FALSE(saved.readAll().contains("raw_data"));  // defaults are not written
  saved.close();
  raw_.extensions = QStringList{".DAT", "txt"};
  raw_.auto_range = false;
  raw_.range_min = 20.5;
  raw_.range_max = 38.0;
  config_.SetRawDataConfig(raw_);
  ProjectConfig loaded;
  ASSERT_TRUE(config_.SaveToFile(file));
  ASSERT_TRUE(loaded.LoadFromFile(file));
  EXPECT_EQ(loaded.GetRawDataConfig().extensions, (QStringList{"dat", "txt"}));
  EXPECT_EQ(loaded.GetRawDataConfig(), config_.GetRawDataConfig());

  raw_.extensions.clear();  // turned off, not back to the default
  raw_.range_max = 0.0;
  config_.SetRawDataConfig(raw_);
  ASSERT_TRUE(config_.SaveToFile(file));
  ASSERT_TRUE(loaded.LoadFromFile(file));
  EXPECT_TRUE(loaded.GetRawDataConfig().extensions.isEmpty());
  EXPECT_LT(loaded.GetRawDataConfig().range_min, loaded.GetRawDataConfig().range_max);
}
