#include <gtest/gtest.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QTemporaryDir>

#include "atomicfile.h"

namespace
{

// Arbitrary binary content, including a NUL byte and both line ending styles.
const QByteArray kOldContent("0 0.100000 0.200000 0.300000 0.400000\n\0tail\r\n", 46);
const QByteArray kNewContent("1 0.500000 0.500000 0.600000 0.600000 0.700000 0.500000\n");

class AtomicFileTest : public ::testing::Test
{
 protected:
  void SetUp() override
  {
    ASSERT_TRUE(dir_.isValid());
    path_ = dir_.filePath("labels.txt");
  }

  void WritePlain(const QByteArray& bytes)
  {
    QFile f(path_);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    ASSERT_EQ(f.write(bytes), bytes.size());
  }

  QByteArray ReadBack() const
  {
    QFile f(path_);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return f.readAll();
  }

  // Files left in the directory; a failed write must not leave temporaries behind.
  QStringList DirectoryEntries() const
  {
    return QDir(dir_.path()).entryList(QDir::Files | QDir::Hidden | QDir::System);
  }

  QTemporaryDir dir_;
  QString path_;
};

}  // namespace

TEST_F(AtomicFileTest, WritesNewFileByteForByte)
{
  QString error;
  ASSERT_TRUE(atomicfile::WriteFile(path_, kNewContent, atomicfile::Mode::kText, &error))
      << error.toStdString();
  EXPECT_EQ(ReadBack(), kNewContent);
  EXPECT_TRUE(error.isEmpty());
}

TEST_F(AtomicFileTest, ReplacesExistingFile)
{
  WritePlain(kOldContent);
  ASSERT_TRUE(atomicfile::WriteFile(path_, kNewContent, atomicfile::Mode::kBinary));
  EXPECT_EQ(ReadBack(), kNewContent);
  EXPECT_EQ(DirectoryEntries(), QStringList{"labels.txt"});
}

TEST_F(AtomicFileTest, WriterStreamsIntoDevice)
{
  const bool ok = atomicfile::WriteFile(
      path_,
      [](QIODevice& device)
      {
        device.write("1 0.5");
        device.write(" 0.5\n");
        return true;
      },
      atomicfile::Mode::kText);
  ASSERT_TRUE(ok);
  EXPECT_EQ(ReadBack(), QByteArray("1 0.5 0.5\n"));
}

TEST_F(AtomicFileTest, AbortedWriterKeepsPreviousContentByteForByte)
{
  WritePlain(kOldContent);

  QString error;
  const bool ok = atomicfile::WriteFile(
      path_,
      [](QIODevice& device)
      {
        // Half of the new content is already written when the writer gives up.
        device.write(kNewContent.left(kNewContent.size() / 2));
        return false;
      },
      atomicfile::Mode::kText, &error);

  EXPECT_FALSE(ok);
  EXPECT_TRUE(error.contains(path_)) << error.toStdString();
  EXPECT_EQ(ReadBack(), kOldContent);
  EXPECT_EQ(DirectoryEntries(), QStringList{"labels.txt"});
}

TEST_F(AtomicFileTest, CancelWritingInsideWriterKeepsPreviousContent)
{
  WritePlain(kOldContent);

  // The writer reports success, but the save was cancelled on the device
  // (what QSaveFile does by itself after a write error): commit must fail.
  const bool ok = atomicfile::WriteFile(
      path_,
      [](QIODevice& device)
      {
        device.write(kNewContent);
        auto* save_file = qobject_cast<QSaveFile*>(&device);
        if (save_file != nullptr) save_file->cancelWriting();
        return true;
      },
      atomicfile::Mode::kBinary);

  EXPECT_FALSE(ok);
  EXPECT_EQ(ReadBack(), kOldContent);
  EXPECT_EQ(DirectoryEntries(), QStringList{"labels.txt"});
}

TEST_F(AtomicFileTest, AbortedWriteOfNewFileCreatesNothing)
{
  const bool ok = atomicfile::WriteFile(
      path_,
      [](QIODevice& device)
      {
        device.write(kNewContent);
        return false;
      },
      atomicfile::Mode::kText);

  EXPECT_FALSE(ok);
  EXPECT_FALSE(QFile::exists(path_));
  EXPECT_TRUE(DirectoryEntries().isEmpty());
}

TEST_F(AtomicFileTest, MissingDirectoryFailsWithError)
{
  const QString path = dir_.filePath("missing/labels.txt");
  QString error;
  EXPECT_FALSE(atomicfile::WriteFile(path, kNewContent, atomicfile::Mode::kText, &error));
  EXPECT_TRUE(error.contains(path)) << error.toStdString();
  EXPECT_FALSE(QFile::exists(path));
}

// Works as root too (unlike read-only directories): QSaveFile cannot replace a
// directory, so the write fails and the directory is left as it was.
TEST_F(AtomicFileTest, TargetThatIsADirectoryFailsWithError)
{
  ASSERT_TRUE(QDir().mkpath(path_));
  QString error;
  EXPECT_FALSE(atomicfile::WriteFile(path_, kNewContent, atomicfile::Mode::kText, &error));
  EXPECT_TRUE(error.contains(path_)) << error.toStdString();
  EXPECT_TRUE(QFileInfo(path_).isDir());
  EXPECT_TRUE(DirectoryEntries().isEmpty());
}
