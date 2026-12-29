// ModelDownloadManager: SHA-256 of local files and downloads from file:// URLs (no network).

#include "modeldownloadmanager.h"

#include <gtest/gtest.h>

#include <QFile>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

#include <optional>

namespace
{

// SHA-256 of "abc" (FIPS 180-2 test vector).
const char kAbcSha256[] = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";

class ModelDownloadManagerTest : public ::testing::Test
{
 protected:
  void SetUp() override
  {
    ASSERT_TRUE(dir_.isValid());
    source_ = WriteFile("source.bin", "abc");
    QObject::connect(&manager_, &ModelDownloadManager::downloadFinished,
                     [this](const QString& path) { finished_ = path; });
    QObject::connect(&manager_, &ModelDownloadManager::downloadError,
                     [this](const QString& error) { error_ = error; });
    QObject::connect(&manager_, &ModelDownloadManager::checksumVerified,
                     [this](bool valid, const QString&) { verified_ = valid; });
  }

  QString WriteFile(const QString& name, const QByteArray& content)
  {
    const QString path = dir_.filePath(name);
    QFile file(path);
    EXPECT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(content);
    return path;
  }

  ModelDownloadInfo Info(const QString& checksum) const
  {
    ModelDownloadInfo info;
    info.id = "model";
    info.name = "Model";
    info.download_url = QUrl::fromLocalFile(source_).toString();
    info.checksum_sha256 = checksum;
    return info;
  }

  bool WaitForResult()
  {
    return QTest::qWaitFor([this]() { return finished_ || error_; }, 10000);
  }

  QTemporaryDir dir_;
  QString source_;
  ModelDownloadManager manager_;
  std::optional<QString> finished_;
  std::optional<QString> error_;
  std::optional<bool> verified_;
};

}  // namespace

TEST_F(ModelDownloadManagerTest, ChecksumOfALocalFile)
{
  EXPECT_EQ(ModelDownloadManager::CalculateChecksum(source_), kAbcSha256);
  EXPECT_TRUE(ModelDownloadManager::VerifyChecksum(source_, QString(kAbcSha256).toUpper()));
  EXPECT_FALSE(ModelDownloadManager::VerifyChecksum(source_, QString(64, '0')));
  EXPECT_TRUE(ModelDownloadManager::CalculateChecksum(dir_.filePath("missing")).isEmpty());
  EXPECT_FALSE(ModelDownloadManager::VerifyChecksum(dir_.filePath("missing"), ""));

  // Larger than one read block.
  const QString big = WriteFile("big.bin", QByteArray(3 * 1024 * 1024 + 5, 'x'));
  EXPECT_EQ(ModelDownloadManager::CalculateChecksum(big).size(), 64);
}

TEST_F(ModelDownloadManagerTest, DownloadsAndVerifies)
{
  const QString destination = dir_.filePath("models/model.pkl");
  manager_.DownloadModelToPath(Info(kAbcSha256), destination);
  EXPECT_TRUE(manager_.IsDownloading());
  ASSERT_TRUE(WaitForResult());
  ASSERT_TRUE(finished_) << error_.value_or("").toStdString();
  EXPECT_EQ(*finished_, destination);
  EXPECT_EQ(verified_, true);
  EXPECT_TRUE(ModelDownloadManager::VerifyChecksum(destination, kAbcSha256));
  EXPECT_FALSE(QFile::exists(destination + ".part"));
  EXPECT_FALSE(manager_.IsDownloading());
}

TEST_F(ModelDownloadManagerTest, ChecksumMismatchKeepsNoFile)
{
  const QString destination = dir_.filePath("model.pkl");
  manager_.DownloadModelToPath(Info(QString(64, 'a')), destination);
  ASSERT_TRUE(WaitForResult());
  ASSERT_TRUE(error_);
  EXPECT_FALSE(finished_);
  EXPECT_TRUE(error_->contains("Checksum mismatch")) << error_->toStdString();
  EXPECT_EQ(verified_, false);
  EXPECT_FALSE(QFile::exists(destination));
  EXPECT_FALSE(QFile::exists(destination + ".part"));
}

TEST_F(ModelDownloadManagerTest, LargerThanExpectedDownloadIsAborted)
{
  const QString destination = dir_.filePath("model.pkl");
  ModelDownloadInfo info = Info(kAbcSha256);
  info.size_bytes = 2;  // "abc" has 3
  manager_.DownloadModelToPath(info, destination);
  ASSERT_TRUE(WaitForResult());
  ASSERT_TRUE(error_);
  EXPECT_FALSE(finished_);
  EXPECT_TRUE(error_->contains("larger than the expected 2 bytes")) << error_->toStdString();
  EXPECT_FALSE(QFile::exists(destination));
  EXPECT_FALSE(QFile::exists(destination + ".part"));

  // The exact size is accepted.
  error_.reset();
  info.size_bytes = 3;
  manager_.DownloadModelToPath(info, destination);
  ASSERT_TRUE(WaitForResult());
  EXPECT_TRUE(finished_) << error_.value_or("").toStdString();
}

TEST_F(ModelDownloadManagerTest, VerifiedExistingFileIsNotDownloadedAgain)
{
  const QString destination = WriteFile("model.pkl", "abc");
  ModelDownloadInfo info = Info(kAbcSha256);
  info.download_url = QUrl::fromLocalFile(dir_.filePath("does-not-exist")).toString();
  manager_.DownloadModelToPath(info, destination);
  ASSERT_TRUE(WaitForResult());
  ASSERT_TRUE(finished_) << error_.value_or("").toStdString();
  EXPECT_EQ(verified_, true);
}

TEST_F(ModelDownloadManagerTest, ChangedExistingFileIsReplaced)
{
  const QString destination = WriteFile("model.pkl", "corrupted");
  manager_.DownloadModelToPath(Info(kAbcSha256), destination);
  ASSERT_TRUE(WaitForResult());
  ASSERT_TRUE(finished_) << error_.value_or("").toStdString();
  EXPECT_TRUE(ModelDownloadManager::VerifyChecksum(destination, kAbcSha256));
}

TEST_F(ModelDownloadManagerTest, FailedDownloadReportsOneError)
{
  ModelDownloadInfo info = Info(kAbcSha256);
  info.download_url = QUrl::fromLocalFile(dir_.filePath("does-not-exist")).toString();
  int errors = 0;
  QObject::connect(&manager_, &ModelDownloadManager::downloadError, [&errors]() { ++errors; });
  manager_.DownloadModelToPath(info, dir_.filePath("model.pkl"));
  ASSERT_TRUE(WaitForResult());
  QTest::qWait(50);
  EXPECT_EQ(errors, 1);
  EXPECT_FALSE(QFile::exists(dir_.filePath("model.pkl.part")));
}

TEST_F(ModelDownloadManagerTest, RefusesDownloadsWithoutChecksum)
{
  manager_.DownloadModelToPath(Info(""), dir_.filePath("model.pkl"));
  ASSERT_TRUE(error_);
  EXPECT_FALSE(manager_.IsDownloading());
}

TEST_F(ModelDownloadManagerTest, CancelRemovesThePartialFile)
{
  const QString destination = dir_.filePath("model.pkl");
  manager_.DownloadModelToPath(Info(kAbcSha256), destination);
  manager_.CancelDownload();
  EXPECT_FALSE(manager_.IsDownloading());
  QTest::qWait(100);
  EXPECT_FALSE(finished_);
  EXPECT_FALSE(error_);
  EXPECT_FALSE(QFile::exists(destination));
  EXPECT_FALSE(QFile::exists(destination + ".part"));
}
