// MainWindow keeps annotations that could not be saved (PS-902): a failed auto-save is retried
// before the image is replaced or the window closes, and the user decides (Retry / Discard /
// Cancel) when it fails again. Closing saves the polygon being drawn, and an image that cannot
// be read leaves the shown image current. Saves are made to fail by replacing the labels folder
// with a regular file (works when the tests run as root, unlike a read-only folder).
// main() lives in mainwindow_test.cpp (QSettings redirection).

#include <gtest/gtest.h>
#include <segcore/annotation_set.h>

#include <QAbstractButton>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QMessageBox>
#include <QSettings>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "mainwindow.h"
#include "polygoncanvas.h"

namespace
{

QByteArray ReadFile(const QString& path)
{
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly))
    return {};
  return file.readAll();
}

// One answer to a message box: the button to click and an optional action run before it.
struct Answer
{
  QMessageBox::StandardButton button;
  std::function<void()> before;
};

}  // namespace

class MainWindowUnsavedTest : public ::testing::Test
{
 protected:
  void SetUp() override
  {
    ASSERT_TRUE(root_.isValid());
    dir_ = root_.path() + "/Unsaved";
    ASSERT_TRUE(QDir().mkpath(dir_ + "/images"));
    ASSERT_TRUE(QDir().mkpath(dir_ + "/labels"));
    for (const char* name : {"a", "b", "c"})
    {
      QImage image(20, 10, QImage::Format_RGB32);
      image.fill(Qt::gray);
      ASSERT_TRUE(image.save(dir_ + "/images/" + name + ".png"));
    }
    ProjectConfig config;
    config.SetProjectName("Unsaved");
    config.AddClass("leg", QColor(10, 20, 30));
    ASSERT_TRUE(config.SaveToFile(dir_ + "/Unsaved.polyseg"));

    QSettings settings("PolySeg", "PolySeg");
    settings.clear();
    settings.setValue("lastProject", dir_ + "/Unsaved.polyseg");
    settings.sync();
    window_ = std::make_unique<MainWindow>();
    window_->show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(window_.get()));
    canvas_ = window_->findChild<PolygonCanvas*>();
    ASSERT_NE(canvas_, nullptr);
    ASSERT_EQ(Current(), "a.png");
  }

  void TearDown() override { window_.reset(); }

  // Every label write fails while labels/ is a regular file. The folder must be empty.
  void BreakLabels() const
  {
    ASSERT_TRUE(QDir(dir_ + "/labels").removeRecursively());
    QFile file(dir_ + "/labels");
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
  }
  void RestoreLabels() const
  {
    ASSERT_TRUE(QFile::remove(dir_ + "/labels"));
    ASSERT_TRUE(QDir().mkpath(dir_ + "/labels"));
  }

  void BreakImage(const QString& name) const
  {
    QFile broken(dir_ + "/images/" + name);
    ASSERT_TRUE(broken.open(QIODevice::WriteOnly | QIODevice::Truncate));
    broken.write("not an image");
  }

  size_t SegmentCount() const { return Set() == nullptr ? 0 : Set()->GetSegments().size(); }

  // A polygon in progress with three points on the shown image.
  void DrawTriangle()
  {
    segcore::AnnotationSet* set = Set();
    ASSERT_NE(set, nullptr);
    const segcore::SegmentId id = set->BeginSegment(0);
    set->AddPoint(id, {2, 2});
    set->AddPoint(id, {10, 2});
    set->AddPoint(id, {10, 8});
  }

  // Runs `action`, answering each modal message box with the next of `answers`. Returns the
  // titles of the boxes shown.
  std::vector<std::string> Answering(std::vector<Answer> answers,
                                     const std::function<void()>& action)
  {
    std::vector<std::string> titles;
    size_t next = 0;
    QTimer driver;
    driver.setInterval(10);
    QObject::connect(&driver, &QTimer::timeout,
                     [&]()
                     {
                       auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                       if (box == nullptr || !box->isVisible())
                         return;
                       titles.push_back(box->windowTitle().toStdString());
                       if (next >= answers.size())
                       {
                         ADD_FAILURE() << "unexpected box: " << titles.back();
                         box->done(QMessageBox::Cancel);
                         return;
                       }
                       const Answer answer = answers[next++];
                       if (answer.before)
                         answer.before();
                       QAbstractButton* button = box->button(answer.button);
                       if (button == nullptr)
                       {
                         ADD_FAILURE() << "no such button in " << titles.back();
                         box->done(QMessageBox::Cancel);
                         return;
                       }
                       button->click();
                     });
    driver.start();
    action();
    driver.stop();
    EXPECT_EQ(next, answers.size()) << "boxes answered";
    return titles;
  }

  void Press(Qt::Key key) { QTest::keyClick(canvas_, key); }

  segcore::AnnotationSet* Set() const
  {
    return dynamic_cast<segcore::AnnotationSet*>(canvas_->GetAnnotationSet());
  }
  QString LabelPath(const QString& base) const { return dir_ + "/labels/" + base + ".txt"; }
  std::string Current() const
  {
    return QFileInfo(window_->CurrentImagePath()).fileName().toStdString();
  }

  QTemporaryDir root_;
  QString dir_;
  std::unique_ptr<MainWindow> window_;
  PolygonCanvas* canvas_ = nullptr;
};

TEST_F(MainWindowUnsavedTest, FailedSaveBlocksNavigationUntilDiscarded)
{
  BreakLabels();
  DrawTriangle();

  // Cancel: the image and its polygon stay.
  auto titles = Answering({{QMessageBox::Cancel, {}}}, [&]() { Press(Qt::Key_Right); });
  EXPECT_EQ(titles, (std::vector<std::string>{"Annotations Not Saved"}));
  EXPECT_EQ(Current(), "a.png");
  EXPECT_EQ(window_->CurrentImageIndex(), 0);
  ASSERT_NE(Set(), nullptr);
  EXPECT_EQ(Set()->GetSegments().size(), 1u);

  // Discard: navigation goes on, nothing is written.
  titles = Answering({{QMessageBox::Discard, {}}}, [&]() { Press(Qt::Key_Right); });
  EXPECT_EQ(titles.size(), 1u);
  EXPECT_EQ(Current(), "b.png");
  EXPECT_FALSE(QFile::exists(LabelPath("a")));

  // The discarded state does not ask again on the next image.
  titles = Answering({}, [&]() { Press(Qt::Key_Right); });
  EXPECT_TRUE(titles.empty());
  EXPECT_EQ(Current(), "c.png");
}

TEST_F(MainWindowUnsavedTest, RetryAfterTheFolderIsWritableSaves)
{
  BreakLabels();
  DrawTriangle();

  const auto titles = Answering({{QMessageBox::Retry, [&]() { RestoreLabels(); }}},
                                [&]() { Press(Qt::Key_Right); });
  EXPECT_EQ(titles.size(), 1u);
  EXPECT_EQ(Current(), "b.png");
  const QByteArray saved = ReadFile(LabelPath("a"));
  EXPECT_TRUE(saved.startsWith("0 0.1")) << saved.toStdString();
  EXPECT_EQ(saved.count('\n'), 1);
}

TEST_F(MainWindowUnsavedTest, FailedSaveIsRetriedSilentlyWhenTheFolderRecovered)
{
  BreakLabels();
  DrawTriangle();
  canvas_->FinishCurrentPolygon();  // auto-save fails
  EXPECT_FALSE(QFile::exists(LabelPath("a")));

  RestoreLabels();
  const auto titles = Answering({}, [&]() { Press(Qt::Key_Right); });
  EXPECT_TRUE(titles.empty());
  EXPECT_EQ(Current(), "b.png");
  EXPECT_EQ(ReadFile(LabelPath("a")).count('\n'), 1);
}

TEST_F(MainWindowUnsavedTest, CloseSavesPolygonInProgress)
{
  DrawTriangle();
  EXPECT_TRUE(window_->close());
  EXPECT_FALSE(window_->isVisible());
  const QByteArray saved = ReadFile(LabelPath("a"));
  EXPECT_TRUE(saved.startsWith("0 0.1")) << saved.toStdString();
  EXPECT_EQ(saved.count('\n'), 1);
}

TEST_F(MainWindowUnsavedTest, CloseWithFailedSaveAsks)
{
  BreakLabels();
  DrawTriangle();

  bool closed = true;
  auto titles = Answering({{QMessageBox::Cancel, {}}}, [&]() { closed = window_->close(); });
  EXPECT_EQ(titles, (std::vector<std::string>{"Annotations Not Saved"}));
  EXPECT_FALSE(closed);
  EXPECT_TRUE(window_->isVisible());
  ASSERT_NE(Set(), nullptr);
  EXPECT_EQ(Set()->GetSegments().size(), 1u);

  titles = Answering({{QMessageBox::Discard, {}}}, [&]() { closed = window_->close(); });
  EXPECT_EQ(titles.size(), 1u);
  EXPECT_TRUE(closed);
  EXPECT_FALSE(window_->isVisible());
}

TEST_F(MainWindowUnsavedTest, FailedImageLoadKeepsTheShownImage)
{
  // c.png differs in size from a.png: the canvas must still hold a.png afterwards.
  QImage wide(30, 10, QImage::Format_RGB32);
  wide.fill(Qt::gray);
  ASSERT_TRUE(wide.save(dir_ + "/images/c.png"));
  BreakImage("b.png");
  DrawTriangle();
  canvas_->FinishCurrentPolygon();

  const auto titles = Answering({{QMessageBox::Ok, {}}}, [&]() { Press(Qt::Key_Right); });
  EXPECT_EQ(titles, (std::vector<std::string>{"Error"}));
  EXPECT_EQ(Current(), "a.png");
  EXPECT_EQ(window_->CurrentImageIndex(), 0);
  EXPECT_EQ(canvas_->GetOriginalImageSize(), QSize(20, 10));
  EXPECT_EQ(SegmentCount(), 1u);
  EXPECT_EQ(window_->ImageList().value(window_->CurrentImageIndex()).toStdString(), Current());

  // Navigation goes on from the shown image, not from the broken one.
  Press(Qt::Key_Left);
  EXPECT_EQ(Current(), "c.png");
  EXPECT_EQ(window_->CurrentImageIndex(), 2);
  EXPECT_EQ(canvas_->GetOriginalImageSize(), QSize(30, 10));
}

// The target image cannot be read: nothing is decided about the unsaved annotations, so the
// next attempt to drop them still asks.
TEST_F(MainWindowUnsavedTest, FailedImageLoadDoesNotDiscardUnsavedEdits)
{
  BreakLabels();
  BreakImage("b.png");
  DrawTriangle();

  auto titles = Answering({{QMessageBox::Ok, {}}}, [&]() { Press(Qt::Key_Right); });
  EXPECT_EQ(titles, (std::vector<std::string>{"Error"}));
  EXPECT_EQ(Current(), "a.png");
  EXPECT_EQ(SegmentCount(), 1u);

  bool closed = true;
  titles = Answering({{QMessageBox::Cancel, {}}}, [&]() { closed = window_->close(); });
  EXPECT_EQ(titles, (std::vector<std::string>{"Annotations Not Saved"}));
  EXPECT_FALSE(closed);
  EXPECT_EQ(SegmentCount(), 1u);
}

TEST_F(MainWindowUnsavedTest, RetryThatFailsAgainAsksAgain)
{
  BreakLabels();
  DrawTriangle();

  const auto titles =
      Answering({{QMessageBox::Retry, {}}, {QMessageBox::Retry, [&]() { RestoreLabels(); }}},
                [&]() { Press(Qt::Key_Right); });
  EXPECT_EQ(titles, (std::vector<std::string>{"Annotations Not Saved", "Annotations Not Saved"}));
  EXPECT_EQ(Current(), "b.png");
  EXPECT_EQ(ReadFile(LabelPath("a")).count('\n'), 1);
}

// Save without polygons writes an empty label file ("reviewed, no objects"); when it failed,
// the retry must write that marker too, not follow the auto-save rule (which creates nothing).
TEST_F(MainWindowUnsavedTest, FailedExplicitSaveIsRetriedAsExplicit)
{
  BreakLabels();
  const auto titles = Answering({{QMessageBox::Ok, {}}}, [&]() { window_->Save(); });
  EXPECT_EQ(titles, (std::vector<std::string>{"Save Failed"}));

  RestoreLabels();
  EXPECT_TRUE(Answering({}, [&]() { Press(Qt::Key_Right); }).empty());
  EXPECT_EQ(Current(), "b.png");
  EXPECT_TRUE(QFile::exists(LabelPath("a")));
  EXPECT_TRUE(ReadFile(LabelPath("a")).isEmpty());
}

// An extension change drops the shown image from the list; Cancel keeps it with its polygon.
TEST_F(MainWindowUnsavedTest, ExtensionChangeCancelKeepsTheImage)
{
  BreakLabels();
  DrawTriangle();
  canvas_->FinishCurrentPolygon();

  ProjectConfig config = window_->Config();
  config.SetImageExtensions({"webp"});
  const auto titles =
      Answering({{QMessageBox::Cancel, {}}}, [&]() { window_->ApplyProjectConfigEdits(config); });
  EXPECT_EQ(titles, (std::vector<std::string>{"Annotations Not Saved"}));
  EXPECT_TRUE(window_->ImageList().isEmpty());
  EXPECT_EQ(Current(), "a.png");
  EXPECT_EQ(SegmentCount(), 1u);
  EXPECT_FALSE(canvas_->pixmap().isNull());
  EXPECT_EQ(window_->statusBar()->currentMessage(), "Image kept: annotations not saved");
}

// An extension change whose first image cannot be read keeps the shown image and says why
// (not "annotations not saved": nothing was unsaved).
TEST_F(MainWindowUnsavedTest, ExtensionChangeToUnreadableImageSaysSo)
{
  QFile broken(dir_ + "/images/d.jpg");
  ASSERT_TRUE(broken.open(QIODevice::WriteOnly));
  broken.write("not an image");
  broken.close();

  ProjectConfig config = window_->Config();
  config.SetImageExtensions({"jpg"});
  const auto titles =
      Answering({{QMessageBox::Ok, {}}}, [&]() { window_->ApplyProjectConfigEdits(config); });
  EXPECT_EQ(titles, (std::vector<std::string>{"Error"}));
  EXPECT_EQ(Current(), "a.png");
  EXPECT_EQ(window_->statusBar()->currentMessage(), "Image kept: d.jpg could not be read");
}

// PS-909 + PS-902: unsaved edits of an image moved to the trash belong to that image. They are
// not retried or asked about afterwards, and nothing writes labels/<removed>.txt again.
TEST_F(MainWindowUnsavedTest, RemovedImageDropsItsUnsavedEdits)
{
  BreakLabels();
  DrawTriangle();
  canvas_->FinishCurrentPolygon();  // auto-save fails
  RestoreLabels();

  auto titles =
      Answering({{QMessageBox::Yes, {}}}, [&]() { window_->RemoveCurrentImageFromProject(); });
  EXPECT_EQ(titles, (std::vector<std::string>{"Remove Image from Project"}));
  EXPECT_EQ(Current(), "b.png");
  EXPECT_FALSE(QFile::exists(dir_ + "/images/a.png"));

  titles = Answering({}, [&]() { window_->RefreshProject(); });
  EXPECT_TRUE(titles.empty());
  titles = Answering({}, [&]() { Press(Qt::Key_Right); });
  EXPECT_TRUE(titles.empty());
  EXPECT_EQ(Current(), "c.png");
  bool closed = false;
  titles = Answering({}, [&]() { closed = window_->close(); });
  EXPECT_TRUE(titles.empty());
  EXPECT_TRUE(closed);
  EXPECT_FALSE(QFile::exists(LabelPath("a")));
}

// The same when the next image cannot be read and the canvas is cleared instead.
TEST_F(MainWindowUnsavedTest, RemovedImageWithUnreadableNextImageAsksNothing)
{
  BreakLabels();
  DrawTriangle();
  canvas_->FinishCurrentPolygon();  // auto-save fails
  RestoreLabels();
  BreakImage("b.png");

  auto titles = Answering({{QMessageBox::Yes, {}}, {QMessageBox::Ok, {}}},
                          [&]() { window_->RemoveCurrentImageFromProject(); });
  EXPECT_EQ(titles, (std::vector<std::string>{"Remove Image from Project", "Error"}));
  EXPECT_TRUE(window_->CurrentImagePath().isEmpty());
  EXPECT_EQ(window_->CurrentImageIndex(), -1);

  bool closed = false;
  titles = Answering({}, [&]() { closed = window_->close(); });
  EXPECT_TRUE(titles.empty());
  EXPECT_TRUE(closed);
  EXPECT_FALSE(QFile::exists(LabelPath("a")));
}
