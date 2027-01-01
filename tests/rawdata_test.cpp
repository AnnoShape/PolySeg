#include "rawdata.h"

#include <gtest/gtest.h>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QImageReader>
#include <QTemporaryDir>

#include <cmath>
#include <limits>

#include "datasetexporter.h"
#include "datasetexportrequest.h"
#include "edgeassist.h"
#include "flirfixture.h"
#include "npyfixture.h"
#include "pngfixture.h"
#include "skiponwindows.h"
#include "tifffixture.h"

// Raw data files as project images, without widgets.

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
  SKIP_ON_WINDOWS("needs symbolic links");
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
#ifdef Q_OS_WIN
  if (qEnvironmentVariableIsSet("POLYSEG_TEST_WINE"))
  {
    GTEST_SKIP() << "Wine has no directory junctions";
  }
#endif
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
  SKIP_ON_WINDOWS("uses absolute paths without a drive");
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

// Numeric TIFF files, listed through either extension list.
TEST_F(RawDataTest, ListsNumericTiffFiles)
{
  const QByteArray numeric = tifffixture::Tiff(std::vector<quint16>{1, 2, 3, 4}, 2, 2);
  Write("images/n.tif", numeric);
  Write("images/N2.TIFF", numeric);
  Write("images/grey8.tif", tifffixture::Tiff(std::vector<quint8>{1, 2, 3, 4}, 2, 2));
  Write("images/wide.tif", tifffixture::Tiff(std::vector<double>(4), 2, 2));
  WriteImage("b.png");
  Write("images/b.tif", numeric);

  // TIFF is in neither list
  RawDataConfig txt_only;
  txt_only.extensions = QStringList{"txt"};
  config_.SetRawDataConfig(txt_only);
  EXPECT_EQ(rawdata::ListImages(Project(), config_), (QStringList{"b.png"}));

  // Default raw data extensions: measurements only; b.tif belongs to b.png like a data file does
  config_.SetRawDataConfig(raw_);
  EXPECT_EQ(rawdata::ListImages(Project(), config_),
            (QStringList{"N2.TIFF", "b.png", "n.tif", "wide.tif"}));

  // Both lists: ordinary TIFF files are listed too, each file once
  config_.SetImageExtensions({"png", "tif"});
  EXPECT_EQ(rawdata::ListImages(Project(), config_),
            (QStringList{"N2.TIFF", "b.png", "grey8.tif", "n.tif", "wide.tif"}));

  // Image extension only: every TIFF file, as before
  config_.SetRawDataConfig(txt_only);
  EXPECT_EQ(rawdata::ListImages(Project(), config_),
            (QStringList{"b.png", "b.tif", "grey8.tif", "n.tif", "wide.tif"}));

  EXPECT_TRUE(rawdata::IsRawFile(ImagePath("n.tif"), raw_));
  EXPECT_TRUE(rawdata::IsRawFile(ImagePath("n.tif"), txt_only));
  EXPECT_FALSE(rawdata::IsRawFile(ImagePath("grey8.tif"), raw_));
  EXPECT_TRUE(rawdata::HeaderProblem(ImagePath("n.tif"), raw_).isEmpty());
  EXPECT_TRUE(rawdata::HeaderProblem(ImagePath("grey8.tif"), raw_).isEmpty());
  EXPECT_FALSE(rawdata::HeaderProblem(ImagePath("wide.tif"), raw_).isEmpty());
}

TEST_F(RawDataTest, NumericTiffIsShownInItsOwnRange)
{
  // A narrow range far from 0: the automatic range covers it, whatever the type
  const auto check = [this](const QByteArray& bytes, const char* type)
  {
    Write("images/a.tif", bytes);
    const QImage image = rawdata::LoadImage(ImagePath("a.tif"), raw_, &error_);
    ASSERT_EQ(image.size(), QSize(3, 1)) << type << error_.toStdString();
    EXPECT_EQ(image.format(), QImage::Format_Grayscale8) << type;
    EXPECT_EQ(qGray(image.pixel(0, 0)), 0) << type;
    EXPECT_NEAR(qGray(image.pixel(1, 0)), 127, 1) << type;
    EXPECT_EQ(qGray(image.pixel(2, 0)), 255) << type;
    EXPECT_EQ(rawdata::ImageSize(ImagePath("a.tif"), raw_), QSize(3, 1));
  };
  check(tifffixture::Tiff(std::vector<quint16>{40000, 40100, 40200}, 3, 1), "uint16");
  check(tifffixture::Tiff(std::vector<qint16>{-300, -200, -100}, 3, 1), "int16");
  check(tifffixture::Tiff(std::vector<float>{-0.5f, 0.0f, 0.5f}, 3, 1), "float32");

  // The manual range is the same for every file
  raw_.auto_range = false;
  raw_.range_min = 0.0;
  raw_.range_max = 1000.0;
  Write("images/a.tif", tifffixture::Tiff(std::vector<quint16>{0, 500, 2000}, 3, 1));
  const QImage image = rawdata::LoadImage(ImagePath("a.tif"), raw_, &error_);
  EXPECT_EQ(qGray(image.pixel(0, 0)), 0);
  EXPECT_NEAR(qGray(image.pixel(1, 0)), 127, 1);
  EXPECT_EQ(qGray(image.pixel(2, 0)), 255);
}

// One bright pixel in 400: both percentiles are 0, the full range still shows it.
TEST_F(RawDataTest, SparseSignalStaysVisible)
{
  std::vector<quint16> values(400, 0);
  values[37] = 900;
  Write("images/a.tif", tifffixture::Tiff(values, 20, 20));
  const QImage image = rawdata::LoadImage(ImagePath("a.tif"), raw_, &error_);
  ASSERT_FALSE(image.isNull());
  EXPECT_EQ(qGray(image.pixel(17, 1)), 255);
  EXPECT_EQ(qGray(image.pixel(0, 0)), 0);

  Write("images/a.tif", tifffixture::Tiff(std::vector<quint16>(4, 7), 2, 2));
  std::shared_ptr<const PixelValues> pixels;
  EXPECT_FALSE(rawdata::LoadImage(ImagePath("a.tif"), raw_, &error_, &pixels).isNull());
  EXPECT_EQ(pixels->isoline_step, 1.0);  // constant image: any step will do
}

TEST_F(RawDataTest, NoDataIsMarkedAndLeftOutOfTheRange)
{
  constexpr float kNan = std::numeric_limits<float>::quiet_NaN();
  constexpr float kInf = std::numeric_limits<float>::infinity();
  std::shared_ptr<const PixelValues> pixels;
  // `missing` pixels are NoData, 1 and 3 are the ends of the range
  const auto check = [&](const QByteArray& bytes, const std::vector<int>& missing)
  {
    Write("images/a.tif", bytes);
    const QImage image = rawdata::LoadImage(ImagePath("a.tif"), raw_, &error_, &pixels);
    ASSERT_FALSE(image.isNull()) << error_.toStdString();
    for (int x = 0; x < image.width(); ++x)
    {
      const bool is_missing = std::count(missing.begin(), missing.end(), x) > 0;
      EXPECT_EQ(image.pixel(x, 0) == rawdata::kNoDataColor, is_missing) << x;
      EXPECT_EQ(std::isnan(pixels->At(x, 0)), is_missing) << x;
    }
    EXPECT_EQ(image.pixel(0, 0), qRgb(0, 0, 0));
    EXPECT_EQ(image.pixel(1, 0), qRgb(255, 255, 255));
  };
  check(tifffixture::Tiff(std::vector<float>{1, 3, kNan, kInf, -kInf}, 5, 1), {2, 3, 4});
  check(tifffixture::Tiff(std::vector<float>{1, 3, -9999, 2}, 4, 1, "-9999"), {2});
  // The tag is text: its double lies just below the lowest float
  check(tifffixture::Tiff(std::vector<float>{1, 3, std::numeric_limits<float>::lowest()}, 3, 1,
                          "-3.4028235e+38"),
        {2});
  check(tifffixture::Tiff(std::vector<float>{0.5f, 3, 0.1f}, 3, 1, "0.1"), {2});
  check(tifffixture::Tiff(std::vector<quint16>{75, 15713, 0}, 3, 1, "0"), {2});
  check(tifffixture::Tiff(std::vector<qint16>{-5, 5, -32768}, 3, 1, "-32768"), {2});

  // The value of the project replaces the one of the file, for a wrong or missing tag
  raw_.nodata = 9.0;
  check(tifffixture::Tiff(std::vector<quint16>{0, 5, 9}, 3, 1), {2});
  check(tifffixture::Tiff(std::vector<quint16>{0, 5, 9}, 3, 1, "0"), {2});

  // ... but the lowest float stays NoData: 9 may be meant for the other files of the project
  check(tifffixture::Tiff(std::vector<float>{1, 3, std::numeric_limits<float>::lowest(), 9}, 4, 1,
                          "-3.4028235e+38"),
        {2, 3});

  Write("images/a.tif", tifffixture::Tiff(std::vector<quint16>{9, 9}, 2, 1));
  EXPECT_TRUE(rawdata::LoadImage(ImagePath("a.tif"), raw_, &error_, &pixels).isNull());
  EXPECT_TRUE(error_.contains("NoData")) << error_.toStdString();
  EXPECT_EQ(pixels, nullptr);
}

TEST_F(RawDataTest, ScaleOffsetAndUnit)
{
  Write("images/a.tif", tifffixture::Tiff(std::vector<quint16>{43460, 52253, 0}, 3, 1, "0"));
  std::shared_ptr<const PixelValues> pixels;
  ASSERT_FALSE(rawdata::LoadImage(ImagePath("a.tif"), raw_, &error_, &pixels).isNull());
  EXPECT_EQ(pixels->At(0, 0), 43460.0f);  // unscaled by default
  EXPECT_EQ(pixels->UnitSuffix(), "");
  EXPECT_EQ(pixels->isoline_step, 1000.0);  // about ten steps over 8793

  // Landsat ST_B10
  raw_.scale = 0.00341802;
  raw_.offset = 149.0;
  raw_.unit = "K";
  ASSERT_FALSE(rawdata::LoadImage(ImagePath("a.tif"), raw_, &error_, &pixels).isNull());
  EXPECT_NEAR(pixels->At(0, 0), 297.547, 1e-3);
  EXPECT_NEAR(pixels->At(1, 0), 327.602, 1e-3);
  EXPECT_TRUE(std::isnan(pixels->At(2, 0)));  // NoData is a stored value, not 149 K
  EXPECT_EQ(pixels->UnitSuffix(), " K");
  EXPECT_EQ(pixels->isoline_step, 5.0);
  EXPECT_TRUE(pixels->Contains(2, 0));
  EXPECT_FALSE(pixels->Contains(3, 0));

  // The manual range is in kelvin too
  raw_.auto_range = false;
  raw_.range_min = 297.547;
  raw_.range_max = 357.657;
  raw_.isoline_step = 0.25;
  const QImage image = rawdata::LoadImage(ImagePath("a.tif"), raw_, &error_, &pixels);
  EXPECT_NEAR(qRed(image.pixel(1, 0)), 127, 1);
  EXPECT_EQ(pixels->isoline_step, 0.25);

  raw_.scale = 1e38;  // out of the float range
  raw_.auto_range = true;
  EXPECT_TRUE(rawdata::LoadImage(ImagePath("a.tif"), raw_, &error_, &pixels).isNull());
}

TEST_F(RawDataTest, UnreadableTiffFilesAreReported)
{
  const QByteArray whole = tifffixture::Tiff(std::vector<float>(100, 1.0f), 10, 10);
  Write("images/cut.tif", whole.left(200));
  Write("images/wide.tif", tifffixture::Tiff(std::vector<double>(4), 2, 2));
  Write("images/junk.tif", "not a TIFF file at all");
  tifffixture::Options options;
  options.width = 2;
  options.height = 1;
  options.samples = 4;
  Write("images/bands4.tif", tifffixture::Tiff(std::vector<float>(8), options));
  std::shared_ptr<const PixelValues> pixels;
  for (const char* name : {"cut.tif", "wide.tif", "junk.tif", "bands4.tif", "missing.tif"})
  {
    error_.clear();
    EXPECT_TRUE(rawdata::LoadImage(ImagePath(name), raw_, &error_, &pixels).isNull()) << name;
    EXPECT_FALSE(error_.isEmpty()) << name;
    EXPECT_TRUE(rawdata::PluginImagePath(Project(), ImagePath(name), raw_, &error_).isEmpty() ||
                !rawdata::IsRawFile(ImagePath(name), raw_))
        << name;
  }
  EXPECT_TRUE(rawdata::HeaderProblem(ImagePath("cut.tif"), raw_).contains("truncated"));
  EXPECT_FALSE(rawdata::ImageSize(ImagePath("cut.tif"), raw_).isValid());
  rawdata::LoadImage(ImagePath("bands4.tif"), raw_, &error_);
  EXPECT_TRUE(error_.contains("4 bands of 32-bit floating point")) << error_.toStdString();
}

// 8-bit and RGB(A) TIFF files go through QImageReader exactly as other pictures.
TEST_F(RawDataTest, OrdinaryTiffIsUnchanged)
{
  raw_.scale = 2.0;
  raw_.nodata = 10.0;
  tifffixture::Options options;
  options.width = 2;
  options.height = 2;
  const std::vector<quint8> grey = {10, 20, 30, 40};
  Write("images/grey.tif", tifffixture::Tiff(grey, options));
  options.photometric = 2;
  options.samples = 3;
  Write("images/rgb.tif",
        tifffixture::Tiff(std::vector<quint8>{255, 0, 0, 0, 255, 0, 0, 0, 255, 9, 9, 9}, options));
  Write("images/rgb16.tif",
        tifffixture::Tiff(std::vector<quint16>{65535, 0, 0, 0, 65535, 0, 0, 0, 65535, 9, 9, 9},
                          options));
  options.samples = 4;
  options.extra_sample = 2;
  Write("images/rgba.tif", tifffixture::Tiff(std::vector<quint8>(16, 128), options));
  for (const char* name : {"grey.tif", "rgb.tif", "rgb16.tif", "rgba.tif"})
  {
    const QString path = ImagePath(name);
    std::shared_ptr<const PixelValues> pixels;
    const QImage image = rawdata::LoadImage(path, raw_, &error_, &pixels);
    ASSERT_FALSE(image.isNull()) << name << error_.toStdString();
    EXPECT_EQ(image, QImageReader(path).read()) << name;
    EXPECT_EQ(pixels, nullptr) << name;
    EXPECT_EQ(rawdata::ImageSize(path, raw_), QSize(2, 2)) << name;
    EXPECT_EQ(rawdata::PluginImagePath(Project(), path, raw_, &error_), path) << name;
  }
  EXPECT_EQ(qGray(rawdata::LoadImage(ImagePath("grey.tif"), raw_, &error_).pixel(1, 0)), 20);
  EXPECT_EQ(rawdata::LoadImage(ImagePath("rgb.tif"), raw_, &error_).pixel(1, 0), qRgb(0, 255, 0));
}

TEST_F(RawDataTest, PluginsGetARenderedPngOfANumericTiff)
{
  Write("images/a.tif", tifffixture::Tiff(std::vector<quint16>{100, 200, 300}, 3, 1));
  const auto rendered = [this]()
  { return rawdata::PluginImagePath(Project(), ImagePath("a.tif"), raw_, &error_); };
  const QString path = rendered();
  ASSERT_EQ(path, rawdata::RenderedDirectory(Project()) + "/a.png") << error_.toStdString();
  EXPECT_EQ(QImage(path).size(), QSize(3, 1));
  EXPECT_EQ(qGray(QImage(path).pixel(2, 0)), 255);
  EXPECT_EQ(QDir(Project() + "/images").entryList(QDir::Files), (QStringList{"a.tif"}));

  raw_.nodata = 300.0;  // rendered again with the new setting
  EXPECT_EQ(QImage(rendered()).pixel(2, 0), rawdata::kNoDataColor);
  raw_.nodata.reset();
  raw_.auto_range = false;
  raw_.range_min = 0.0;
  raw_.range_max = 600.0;
  EXPECT_NEAR(qGray(QImage(rendered()).pixel(2, 0)), 127, 1);
  raw_.scale = 2.0;
  EXPECT_EQ(qGray(QImage(rendered()).pixel(2, 0)), 255);
}

TEST_F(RawDataTest, NumericTiffConfigRoundTrip)
{
  const QString file = dir_.filePath("p.polyseg");
  // A project saved before the numeric fields existed gets no new keys
  raw_.range_min = 5.0;
  config_.SetRawDataConfig(raw_);
  ASSERT_TRUE(config_.SaveToFile(file));
  const auto saved = [&file]()
  {
    QFile project(file);
    EXPECT_TRUE(project.open(QIODevice::ReadOnly));
    return project.readAll();
  };
  for (const char* key : {"\"scale\"", "\"offset\"", "\"unit\"", "\"nodata\"", "\"isoline_step\""})
    EXPECT_FALSE(saved().contains(key)) << key;
  ProjectConfig loaded;
  ASSERT_TRUE(loaded.LoadFromFile(file));
  EXPECT_EQ(loaded.GetRawDataConfig(), config_.GetRawDataConfig());

  raw_.scale = 0.00341802;
  raw_.offset = -149.5;
  raw_.unit = "  mW / m2 ";
  raw_.nodata = -3.4028234663852886e+38;
  raw_.isoline_step = 0.125;
  config_.SetRawDataConfig(raw_);
  EXPECT_EQ(config_.GetRawDataConfig().unit, "mW / m2");
  ASSERT_TRUE(config_.SaveToFile(file));
  ASSERT_TRUE(loaded.LoadFromFile(file));
  EXPECT_EQ(loaded.GetRawDataConfig(), config_.GetRawDataConfig());
  EXPECT_EQ(loaded.GetRawDataConfig().nodata, -3.4028234663852886e+38);
  EXPECT_NE(loaded.GetRawDataConfig(), RawDataConfig());

  // Cleared again: the key is removed, not kept as an unknown one
  loaded.SetRawDataConfig(RawDataConfig());
  ASSERT_TRUE(loaded.SaveToFile(file));
  EXPECT_FALSE(saved().contains("raw_data"));

  // Hand-edited nonsense falls back to the defaults
  raw_.scale = 0.0;
  raw_.offset = std::numeric_limits<double>::infinity();
  raw_.nodata = std::numeric_limits<double>::quiet_NaN();
  raw_.isoline_step = -1.0;
  raw_.unit = QString(500, 'x');
  config_.SetRawDataConfig(raw_);
  const RawDataConfig& fixed = config_.GetRawDataConfig();
  EXPECT_EQ(fixed.scale, 1.0);
  EXPECT_EQ(fixed.offset, 0.0);
  EXPECT_FALSE(fixed.nodata.has_value());
  EXPECT_EQ(fixed.isoline_step, 0.0);
  EXPECT_EQ(fixed.unit.size(), 32);
}

TEST_F(RawDataTest, FlirJpegIsShownAsTemperatures)
{
  const std::vector<quint16> counts = {16000, 16100, 16200, 16300, 18000, 18100,
                                       18200, 18300, 19034, 19100, 19200, 25000};
  Write("images/a.jpg", flirfixture::Jpeg({}, counts));
  Write("images/b.jpg", flirfixture::Picture({}));
  const QString flir = ImagePath("a.jpg");
  std::shared_ptr<const PixelValues> values;

  // Off, as in projects saved before the setting existed: the picture of the camera
  EXPECT_FALSE(rawdata::IsRawFile(flir, raw_));
  EXPECT_EQ(rawdata::LoadImage(flir, raw_, &error_, &values).size(), QSize(8, 6));
  EXPECT_EQ(values, nullptr);
  EXPECT_EQ(rawdata::ImageSize(flir, raw_), QSize(8, 6));
  EXPECT_EQ(rawdata::PluginImagePath(Project(), flir, raw_, &error_), flir);

  raw_.flir_jpeg = true;
  raw_.scale = 2.0;  // of TIFF files, not used here
  raw_.unit = "K";
  config_.SetRawDataConfig(raw_);
  EXPECT_EQ(rawdata::ListImages(Project(), config_), (QStringList{"a.jpg", "b.jpg"}));
  EXPECT_TRUE(rawdata::IsRawFile(flir, raw_));
  EXPECT_TRUE(rawdata::HeaderProblem(flir, raw_).isEmpty());
  EXPECT_EQ(rawdata::ImageSize(flir, raw_), QSize(4, 3));
  const QImage image = rawdata::LoadImage(flir, raw_, &error_, &values);
  EXPECT_EQ(image.size(), QSize(4, 3)) << error_.toStdString();
  EXPECT_TRUE(image.allGray());
  ASSERT_NE(values, nullptr);
  EXPECT_NEAR(values->At(0, 0), 10.8735, 0.001);
  EXPECT_EQ(values->UnitSuffix(), QString::fromUtf8(" \u00b0C"));
  const QString rendered = rawdata::PluginImagePath(Project(), flir, raw_, &error_);
  EXPECT_EQ(rendered, Project() + "/rendered/images/a.png");
  EXPECT_EQ(QImage(rendered).size(), QSize(4, 3));

  // Any other JPEG is not affected
  EXPECT_FALSE(rawdata::IsRawFile(ImagePath("b.jpg"), raw_));
  EXPECT_EQ(rawdata::LoadImage(ImagePath("b.jpg"), raw_, &error_, &values).size(), QSize(8, 6));
  EXPECT_EQ(values, nullptr);

  EXPECT_EQ(RawDataConfig::FromJson(raw_.ToJson()), raw_);
  EXPECT_FALSE(RawDataConfig().ToJson().contains("flir_jpeg"));
}

TEST_F(RawDataTest, Png16IsShownAsValuesWhenSwitchedOn)
{
  Write("images/a.png", pngfixture::Grey16({1000, 1500, 2000, 0}, 4, 1));
  WriteImage("b.png");
  const QString path = ImagePath("a.png");
  std::shared_ptr<const PixelValues> values;

  // Off, as in projects saved before the setting existed: an ordinary picture
  EXPECT_FALSE(RawDataConfig().ToJson().contains("png16"));
  EXPECT_FALSE(rawdata::IsRawFile(path, raw_));
  EXPECT_EQ(rawdata::LoadImage(path, raw_, &error_, &values), QImageReader(path).read());
  EXPECT_EQ(values, nullptr);
  EXPECT_EQ(rawdata::PluginImagePath(Project(), path, raw_, &error_), path);
  const QStringList listed = rawdata::ListImages(Project(), config_);
  EXPECT_EQ(listed, (QStringList{"a.png", "b.png"}));

  raw_.png16 = true;
  raw_.scale = 0.01;
  raw_.offset = -5.0;
  raw_.unit = "m";
  raw_.nodata = 0.0;
  EXPECT_EQ(RawDataConfig::FromJson(raw_.ToJson()), raw_);
  EXPECT_NE(raw_, RawDataConfig());
  config_.SetRawDataConfig(raw_);
  EXPECT_EQ(rawdata::ListImages(Project(), config_), listed);
  EXPECT_TRUE(rawdata::IsRawFile(path, raw_));
  EXPECT_TRUE(rawdata::HeaderProblem(path, raw_).isEmpty());
  EXPECT_EQ(rawdata::ImageSize(path, raw_), QSize(4, 1));
  const QImage image = rawdata::LoadImage(path, raw_, &error_, &values);
  ASSERT_EQ(image.size(), QSize(4, 1)) << error_.toStdString();
  ASSERT_NE(values, nullptr);
  EXPECT_EQ(values->At(0, 0), 5.0f);
  EXPECT_EQ(values->At(1, 0), 10.0f);
  EXPECT_EQ(values->At(2, 0), 15.0f);
  EXPECT_TRUE(std::isnan(values->At(3, 0)));
  EXPECT_EQ(values->unit, "m");
  EXPECT_EQ(qGray(image.pixel(0, 0)), 0);
  EXPECT_EQ(qGray(image.pixel(2, 0)), 255);
  EXPECT_EQ(image.pixel(3, 0), rawdata::kNoDataColor);

  // Plugins get the same picture, rendered again after a change of the settings
  const auto rendered = [&]()
  { return QImage(rawdata::PluginImagePath(Project(), path, raw_, &error_)); };
  EXPECT_EQ(rendered().pixel(3, 0), rawdata::kNoDataColor);
  raw_.nodata.reset();
  EXPECT_NE(rendered().pixel(3, 0), rawdata::kNoDataColor);

  // 8-bit files are not affected
  EXPECT_FALSE(rawdata::IsRawFile(ImagePath("b.png"), raw_));
  EXPECT_FALSE(rawdata::LoadImage(ImagePath("b.png"), raw_, &error_, &values).isNull());
  EXPECT_EQ(values, nullptr);
}

// GDAL writes the NoData value of a 16-bit PNG as its transparent grey level.
TEST_F(RawDataTest, Png16TransparentValueIsNoData)
{
  raw_.png16 = true;
  pngfixture::Options options;
  options.width = 3;
  options.height = 1;
  options.before_pixels = pngfixture::Chunk("tRNS", QByteArray("\x03\xe7", 2));
  Write("images/a.png", pngfixture::Png(pngfixture::Samples({1, 999, 3}), options));
  std::shared_ptr<const PixelValues> values;
  ASSERT_FALSE(rawdata::LoadImage(ImagePath("a.png"), raw_, &error_, &values).isNull());
  EXPECT_EQ(values->At(0, 0), 1.0f);
  EXPECT_TRUE(std::isnan(values->At(1, 0)));

  raw_.nodata = 3.0;  // the value of the project replaces it
  ASSERT_FALSE(rawdata::LoadImage(ImagePath("a.png"), raw_, &error_, &values).isNull());
  EXPECT_EQ(values->At(1, 0), 999.0f);
  EXPECT_TRUE(std::isnan(values->At(2, 0)));
}

TEST_F(RawDataTest, Png16WithATemperatureFileStaysAPicture)
{
  raw_.png16 = true;
  config_.SetRawDataConfig(raw_);
  const QByteArray png = pngfixture::Grey16({1, 2, 3, 4, 5, 6}, 3, 2);
  Write("images/a.png", png);
  Write("images/a.txt", kFrame);
  Write("images/b.png", png);
  Write("images/c.png", png);
  ASSERT_TRUE(QDir(Project()).mkpath("thermal"));
  Write("thermal/b.txt", kFrame);
  EXPECT_EQ(rawdata::ListImages(Project(), config_), (QStringList{"a.png", "b.png", "c.png"}));
  for (const char* name : {"a.png", "b.png"})
  {
    std::shared_ptr<const PixelValues> values;
    EXPECT_FALSE(rawdata::IsRawFile(ImagePath(name), raw_)) << name;
    EXPECT_EQ(rawdata::LoadImage(ImagePath(name), raw_, &error_, &values),
              QImageReader(ImagePath(name)).read());
    EXPECT_EQ(values, nullptr) << name;
  }
  EXPECT_TRUE(rawdata::IsRawFile(ImagePath("c.png"), raw_));
}

// The label file images/a.txt is not a temperature file.
TEST_F(RawDataTest, Png16WithTheLabelsInTheImageFolder)
{
  SKIP_ON_WINDOWS("needs symbolic links");
  raw_.png16 = true;
  config_.SetRawDataConfig(raw_);
  Write("images/a.png", pngfixture::Grey16({1, 2}, 2, 1));
  Write("images/a.txt", "0 0.1 0.1 0.9 0.1 0.9 0.9\n");
  ASSERT_TRUE(QDir(Project()).rmdir("labels"));
  ASSERT_TRUE(QFile::link("images", Project() + "/labels"));
  EXPECT_EQ(rawdata::ListImages(Project(), config_), (QStringList{"a.png"}));
  EXPECT_TRUE(rawdata::IsRawFile(ImagePath("a.png"), raw_));

  ASSERT_TRUE(QDir(Project()).mkpath("thermal"));
  Write("thermal/a.txt", "2 1\n10 20\n");
  EXPECT_FALSE(rawdata::IsRawFile(ImagePath("a.png"), raw_));
}

// PNG in both extension lists: every file is listed once, whatever it contains.
TEST_F(RawDataTest, PngInBothExtensionLists)
{
  raw_.png16 = true;
  raw_.extensions = QStringList{"txt", "png"};
  config_.SetRawDataConfig(raw_);
  Write("images/a.png", pngfixture::Grey16({1, 2}, 2, 1));
  WriteImage("b.png");
  EXPECT_EQ(rawdata::ListImages(Project(), config_), (QStringList{"a.png", "b.png"}));
}

TEST_F(RawDataTest, UnreadablePng16IsReported)
{
  const QByteArray png = pngfixture::Grey16({1, 2, 3, 4, 5, 6}, 3, 2);
  Write("images/cut.png", png.left(50));
  pngfixture::Options options;
  options.width = 40000;
  options.height = 2;
  Write("images/wide.png", pngfixture::Png({}, options));
  raw_.png16 = true;
  for (const char* name : {"cut.png", "wide.png"})
  {
    error_.clear();
    EXPECT_TRUE(rawdata::LoadImage(ImagePath(name), raw_, &error_).isNull()) << name;
    EXPECT_FALSE(error_.isEmpty()) << name;
    EXPECT_TRUE(rawdata::IsRawFile(ImagePath(name), raw_)) << name;
    EXPECT_TRUE(rawdata::PluginImagePath(Project(), ImagePath(name), raw_, &error_).isEmpty());
  }
  EXPECT_TRUE(rawdata::HeaderProblem(ImagePath("wide.png"), raw_).contains("40000 x 2"));
  EXPECT_FALSE(rawdata::ImageSize(ImagePath("wide.png"), raw_).isValid());
}

// NumPy arrays follow the extension lists like a data file; their content is not looked at.
TEST_F(RawDataTest, ListsNpyFilesOnlyWhenAsked)
{
  Write("images/n.npy", npyfixture::Npy<float>({1, 2, 3, 4}, 2, 2));
  Write("images/features.NPY", npyfixture::Header(npyfixture::Dict("<f4", "(0, 8, 8)")));
  WriteImage("b.png");
  Write("images/b.npy", npyfixture::Npy<quint8>({0, 1}, 2, 1));  // the mask of b.png

  // A project that never changed the setting does not show the arrays it has in images/
  config_.SetRawDataConfig(RawDataConfig::FromJson({}));
  EXPECT_EQ(rawdata::ListImages(Project(), config_), (QStringList{"b.png"}));

  raw_.extensions.append("npy");
  config_.SetRawDataConfig(raw_);
  EXPECT_EQ(rawdata::ListImages(Project(), config_),
            (QStringList{"b.png", "features.NPY", "n.npy"}));
  EXPECT_TRUE(rawdata::HeaderProblem(ImagePath("n.npy"), raw_).isEmpty());
  EXPECT_TRUE(rawdata::HeaderProblem(ImagePath("features.NPY"), raw_).contains("(0, 8, 8)"));

  // As an image extension they are the same measurements
  config_.SetRawDataConfig(RawDataConfig());
  config_.SetImageExtensions({"npy"});
  EXPECT_EQ(rawdata::ListImages(Project(), config_),
            (QStringList{"b.npy", "features.NPY", "n.npy"}));
  EXPECT_TRUE(rawdata::IsRawFile(ImagePath("n.npy"), RawDataConfig()));
}

TEST_F(RawDataTest, NpyIsShownWithTheSettingsOfTheProject)
{
  const QString path = ImagePath("a.npy");
  std::shared_ptr<const PixelValues> pixels;
  Write("images/a.npy", npyfixture::Npy<double>({-300, -200, -100}, 3, 1));
  QImage image = rawdata::LoadImage(path, raw_, &error_, &pixels);
  ASSERT_EQ(image.size(), QSize(3, 1)) << error_.toStdString();
  EXPECT_EQ(image.format(), QImage::Format_Grayscale8);
  EXPECT_EQ(qGray(image.pixel(0, 0)), 0);
  EXPECT_NEAR(qGray(image.pixel(1, 0)), 127, 1);
  EXPECT_EQ(qGray(image.pixel(2, 0)), 255);
  EXPECT_EQ(rawdata::ImageSize(path, raw_), QSize(3, 1));
  ASSERT_NE(pixels, nullptr);
  EXPECT_EQ(pixels->At(1, 0), -200.0f);
  EXPECT_EQ(pixels->isoline_step, 20.0);

  // Scale, offset, unit, isoline step and range; NoData is a stored value, compared exactly
  Write("images/a.npy", npyfixture::Npy<qint32>({0, 200000000, 200000001}, 3, 1));
  raw_.scale = 1e-7;
  raw_.offset = 5.0;
  raw_.unit = "mm";
  raw_.nodata = 200000001.0;
  raw_.isoline_step = 0.25;
  raw_.auto_range = false;
  raw_.range_min = 5.0;
  raw_.range_max = 45.0;
  image = rawdata::LoadImage(path, raw_, &error_, &pixels);
  ASSERT_NE(pixels, nullptr) << error_.toStdString();
  EXPECT_EQ(pixels->At(0, 0), 5.0f);
  EXPECT_EQ(pixels->At(1, 0), 25.0f);
  EXPECT_TRUE(std::isnan(pixels->At(2, 0)));
  EXPECT_EQ(pixels->UnitSuffix(), " mm");
  EXPECT_EQ(pixels->isoline_step, 0.25);
  EXPECT_NEAR(qRed(image.pixel(1, 0)), 127, 1);
  EXPECT_EQ(image.pixel(2, 0), rawdata::kNoDataColor);

  // For plugins: made again after a setting changed
  const auto rendered = [&]()
  { return QImage(rawdata::PluginImagePath(Project(), path, raw_, &error_)); };
  EXPECT_EQ(rendered(), image);
  raw_.nodata.reset();
  EXPECT_NE(rendered().pixel(2, 0), rawdata::kNoDataColor);
  raw_.offset = 25.0;
  EXPECT_EQ(qGray(rendered().pixel(1, 0)), 255);
  EXPECT_EQ(QDir(Project() + "/images").entryList(QDir::Files), (QStringList{"a.npy"}));
}

TEST_F(RawDataTest, UnreadableNpyFilesAreReported)
{
  const QByteArray whole = npyfixture::Npy<float>({1, 2, 3, 4}, 2, 2);
  Write("images/cut.npy", whole.left(whole.size() - 1));
  Write("images/junk.npy", "not an array");
  constexpr float kNan = std::numeric_limits<float>::quiet_NaN();
  Write("images/nan.npy", npyfixture::Npy<float>({kNan, kNan}, 2, 1));
  std::shared_ptr<const PixelValues> pixels;
  for (const char* name : {"cut.npy", "junk.npy", "missing.npy"})
  {
    error_.clear();
    EXPECT_TRUE(rawdata::LoadImage(ImagePath(name), raw_, &error_, &pixels).isNull()) << name;
    EXPECT_FALSE(error_.isEmpty()) << name;
    EXPECT_EQ(rawdata::HeaderProblem(ImagePath(name), raw_), error_) << name;
    EXPECT_FALSE(rawdata::ImageSize(ImagePath(name), raw_).isValid()) << name;
    EXPECT_TRUE(rawdata::PluginImagePath(Project(), ImagePath(name), raw_, &error_).isEmpty());
  }
  EXPECT_TRUE(rawdata::LoadImage(ImagePath("nan.npy"), raw_, &error_, &pixels).isNull());
  EXPECT_TRUE(error_.contains("NoData")) << error_.toStdString();
  EXPECT_EQ(pixels, nullptr);
}
