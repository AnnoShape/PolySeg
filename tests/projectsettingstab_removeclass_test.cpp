// Removing a class in Project Settings (PS-901): the tab counts the polygons of
// the class and records what happens to them; it never writes a label file.
// Linked into classguidelines_ui_tests, which provides the QApplication.

#include <gtest/gtest.h>

#include <QColor>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include "classidrewrite.h"
#include "projectconfig.h"
#include "projectsettingstab.h"

namespace
{

constexpr char kTriangle[] = " 0.1 0.1 0.9 0.1 0.5 0.9\n";

class ProjectSettingsTabRemoveClassTest : public ::testing::Test
{
 protected:
  void SetUp() override
  {
    ASSERT_TRUE(project_.isValid());
    ASSERT_TRUE(QDir().mkpath(project_.path() + "/labels"));
    config_.AddClass("leg", QColor(Qt::red));     // id 0
    config_.AddClass("arm", QColor(Qt::blue));    // id 1
    config_.AddClass("head", QColor(Qt::green));  // id 2
    Write("a.txt", QByteArray("0") + kTriangle + "1" + kTriangle + "0" + kTriangle);
    Write("b.txt", QByteArray("1") + kTriangle);
    Write("b.meta", QByteArray("0") + kTriangle);
  }

  void Write(const QString& name, const QByteArray& bytes)
  {
    QFile f(project_.path() + "/labels/" + name);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write(bytes);
  }

  QByteArray Read(const QString& name) const
  {
    QFile f(project_.path() + "/labels/" + name);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
  }

  QTemporaryDir project_;
  ProjectConfig config_;
};

}  // namespace

TEST_F(ProjectSettingsTabRemoveClassTest, CountsPolygonsAndImages)
{
  ProjectSettingsTab tab(config_, project_.path());
  const classids::ClassCount leg = tab.ClassUsageCount(0);
  EXPECT_EQ(leg.label_polygons, 2);
  EXPECT_EQ(leg.label_files, 1);
  EXPECT_EQ(leg.meta_polygons, 1);
  EXPECT_EQ(tab.ClassUsageCount(1).label_files, 2);
  EXPECT_FALSE(tab.ClassUsageCount(2).IsUsed());
}

TEST_F(ProjectSettingsTabRemoveClassTest, ReassignIsRecordedNotWritten)
{
  const QByteArray before = Read("a.txt");
  ProjectSettingsTab tab(config_, project_.path());
  ASSERT_TRUE(tab.RemoveClassAt(0, 1));  // leg -> arm
  EXPECT_EQ(config_.GetClasses().size(), 2);
  EXPECT_EQ(config_.GetClass(0), nullptr);
  EXPECT_EQ(tab.PendingClassRemap(), (QMap<int, int>{{0, 1}}));
  // Counted with the pending reassignment, written only when the settings are saved.
  EXPECT_EQ(tab.ClassUsageCount(1).label_polygons, 4);
  EXPECT_EQ(Read("a.txt"), before);

  // Removing arm afterwards takes the reassigned polygons along.
  ASSERT_TRUE(tab.RemoveClassAt(0, classids::kDeletePolygons));
  EXPECT_EQ(tab.PendingClassRemap(), (QMap<int, int>{{0, -1}, {1, -1}}));
}

TEST_F(ProjectSettingsTabRemoveClassTest, UnusedClassNeedsNoLabelChange)
{
  ProjectSettingsTab tab(config_, project_.path());
  ASSERT_TRUE(tab.RemoveClassAt(2, classids::kDeletePolygons));
  EXPECT_TRUE(tab.PendingClassRemap().isEmpty());
  EXPECT_EQ(config_.GetClasses().size(), 2);
}

TEST_F(ProjectSettingsTabRemoveClassTest, InvalidRemovalChangesNothing)
{
  ProjectSettingsTab tab(config_, project_.path());
  EXPECT_FALSE(tab.RemoveClassAt(0, 0));   // onto itself
  EXPECT_FALSE(tab.RemoveClassAt(0, 42));  // no such class
  EXPECT_FALSE(tab.RemoveClassAt(7, 1));   // no such row
  EXPECT_EQ(config_.GetClasses().size(), 3);
  EXPECT_TRUE(tab.PendingClassRemap().isEmpty());
}

TEST_F(ProjectSettingsTabRemoveClassTest, NoProjectDirectoryCountsNothing)
{
  ProjectSettingsTab tab(config_, QString());
  EXPECT_FALSE(tab.ClassUsageCount(0).IsUsed());
  ASSERT_TRUE(tab.RemoveClassAt(0, 1));
  EXPECT_TRUE(tab.PendingClassRemap().isEmpty());
}
