#include "objectlist.h"

#include <gtest/gtest.h>

#include <QSignalSpy>
#include <QTreeView>

namespace
{

QVector<ObjectListModel::Object> TwoObjects()
{
  return {{7, "cow", Qt::red, 4, 120.5, true}, {9, "hoof", Qt::green, 12, 30.0, false}};
}

}  // namespace

TEST(ObjectListModelTest, ShowsClassPointsAreaAndVisibility)
{
  ObjectListModel model;
  model.SetObjects(TwoObjects());
  ASSERT_EQ(model.rowCount(), 2);
  ASSERT_EQ(model.columnCount(), ObjectListModel::kColumnCount);
  EXPECT_EQ(model.index(0, ObjectListModel::kClassColumn).data().toString(), "1  cow");
  EXPECT_EQ(model.index(1, ObjectListModel::kPointsColumn).data().toInt(), 12);
  EXPECT_EQ(model.index(1, ObjectListModel::kAreaColumn).data().toString(), "30");
  EXPECT_EQ(model.index(0, 0).data(Qt::CheckStateRole).toInt(), Qt::Checked);
  EXPECT_EQ(model.index(1, 0).data(Qt::CheckStateRole).toInt(), Qt::Unchecked);
  EXPECT_EQ(model.index(1, 0).data(Qt::DecorationRole).value<QColor>(), QColor(Qt::green));
  EXPECT_EQ(model.HiddenCount(), 1);
  EXPECT_EQ(model.RowOf(9), 1);
  EXPECT_EQ(model.RowOf(8), -1);
  for (int column = 0; column < model.columnCount(); ++column)
    EXPECT_FALSE(model.headerData(column, Qt::Horizontal).toString().isEmpty());
}

TEST(ObjectListModelTest, ResetsOnlyWhenTheRowsChange)
{
  ObjectListModel model;
  model.SetObjects(TwoObjects());
  QSignalSpy reset(&model, &QAbstractItemModel::modelReset);
  QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);
  auto objects = TwoObjects();
  objects[1].points = 13;
  model.SetObjects(objects);
  EXPECT_EQ(reset.count(), 0);
  EXPECT_EQ(changed.count(), 1);
  objects.removeFirst();
  model.SetObjects(objects);
  EXPECT_EQ(reset.count(), 1);
  EXPECT_EQ(model.rowCount(), 1);
}

TEST(ObjectListModelTest, CheckBoxIsReportedNotApplied)
{
  ObjectListModel model;
  model.SetObjects(TwoObjects());
  QSignalSpy edited(&model, &ObjectListModel::VisibilityEdited);
  EXPECT_TRUE(model.setData(model.index(0, 0), Qt::Unchecked, Qt::CheckStateRole));
  ASSERT_EQ(edited.count(), 1);
  EXPECT_EQ(edited[0][0].value<segcore::SegmentId>(), 7u);
  EXPECT_FALSE(edited[0][1].toBool());
  EXPECT_TRUE(model.Objects()[0].visible);
  EXPECT_FALSE(model.setData(model.index(0, 1), 5));
}

TEST(ObjectListDockTest, ReportsUserSelectionOnly)
{
  ObjectListModel model;
  model.SetObjects(TwoObjects());
  ObjectListDock dock(&model);
  QSignalSpy activated(&dock, &ObjectListDock::ObjectActivated);
  dock.SetSelectedObject(9);
  EXPECT_EQ(dock.View()->currentIndex().row(), 1);
  EXPECT_EQ(activated.count(), 0);
  dock.View()->setCurrentIndex(model.index(0, 0));
  ASSERT_EQ(activated.count(), 1);
  EXPECT_EQ(activated[0][0].value<segcore::SegmentId>(), 7u);
  dock.SetSelectedObject(segcore::kInvalidSegmentId);
  EXPECT_FALSE(dock.View()->selectionModel()->hasSelection());
  EXPECT_EQ(activated.count(), 1);
}
