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

#include "imagelistmodel.h"
#include "mainwindow.h"
#include "polygoncanvas.h"
#include "projectconfig.h"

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
