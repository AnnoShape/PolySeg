#ifndef DOWNLOADPAGE_H
#define DOWNLOADPAGE_H

#include <QWizardPage>

#include "../modeldownloadmanager.h"

namespace Ui
{
class DownloadPage;
}

class PluginWizard;

/**
 * @brief Model download page with progress tracking
 *
 * Handles:
 * - Downloading the pre-trained model through ModelDownloadManager
 * - Progress bar and download statistics
 * - SHA-256 verification (the model is used only when it matches)
 */
class DownloadPage : public QWizardPage
{
  Q_OBJECT

 public:
  explicit DownloadPage(PluginWizard* wizard);
  ~DownloadPage() override;

  void initializePage() override;
  void cleanupPage() override;
  bool validatePage() override;
  bool isComplete() const override;

 private slots:
  void OnDownloadProgress(qint64 bytesReceived, qint64 bytesTotal);
  void OnDownloadFinished(const QString& path);
  void OnDownloadError(const QString& error);
  void OnCancelDownload();

 private:
  void ConnectSignals();
  void StartDownload();
  QString GetDestinationPath() const;
  QString FormatBytes(qint64 bytes) const;
  QString FormatSpeed(qint64 bytesPerSecond) const;

  PluginWizard* wizard_;
  Ui::DownloadPage* ui_;

  ModelDownloadManager* download_manager_;

  // State
  bool download_complete_;
  qint64 download_start_time_;
  qint64 last_bytes_received_;
  qint64 last_time_;
};

#endif  // DOWNLOADPAGE_H
