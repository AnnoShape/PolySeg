#ifndef MODELDOWNLOADMANAGER_H
#define MODELDOWNLOADMANAGER_H

#include <QCryptographicHash>
#include <QFutureWatcher>
#include <QObject>

class QFile;
class QNetworkAccessManager;
class QNetworkReply;

/**
 * @brief Information about a model to download
 */
struct ModelDownloadInfo
{
  QString id;
  QString name;
  QString download_url;
  qint64 size_bytes = 0;    // Expected size; a larger download is aborted. 0: unknown
  QString checksum_sha256;  // Hex; required, a download is accepted only when it matches
  QString plugin_id;        // "detectron2" or "smp"
};

/**
 * @brief Downloads a model file and verifies its SHA-256 checksum
 *
 * The data is streamed to "<destination>.part" and hashed as it arrives; the file gets its
 * final name only when the checksum matches. An existing destination file is kept when its
 * checksum matches (computed in a worker thread). One download at a time.
 */
class ModelDownloadManager : public QObject
{
  Q_OBJECT

 public:
  explicit ModelDownloadManager(QObject* parent = nullptr);
  ~ModelDownloadManager() override;

  /**
   * @brief Download a model to `destination` (asynchronous)
   *
   * Emits downloadProgress while downloading, checksumVerified once the checksum is known,
   * then downloadFinished or downloadError (exactly one of them).
   */
  void DownloadModelToPath(const ModelDownloadInfo& info, const QString& destination);

  /**
   * @brief Stop the current download without a finished or error signal; removes the
   * partial file
   */
  void CancelDownload();

  /**
   * @brief Check if a download (or the check of an existing file) is in progress
   */
  bool IsDownloading() const;

  /**
   * @brief Verify the SHA-256 checksum of a file
   * @param expected_sha256 Expected checksum (hex string, any case)
   */
  static bool VerifyChecksum(const QString& file_path, const QString& expected_sha256);

  /**
   * @brief SHA-256 of a file, read in blocks (not loaded into memory)
   * @return Checksum as lowercase hex string, empty on error
   */
  static QString CalculateChecksum(const QString& file_path);

 signals:
  void downloadProgress(qint64 bytes_received, qint64 bytes_total);
  void downloadFinished(const QString& file_path);
  void downloadError(const QString& error_message);
  void checksumVerified(bool success, const QString& file_path);
  void statusMessage(const QString& message);

 private:
  void OnExistingFileChecked();
  void StartDownload();
  void OnReadyRead();
  void OnReplyFinished();
  // Ends the download: closes and removes the partial file, emits downloadError.
  void Fail(const QString& error_message);
  void Cleanup();

  QNetworkAccessManager* network_manager_;
  QNetworkReply* current_reply_ = nullptr;
  QFile* output_file_ = nullptr;
  QCryptographicHash hash_{QCryptographicHash::Sha256};
  QFutureWatcher<QString>* existing_check_ = nullptr;
  ModelDownloadInfo current_download_;
  QString current_destination_;
};

#endif  // MODELDOWNLOADMANAGER_H
