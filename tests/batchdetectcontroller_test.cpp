#include "batchdetectcontroller.h"

#include <gtest/gtest.h>

#include <QJsonObject>
#include <QSize>

#include <functional>

#include "fakeservesession.h"

// BatchDetectController with a fake session: no process is started, the test
// answers every request itself.

namespace
{

struct ProgressEvent
{
  int done;
  int total;
  QString image;
};

class BatchDetectControllerTest : public ::testing::Test
{
 protected:
  void SetUp() override
  {
    spec_.program = "plugin";
    spec_.arguments = {"serve", "--conf", "0.5"};
    QObject::connect(&controller_, &BatchDetectController::Progress,
                     [this](int done, int total, const QString& image)
                     { progress_.append({done, total, image}); });
    QObject::connect(&controller_, &BatchDetectController::ImageFailed,
                     [this](const QString& image, const QString& reason)
                     { failed_.append(image + ": " + reason); });
    QObject::connect(&controller_, &BatchDetectController::Finished,
                     [this](const BatchDetectSummary& summary) { summaries_.append(summary); });
  }

  BatchDetectController::Hooks MakeHooks()
  {
    BatchDetectController::Hooks hooks;
    hooks.approve = [this]()
    {
      ++approve_calls_;
      if (on_approve_)
      {
        on_approve_();  // E.g. what happens while a modal trust dialog is open
      }
      return approvals_left_-- > 0;
    };
    hooks.start_spec = [this](PluginServeStart* start, QString* error)
    {
      *start = spec_;
      *error = spec_error_;
      return spec_error_.isEmpty();
    };
    hooks.image_timeout_ms = []() { return 30000; };
    hooks.handle_result = [this](const QString& image, const QJsonArray& detections, QString* error)
    {
      handled_.append(image + ":" + QString::number(detections.size()));
      if (!handle_error_.isEmpty())
      {
        *error = handle_error_;
        return BatchDetectController::Outcome::kFailed;
      }
      return detections.isEmpty() ? BatchDetectController::Outcome::kNothingFound
                                  : BatchDetectController::Outcome::kDetected;
    };
    hooks.skip = [this](const QString& image) { return skip_.contains(image); };
    return hooks;
  }

  bool Run(const QStringList& images) { return controller_.Start(&session_, images, MakeHooks()); }

  static QJsonArray OneDetection() { return QJsonArray{QJsonObject{{"class", "leg"}}}; }

  FakeServeSession session_;
  BatchDetectController controller_;
  PluginServeStart spec_;
  int approve_calls_ = 0;
  int approvals_left_ = 1000;
  std::function<void()> on_approve_;
  QString handle_error_;
  QString spec_error_;  // Non-empty: start_spec fails with it.
  QStringList skip_;
  QStringList handled_;
  QStringList failed_;
  QList<ProgressEvent> progress_;
  QList<BatchDetectSummary> summaries_;
};

}  // namespace

TEST_F(BatchDetectControllerTest, ProcessesAllImagesWithOneStart)
{
  ASSERT_TRUE(Run({"a.png", "b.png"}));
  ASSERT_EQ(session_.requests.size(), 1);
  EXPECT_EQ(session_.requests[0].image_path, "a.png");
  EXPECT_EQ(session_.requests[0].timeout_ms, 30000);
  EXPECT_TRUE(controller_.IsRunning());
  session_.EmitResult(OneDetection());
  ASSERT_EQ(session_.requests.size(), 2);
  session_.EmitResult();

  ASSERT_EQ(session_.starts.size(), 1);
  EXPECT_EQ(session_.starts[0], spec_);
  EXPECT_EQ(handled_, QStringList({"a.png:1", "b.png:0"}));
  EXPECT_FALSE(controller_.IsRunning());
  ASSERT_EQ(summaries_.size(), 1);
  EXPECT_EQ(summaries_[0].total, 2);
  EXPECT_EQ(summaries_[0].succeeded, 2);
  EXPECT_EQ(summaries_[0].failed, 0);
  EXPECT_FALSE(summaries_[0].cancelled);
  EXPECT_TRUE(summaries_[0].stop_reason.isEmpty());
  ASSERT_EQ(progress_.size(), 3);
  EXPECT_EQ(progress_[0].done, 0);
  EXPECT_EQ(progress_[0].image, "a.png");
  EXPECT_EQ(progress_[1].done, 1);
  EXPECT_EQ(progress_[1].image, "b.png");
  EXPECT_EQ(progress_[2].done, 2);
  EXPECT_EQ(progress_[2].total, 2);
  EXPECT_TRUE(progress_[2].image.isEmpty());
  // The plugin keeps running for the next batch
  EXPECT_EQ(session_.stop_count, 0);
}

TEST_F(BatchDetectControllerTest, CountsImagesWithDetections)
{
  ASSERT_TRUE(Run({"a.png", "b.png", "c.png"}));
  session_.EmitResult(OneDetection());
  session_.EmitResult();
  handle_error_ = "disk full";
  session_.EmitResult(OneDetection());

  ASSERT_EQ(summaries_.size(), 1);
  EXPECT_EQ(summaries_.first().succeeded, 2);
  EXPECT_EQ(summaries_.first().detected, 1);
  EXPECT_EQ(summaries_.first().failed, 1);
}

// Raw data files reach the plugin as a rendered PNG; reports keep the project image.
TEST_F(BatchDetectControllerTest, SendsPluginImageFromHook)
{
  BatchDetectController::Hooks hooks = MakeHooks();
  hooks.plugin_image = [](const QString& image, QString* error)
  {
    *error = "cannot render";
    return image == "a.txt" ? QString("rendered/a.png") : QString();
  };
  ASSERT_TRUE(controller_.Start(&session_, {"bad.txt", "a.txt"}, hooks));
  ASSERT_EQ(session_.requests.size(), 1);
  EXPECT_EQ(session_.requests[0].image_path, "rendered/a.png");
  session_.EmitResult();

  EXPECT_EQ(failed_, QStringList{"bad.txt: cannot render"});
  ASSERT_EQ(summaries_.size(), 1);
  EXPECT_EQ(summaries_[0].succeeded, 1);
  EXPECT_EQ(summaries_[0].failed, 1);
}

// The controller reads no image: the size comes from the hook, 0 x 0 without a valid one.
TEST_F(BatchDetectControllerTest, SendsImageSizeFromHook)
{
  BatchDetectController::Hooks hooks = MakeHooks();
  hooks.image_size = [](const QString& image)
  { return image == "a.png" ? QSize(320, 240) : QSize(); };
  ASSERT_TRUE(controller_.Start(&session_, {"a.png", "b.png"}, hooks));
  session_.EmitResult();
  session_.EmitResult();
  ASSERT_TRUE(Run({"c.png"}));  // no hook

  ASSERT_EQ(session_.requests.size(), 3);
  EXPECT_EQ(session_.requests[0].width, 320);
  EXPECT_EQ(session_.requests[0].height, 240);
  EXPECT_EQ(session_.requests[1].width, 0);
  EXPECT_EQ(session_.requests[1].height, 0);
  EXPECT_EQ(session_.requests[2].width, 0);
}

TEST_F(BatchDetectControllerTest, RestartsPluginAfterFailure)
{
  Run({"a.png", "b.png"});
  session_.EmitFailed("No result within 30 s");
  ASSERT_EQ(session_.requests.size(), 2);
  session_.EmitResult();

  EXPECT_EQ(session_.starts.size(), 2);
  EXPECT_EQ(failed_, QStringList{"a.png: No result within 30 s"});
  EXPECT_EQ(handled_, QStringList{"b.png:0"});
  ASSERT_EQ(summaries_.size(), 1);
  EXPECT_EQ(summaries_[0].succeeded, 1);
  EXPECT_EQ(summaries_[0].failed, 1);
  EXPECT_TRUE(summaries_[0].stop_reason.isEmpty());
}

// The plugin reported an error for one image and is still running: no restart.
TEST_F(BatchDetectControllerTest, ErrorResultMarksImageFailedWithoutRestart)
{
  Run({"a.png", "b.png"});
  session_.EmitError("cannot read image");
  session_.EmitResult();

  EXPECT_EQ(session_.starts.size(), 1);
  EXPECT_EQ(failed_, QStringList{"a.png: cannot read image"});
  ASSERT_EQ(summaries_.size(), 1);
  EXPECT_EQ(summaries_[0].failed, 1);
}

TEST_F(BatchDetectControllerTest, FailureToHandleResultMarksImageFailed)
{
  handle_error_ = "disk full";
  Run({"a.png"});
  session_.EmitResult(OneDetection());

  EXPECT_EQ(failed_, QStringList{"a.png: disk full"});
  ASSERT_EQ(summaries_.size(), 1);
  EXPECT_EQ(summaries_[0].succeeded, 0);
  EXPECT_EQ(summaries_[0].failed, 1);
}

TEST_F(BatchDetectControllerTest, StopsAfterThreeFailuresInARow)
{
  Run({"a.png", "b.png", "c.png", "d.png", "e.png"});
  session_.EmitFailed("crashed");
  session_.EmitError("cannot read image");
  session_.EmitFailed("crashed again");

  EXPECT_EQ(session_.requests.size(), 3);
  EXPECT_EQ(failed_.size(), 3);
  EXPECT_FALSE(controller_.IsRunning());
  EXPECT_EQ(session_.stop_count, 1);
  ASSERT_EQ(summaries_.size(), 1);
  EXPECT_EQ(summaries_[0].failed, 3);
  EXPECT_TRUE(summaries_[0].stop_reason.contains("3 failed images in a row"));
  EXPECT_TRUE(summaries_[0].stop_reason.contains("crashed again"));
}

TEST_F(BatchDetectControllerTest, SuccessResetsFailureCount)
{
  Run({"a.png", "b.png", "c.png", "d.png", "e.png"});
  session_.EmitError("bad");
  session_.EmitError("bad");
  session_.EmitResult();
  session_.EmitError("bad");
  session_.EmitError("bad");

  ASSERT_EQ(summaries_.size(), 1);
  EXPECT_EQ(summaries_[0].succeeded, 1);
  EXPECT_EQ(summaries_[0].failed, 4);
  EXPECT_TRUE(summaries_[0].stop_reason.isEmpty());
}

TEST_F(BatchDetectControllerTest, CancelAbandonsPendingRequestAndStopsPlugin)
{
  Run({"a.png", "b.png"});
  controller_.Cancel();
  session_.EmitResult(OneDetection(), "1");  // late answer to the abandoned request

  EXPECT_EQ(session_.stop_count, 1);
  EXPECT_TRUE(handled_.isEmpty());
  EXPECT_EQ(session_.requests.size(), 1);
  EXPECT_FALSE(controller_.IsRunning());
  ASSERT_EQ(summaries_.size(), 1);
  EXPECT_TRUE(summaries_[0].cancelled);
  EXPECT_EQ(summaries_[0].succeeded, 0);
}

TEST_F(BatchDetectControllerTest, TrustDenialBeforeStartRunsNothing)
{
  approvals_left_ = 0;
  Run({"a.png"});

  EXPECT_TRUE(session_.starts.isEmpty());
  EXPECT_TRUE(session_.requests.isEmpty());
  ASSERT_EQ(summaries_.size(), 1);
  EXPECT_EQ(summaries_[0].stop_reason, "Plugin not approved");
}

TEST_F(BatchDetectControllerTest, TrustDenialBeforeRequestSendsNothing)
{
  approvals_left_ = 1;
  Run({"a.png"});

  EXPECT_EQ(session_.starts.size(), 1);
  EXPECT_TRUE(session_.requests.isEmpty());
  EXPECT_EQ(session_.stop_count, 1);
  ASSERT_EQ(summaries_.size(), 1);
  EXPECT_EQ(summaries_[0].stop_reason, "Plugin not approved");
}

TEST_F(BatchDetectControllerTest, ApprovesBeforeEveryStartAndRequest)
{
  Run({"a.png", "b.png", "c.png"});
  session_.EmitFailed("crashed");  // restart for b
  session_.EmitResult();
  session_.EmitResult();

  // 2 starts + 3 requests
  EXPECT_EQ(session_.starts.size(), 2);
  EXPECT_EQ(approve_calls_, 5);
}

TEST_F(BatchDetectControllerTest, SettingsChangeRestartsPluginBeforeNextRequest)
{
  Run({"a.png", "b.png"});
  spec_.arguments = QStringList{"serve", "--conf", "0.9"};
  session_.EmitResult();

  ASSERT_EQ(session_.starts.size(), 2);
  EXPECT_EQ(session_.starts[1].arguments, spec_.arguments);
  ASSERT_EQ(session_.requests.size(), 2);
  EXPECT_EQ(session_.requests[1].image_path, "b.png");
}

TEST_F(BatchDetectControllerTest, StartFailureStopsBatch)
{
  session_.auto_ready = false;
  Run({"a.png", "b.png"});
  session_.EmitFailed("Plugin was not ready within 120 s");

  EXPECT_TRUE(session_.requests.isEmpty());
  EXPECT_TRUE(failed_.isEmpty());
  ASSERT_EQ(summaries_.size(), 1);
  EXPECT_EQ(summaries_[0].stop_reason, "Plugin failed to start: Plugin was not ready within 120 s");
}

TEST_F(BatchDetectControllerTest, IgnoresResultForOtherRequest)
{
  Run({"a.png"});
  session_.EmitResult(OneDetection(), "stale");

  EXPECT_TRUE(handled_.isEmpty());
  EXPECT_TRUE(controller_.IsRunning());
  session_.EmitResult();
  EXPECT_EQ(handled_, QStringList{"a.png:0"});
}

TEST_F(BatchDetectControllerTest, ReusesRunningPluginForNextBatch)
{
  Run({"a.png"});
  session_.EmitResult();
  ASSERT_TRUE(Run({"b.png"}));
  session_.EmitResult();

  EXPECT_EQ(session_.starts.size(), 1);
  EXPECT_EQ(handled_, QStringList({"a.png:0", "b.png:0"}));

  // A session this controller did not start is started first
  FakeServeSession other;
  other.EmitReady();
  ASSERT_TRUE(controller_.Start(&other, {"c.png"}, MakeHooks()));
  EXPECT_EQ(other.starts.size(), 1);
}

TEST_F(BatchDetectControllerTest, RefusesSecondBatchWhileRunning)
{
  Run({"a.png"});
  EXPECT_FALSE(Run({"b.png"}));
  session_.EmitResult();

  EXPECT_EQ(handled_, QStringList{"a.png:0"});
}

// The plugin settings became unusable during the batch (plugin disabled, serve mode left): the
// batch stops with the reason before the next image, and the plugin is stopped.
TEST_F(BatchDetectControllerTest, InvalidStartSpecStopsBatchBeforeNextImage)
{
  Run({"a.png", "b.png"});
  spec_error_ = "The plugin was disabled";
  session_.EmitResult();

  EXPECT_EQ(session_.requests.size(), 1);
  EXPECT_EQ(session_.stop_count, 1);
  EXPECT_FALSE(controller_.IsRunning());
  ASSERT_EQ(summaries_.size(), 1);
  EXPECT_EQ(summaries_[0].succeeded, 1);
  EXPECT_EQ(summaries_[0].stop_reason, "The plugin was disabled");
}

TEST_F(BatchDetectControllerTest, InvalidStartSpecStartsNothing)
{
  spec_error_ = "serve_args: unbalanced quote";
  Run({"a.png"});

  EXPECT_TRUE(session_.starts.isEmpty());
  ASSERT_EQ(summaries_.size(), 1);
  EXPECT_EQ(summaries_[0].stop_reason, "serve_args: unbalanced quote");
}

// Images the user approves during the batch are left out: before their request, also while the
// plugin starts, and before their result is handled. They count as skipped, not failed.
TEST_F(BatchDetectControllerTest, SkipsImagesApprovedDuringBatch)
{
  session_.auto_ready = false;
  skip_ = {"b.png"};
  Run({"a.png", "b.png", "c.png", "d.png"});
  skip_.append("a.png");  // while the plugin starts
  session_.EmitReady();
  ASSERT_EQ(session_.requests.size(), 1);
  EXPECT_EQ(session_.requests[0].image_path, "c.png");
  skip_.append("c.png");  // while its request runs
  session_.EmitResult(OneDetection());
  ASSERT_EQ(session_.requests.size(), 2);
  EXPECT_EQ(session_.requests[1].image_path, "d.png");
  session_.EmitResult(OneDetection());

  EXPECT_EQ(handled_, QStringList{"d.png:1"});
  EXPECT_TRUE(failed_.isEmpty());
  ASSERT_EQ(summaries_.size(), 1);
  EXPECT_EQ(summaries_[0].succeeded, 1);
  EXPECT_EQ(summaries_[0].skipped, 3);
  EXPECT_EQ(summaries_[0].failed, 0);
  EXPECT_EQ(progress_.last().done, 4);
  EXPECT_EQ(progress_.last().total, 4);
}

TEST_F(BatchDetectControllerTest, RefusedRequestCountsAsFailure)
{
  session_.refuse_detect = true;
  Run({"a.png", "b.png", "c.png", "d.png"});

  EXPECT_EQ(failed_.size(), 3);
  EXPECT_TRUE(failed_[0].startsWith("a.png: ")) << failed_[0].toStdString();
  EXPECT_FALSE(controller_.IsRunning());
  ASSERT_EQ(summaries_.size(), 1);
  EXPECT_EQ(summaries_[0].failed, 3);
  EXPECT_TRUE(summaries_[0].stop_reason.contains("3 failed images in a row"));
}

TEST_F(BatchDetectControllerTest, CancelFromProgressSlotFinishesOnce)
{
  QObject::connect(&controller_, &BatchDetectController::Progress, &controller_,
                   [this](int done)
                   {
                     if (done == 1)
                     {
                       controller_.Cancel();
                     }
                   });
  Run({"a.png", "b.png", "c.png"});
  session_.EmitResult();

  EXPECT_EQ(session_.requests.size(), 1);
  EXPECT_FALSE(controller_.IsRunning());
  ASSERT_EQ(summaries_.size(), 1);
  EXPECT_TRUE(summaries_[0].cancelled);
  EXPECT_EQ(summaries_[0].succeeded, 1);
}

TEST_F(BatchDetectControllerTest, CancelFromImageFailedSlotFinishesOnce)
{
  QObject::connect(&controller_, &BatchDetectController::ImageFailed, &controller_,
                   [this]() { controller_.Cancel(); });
  Run({"a.png", "b.png"});
  session_.EmitError("cannot read image");

  EXPECT_EQ(session_.requests.size(), 1);
  EXPECT_EQ(session_.starts.size(), 1);
  ASSERT_EQ(summaries_.size(), 1);
  EXPECT_TRUE(summaries_[0].cancelled);
  EXPECT_EQ(summaries_[0].failed, 1);
}

// A Ready arriving after the cancel (the session was stopped meanwhile) sends nothing.
TEST_F(BatchDetectControllerTest, CancelWhileStartingIgnoresLateReady)
{
  session_.auto_ready = false;
  Run({"a.png"});
  controller_.Cancel();
  session_.EmitReady();

  EXPECT_TRUE(session_.requests.isEmpty());
  EXPECT_EQ(session_.stop_count, 1);
  ASSERT_EQ(summaries_.size(), 1);
  EXPECT_TRUE(summaries_[0].cancelled);
}

// approve may open a modal trust dialog: a cancel from its nested event loop must not be followed
// by a start or a request.
TEST_F(BatchDetectControllerTest, CancelDuringApprovalBeforeStartStartsNothing)
{
  on_approve_ = [this]() { controller_.Cancel(); };
  approvals_left_ = 0;  // Denied as well: still one Finished
  Run({"a.png"});

  EXPECT_TRUE(session_.starts.isEmpty());
  EXPECT_TRUE(session_.requests.isEmpty());
  ASSERT_EQ(summaries_.size(), 1);
  EXPECT_TRUE(summaries_[0].cancelled);
}

TEST_F(BatchDetectControllerTest, CancelDuringApprovalBeforeRequestSendsNothing)
{
  on_approve_ = [this]()
  {
    if (approve_calls_ == 2)
    {
      controller_.Cancel();
    }
  };
  Run({"a.png"});

  EXPECT_EQ(session_.starts.size(), 1);
  EXPECT_TRUE(session_.requests.isEmpty());
  EXPECT_TRUE(failed_.isEmpty());
  ASSERT_EQ(summaries_.size(), 1);
  EXPECT_TRUE(summaries_[0].cancelled);
  EXPECT_EQ(summaries_[0].failed, 0);
}

TEST_F(BatchDetectControllerTest, EmptyListFinishesAtOnce)
{
  ASSERT_TRUE(Run({}));

  EXPECT_FALSE(controller_.IsRunning());
  EXPECT_TRUE(session_.starts.isEmpty());
  ASSERT_EQ(summaries_.size(), 1);
  EXPECT_EQ(summaries_[0].total, 0);
  EXPECT_TRUE(summaries_[0].stop_reason.isEmpty());
}

TEST_F(BatchDetectControllerTest, PromptGoesToPluginsThatAnswerPromptsOnly)
{
  BatchDetectController::Hooks hooks = MakeHooks();
  hooks.prompt = []() { return QJsonObject{{"box", QJsonArray{0, 0, 1, 1}}}; };
  ASSERT_TRUE(controller_.Start(&session_, {"a.png"}, hooks));
  EXPECT_TRUE(session_.requests.isEmpty());
  ASSERT_EQ(summaries_.size(), 1);
  EXPECT_EQ(summaries_[0].stop_reason, BatchDetectController::kNoPrompts);

  session_.supports_prompts = true;
  session_.Stop();
  ASSERT_TRUE(controller_.Start(&session_, {"a.png"}, hooks));
  ASSERT_EQ(session_.requests.size(), 1);
  EXPECT_EQ(session_.requests[0].prompt, hooks.prompt());
  session_.EmitResult(OneDetection());
  ASSERT_TRUE(Run({"b.png"}));  // a batch after it has no prompt
  EXPECT_TRUE(session_.requests.last().prompt.isEmpty());
}
