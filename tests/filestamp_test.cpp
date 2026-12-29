// FileStamp and NextBackupPath (PS-982): detection of files changed by another
// program between the editor's load and its next write.

#include "filestamp.h"

#include <gtest/gtest.h>

#include <QDateTime>
#include <QFile>
#include <QTemporaryDir>
#include <QTimeZone>

namespace
{

class FileStampTest : public ::testing::Test
{
 protected:
  void SetUp() override
  {
    ASSERT_TRUE(dir_.isValid());
    path_ = dir_.filePath("a.txt");
  }

  static void Write(const QString& path, const QByteArray& bytes)
  {
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    ASSERT_EQ(file.write(bytes), bytes.size());
  }

  static void SetModified(const QString& path, const QDateTime& time)
  {
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::ReadWrite));
    ASSERT_TRUE(file.setFileTime(time, QFileDevice::FileModificationTime));
  }

  QTemporaryDir dir_;
  QString path_;
};

const QDateTime kTime(QDate(2026, 1, 2), QTime(3, 4, 5), QTimeZone::UTC);

TEST_F(FileStampTest, MissingFileEqualsDefaultStamp)
{
  const FileStamp stamp = FileStamp::Capture(path_);
  EXPECT_FALSE(stamp.Exists());
  EXPECT_TRUE(stamp.Hash().isEmpty());
  EXPECT_TRUE(stamp.SameContentAs(FileStamp()));
}

TEST_F(FileStampTest, DirectoryCountsAsMissing)
{
  EXPECT_FALSE(FileStamp::Capture(dir_.path()).Exists());
}

TEST_F(FileStampTest, CapturesSizeTimeAndHash)
{
  Write(path_, "0 0.1 0.2\n");
  SetModified(path_, kTime);
  const FileStamp stamp = FileStamp::Capture(path_);
  EXPECT_TRUE(stamp.Exists());
  EXPECT_EQ(stamp.Size(), 10);
  EXPECT_EQ(stamp.Modified(), kTime);
  EXPECT_EQ(stamp.Hash().size(), 32);
}

TEST_F(FileStampTest, UnchangedFileIsSameContent)
{
  Write(path_, "0 0.1 0.2\n");
  EXPECT_TRUE(FileStamp::Capture(path_).SameContentAs(FileStamp::Capture(path_)));
}

TEST_F(FileStampTest, CreatedFileIsAChange)
{
  const FileStamp before = FileStamp::Capture(path_);
  Write(path_, "");
  EXPECT_FALSE(before.SameContentAs(FileStamp::Capture(path_)));
  EXPECT_FALSE(FileStamp::Capture(path_).SameContentAs(before));
}

TEST_F(FileStampTest, RemovedFileIsAChange)
{
  Write(path_, "0 0.1 0.2\n");
  const FileStamp before = FileStamp::Capture(path_);
  ASSERT_TRUE(QFile::remove(path_));
  EXPECT_FALSE(before.SameContentAs(FileStamp::Capture(path_)));
}

TEST_F(FileStampTest, SizeChangeIsAChange)
{
  Write(path_, "0 0.1 0.2\n");
  const FileStamp before = FileStamp::Capture(path_);
  Write(path_, "0 0.1 0.2\n1 0.3 0.4\n");
  EXPECT_FALSE(before.SameContentAs(FileStamp::Capture(path_)));
}

TEST_F(FileStampTest, SameSizeAndTimeWithOtherContentIsAChange)
{
  // A rewrite within the file system's time resolution: only the hash tells.
  Write(path_, "0 0.1 0.2\n");
  SetModified(path_, kTime);
  const FileStamp before = FileStamp::Capture(path_);
  Write(path_, "1 0.1 0.2\n");
  SetModified(path_, kTime);
  const FileStamp after = FileStamp::Capture(path_);
  ASSERT_EQ(after.Size(), before.Size());
  ASSERT_EQ(after.Modified(), before.Modified());
  EXPECT_FALSE(before.SameContentAs(after));
}

TEST_F(FileStampTest, NewTimeWithSameContentIsNoChange)
{
  // `touch`, or a checkout that writes the same bytes.
  Write(path_, "0 0.1 0.2\n");
  SetModified(path_, kTime);
  const FileStamp before = FileStamp::Capture(path_);
  SetModified(path_, kTime.addSecs(60));
  const FileStamp after = FileStamp::Capture(path_);
  ASSERT_NE(after.Modified(), before.Modified());
  EXPECT_TRUE(before.SameContentAs(after));
}

TEST(NextBackupPathTest, NeverPicksAnExistingBackup)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = dir.filePath("p.polyseg");
  EXPECT_EQ(NextBackupPath(path), path + ".bak");
  QFile first(path + ".bak");
  ASSERT_TRUE(first.open(QIODevice::WriteOnly));
  EXPECT_EQ(NextBackupPath(path), path + ".bak.1");
  QFile second(path + ".bak.1");
  ASSERT_TRUE(second.open(QIODevice::WriteOnly));
  EXPECT_EQ(NextBackupPath(path), path + ".bak.2");
}

}  // namespace
