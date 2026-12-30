#include "imageremoval.h"

#include <gtest/gtest.h>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#include "labelstore.h"
#include "projectconfig.h"

namespace
{

const QDateTime kNow(QDate(2026, 12, 29), QTime(14, 5, 9, 42));
constexpr char kTrash[] = ".trash/20261229-140509-042";

class ImageRemovalTest : public ::testing::Test
{
 protected:
  void SetUp() override
  {
    ASSERT_TRUE(dir_.isValid());
    project_ = dir_.path();
    labels_.SetProjectDirectory(project_);
    WriteFile("images/a.png", "image a");
    WriteFile("images/b.01.png", "image b");
    WriteFile("labels/a.txt", "0 0.1 0.1 0.2 0.2 0.3 0.3\n");
    config_.GetSplitConfig().enabled = true;
    config_.SetImageSplit("a.png", "train");
    config_.SetImageSplit("b.01.png", "val");
  }

  void WriteFile(const QString& relative_path, const QByteArray& bytes)
  {
    const QString path = project_ + "/" + relative_path;
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write(bytes);
  }

  QByteArray ReadFile(const QString& relative_path) const
  {
    QFile f(project_ + "/" + relative_path);
    if (!f.open(QIODevice::ReadOnly))
      return {};
    return f.readAll();
  }

  bool Exists(const QString& relative_path) const
  {
    return QFileInfo::exists(project_ + "/" + relative_path);
  }

  QTemporaryDir dir_;
  QString project_;
  LabelStore labels_;
  ProjectConfig config_;
};

}  // namespace

TEST_F(ImageRemovalTest, RelatedFilesListsImageLabelFilesAndStatsCsv)
{
  WriteFile("labels/b.01.txt", "");
  WriteFile("labels/b.01.txt.bak", "x");
  WriteFile("labels/b.01.meta", "x");
  WriteFile("labels/b.01.stats.csv", "x");
  WriteFile("labels/b.01.temperature_stats.csv", "x");
  WriteFile("labels/b.01.value_stats.csv", "x");
  WriteFile("labels/b.02.stats.csv", "x");  // another image

  const QString p = project_ + "/";
  EXPECT_EQ(
      imageremoval::RelatedFiles(labels_, "b.01.png"),
      (QStringList{p + "images/b.01.png", p + "labels/b.01.txt", p + "labels/b.01.txt.bak",
                   p + "labels/b.01.meta", p + "labels/b.01.stats.csv",
                   p + "labels/b.01.temperature_stats.csv", p + "labels/b.01.value_stats.csv"}));
  EXPECT_EQ(imageremoval::RelatedFiles(labels_, "missing.png"), QStringList());
}

TEST_F(ImageRemovalTest, NewTrashDirectoryIsUnique)
{
  const QString first = imageremoval::NewTrashDirectory(project_, kNow);
  EXPECT_EQ(first, project_ + "/" + kTrash);
  ASSERT_TRUE(QDir().mkpath(first));
  EXPECT_EQ(imageremoval::NewTrashDirectory(project_, kNow), first + "-2");
  ASSERT_TRUE(QDir().mkpath(first + "-2"));
  EXPECT_EQ(imageremoval::NewTrashDirectory(project_, kNow), first + "-3");
}

TEST_F(ImageRemovalTest, MovesAllRelatedFilesAndDropsSplit)
{
  WriteFile("labels/a.meta", "meta a");
  WriteFile("labels/a.stats.csv", "csv a");

  const imageremoval::RemovalResult result =
      imageremoval::MoveImageToTrash(labels_, "a.png", kNow, &config_);

  ASSERT_TRUE(result.ok) << result.error.toStdString();
  EXPECT_EQ(result.trash_directory, project_ + "/" + kTrash);
  EXPECT_EQ(result.moved_files,
            (QStringList{"images/a.png", "labels/a.txt", "labels/a.meta", "labels/a.stats.csv"}));
  const QString trash = QString(kTrash) + "/";
  EXPECT_EQ(ReadFile(trash + "images/a.png"), "image a");
  EXPECT_EQ(ReadFile(trash + "labels/a.txt"), "0 0.1 0.1 0.2 0.2 0.3 0.3\n");
  EXPECT_EQ(ReadFile(trash + "labels/a.meta"), "meta a");
  EXPECT_EQ(ReadFile(trash + "labels/a.stats.csv"), "csv a");
  EXPECT_FALSE(Exists("images/a.png"));
  EXPECT_FALSE(Exists("labels/a.txt"));
  EXPECT_FALSE(Exists("labels/a.meta"));
  EXPECT_FALSE(Exists("labels/a.stats.csv"));

  EXPECT_EQ(config_.GetImageSplit("a.png"), "");
  EXPECT_EQ(config_.GetImageSplits().size(), 1);
  EXPECT_EQ(config_.GetImageSplit("b.01.png"), "val");
  EXPECT_TRUE(Exists("images/b.01.png"));
}

TEST_F(ImageRemovalTest, ImageWithoutLabelsAndSplitIsMoved)
{
  config_.ClearImageSplits();
  const imageremoval::RemovalResult result =
      imageremoval::MoveImageToTrash(labels_, project_ + "/images/b.01.png", kNow, &config_);
  ASSERT_TRUE(result.ok) << result.error.toStdString();
  EXPECT_EQ(result.moved_files, QStringList{"images/b.01.png"});
  EXPECT_FALSE(Exists("images/b.01.png"));
  EXPECT_TRUE(Exists(QString(kTrash) + "/images/b.01.png"));
}

TEST_F(ImageRemovalTest, MissingImageIsAnErrorEvenWithLabels)
{
  WriteFile("labels/gone.txt", "x");
  const imageremoval::RemovalResult result =
      imageremoval::MoveImageToTrash(labels_, "gone.png", kNow, &config_);
  EXPECT_FALSE(result.ok);
  EXPECT_FALSE(result.error.isEmpty());
  EXPECT_TRUE(Exists("labels/gone.txt"));
  EXPECT_FALSE(Exists(".trash"));
}

TEST_F(ImageRemovalTest, FailedMoveRestoresMovedFilesAndKeepsSplit)
{
  WriteFile("labels/a.meta", "meta a");
  // The image and the label move, the .meta does not.
  const imageremoval::FileMover fail_on_meta =
      [](const QString& source, const QString& target, QString* error)
  {
    if (source.endsWith(".meta"))
    {
      *error = "refused by test";
      return false;
    }
    return QFile::rename(source, target);
  };

  const imageremoval::RemovalResult result =
      imageremoval::MoveImageToTrash(labels_, "a.png", kNow, &config_, fail_on_meta);

  EXPECT_FALSE(result.ok);
  EXPECT_TRUE(result.error.contains("labels/a.meta")) << result.error.toStdString();
  EXPECT_TRUE(result.error.contains("refused by test"));
  EXPECT_TRUE(result.trash_directory.isEmpty());
  EXPECT_TRUE(result.moved_files.isEmpty());
  EXPECT_EQ(ReadFile("images/a.png"), "image a");
  EXPECT_EQ(ReadFile("labels/a.txt"), "0 0.1 0.1 0.2 0.2 0.3 0.3\n");
  EXPECT_EQ(ReadFile("labels/a.meta"), "meta a");
  EXPECT_FALSE(Exists(kTrash));
  EXPECT_EQ(config_.GetImageSplit("a.png"), "train");
}

TEST_F(ImageRemovalTest, UncreatableTrashMovesNothing)
{
  WriteFile(".trash", "a file where the trash folder belongs");
  const imageremoval::RemovalResult result =
      imageremoval::MoveImageToTrash(labels_, "a.png", kNow, &config_);
  EXPECT_FALSE(result.ok);
  EXPECT_TRUE(result.error.startsWith("Cannot create")) << result.error.toStdString();
  EXPECT_TRUE(Exists("images/a.png"));
  EXPECT_TRUE(Exists("labels/a.txt"));
  EXPECT_EQ(config_.GetImageSplit("a.png"), "train");
}

TEST(ImageRemovalIndexTest, IndexAfterRemoval)
{
  // Three images, the middle one removed: the next one moved into its place.
  EXPECT_EQ(imageremoval::IndexAfterRemoval(1, 2), 1);
  EXPECT_EQ(imageremoval::IndexAfterRemoval(0, 2), 0);
  // The last one removed: wrap to the first.
  EXPECT_EQ(imageremoval::IndexAfterRemoval(2, 2), 0);
  // The only image removed.
  EXPECT_EQ(imageremoval::IndexAfterRemoval(0, 0), -1);
  // No image was shown.
  EXPECT_EQ(imageremoval::IndexAfterRemoval(-1, 3), 0);
}

TEST_F(ImageRemovalTest, LabelFilesSharedWithAnotherImageStay)
{
  // a.jpg maps to labels/a.txt too (label stem collision): its annotations stay.
  WriteFile("images/a.jpg", "image a jpg");
  WriteFile("labels/a.meta", "meta a");

  EXPECT_EQ(imageremoval::RelatedFiles(labels_, "a.png"), QStringList{project_ + "/images/a.png"});
  const imageremoval::RemovalResult result =
      imageremoval::MoveImageToTrash(labels_, "a.png", kNow, &config_);

  ASSERT_TRUE(result.ok) << result.error.toStdString();
  EXPECT_EQ(result.moved_files, QStringList{"images/a.png"});
  EXPECT_FALSE(Exists("images/a.png"));
  EXPECT_TRUE(Exists("images/a.jpg"));
  EXPECT_EQ(ReadFile("labels/a.txt"), "0 0.1 0.1 0.2 0.2 0.3 0.3\n");
  EXPECT_EQ(ReadFile("labels/a.meta"), "meta a");
}
