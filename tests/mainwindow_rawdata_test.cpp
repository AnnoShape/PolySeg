// Project with raw thermal TXT frames in images/ (PS-981): listing, rendering, labels, edge
// assist temperatures and files that cannot be read.
// main() lives in mainwindow_test.cpp (QSettings redirection).

#include <gtest/gtest.h>

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QMessageBox>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>

#include <memory>
#include <vector>

#include "imagelistmodel.h"
#include "mainwindow.h"
#include "polygoncanvas.h"
#include "projectconfig.h"
#include "rawdata.h"
#include "tifffixture.h"

namespace
{

class MainWindowRawDataTest : public ::testing::Test
{
 protected:
  void SetUp() override
  {
    ASSERT_TRUE(root_.isValid());
    dir_ = root_.path() + "/Raw";
    ASSERT_TRUE(QDir().mkpath(dir_ + "/images"));
    ASSERT_TRUE(QDir().mkpath(dir_ + "/labels"));
    WriteImages();

    ProjectConfig config;
    config.SetProjectName("Raw");
    config.AddClass("Leg", QColor(10, 20, 30));
    CropConfig crop;  // for imported images only
    crop.enabled = true;
    crop.x = 5;
    crop.y = 5;
    crop.width = 10;
    crop.height = 10;
    config.SetCropConfig(crop);
    Configure(&config);
    ASSERT_TRUE(config.SaveToFile(dir_ + "/Raw.polyseg"));
    QSettings settings("PolySeg", "PolySeg");
    settings.clear();
    settings.setValue("lastProject", dir_ + "/Raw.polyseg");
    settings.sync();

    QObject::connect(
        &timer_, &QTimer::timeout,
        [this]()
        {
          if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
          {
            boxes_ << box->text();
            box->done(QMessageBox::Ok);
          }
        });
    timer_.start(1);
    window_ = std::make_unique<MainWindow>();
    canvas_ = window_->findChild<PolygonCanvas*>();
    ASSERT_NE(canvas_, nullptr);
  }

  virtual void WriteImages()
  {
    QByteArray frame = "40 30\n";
    for (int y = 0; y < 30; ++y)
    {
      for (int x = 0; x < 40; ++x)
        frame += x < 20 ? "20.5 " : "35.25 ";
      frame += "\n";
    }
    Write("images/a_names.txt", "leg\nfoot\n");  // not a thermal frame
    Write("images/f1.txt", frame);
    Write("images/f2.txt", frame);
    Write("images/f3.txt", "40 30\n1 2 3\n");  // good header, values missing
  }

  virtual void Configure(ProjectConfig* /*config*/) {}

  void Write(const QString& relative, const QByteArray& bytes)
  {
    QFile file(dir_ + "/" + relative);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(bytes);
  }

  QString Shown() const { return QFileInfo(window_->CurrentImagePath()).fileName(); }

  QTemporaryDir root_;
  QString dir_;
  QTimer timer_;
  QStringList boxes_;
  std::unique_ptr<MainWindow> window_;
  PolygonCanvas* canvas_ = nullptr;
};

// Numeric TIFF files (uint16, NoData 0): left half 40000, right half 41000, first row NoData.
class MainWindowNumericTiffTest : public MainWindowRawDataTest
{
 protected:
  static constexpr int kWidth = 40;
  static constexpr int kHeight = 30;

  static QByteArray TiffBytes()
  {
    std::vector<quint16> values(static_cast<size_t>(kWidth) * kHeight);
    for (int y = 0; y < kHeight; ++y)
    {
      for (int x = 0; x < kWidth; ++x)
        values[static_cast<size_t>(y) * kWidth + x] =
            static_cast<quint16>(y == 0 ? 0 : (x < kWidth / 2 ? 40000 : 41000));
    }
    return tifffixture::Tiff(values, kWidth, kHeight, "0");
  }

  void WriteImages() override
  {
    Write("images/a.tif", TiffBytes());
    Write("images/b.tif", TiffBytes());
    Write("images/cut.tif", TiffBytes().left(300));
    Write("images/wide.tif", tifffixture::Tiff(std::vector<double>(4), 2, 2));
  }

  void Configure(ProjectConfig* config) override
  {
    config->SetImageExtensions({"png", "tif"});
    RawDataConfig raw;
    raw.scale = 0.01;
    raw.offset = -100.0;
    raw.unit = "K";
    config->SetRawDataConfig(raw);
  }
};

}  // namespace

TEST_F(MainWindowRawDataTest, FramesAreShownWithTheirTemperatures)
{
  EXPECT_EQ(window_->ImageList(), (QStringList{"a_names.txt", "f1.txt", "f2.txt", "f3.txt"}));
  EXPECT_EQ(Shown(), "f1.txt");  // the first one that can be read, without an error box
  EXPECT_TRUE(boxes_.isEmpty()) << boxes_.join("|").toStdString();
  EXPECT_EQ(canvas_->GetPixmap().size(), QSize(40, 30));

  EdgeAssist assist;
  assist.SetImage(canvas_->GetPixmap().toImage(), window_->CurrentImagePath(), std::nullopt);
  ASSERT_TRUE(assist.EnsureField());
  EXPECT_TRUE(assist.UsesTemperatureFile());
}

TEST_F(MainWindowRawDataTest, LabelsUseTheStemAndTheSourceStaysUnchanged)
{
  QFile source(dir_ + "/images/f1.txt");
  ASSERT_TRUE(source.open(QIODevice::ReadOnly));
  const QByteArray before = source.readAll();
  source.close();

  window_->Save();
  EXPECT_TRUE(QFile::exists(dir_ + "/labels/f1.txt"));
  ASSERT_TRUE(source.open(QIODevice::ReadOnly));
  EXPECT_EQ(source.readAll(), before);
  EXPECT_EQ(QDir(dir_ + "/images").entryList(QDir::Files).size(), 4);  // no PNG copy
}

TEST_F(MainWindowRawDataTest, UnreadableFilesAreMarkedAndSkipped)
{
  auto* model = window_->findChild<ImageListModel*>();
  ASSERT_NE(model, nullptr);
  EXPECT_EQ(model->StateAt(0), ImageState::kUnreadable);
  EXPECT_EQ(model->StateAt(3), ImageState::kUntouched);  // seen only when it is opened

  window_->NextImage();
  EXPECT_EQ(Shown(), "f2.txt");
  window_->NextImage();  // f3: the values are missing
  EXPECT_EQ(Shown(), "f2.txt");
  ASSERT_EQ(boxes_.size(), 1);
  EXPECT_TRUE(boxes_.first().contains("f3.txt")) << boxes_.first().toStdString();
  EXPECT_EQ(model->StateAt(3), ImageState::kUnreadable);

  window_->NextImage();  // past f3 and a_names
  EXPECT_EQ(Shown(), "f1.txt");
  window_->PreviousImage();
  EXPECT_EQ(Shown(), "f2.txt");
  window_->NextUnlabeledImage();
  EXPECT_EQ(Shown(), "f1.txt");
  EXPECT_EQ(boxes_.size(), 1);
}

TEST_F(MainWindowNumericTiffTest, ShownWithAUsefulRangeAndRefusedWithAReason)
{
  EXPECT_EQ(window_->ImageList(), (QStringList{"a.tif", "b.tif", "cut.tif", "wide.tif"}));
  EXPECT_EQ(Shown(), "a.tif");
  EXPECT_TRUE(boxes_.isEmpty()) << boxes_.join("|").toStdString();
  // The project crop is for imported pictures: the file is shown whole
  const QImage shown = canvas_->GetPixmap().toImage();
  ASSERT_EQ(shown.size(), QSize(kWidth, kHeight));
  EXPECT_EQ(shown.pixel(5, 0), rawdata::kNoDataColor);
  EXPECT_EQ(qGray(shown.pixel(5, 5)), 0);
  EXPECT_EQ(qGray(shown.pixel(35, 5)), 255);

  auto* model = window_->findChild<ImageListModel*>();
  ASSERT_NE(model, nullptr);
  EXPECT_EQ(model->StateAt(2), ImageState::kUnreadable);
  EXPECT_EQ(model->StateAt(3), ImageState::kUnreadable);
  EXPECT_EQ(QDir(dir_ + "/images").entryList(QDir::Files).size(), 4);  // no PNG copy
}

// The crop would load the file as a picture and write 8 or 16-bit grey levels back.
TEST_F(MainWindowNumericTiffTest, ImportKeepsTheFileAsItIs)
{
  const QString source = root_.path() + "/new.tif";
  Write("../new.tif", TiffBytes());
  for (int run = 0; run < 2; ++run)  // the second time it is recognised as already added
  {
    window_->AddImageFiles({source});
    QFile added(dir_ + "/images/new.tif");
    ASSERT_TRUE(added.open(QIODevice::ReadOnly));
    EXPECT_EQ(added.readAll(), TiffBytes());
  }
  EXPECT_EQ(window_->ImageList().size(), 5);
}
