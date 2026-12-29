// MainWindow and files changed by other programs (PS-982): a label file or a
// project file rewritten on disk after PolySeg loaded it is never overwritten
// silently; the user reloads or keeps their version, and the other version is
// kept in a .bak file. Runs offscreen; message boxes are answered by a timer.
// main() lives in mainwindow_test.cpp.

#include <gtest/gtest.h>

#include <QAbstractButton>
#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QMessageBox>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QTimer>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "mainwindow.h"
#include "polygoncanvas.h"

namespace
{

// Not in the serializer's format (6 decimals): a rewrite by PolySeg changes these bytes.
const QByteArray kLabel = "0 0.25 0.25 0.75 0.25 0.75 0.75\n";
const QByteArray kOtherLabel = "0 0.1 0.1 0.9 0.1 0.9 0.9\n";
const QVector<QPointF> kTriangle = {{0.2, 0.2}, {0.4, 0.2}, {0.4, 0.4}};

QByteArray ReadFile(const QString& path)
{
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly))
    return {};
  return file.readAll();
}

bool WriteFile(const QString& path, const QByteArray& data)
{
  QFile file(path);
  return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

int LineCount(const QByteArray& text)
{
  return static_cast<int>(text.count('\n'));
}

}  // namespace

class MainWindowExternalChangeTest : public ::testing::Test
{
 protected:
  void SetUp() override
  {
    ASSERT_TRUE(root_.isValid());
    dir_ = root_.path() + "/Ext";
    ASSERT_TRUE(QDir().mkpath(dir_ + "/images"));
    ASSERT_TRUE(QDir().mkpath(dir_ + "/labels"));
    QImage image(20, 10, QImage::Format_RGB32);
    image.fill(Qt::gray);
    ASSERT_TRUE(image.save(dir_ + "/images/a.png"));

    ProjectConfig config;
    config.SetProjectName("Ext");
    config.AddClass("leg", QColor(10, 20, 30));
    ASSERT_TRUE(config.SaveToFile(ProjectFile()));
  }

  void TearDown() override { window_.reset(); }

  void OpenWindow()
  {
    QSettings settings("PolySeg", "PolySeg");
    settings.clear();
    settings.setValue("lastProject", ProjectFile());
    settings.sync();
    window_ = std::make_unique<MainWindow>();
    canvas_ = window_->findChild<PolygonCanvas*>();
    ASSERT_NE(canvas_, nullptr);
    ASSERT_FALSE(window_->CurrentImagePath().isEmpty());
  }

  // Runs `action`; every message box is recorded and answered with the button
  // labelled `answer` (any other box is closed). Queued work (a reload) runs too.
  void Run(const std::function<void()>& action, const QString& answer)
  {
    QTimer driver;
    driver.setInterval(10);
    QObject::connect(&driver, &QTimer::timeout,
                     [&]()
                     {
                       auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                       if (box == nullptr)
                         return;
                       boxes_.push_back(box->windowTitle().toStdString());
                       for (QAbstractButton* button : box->buttons())
                       {
                         if (button->text() == answer)
                         {
                           button->click();
                           return;
                         }
                       }
                       box->done(0);
                     });
    driver.start();
    action();
    QApplication::processEvents();
    driver.stop();
  }

  void AddPolygon(const QString& answer = {})
  {
    Run([this]() { ASSERT_TRUE(canvas_->AddPolygonFromNormalized(kTriangle, 0)); }, answer);
  }

  QString ProjectFile() const { return dir_ + "/Ext.polyseg"; }
  QString LabelPath() const { return dir_ + "/labels/a.txt"; }
  QString BackupPath() const { return LabelPath() + ".bak"; }

  QTemporaryDir root_;
  QString dir_;
  std::unique_ptr<MainWindow> window_;
  PolygonCanvas* canvas_ = nullptr;
  std::vector<std::string> boxes_;
};

TEST_F(MainWindowExternalChangeTest, OwnWritesAreNotExternalChanges)
{
  ASSERT_TRUE(WriteFile(LabelPath(), kLabel));
  OpenWindow();

  AddPolygon();
  AddPolygon();

  EXPECT_TRUE(boxes_.empty());
  EXPECT_EQ(LineCount(ReadFile(LabelPath())), 3);
  EXPECT_FALSE(QFile::exists(BackupPath()));
}

TEST_F(MainWindowExternalChangeTest, NewTimestampWithSameContentIsNoChange)
{
  ASSERT_TRUE(WriteFile(LabelPath(), kLabel));
  OpenWindow();
  {
    QFile file(LabelPath());
    ASSERT_TRUE(file.open(QIODevice::ReadWrite));
    ASSERT_TRUE(file.setFileTime(QDateTime(QDate(2001, 2, 3), QTime(4, 5, 6), QTimeZone::UTC),
                                 QFileDevice::FileModificationTime));
  }

  AddPolygon();

  EXPECT_TRUE(boxes_.empty());
  EXPECT_EQ(LineCount(ReadFile(LabelPath())), 2);
}

TEST_F(MainWindowExternalChangeTest, ReloadKeepsDiskVersionAndBacksUpMine)
{
  ASSERT_TRUE(WriteFile(LabelPath(), kLabel));
  OpenWindow();
  ASSERT_TRUE(WriteFile(LabelPath(), kOtherLabel));

  AddPolygon("Reload from Disk");

  EXPECT_EQ(boxes_, std::vector<std::string>{"Label File Changed"});
  EXPECT_EQ(ReadFile(LabelPath()), kOtherLabel);
  // Mine: the loaded polygon plus the new one.
  EXPECT_EQ(LineCount(ReadFile(BackupPath())), 2);
  EXPECT_EQ(canvas_->GetAnnotationCount(), 1);

  // The reloaded file is the new baseline: the next edit saves without asking.
  AddPolygon();
  EXPECT_EQ(boxes_.size(), 1u);
  EXPECT_EQ(LineCount(ReadFile(LabelPath())), 2);
}

TEST_F(MainWindowExternalChangeTest, KeepMineBacksUpDiskVersion)
{
  ASSERT_TRUE(WriteFile(LabelPath(), kLabel));
  OpenWindow();
  ASSERT_TRUE(WriteFile(LabelPath(), kOtherLabel));

  AddPolygon("Keep Mine");

  EXPECT_EQ(boxes_, std::vector<std::string>{"Label File Changed"});
  EXPECT_EQ(ReadFile(BackupPath()), kOtherLabel);
  EXPECT_EQ(LineCount(ReadFile(LabelPath())), 2);
  EXPECT_EQ(canvas_->GetAnnotationCount(), 2);

  AddPolygon();
  EXPECT_EQ(boxes_.size(), 1u);
  EXPECT_EQ(LineCount(ReadFile(LabelPath())), 3);
}

TEST_F(MainWindowExternalChangeTest, LabelCreatedOnDiskForUntouchedImageIsDetected)
{
  OpenWindow();
  ASSERT_TRUE(WriteFile(LabelPath(), kOtherLabel));

  AddPolygon("Reload from Disk");

  EXPECT_EQ(boxes_, std::vector<std::string>{"Label File Changed"});
  EXPECT_EQ(ReadFile(LabelPath()), kOtherLabel);
  EXPECT_EQ(LineCount(ReadFile(BackupPath())), 1);
  EXPECT_EQ(canvas_->GetAnnotationCount(), 1);
}

TEST_F(MainWindowExternalChangeTest, LabelRemovedOnDiskIsDetected)
{
  ASSERT_TRUE(WriteFile(LabelPath(), kLabel));
  OpenWindow();
  ASSERT_TRUE(QFile::remove(LabelPath()));

  AddPolygon("Keep Mine");

  EXPECT_EQ(boxes_, std::vector<std::string>{"Label File Changed"});
  EXPECT_FALSE(QFile::exists(BackupPath()));
  EXPECT_EQ(LineCount(ReadFile(LabelPath())), 2);
}

TEST_F(MainWindowExternalChangeTest, ExplicitSaveAsksToo)
{
  ASSERT_TRUE(WriteFile(LabelPath(), kLabel));
  OpenWindow();
  ASSERT_TRUE(WriteFile(LabelPath(), kOtherLabel));

  Run([this]() { window_->Save(); }, "Reload from Disk");

  ASSERT_FALSE(boxes_.empty());
  EXPECT_EQ(boxes_.front(), "Label File Changed");
  EXPECT_EQ(ReadFile(LabelPath()), kOtherLabel);
  EXPECT_EQ(LineCount(ReadFile(BackupPath())), 1);
}

TEST_F(MainWindowExternalChangeTest, ChangedProjectFileIsNotOverwrittenOnCancel)
{
  OpenWindow();
  const QByteArray external = ReadFile(ProjectFile()).replace("\"Ext\"", "\"Renamed\"");
  ASSERT_TRUE(WriteFile(ProjectFile(), external));

  Run([this]() { window_->SaveProject(); }, "Cancel");

  ASSERT_FALSE(boxes_.empty());
  EXPECT_EQ(boxes_.front(), "Project File Changed");
  EXPECT_EQ(ReadFile(ProjectFile()), external);
  EXPECT_FALSE(QFile::exists(ProjectFile() + ".bak"));
}

TEST_F(MainWindowExternalChangeTest, OverwriteOfChangedProjectFileKeepsBackup)
{
  OpenWindow();
  const QByteArray external = ReadFile(ProjectFile()).replace("\"Ext\"", "\"Renamed\"");
  ASSERT_TRUE(WriteFile(ProjectFile(), external));

  Run([this]() { window_->SaveProject(); }, "Overwrite");

  ASSERT_FALSE(boxes_.empty());
  EXPECT_EQ(boxes_.front(), "Project File Changed");
  EXPECT_EQ(ReadFile(ProjectFile() + ".bak"), external);
  EXPECT_TRUE(ReadFile(ProjectFile()).contains("\"Ext\""));

  // Its own write is the new baseline.
  boxes_.clear();
  Run([this]() { window_->SaveProject(); }, "Overwrite");
  for (const std::string& title : boxes_)
    EXPECT_NE(title, "Project File Changed");
  EXPECT_FALSE(QFile::exists(ProjectFile() + ".bak.1"));
}

TEST_F(MainWindowExternalChangeTest, RemovedProjectFileIsWrittenWithoutAsking)
{
  OpenWindow();
  ASSERT_TRUE(QFile::remove(ProjectFile()));

  Run([this]() { window_->SaveProject(); }, "Overwrite");

  for (const std::string& title : boxes_)
    EXPECT_NE(title, "Project File Changed");
  EXPECT_TRUE(QFile::exists(ProjectFile()));
  EXPECT_FALSE(QFile::exists(ProjectFile() + ".bak"));
}
