#include "modeldownloadmanager.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QtConcurrent/QtConcurrentRun>

namespace
{
constexpr qint64 kChecksumBufferSize = 1 << 20;  // Read files for hashing in 1 MB blocks
}

ModelDownloadManager::ModelDownloadManager(QObject* parent)
    : QObject(parent), network_manager_(new QNetworkAccessManager(this))
{
}

ModelDownloadManager::~ModelDownloadManager()
{
  Cleanup();
}

void ModelDownloadManager::DownloadModelToPath(const ModelDownloadInfo& info,
                                               const QString& destination)
{
  if (IsDownloading())
  {
    emit downloadError(tr("Another download is in progress"));
    return;
  }
  if (info.checksum_sha256.isEmpty())
  {
    emit downloadError(tr("No SHA-256 checksum for %1; it cannot be verified").arg(info.name));
    return;
  }
  current_download_ = info;
  current_destination_ = destination;
  if (!QDir().mkpath(QFileInfo(destination).absolutePath()))
  {
    emit downloadError(tr("Cannot create the folder of %1").arg(destination));
    return;
  }

  if (!QFile::exists(destination))
  {
    StartDownload();
    return;
  }

  // Hashing a large file takes a while: keep the UI responsive.
  emit statusMessage(tr("File exists, verifying checksum..."));
  existing_check_ = new QFutureWatcher<QString>(this);
  connect(existing_check_, &QFutureWatcher<QString>::finished, this,
          &ModelDownloadManager::OnExistingFileChecked);
  existing_check_->setFuture(QtConcurrent::run(&CalculateChecksum, destination));
}

void ModelDownloadManager::OnExistingFileChecked()
{
  const QString actual = existing_check_->result();
  existing_check_->deleteLater();
  existing_check_ = nullptr;
  if (actual.compare(current_download_.checksum_sha256, Qt::CaseInsensitive) == 0)
  {
    emit checksumVerified(true, current_destination_);
    emit statusMessage(tr("File verified"));
    emit downloadFinished(current_destination_);
    return;
  }
  emit statusMessage(tr("Existing file differs, downloading again..."));
  StartDownload();
}

void ModelDownloadManager::StartDownload()
{
  const QUrl url(current_download_.download_url);
  if (!url.isValid() || url.isEmpty())
  {
    emit downloadError(tr("Invalid download URL: %1").arg(current_download_.download_url));
    return;
  }

  output_file_ = new QFile(current_destination_ + ".part", this);
  if (!output_file_->open(QIODevice::WriteOnly))
  {
    Fail(tr("Cannot create %1: %2").arg(output_file_->fileName(), output_file_->errorString()));
    return;
  }
  hash_.reset();
  emit statusMessage(tr("Downloading %1").arg(current_download_.name));

  QNetworkRequest request(url);
  request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                       QNetworkRequest::NoLessSafeRedirectPolicy);
  current_reply_ = network_manager_->get(request);
  // Errors (including SSL) end in finished with reply->error() set: reported once there.
  connect(current_reply_, &QNetworkReply::downloadProgress, this,
          &ModelDownloadManager::downloadProgress);
  connect(current_reply_, &QNetworkReply::readyRead, this, &ModelDownloadManager::OnReadyRead);
  connect(current_reply_, &QNetworkReply::finished, this, &ModelDownloadManager::OnReplyFinished);
}

void ModelDownloadManager::OnReadyRead()
{
  const QByteArray data = current_reply_->readAll();
  const qint64 expected_size = current_download_.size_bytes;
  if (expected_size > 0 && output_file_->pos() + data.size() > expected_size)
  {
    // Not the expected file (or an endless response): stop before filling the disk.
    Fail(tr("The download is larger than the expected %1 bytes").arg(expected_size));
    return;
  }
  hash_.addData(data);
  if (output_file_->write(data) != data.size())
  {
    Fail(tr("Cannot write %1: %2").arg(output_file_->fileName(), output_file_->errorString()));
  }
}

void ModelDownloadManager::OnReplyFinished()
{
  if (current_reply_->error() != QNetworkReply::NoError)
  {
    Fail(tr("Download failed: %1").arg(current_reply_->errorString()));
    return;
  }
  OnReadyRead();
  if (current_reply_ == nullptr)
  {
    return;  // Write failed
  }
  if (!output_file_->flush())
  {
    Fail(tr("Cannot write %1: %2").arg(output_file_->fileName(), output_file_->errorString()));
    return;
  }

  const QString actual = QString::fromLatin1(hash_.result().toHex());
  const bool valid = actual.compare(current_download_.checksum_sha256, Qt::CaseInsensitive) == 0;
  emit checksumVerified(valid, current_destination_);
  if (!valid)
  {
    Fail(tr("Checksum mismatch: expected %1, got %2")
             .arg(current_download_.checksum_sha256.toLower(), actual));
    return;
  }

  const QString partial_path = output_file_->fileName();
  output_file_->close();
  QFile::remove(current_destination_);
  if (!QFile::rename(partial_path, current_destination_))
  {
    QFile::remove(partial_path);
    Fail(tr("Cannot rename %1 to %2").arg(partial_path, current_destination_));
    return;
  }
  Cleanup();
  emit statusMessage(tr("Model ready: %1").arg(current_download_.name));
  emit downloadFinished(current_destination_);
}

void ModelDownloadManager::Fail(const QString& error_message)
{
  Cleanup();
  emit downloadError(error_message);
}

void ModelDownloadManager::Cleanup()
{
  if (existing_check_ != nullptr)
  {
    // The hash runs on; its result is ignored.
    existing_check_->disconnect(this);
    existing_check_->deleteLater();
    existing_check_ = nullptr;
  }
  if (current_reply_ != nullptr)
  {
    current_reply_->disconnect(this);
    current_reply_->abort();
    current_reply_->deleteLater();
    current_reply_ = nullptr;
  }
  if (output_file_ != nullptr)
  {
    // Still open: the download did not complete (the final file was renamed and closed).
    if (output_file_->isOpen())
    {
      output_file_->close();
      output_file_->remove();
    }
    delete output_file_;
    output_file_ = nullptr;
  }
}

void ModelDownloadManager::CancelDownload()
{
  if (IsDownloading())
  {
    Cleanup();
    emit statusMessage(tr("Download cancelled"));
  }
}

bool ModelDownloadManager::IsDownloading() const
{
  return current_reply_ != nullptr || existing_check_ != nullptr;
}

bool ModelDownloadManager::VerifyChecksum(const QString& file_path, const QString& expected_sha256)
{
  const QString actual = CalculateChecksum(file_path);
  return !actual.isEmpty() && actual.compare(expected_sha256, Qt::CaseInsensitive) == 0;
}

QString ModelDownloadManager::CalculateChecksum(const QString& file_path)
{
  QFile file(file_path);
  if (!file.open(QIODevice::ReadOnly))
  {
    return QString();
  }
  QCryptographicHash hash(QCryptographicHash::Sha256);
  while (!file.atEnd())
  {
    const QByteArray block = file.read(kChecksumBufferSize);
    if (block.isEmpty())
    {
      return QString();  // Read error
    }
    hash.addData(block);
  }
  return QString::fromLatin1(hash.result().toHex());
}
