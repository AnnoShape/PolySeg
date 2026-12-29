// MainWindow image list dock, Go to Image and resume at the last image (PS-906).
// main() lives in mainwindow_test.cpp (QSettings redirection).

#include <gtest/gtest.h>
#include <segcore/annotation_set.h>

#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QLineEdit>
#include <QListView>
#include <QMessageBox>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

#include <functional>
#include <memory>
#include <string>

#include "imagelistdock.h"
#include "imagelistmodel.h"
#include "mainwindow.h"
#include "polygoncanvas.h"

class MainWindowImageListTest : public ::testing::Test
{
 protected:
  void SetUp() override
  {
    ASSERT_TRUE(root_.isValid());
    dir_ = root_.path() + "/List";
    ASSERT_TRUE(QDir().mkpath(dir_ + "/images"));
    ASSERT_TRUE(QDir().mkpath(dir_ + "/labels"));
    for (const char* name : {"a", "b", "c"})
    {
      QImage image(20, 10, QImage::Format_RGB32);
      image.fill(Qt::gray);
      ASSERT_TRUE(image.save(dir_ + "/images/" + name + ".png"));
    }
    WriteFile(dir_ + "/labels/a.txt", "0 0.25 0.25 0.75 0.25 0.75 0.75\n");
    WriteFile(dir_ + "/labels/c.meta", "0 0.25 0.25 0.75 0.25 0.75 0.75\n");

    ProjectConfig config;
    config.SetProjectName("List");
    config.AddClass("leg", QColor(10, 20, 30));
    project_file_ = dir_ + "/List.polyseg";
    ASSERT_TRUE(config.SaveToFile(project_file_));

    QSettings settings("PolySeg", "PolySeg");
    settings.clear();
    settings.sync();
    OpenWindow();
  }

  void TearDown() override { window_.reset(); }

  // Opens a new window on the project as the last project; keeps the other settings, so the
  // stored last image survives.
  void OpenWindow()
  {
    window_.reset();
    QSettings settings("PolySeg", "PolySeg");
    settings.setValue("lastProject", project_file_);
    settings.sync();
    window_ = std::make_unique<MainWindow>();
    window_->show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(window_.get()));
    canvas_ = window_->findChild<PolygonCanvas*>();
    dock_ = window_->findChild<ImageListDock*>();
    ASSERT_NE(canvas_, nullptr);
    ASSERT_NE(dock_, nullptr);
    model_ = qobject_cast<ImageListModel*>(dock_->FilterModel()->sourceModel());
    ASSERT_NE(model_, nullptr);
  }

  static void WriteFile(const QString& path, const QByteArray& content)
  {
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly)) << path.toStdString();
    ASSERT_EQ(file.write(content), content.size());
  }

  // Runs `action` and closes every message box it opens.
  static void ClosingBoxes(const std::function<void()>& action)
  {
    QTimer driver;
    driver.setInterval(10);
    QObject::connect(&driver, &QTimer::timeout,
                     []()
                     {
                       auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                       if (box != nullptr)
                         box->done(QMessageBox::Ok);
                     });
    driver.start();
    action();
    driver.stop();
  }

  std::string Current() const
  {
    return QFileInfo(window_->CurrentImagePath()).fileName().toStdString();
  }

  // Row of the full list that the dock marks as shown; -1 when none.
  int MarkedRow() const
  {
    const QModelIndex index = dock_->View()->currentIndex();
    return index.isValid() ? dock_->FilterModel()->mapToSource(index).row() : -1;
  }

  QTemporaryDir root_;
  QString dir_;
  QString project_file_;
  std::unique_ptr<MainWindow> window_;
  PolygonCanvas* canvas_ = nullptr;
  ImageListDock* dock_ = nullptr;
  ImageListModel* model_ = nullptr;
};

TEST_F(MainWindowImageListTest, ListShowsImagesWithStates)
{
  ASSERT_EQ(model_->Images(), (QStringList{"a.png", "b.png", "c.png"}));
  EXPECT_EQ(model_->StateAt(0), ImageState::kAnnotated);
  EXPECT_EQ(model_->StateAt(1), ImageState::kUntouched);
  EXPECT_EQ(model_->StateAt(2), ImageState::kPendingReview);
  EXPECT_EQ(MarkedRow(), 0);
}

TEST_F(MainWindowImageListTest, ActivatingAnItemShowsThatImage)
{
  emit dock_->ImageActivated(2);
  EXPECT_EQ(Current(), "c.png");
  EXPECT_EQ(MarkedRow(), 2);
  // Keyboard navigation moves the mark too.
  QTest::keyClick(canvas_, Qt::Key_Left);
  EXPECT_EQ(Current(), "b.png");
  EXPECT_EQ(MarkedRow(), 1);
}

TEST_F(MainWindowImageListTest, ActivatingSavesThePolygonBeingDrawn)
{
  emit dock_->ImageActivated(1);
  auto* set = dynamic_cast<segcore::AnnotationSet*>(canvas_->GetAnnotationSet());
  ASSERT_NE(set, nullptr);
  const segcore::SegmentId id = set->BeginSegment(0);
  set->AddPoint(id, {2, 2});
  set->AddPoint(id, {10, 2});
  set->AddPoint(id, {10, 8});

  emit dock_->ImageActivated(0);
  EXPECT_EQ(Current(), "a.png");
  EXPECT_TRUE(QFileInfo::exists(dir_ + "/labels/b.txt"));
  EXPECT_EQ(model_->StateAt(1), ImageState::kAnnotated);
}

// Activating a row that does not show another image (here the shown one, while the list
// selection had moved) marks the shown image again, so the list never points elsewhere.
TEST_F(MainWindowImageListTest, ActivationWithoutImageChangeKeepsTheMark)
{
  ASSERT_EQ(Current(), "a.png");
  dock_->View()->setCurrentIndex(dock_->FilterModel()->mapFromSource(model_->index(2)));
  ASSERT_EQ(MarkedRow(), 2);
  emit dock_->ImageActivated(0);
  EXPECT_EQ(Current(), "a.png");
  EXPECT_EQ(MarkedRow(), 0);
}

TEST_F(MainWindowImageListTest, SaveAndApproveUpdateTheState)
{
  emit dock_->ImageActivated(1);
  // Save without polygons marks the image as reviewed with no objects.
  ClosingBoxes([this]() { window_->Save(); });
  EXPECT_EQ(model_->StateAt(1), ImageState::kReviewedEmpty);

  emit dock_->ImageActivated(2);
  ASSERT_EQ(model_->StateAt(2), ImageState::kPendingReview);
  // The last unreviewed image: Next Unreviewed reports that the review is complete.
  ClosingBoxes([this]() { window_->ApproveCurrentAnnotations(); });
  EXPECT_EQ(model_->StateAt(2), ImageState::kReviewedEmpty);
}

TEST_F(MainWindowImageListTest, StateFilterHidesOtherImages)
{
  dock_->StateFilterCombo()->setCurrentIndex(
      dock_->StateFilterCombo()->findData(static_cast<int>(ImageState::kPendingReview)));
  ASSERT_EQ(dock_->FilterModel()->rowCount(), 1);
  EXPECT_EQ(MarkedRow(), -1);
  dock_->NameFilterEdit()->setText("zzz");
  EXPECT_EQ(dock_->FilterModel()->rowCount(), 0);
}

TEST_F(MainWindowImageListTest, GoToAcceptsNumberAndName)
{
  EXPECT_TRUE(window_->GoToImageInput("3"));
  EXPECT_EQ(Current(), "c.png");
  EXPECT_TRUE(window_->GoToImageInput("b"));
  EXPECT_EQ(Current(), "b.png");
  EXPECT_FALSE(window_->GoToImageInput("9"));
  EXPECT_EQ(Current(), "b.png");
}

TEST_F(MainWindowImageListTest, GoToHasAConfigurableShortcut)
{
  QAction* go_to = nullptr;
  for (QAction* action : window_->findChildren<QAction*>())
  {
    if (action->objectName() == "actionGoToImage")
      go_to = action;
  }
  ASSERT_NE(go_to, nullptr);
  EXPECT_EQ(go_to->shortcut(), QKeySequence("Ctrl+J"));
}

TEST_F(MainWindowImageListTest, ReopeningResumesAtTheLastImage)
{
  emit dock_->ImageActivated(2);
  OpenWindow();
  EXPECT_EQ(Current(), "c.png");
  EXPECT_EQ(MarkedRow(), 2);

  // The image is gone: the project opens at the first image.
  window_.reset();
  ASSERT_TRUE(QFile::remove(dir_ + "/images/c.png"));
  OpenWindow();
  EXPECT_EQ(Current(), "a.png");
}

TEST_F(MainWindowImageListTest, RescanAddsNewImagesToTheList)
{
  emit dock_->ImageActivated(1);
  QImage image(20, 10, QImage::Format_RGB32);
  image.fill(Qt::white);
  ASSERT_TRUE(image.save(dir_ + "/images/0.png"));
  // Add Images with no file only rescans the images folder.
  ClosingBoxes([this]() { window_->AddImageFiles({}); });
  ASSERT_EQ(model_->Images(), (QStringList{"0.png", "a.png", "b.png", "c.png"}));
  EXPECT_EQ(model_->StateAt(1), ImageState::kAnnotated);
  // The shown image moved one row down, and so did its mark.
  EXPECT_EQ(Current(), "b.png");
  EXPECT_EQ(MarkedRow(), 2);
}

TEST_F(MainWindowImageListTest, ClickingAFilteredRowShowsThatImageAndFocusesTheCanvas)
{
  dock_->NameFilterEdit()->setText("c");
  ASSERT_EQ(dock_->FilterModel()->rowCount(), 1);
  QListView* view = dock_->View();
  const QRect row = view->visualRect(dock_->FilterModel()->index(0, 0));
  ASSERT_TRUE(row.isValid());
  QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::NoModifier, row.center());
  EXPECT_EQ(Current(), "c.png");
  EXPECT_EQ(MarkedRow(), 2);
  // Canvas keys (numbers, Delete, Enter) go to the canvas again, not to the list.
  EXPECT_EQ(window_->focusWidget(), canvas_);
}

TEST_F(MainWindowImageListTest, ListKeysStayInAFloatingDock)
{
  dock_->setFloating(true);
  dock_->show();
  ASSERT_TRUE(QTest::qWaitForWindowExposed(dock_));
  QListView* view = dock_->View();
  view->setFocus();
  // End moves in the list; it does not switch to the last image behind it.
  QTest::keyClick(view, Qt::Key_End);
  EXPECT_EQ(Current(), "a.png");
  EXPECT_EQ(view->currentIndex().row(), 2);
}
