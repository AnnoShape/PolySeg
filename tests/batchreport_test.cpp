#include "batchreport.h"

#include <gtest/gtest.h>

#include "batchdetectcontroller.h"

namespace
{

BatchDetectSummary Summary()
{
  BatchDetectSummary summary;
  summary.total = 10;
  summary.succeeded = 5;
  summary.detected = 4;
  summary.failed = 2;
  summary.skipped = 3;
  return summary;
}

}  // namespace

TEST(BatchReportTest, CompleteBatch)
{
  EXPECT_EQ(FormatBatchReport(Summary()),
            "Batch detection complete!\n\n"
            "Processed: 7 images\n"
            "Detections found: 4 images\n"
            "Failed: 2 images\n"
            "Skipped (approved): 3 images\n\n"
            "Use Tools -> Next Unreviewed to review detections.");
  EXPECT_EQ(FormatBatchStatus(Summary()),
            "Batch detection complete: 4 detected, 2 failed, 3 skipped");
}

TEST(BatchReportTest, StoppedBatchGivesTheReason)
{
  BatchDetectSummary summary = Summary();
  summary.stop_reason = "Plugin failed to start: 100%1";
  const QString report = FormatBatchReport(summary);
  EXPECT_TRUE(report.startsWith("Batch detection stopped.")) << report.toStdString();
  EXPECT_TRUE(report.endsWith("\n\nPlugin failed to start: 100%1")) << report.toStdString();
  EXPECT_EQ(FormatBatchStatus(summary), "Batch detection stopped: 4 detected, 2 failed, 3 skipped");
}

TEST(BatchReportTest, SharedLabelImagesAreListed)
{
  BatchDetectSummary summary = Summary();
  summary.shared_label_images = QStringList{"x.jpg", "x.png"};
  EXPECT_TRUE(FormatBatchReport(summary).contains(
      "Skipped (shared label file): 2 images: x.jpg, x.png\n\n"));
}

TEST(BatchReportTest, CancelledOrDeniedBatchHasOnlyAStatusLine)
{
  BatchDetectSummary cancelled = Summary();
  cancelled.cancelled = true;
  EXPECT_TRUE(FormatBatchReport(cancelled).isEmpty());
  EXPECT_EQ(FormatBatchStatus(cancelled), "Batch detection cancelled (7 of 10 processed)");

  BatchDetectSummary denied = Summary();
  denied.stop_reason = BatchDetectController::kNotApproved;
  EXPECT_TRUE(FormatBatchReport(denied).isEmpty());
  EXPECT_EQ(FormatBatchStatus(denied), "Batch stopped: plugin not approved (7 of 10 processed)");
}
