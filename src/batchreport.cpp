#include "batchreport.h"

#include "batchdetectcontroller.h"

QString FormatBatchReport(const BatchDetectSummary& summary)
{
  if (summary.cancelled || summary.stop_reason == BatchDetectController::kNotApproved)
  {
    return QString();
  }
  const bool stopped = !summary.stop_reason.isEmpty();
  QString report = QString(
                       "Batch detection %1\n\n"
                       "Processed: %2 images\n"
                       "Detections found: %3 images\n"
                       "Failed: %4 images\n"
                       "Skipped (approved): %5 images\n\n")
                       .arg(stopped ? "stopped." : "complete!")
                       .arg(summary.succeeded + summary.failed)
                       .arg(summary.detected)
                       .arg(summary.failed)
                       .arg(summary.skipped);
  if (!summary.shared_label_images.isEmpty())
  {
    report += QString("Skipped (shared label file): %1 images: %2\n\n")
                  .arg(summary.shared_label_images.size())
                  .arg(summary.shared_label_images.join(", "));
  }
  report +=
      stopped ? summary.stop_reason : QString("Use Tools -> Next Unreviewed to review detections.");
  return report;
}

QString FormatBatchStatus(const BatchDetectSummary& summary)
{
  const int processed = summary.succeeded + summary.failed;
  if (summary.cancelled)
  {
    return QString("Batch detection cancelled (%1 of %2 processed)")
        .arg(processed)
        .arg(summary.total);
  }
  if (summary.stop_reason == BatchDetectController::kNotApproved)
  {
    return QString("Batch stopped: plugin not approved (%1 of %2 processed)")
        .arg(processed)
        .arg(summary.total);
  }
  return QString("Batch detection %1: %2 detected, %3 failed, %4 skipped")
      .arg(summary.stop_reason.isEmpty() ? "complete" : "stopped")
      .arg(summary.detected)
      .arg(summary.failed)
      .arg(summary.skipped);
}
