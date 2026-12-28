#include "classlookup.h"

#include <gtest/gtest.h>

#include "projectconfig.h"

namespace
{

ProjectClass MakeClass(int id, int index, const QString& name, const QColor& color)
{
  ProjectClass pc;
  pc.id = id;
  pc.index = index;
  pc.name = name;
  pc.color = color;
  return pc;
}

// Ids that are neither list positions nor ProjectClass::index values: what a project
// looks like after classes were removed and reordered.
QVector<ProjectClass> ReorderedClasses()
{
  return {MakeClass(5, 0, "leg", Qt::red), MakeClass(2, 1, "arm", Qt::green),
          MakeClass(9, 2, "head", Qt::blue)};
}

}  // namespace

TEST(ClassLookupTest, FindsClassById)
{
  const QVector<ProjectClass> classes = ReorderedClasses();
  ASSERT_NE(FindClassById(classes, 9), nullptr);
  EXPECT_EQ(FindClassById(classes, 9)->name, "head");
  EXPECT_EQ(FindClassById(classes, 2)->name, "arm");
  EXPECT_EQ(FindClassById(classes, 0), nullptr);
  EXPECT_EQ(FindClassById(classes, 1), nullptr);
  EXPECT_EQ(FindClassById({}, 5), nullptr);
}

TEST(ClassLookupTest, PositionIsListOrderNotId)
{
  const QVector<ProjectClass> classes = ReorderedClasses();
  EXPECT_EQ(ClassPositionById(classes, 5), 0);
  EXPECT_EQ(ClassPositionById(classes, 2), 1);
  EXPECT_EQ(ClassPositionById(classes, 9), 2);
  EXPECT_EQ(ClassPositionById(classes, 3), -1);
}

TEST(ClassLookupTest, ColorTableIsIndexedById)
{
  const QVector<QColor> table = ClassColorTableById(ReorderedClasses(), Qt::gray);
  ASSERT_EQ(table.size(), 10);
  EXPECT_EQ(table[5], QColor(Qt::red));
  EXPECT_EQ(table[2], QColor(Qt::green));
  EXPECT_EQ(table[9], QColor(Qt::blue));
  // Ids without a class (removed ones and the list positions 0 and 1) get the fallback
  EXPECT_EQ(table[0], QColor(Qt::gray));
  EXPECT_EQ(table[1], QColor(Qt::gray));
  EXPECT_EQ(table[3], QColor(Qt::gray));
}

TEST(ClassLookupTest, ColorTableFollowsRemovedAndMovedClasses)
{
  ProjectConfig config;
  config.AddClass("leg", Qt::red);    // id 0
  config.AddClass("arm", Qt::green);  // id 1
  config.AddClass("head", Qt::blue);  // id 2
  config.RemoveClass(0);
  config.MoveClass(2, -1);  // head before arm: index 0 = head (id 2), index 1 = arm (id 1)
  ASSERT_EQ(config.GetClasses()[0].id, 2);

  const QVector<QColor> table = ClassColorTableById(config.GetClasses());
  EXPECT_EQ(table.value(1), QColor(Qt::green));
  EXPECT_EQ(table.value(2), QColor(Qt::blue));
  EXPECT_EQ(table.value(0), QColor(Qt::red));  // fallback, the class of id 0 is gone
  EXPECT_EQ(ClassPositionText(config.GetClasses(), 1), "arm [2/2]");
  EXPECT_EQ(ClassPositionText(config.GetClasses(), 2), "head [1/2]");
  EXPECT_TRUE(ClassPositionText(config.GetClasses(), 0).isEmpty());
}

TEST(ClassLookupTest, NamesAreIndexedById)
{
  const QStringList names = ClassNamesById(ReorderedClasses());
  ASSERT_EQ(names.size(), 10);
  EXPECT_EQ(names[5], "leg");
  EXPECT_EQ(names[2], "arm");
  EXPECT_EQ(names[9], "head");
  EXPECT_TRUE(names[0].isEmpty());
  EXPECT_TRUE(names[1].isEmpty());
}

TEST(ClassLookupTest, NegativeIdsAreSkipped)
{
  const QVector<ProjectClass> classes = {MakeClass(-1, 0, "broken", Qt::black),
                                         MakeClass(1, 1, "arm", Qt::green)};
  EXPECT_EQ(ClassColorTableById(classes).size(), 2);
  EXPECT_EQ(ClassNamesById(classes).size(), 2);
}

TEST(ClassLookupTest, PositionTextUsesListPosition)
{
  const QVector<ProjectClass> classes = ReorderedClasses();
  EXPECT_EQ(ClassPositionText(classes, 5), "leg [1/3]");
  EXPECT_EQ(ClassPositionText(classes, 2), "arm [2/3]");
  EXPECT_EQ(ClassPositionText(classes, 9), "head [3/3]");
  EXPECT_TRUE(ClassPositionText(classes, 1).isEmpty());
}

TEST(ClassLookupTest, EmptyClassList)
{
  const QVector<ProjectClass> none;
  EXPECT_EQ(FindClassById(none, 0), nullptr);
  EXPECT_EQ(ClassPositionById(none, 0), -1);
  EXPECT_TRUE(ClassColorTableById(none).isEmpty());
  EXPECT_TRUE(ClassNamesById(none).isEmpty());
  EXPECT_TRUE(ClassPositionText(none, 0).isEmpty());
}
