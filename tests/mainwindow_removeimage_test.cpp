// Remove Image from Project (PS-909): the image and its annotation files move
// to <project>/.trash/<timestamp>/, the split assignment leaves the project
// file, and the image list and current index stay consistent.
// main() lives in mainwindow_test.cpp (QSettings redirection).

#include <gtest/gtest.h>

#include <QAbstractButton>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QMessageBox>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>

#include <memory>
#include <string>
#include <vector>

#include "mainwindow.h"
#include "projectconfig.h"

namespace
{

const QByteArray kLabel = "0 0.250000 0.250000 0.750000 0.250000 0.750000 0.750000\n";

bool WriteFile(const QString& path, const QByteArray& bytes)
{
  QFile file(path);
  return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

class MainWindowRemoveImageTest : public ::testing::Test
{
 protected:
  void SetUp() override
  {
    ASSERT_TRUE(root_.isValid());
    dir_ = root_.path() + "/Rm";
    ASSERT_TRUE(QDir().mkpath(dir_ + "/images"));
    ASSERT_TRUE(QDir().mkpath(dir_ + "/labels"));
    for (const char* name : {"a", "b", "c"})
    {
      QImage image(20, 10, QImage::Format_RGB32);
      image.fill(Qt::gray);
      ASSERT_TRUE(image.save(dir_ + "/images/" + name + ".png"));
      ASSERT_TRUE(WriteFile(dir_ + "/labels/" + name + ".txt", kLabel));
    }
    ASSERT_TRUE(WriteFile(dir_ + "/labels/b.meta", kLabel));

    ProjectConfig config;
    config.SetProjectName("Rm");
    config.AddClass("leg", QColor(10, 20, 30));
    config.GetSplitConfig().enabled = true;
    config.SetImageSplit("a.png", "train");
    config.SetImageSplit("b.png", "val");
    config.SetImageSplit("c.png", "test");
    ASSERT_TRUE(config.SaveToFile(ProjectFile()));

    QSettings settings("PolySeg", "PolySeg");
    settings.clear();
    settings.setValue("lastProject", ProjectFile());
    settings.sync();
    window_ = std::make_unique<MainWindow>();
    ASSERT_EQ(window_->ImageList(), (QStringList{"a.png", "b.png", "c.png"}));
    ASSERT_EQ(window_->CurrentImageIndex(), 0);
  }

  void TearDown() override { window_.reset(); }

  QString ProjectFile() const { return dir_ + "/Rm.polyseg"; }

  // Runs Remove Image from Project and answers its confirmation with `answer`;
  // every other box is recorded and closed.
  void Remove(QMessageBox::StandardButton answer)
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
                       texts_.push_back(box->text());
                       QAbstractButton* button = box->button(answer);
                       if (button != nullptr)
                         button->click();
                       else
                         box->done(QMessageBox::Ok);
                     });
    driver.start();
    window_->RemoveCurrentImageFromProject();
    driver.stop();
  }

  // Invariants of the image list after a removal.
  void ExpectConsistent(const QStringList& images, int index) const
  {
    EXPECT_EQ(window_->ImageList(), images);
    EXPECT_EQ(window_->CurrentImageIndex(), index);
    if (index >= 0)
      EXPECT_EQ(QFileInfo(window_->CurrentImagePath()).fileName(), images[index]);
    else
      EXPECT_TRUE(window_->CurrentImagePath().isEmpty());
    EXPECT_EQ(window_->Config().GetTotalImages(), images.size());
  }

  // The single trash folder created by a removal.
  QString TrashFolder() const
  {
    const QStringList entries = QDir(dir_ + "/.trash").entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    return entries.size() == 1 ? dir_ + "/.trash/" + entries.first() : QString();
  }

  QTemporaryDir root_;
  QString dir_;
  std::unique_ptr<MainWindow> window_;
  std::vector<std::string> boxes_;
  QStringList texts_;
};

}  // namespace

TEST_F(MainWindowRemoveImageTest, RemovingMiddleImageShowsTheNextOne)
{
  window_->LoadImageAtIndex(1);
  ASSERT_EQ(window_->CurrentImageIndex(), 1);

  Remove(QMessageBox::Yes);

  ASSERT_EQ(boxes_, std::vector<std::string>{"Remove Image from Project"});
  // The confirmation names the files and the split.
  EXPECT_TRUE(texts_[0].contains("images/b.png"));
  EXPECT_TRUE(texts_[0].contains("labels/b.txt"));
  EXPECT_TRUE(texts_[0].contains("labels/b.meta"));
  EXPECT_TRUE(texts_[0].contains("(val)"));

  ExpectConsistent({"a.png", "c.png"}, 1);
  EXPECT_FALSE(QFile::exists(dir_ + "/images/b.png"));
  EXPECT_FALSE(QFile::exists(dir_ + "/labels/b.txt"));
  EXPECT_FALSE(QFile::exists(dir_ + "/labels/b.meta"));
  const QString trash = TrashFolder();
  ASSERT_FALSE(trash.isEmpty());
  EXPECT_TRUE(QFile::exists(trash + "/images/b.png"));
  EXPECT_TRUE(QFile::exists(trash + "/labels/b.txt"));
  EXPECT_TRUE(QFile::exists(trash + "/labels/b.meta"));

  // The project file was saved without the split of b.png.
  ProjectConfig saved;
  ASSERT_TRUE(saved.LoadFromFile(ProjectFile()));
  EXPECT_FALSE(saved.GetImageSplits().contains("b.png"));
  EXPECT_EQ(saved.GetImageSplit("a.png"), "train");
  EXPECT_EQ(saved.GetImageSplit("c.png"), "test");
  EXPECT_EQ(saved.GetTotalImages(), 2);

  // Navigation goes on over the remaining images.
  window_->NextImage();
  ExpectConsistent({"a.png", "c.png"}, 0);
}

TEST_F(MainWindowRemoveImageTest, RemovingLastImageWrapsToTheFirst)
{
  window_->LoadImageAtIndex(2);
  Remove(QMessageBox::Yes);
  ExpectConsistent({"a.png", "b.png"}, 0);
  EXPECT_FALSE(QFile::exists(dir_ + "/images/c.png"));
}

TEST_F(MainWindowRemoveImageTest, DeclinedRemovalChangesNothing)
{
  Remove(QMessageBox::No);
  ASSERT_EQ(boxes_, std::vector<std::string>{"Remove Image from Project"});
  ExpectConsistent({"a.png", "b.png", "c.png"}, 0);
  EXPECT_TRUE(QFile::exists(dir_ + "/images/a.png"));
  EXPECT_TRUE(QFile::exists(dir_ + "/labels/a.txt"));
  EXPECT_FALSE(QFileInfo::exists(dir_ + "/.trash"));
  EXPECT_EQ(window_->Config().GetImageSplit("a.png"), "train");
}

TEST_F(MainWindowRemoveImageTest, RemovingEveryImageLeavesAnEmptyProject)
{
  Remove(QMessageBox::Yes);
  ExpectConsistent({"b.png", "c.png"}, 0);
  Remove(QMessageBox::Yes);
  ExpectConsistent({"c.png"}, 0);
  Remove(QMessageBox::Yes);
  ExpectConsistent({}, -1);
  EXPECT_EQ(QDir(dir_ + "/.trash").entryList(QDir::Dirs | QDir::NoDotAndDotDot).size(), 3);
  EXPECT_TRUE(QDir(dir_ + "/images").entryList(QDir::Files).isEmpty());
  EXPECT_TRUE(QDir(dir_ + "/labels").entryList(QDir::Files).isEmpty());

  // Nothing left to remove: a warning, no confirmation.
  boxes_.clear();
  Remove(QMessageBox::Yes);
  EXPECT_EQ(boxes_, std::vector<std::string>{"No Image"});
}
