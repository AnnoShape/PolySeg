// MainWindow object list dock and the Move Polygon keys.
// main() lives in mainwindow_test.cpp (QSettings redirection).

#include <gtest/gtest.h>
#include <segcore/iannotation_set.h>

#include <QAction>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QLabel>
#include <QSettings>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QTest>
#include <QTreeView>

#include <memory>

#include "mainwindow.h"
#include "objectlist.h"
#include "polygoncanvas.h"
#include "projectconfig.h"

class MainWindowObjectListTest : public ::testing::Test
{
 protected:
  void SetUp() override
  {
    ASSERT_TRUE(root_.isValid());
    dir_ = root_.path() + "/Objects";
    ASSERT_TRUE(QDir().mkpath(dir_ + "/images"));
    ASSERT_TRUE(QDir().mkpath(dir_ + "/labels"));
    for (const char* name : {"a", "b"})
    {
      QImage image(100, 100, QImage::Format_RGB32);
      image.fill(Qt::gray);
      ASSERT_TRUE(image.save(dir_ + "/images/" + name + ".png"));
    }
    QFile label(dir_ + "/labels/a.txt");
    ASSERT_TRUE(label.open(QIODevice::WriteOnly));
    label.write("0 0.1 0.1 0.3 0.1 0.3 0.3 0.1 0.3\n7 0.5 0.5 0.9 0.5 0.9 0.9\n");
    label.close();

    ProjectConfig config;
    config.SetProjectName("Objects");
    config.AddClass("leg", QColor(10, 20, 30));
    ASSERT_TRUE(config.SaveToFile(dir_ + "/Objects.polyseg"));
    QSettings settings("PolySeg", "PolySeg");
    settings.clear();
    settings.setValue("lastProject", dir_ + "/Objects.polyseg");
    settings.sync();
    window_ = std::make_unique<MainWindow>();
    window_->show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(window_.get()));
    canvas_ = window_->findChild<PolygonCanvas*>();
    dock_ = window_->findChild<ObjectListDock*>();
    ASSERT_NE(dock_, nullptr);
    model_ = window_->findChild<ObjectListModel*>();
    ASSERT_NE(model_, nullptr);
  }

  segcore::SegmentId Selected() const
  {
    return canvas_->GetAnnotationSet()->GetSelectedSegmentId();
  }
  bool StatusBarShows(const QString& text) const
  {
    for (const QLabel* label : window_->statusBar()->findChildren<QLabel*>())
    {
      if (label->text().contains(text) && label->isVisible())
        return true;
    }
    return false;
  }

  QTemporaryDir root_;
  QString dir_;
  std::unique_ptr<MainWindow> window_;
  PolygonCanvas* canvas_ = nullptr;
  ObjectListDock* dock_ = nullptr;
  ObjectListModel* model_ = nullptr;
};

TEST_F(MainWindowObjectListTest, ListsTheObjectsOfTheShownImage)
{
  ASSERT_EQ(model_->rowCount(), 2);
  EXPECT_EQ(model_->Objects()[0].class_name, "leg");
  EXPECT_EQ(model_->Objects()[0].points, 4);
  EXPECT_NEAR(model_->Objects()[0].area, 400.0, 0.1);
  EXPECT_EQ(model_->Objects()[1].class_name, "class 7");  // no such class in the project
  window_->findChild<QAction*>("actionNextImage")->trigger();
  EXPECT_EQ(model_->rowCount(), 0);
}

TEST_F(MainWindowObjectListTest, SelectionIsSharedWithTheCanvas)
{
  const auto& objects = model_->Objects();
  dock_->View()->setCurrentIndex(model_->index(1, 0));
  EXPECT_EQ(Selected(), objects[1].id);
  canvas_->SelectPolygon(QPointF(20, 20));
  EXPECT_EQ(dock_->View()->currentIndex().row(), 0);
  canvas_->DeselectAll();
  EXPECT_FALSE(dock_->View()->selectionModel()->hasSelection());

  dock_->View()->setCurrentIndex(model_->index(1, 0));
  window_->findChild<QAction*>("actionDelete")->trigger();
  ASSERT_EQ(model_->rowCount(), 1);
  EXPECT_EQ(model_->Objects()[0].class_name, "leg");
  window_->Undo();
  EXPECT_EQ(model_->rowCount(), 2);
}

TEST_F(MainWindowObjectListTest, CheckBoxHidesTheObjectAndTheStatusBarSaysSo)
{
  const segcore::SegmentId id = model_->Objects()[0].id;
  ASSERT_TRUE(model_->setData(model_->index(0, 0), Qt::Unchecked, Qt::CheckStateRole));
  EXPECT_TRUE(canvas_->IsObjectHidden(id));
  EXPECT_FALSE(model_->Objects()[0].visible);
  EXPECT_TRUE(StatusBarShows("Hidden objects: 1"));
  ASSERT_TRUE(model_->setData(model_->index(0, 0), Qt::Checked, Qt::CheckStateRole));
  EXPECT_FALSE(canvas_->IsObjectHidden(id));
  EXPECT_FALSE(StatusBarShows("Hidden objects"));
}

TEST_F(MainWindowObjectListTest, KeysMoveTheSelectedPolygonAndSave)
{
  canvas_->SelectObject(model_->Objects()[0].id);
  canvas_->setFocus();
  QTest::keyClick(window_.get(), Qt::Key_Right, Qt::AltModifier);
  QTest::keyClick(window_.get(), Qt::Key_Down, Qt::AltModifier | Qt::ShiftModifier);
  const segcore::Point2D first = canvas_->GetAnnotationSet()->GetSegments()[0].points[0];
  EXPECT_NEAR(first.x, 11.0, 1e-3);
  EXPECT_NEAR(first.y, 20.0, 1e-3);
  EXPECT_EQ(model_->rowCount(), 2);  // still the same image
  QFile label(dir_ + "/labels/a.txt");
  ASSERT_TRUE(label.open(QIODevice::ReadOnly));
  EXPECT_TRUE(label.readAll().startsWith("0 0.110000 0.200000 "));
}
