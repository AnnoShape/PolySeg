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

TEST(ClassLookupTest, DetectionClassNameWinsOverId)
{
  ProjectConfig config;
  config.AddClass("car", Qt::red);     // id 0
  config.AddClass("person", Qt::blue); // id 1

  DetectionClass resolved = ResolveDetectionClass(config, "car", 1);
  EXPECT_EQ(resolved.id, 0);
  EXPECT_EQ(resolved.name, "car");
  EXPECT_FALSE(resolved.created);

  // An unknown name is created even with a known id: never relabelled.
  resolved = ResolveDetectionClass(config, "bike", 0);
  EXPECT_TRUE(resolved.created);
  EXPECT_EQ(resolved.name, "bike");
  EXPECT_EQ(resolved.id, config.GetClasses().last().id);
  EXPECT_EQ(ResolveDetectionClass(config, "bike", -1).id, resolved.id);

  // Names match exactly.
  EXPECT_TRUE(ResolveDetectionClass(config, "Car", -1).created);
}

TEST(ClassLookupTest, DetectionClassWithoutNameUsesProjectClassId)
{
  ProjectConfig config;
  for (int i = 0; i < 3; ++i) config.AddClass(QString("c%1").arg(i), Qt::gray);  // ids 0..2
  config.RemoveClass(0);
  config.MoveClass(2, -1);  // c2 (2), c1 (1): position 1 is c1

  DetectionClass resolved = ResolveDetectionClass(config, "", 1);
  EXPECT_EQ(resolved.id, 1);
  EXPECT_EQ(resolved.name, "c1");
  EXPECT_FALSE(resolved.created);

  // Unknown id: "Class_<id>", created once and found by name afterwards.
  resolved = ResolveDetectionClass(config, "", 0);
  EXPECT_TRUE(resolved.created);
  EXPECT_EQ(resolved.name, "Class_0");
  EXPECT_EQ(ResolveDetectionClass(config, "", 0).id, resolved.id);

  // Neither name nor id: "Unnamed", created once.
  resolved = ResolveDetectionClass(config, "", -1);
  EXPECT_TRUE(resolved.created);
  EXPECT_EQ(resolved.name, "Unnamed");
  EXPECT_FALSE(ResolveDetectionClass(config, "", -1).created);
  EXPECT_EQ(config.GetClasses().size(), 4);
}

TEST(ClassLookupTest, DetectionClassIdAcceptsNumbersAndDigitStrings)
{
  EXPECT_EQ(DetectionClassId(QJsonValue(1)), 1);
  EXPECT_EQ(DetectionClassId(QJsonValue(0)), 0);
  EXPECT_EQ(DetectionClassId(QJsonValue(2.0)), 2);
  EXPECT_EQ(DetectionClassId(QJsonValue("1")), 1);
  EXPECT_EQ(DetectionClassId(QJsonValue("007")), 7);

  EXPECT_EQ(DetectionClassId(QJsonValue()), -1);
  EXPECT_EQ(DetectionClassId(QJsonValue(QJsonValue::Undefined)), -1);
  EXPECT_EQ(DetectionClassId(QJsonValue(-1)), -1);
  EXPECT_EQ(DetectionClassId(QJsonValue(1.5)), -1);
  EXPECT_EQ(DetectionClassId(QJsonValue(1e12)), -1);
  EXPECT_EQ(DetectionClassId(QJsonValue(true)), -1);
  EXPECT_EQ(DetectionClassId(QJsonValue("")), -1);
  EXPECT_EQ(DetectionClassId(QJsonValue("-1")), -1);
  EXPECT_EQ(DetectionClassId(QJsonValue(" 1")), -1);
  EXPECT_EQ(DetectionClassId(QJsonValue("1.0")), -1);
  EXPECT_EQ(DetectionClassId(QJsonValue("car")), -1);
  EXPECT_EQ(DetectionClassId(QJsonValue("99999999999")), -1);

  // A string id selects the project class like a numeric one.
  ProjectConfig config;
  config.AddClass("c0", Qt::gray);
  config.AddClass("c1", Qt::gray);
  const DetectionClass resolved =
      ResolveDetectionClass(config, "", DetectionClassId(QJsonValue("1")));
  EXPECT_EQ(resolved.name, "c1");
  EXPECT_FALSE(resolved.created);
}

// PS-901: ids left in label files by a removed class are named, not hidden.
TEST(ClassLookupTest, UnknownClassesAreListedById)
{
  const QVector<ProjectClass> classes = ReorderedClasses();
  const QMap<int, int> counts = {{2, 4}, {7, 1}, {3, 2}, {5, 1}};
  EXPECT_EQ(UnknownClassName(7), "unknown class 7");
  EXPECT_EQ(UnknownClassIds(classes, counts), (QList<int>{3, 7}));
  EXPECT_EQ(UnknownClassSummary(classes, counts), "2 x unknown class 3, 1 x unknown class 7");
  EXPECT_TRUE(UnknownClassSummary(classes, {{2, 4}, {5, 1}}).isEmpty());
  EXPECT_TRUE(UnknownClassSummary(classes, {}).isEmpty());
  EXPECT_EQ(UnknownClassIds({}, {{0, 1}}), (QList<int>{0}));
}
