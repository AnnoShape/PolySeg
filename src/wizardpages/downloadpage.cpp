#include "downloadpage.h"

#include <QDateTime>
#include <QDir>
#include <QMessageBox>

#include "../builtinplugins.h"
#include "../pluginwizard.h"
#include "ui_downloadpage.h"

DownloadPage::DownloadPage(PluginWizard* wizard)
    : QWizardPage(wizard),
      wizard_(wizard),
      ui_(new Ui::DownloadPage),
      download_manager_(new ModelDownloadManager(this)),
      download_complete_(false),
      download_start_time_(0),
      last_bytes_received_(0),
      last_time_(0)
{
  ui_->setupUi(this);

  setTitle(tr("Downloading Model"));
  setSubTitle(tr("Please wait while the model is being downloaded."));

  ConnectSignals();
}

DownloadPage::~DownloadPage()
{
  delete ui_;
}

void DownloadPage::ConnectSignals()
{
  connect(ui_->cancel_button_, &QPushButton::clicked, this, &DownloadPage::OnCancelDownload);
  connect(download_manager_, &ModelDownloadManager::downloadProgress, this,
          &DownloadPage::OnDownloadProgress);
  connect(download_manager_, &ModelDownloadManager::downloadFinished, this,
          &DownloadPage::OnDownloadFinished);
  connect(download_manager_, &ModelDownloadManager::downloadError, this,
          &DownloadPage::OnDownloadError);
  connect(download_manager_, &ModelDownloadManager::checksumVerified, ui_->verify_checkbox_,
          [this](bool valid, const QString&) { ui_->verify_checkbox_->setChecked(valid); });
  connect(download_manager_, &ModelDownloadManager::statusMessage, ui_->remaining_label_,
          &QLabel::setText);
}

void DownloadPage::initializePage()
{
  download_complete_ = false;

  // Reset UI
  ui_->progress_bar_->setValue(0);
  ui_->progress_label_->setText(tr("Downloaded: 0 MB / 0 MB"));
  ui_->speed_label_->setText(tr("Speed: -- MB/s"));
  ui_->remaining_label_->setText(tr("Remaining: --"));

  ui_->verify_checkbox_->setChecked(false);

  ui_->cancel_button_->setEnabled(true);

  // Set filename and destination
  QString model_id = wizard_->GetSelectedModelId();
  ui_->filename_label_->setText(tr("Downloading: %1").arg(model_id));
  ui_->destination_label_->setText(GetDestinationPath());

  // Start download
  StartDownload();
}

void DownloadPage::cleanupPage()
{
  // Back: the download would otherwise go on and set the model path later.
  download_manager_->CancelDownload();
}

void DownloadPage::StartDownload()
{
  const ModelDownloadInfo info = builtinplugins::PretrainedDownload(wizard_->GetSelectedModelId());
  if (info.download_url.isEmpty())
  {
    // SMP downloads its encoder weights itself; other Detectron2 models come from the model
    // zoo when the plugin first loads them.
    download_complete_ = true;
    ui_->progress_bar_->setValue(100);
    const QString model_id = wizard_->GetSelectedModelId();
    if (model_id.startsWith("lvis_") || model_id.startsWith("cityscapes_"))
    {
      // PolySeg has no download for them; the plugin loads the zoo checkpoint of its config.
      ui_->progress_label_->setText(
          tr("No %1 weights are available for download. The plugin uses the COCO weights "
             "of the Detectron2 model zoo instead (80 COCO classes).")
              .arg(model_id.startsWith("lvis_") ? tr("LVIS") : tr("Cityscapes")));
      ui_->progress_label_->setWordWrap(true);
    }
    else
    {
      ui_->progress_label_->setText(tr("No download required"));
    }
    ui_->cancel_button_->setEnabled(false);
    emit completeChanged();
    return;
  }

  download_start_time_ = QDateTime::currentMSecsSinceEpoch();
  last_time_ = download_start_time_;
  last_bytes_received_ = 0;
  download_manager_->DownloadModelToPath(info, GetDestinationPath());
}

QString DownloadPage::GetDestinationPath() const
{
  QString project_dir = wizard_->GetProjectDir();
  QString model_id = wizard_->GetSelectedModelId();

  return project_dir + "/models/" + model_id + ".pkl";
}

void DownloadPage::OnDownloadProgress(qint64 bytesReceived, qint64 bytesTotal)
{
  if (bytesTotal <= 0)
  {
    return;
  }

  int percent = static_cast<int>((bytesReceived * 100) / bytesTotal);
  ui_->progress_bar_->setValue(percent);

  ui_->progress_label_->setText(
      tr("Downloaded: %1 / %2").arg(FormatBytes(bytesReceived)).arg(FormatBytes(bytesTotal)));

  // Calculate speed
  qint64 current_time = QDateTime::currentMSecsSinceEpoch();
  qint64 elapsed = current_time - last_time_;

  if (elapsed > 500)
  {  // Update every 500ms
    qint64 bytes_diff = bytesReceived - last_bytes_received_;
    qint64 speed = (bytes_diff * 1000) / elapsed;

    ui_->speed_label_->setText(tr("Speed: %1").arg(FormatSpeed(speed)));

    // Estimate remaining time
    if (speed > 0)
    {
      qint64 remaining_bytes = bytesTotal - bytesReceived;
      qint64 remaining_seconds = remaining_bytes / speed;

      if (remaining_seconds < 60)
      {
        ui_->remaining_label_->setText(tr("Remaining: ~%1 seconds").arg(remaining_seconds));
      }
      else
      {
        ui_->remaining_label_->setText(tr("Remaining: ~%1 minutes").arg(remaining_seconds / 60));
      }
    }

    last_bytes_received_ = bytesReceived;
    last_time_ = current_time;
  }
}

void DownloadPage::OnDownloadFinished(const QString& path)
{
  wizard_->SetModelPath(path);
  download_complete_ = true;
  ui_->cancel_button_->setEnabled(false);
  ui_->progress_bar_->setValue(100);
  ui_->remaining_label_->setText(tr("Download complete, checksum verified."));
  emit completeChanged();
}

void DownloadPage::OnDownloadError(const QString& error)
{
  ui_->cancel_button_->setEnabled(false);
  ui_->progress_label_->setText(tr("Download failed"));
  QMessageBox::critical(this, tr("Download Error"),
                        tr("Failed to download the model:\n%1\n\n"
                           "Go back and forward again to retry.")
                            .arg(error));
}

void DownloadPage::OnCancelDownload()
{
  download_manager_->CancelDownload();
  ui_->cancel_button_->setEnabled(false);
  ui_->progress_label_->setText(tr("Download cancelled"));
  wizard()->back();
}

QString DownloadPage::FormatBytes(qint64 bytes) const
{
  if (bytes < 1024)
  {
    return QString("%1 B").arg(bytes);
  }
  else if (bytes < 1024 * 1024)
  {
    return QString("%1 KB").arg(bytes / 1024.0, 0, 'f', 1);
  }
  else if (bytes < 1024 * 1024 * 1024)
  {
    return QString("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 1);
  }
  else
  {
    return QString("%1 GB").arg(bytes / (1024.0 * 1024.0 * 1024.0), 0, 'f', 2);
  }
}

QString DownloadPage::FormatSpeed(qint64 bytesPerSecond) const
{
  if (bytesPerSecond < 1024)
  {
    return QString("%1 B/s").arg(bytesPerSecond);
  }
  else if (bytesPerSecond < 1024 * 1024)
  {
    return QString("%1 KB/s").arg(bytesPerSecond / 1024.0, 0, 'f', 1);
  }
  else
  {
    return QString("%1 MB/s").arg(bytesPerSecond / (1024.0 * 1024.0), 0, 'f', 1);
  }
}

bool DownloadPage::validatePage()
{
  if (!download_complete_)
  {
    QMessageBox::warning(this, tr("Download In Progress"),
                         tr("Please wait for the download to complete."));
    return false;
  }

  return true;
}

bool DownloadPage::isComplete() const
{
  return download_complete_;
}
