// MainWindow Reject & Clear: Reject applies only to AI detections
// under review (.meta). Without a .meta it does nothing and the action is disabled;
// with one it always asks, then removes the .meta and moves the review on. Runs
// offscreen; the confirmation box is answered by a timer. main() lives in
// mainwindow_test.cpp.

#include <gtest/gtest.h>

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QMessageBox>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "mainwindow.h"
#include "polygoncanvas.h"

namespace
{

// Not in the serializer's format (6 decimals): any rewrite changes these bytes.
const QByteArray kLabel = "0 0.25 0.25 0.75 0.25 0.75 0.75\n";

QByteArray ReadFile(const QString& path)
{
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) return {};
  return file.readAll();
}

bool WriteFile(const QString& path, const QByteArray& data)
{
  QFile file(path);
  return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

}  // namespace

class MainWindowRejectTest : public ::testing::Test
{
 protected:
  void SetUp() override
  {
    ASSERT_TRUE(root_.isValid());
    dir_ = root_.path() + "/Review";
    ASSERT_TRUE(QDir().mkpath(dir_ + "/images"));
    ASSERT_TRUE(QDir().mkpath(dir_ + "/labels"));
    AddImage("a");

    ProjectConfig config;
    config.SetProjectName("Review");
    config.AddClass("leg", QColor(10, 20, 30));
    ASSERT_TRUE(config.SaveToFile(dir_ + "/Review.polyseg"));
  }

  void TearDown() override { window_.reset(); }

  void AddImage(const QString& name)
  {
    QImage image(20, 10, QImage::Format_RGB32);
    image.fill(Qt::gray);
    ASSERT_TRUE(image.save(dir_ + "/images/" + name + ".png"));
  }

  void OpenWindow()
  {
    QSettings settings("PolySeg", "PolySeg");
    settings.clear();
    settings.setValue("lastProject", dir_ + "/Review.polyseg");
    settings.sync();
    window_ = std::make_unique<MainWindow>();
    canvas_ = window_->findChild<PolygonCanvas*>();
    ASSERT_NE(canvas_, nullptr);
    ASSERT_FALSE(window_->CurrentImagePath().isEmpty());
  }

  // Runs Reject; every message box is recorded and the confirmation answered with `answer`.
  void Reject(QMessageBox::StandardButton answer)
  {
    Answering(answer, [this]() { window_->RejectCurrentAnnotations(); });
  }

  template <typename Action>
  void Answering(QMessageBox::StandardButton answer, Action action)
  {
    QTimer driver;
    driver.setInterval(10);
    QObject::connect(&driver, &QTimer::timeout,
                     [&]()
                     {
                       auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                       if (box == nullptr) return;
                       boxes_.push_back(box->windowTitle().toStdString());
                       QAbstractButton* button = box->button(answer);
                       if (button != nullptr)
                         button->click();
                       else
                         box->done(QMessageBox::Ok);
                     });
    driver.start();
    action();
    driver.stop();
  }

  QString LabelPath(const QString& name = "a") const { return dir_ + "/labels/" + name + ".txt"; }
  QString MetaPath(const QString& name = "a") const { return dir_ + "/labels/" + name + ".meta"; }
  bool RejectEnabled() const
  {
    auto* action = window_->findChild<QAction*>("actionRejectAnnotations");
    return action != nullptr && action->isEnabled();
  }

  QTemporaryDir root_;
  QString dir_;
  std::unique_ptr<MainWindow> window_;
  PolygonCanvas* canvas_ = nullptr;
  std::vector<std::string> boxes_;
};

TEST_F(MainWindowRejectTest, RejectWithoutMetaKeepsApprovedLabel)
{
  ASSERT_TRUE(WriteFile(LabelPath(), kLabel));
  OpenWindow();
  ASSERT_EQ(canvas_->GetAnnotationCount(), 1);
  EXPECT_FALSE(RejectEnabled());

  Reject(QMessageBox::Yes);

  EXPECT_TRUE(boxes_.empty());
  EXPECT_EQ(canvas_->GetAnnotationCount(), 1);
  EXPECT_EQ(ReadFile(LabelPath()), kLabel);
}

TEST_F(MainWindowRejectTest, RejectWithoutMetaOrPolygonsDoesNothing)
{
  OpenWindow();
  EXPECT_FALSE(RejectEnabled());

  Reject(QMessageBox::Yes);

  EXPECT_TRUE(boxes_.empty());
  EXPECT_FALSE(QFile::exists(LabelPath()));
}

// Regression: starting a training or a batch saved the detections under review as an approved
// label and deleted the .meta.
TEST_F(MainWindowRejectTest, TrainAndBatchDoNotApproveDetectionsUnderReview)
{
  ASSERT_TRUE(WriteFile(MetaPath(), kLabel));
  OpenWindow();
  window_->NextUnreviewedImage();
  ASSERT_EQ(canvas_->GetAnnotationCount(), 1);

  for (const char* slot : {"RunTrainModel", "RunBatchDetect"})
  {
    bool invoked = false;
    Answering(QMessageBox::Cancel,
              [&]() { invoked = QMetaObject::invokeMethod(window_.get(), slot); });
    EXPECT_TRUE(invoked) << slot;
    EXPECT_FALSE(QFile::exists(LabelPath())) << slot;
    EXPECT_EQ(ReadFile(MetaPath()), kLabel) << slot;
    EXPECT_EQ(canvas_->GetAnnotationCount(), 1) << slot;
  }
}

TEST_F(MainWindowRejectTest, DeclinedRejectOnReviewedImageKeepsDetections)
{
  ASSERT_TRUE(WriteFile(MetaPath(), kLabel));
  OpenWindow();
  // Opens the AI review of the only unreviewed image, which shows the .meta detections.
  window_->NextUnreviewedImage();
  ASSERT_EQ(canvas_->GetAnnotationCount(), 1);
  EXPECT_TRUE(RejectEnabled());

  Reject(QMessageBox::No);

  EXPECT_EQ(boxes_, std::vector<std::string>{"Reject & Clear"});
  EXPECT_EQ(ReadFile(MetaPath()), kLabel);
  EXPECT_EQ(canvas_->GetAnnotationCount(), 1);
  EXPECT_TRUE(window_->CurrentImagePath().endsWith("/a.png"));
  EXPECT_TRUE(RejectEnabled());
}

TEST_F(MainWindowRejectTest, ConfirmedRejectOnReviewedImageMovesReviewOn)
{
  AddImage("b");
  ASSERT_TRUE(WriteFile(MetaPath("b"), kLabel));
  OpenWindow();
  window_->LoadImageAtIndex(0);
  // From a.png the review goes to b.png and shows its .meta detections.
  window_->NextUnreviewedImage();
  ASSERT_TRUE(window_->CurrentImagePath().endsWith("/b.png"));
  ASSERT_EQ(canvas_->GetAnnotationCount(), 1);

  Reject(QMessageBox::Yes);

  EXPECT_EQ(boxes_, std::vector<std::string>{"Reject & Clear"});
  EXPECT_FALSE(QFile::exists(MetaPath("b")));
  EXPECT_TRUE(window_->CurrentImagePath().endsWith("/a.png"));
  EXPECT_FALSE(RejectEnabled());
}

TEST_F(MainWindowRejectTest, RejectEnabledFollowsCurrentImage)
{
  AddImage("b");
  ASSERT_TRUE(WriteFile(MetaPath("a"), kLabel));
  OpenWindow();

  window_->LoadImageAtIndex(0);
  EXPECT_TRUE(RejectEnabled());
  window_->LoadImageAtIndex(1);
  EXPECT_FALSE(RejectEnabled());
  window_->LoadImageAtIndex(0);
  EXPECT_TRUE(RejectEnabled());
}

TEST_F(MainWindowRejectTest, ConfirmedRejectWithMetaAndApprovedLabelDeletesMeta)
{
  ASSERT_TRUE(WriteFile(LabelPath(), kLabel));
  ASSERT_TRUE(WriteFile(MetaPath(), kLabel));
  OpenWindow();
  ASSERT_EQ(canvas_->GetAnnotationCount(), 1);

  Reject(QMessageBox::Yes);

  ASSERT_FALSE(boxes_.empty());
  EXPECT_EQ(boxes_.front(), "Reject & Clear");
  EXPECT_EQ(std::count(boxes_.begin(), boxes_.end(), "Reject & Clear"), 1);
  EXPECT_FALSE(QFile::exists(MetaPath()));
  EXPECT_EQ(canvas_->GetAnnotationCount(), 0);
  EXPECT_TRUE(ReadFile(LabelPath()).trimmed().isEmpty());
}

TEST_F(MainWindowRejectTest, DeclinedRejectWithMetaAndApprovedLabelKeepsBoth)
{
  ASSERT_TRUE(WriteFile(LabelPath(), kLabel));
  ASSERT_TRUE(WriteFile(MetaPath(), kLabel));
  OpenWindow();

  Reject(QMessageBox::No);

  EXPECT_EQ(boxes_, std::vector<std::string>{"Reject & Clear"});
  EXPECT_EQ(ReadFile(LabelPath()), kLabel);
  EXPECT_TRUE(QFile::exists(MetaPath()));
}
