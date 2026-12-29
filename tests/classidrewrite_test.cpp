// Class id usage and rewriting in label files (PS-901).
#include <gtest/gtest.h>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#include "classidrewrite.h"
#include "labelstore.h"

namespace
{

constexpr char kTriangle[] = "0.100000 0.100000 0.900000 0.100000 0.500000 0.900000";

QByteArray Line(int class_id)
{
  return QByteArray::number(class_id) + " " + kTriangle + "\n";
}

class ClassIdRewriteTest : public ::testing::Test
{
 protected:
  void SetUp() override
  {
    ASSERT_TRUE(dir_.isValid());
    labels_ = dir_.path() + "/labels";
    ASSERT_TRUE(QDir().mkpath(labels_));
  }

  void Write(const QString& name, const QByteArray& bytes)
  {
    QFile f(labels_ + "/" + name);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write(bytes);
  }

  QByteArray Read(const QString& name) const
  {
    QFile f(labels_ + "/" + name);
    if (!f.open(QIODevice::ReadOnly))
      return {};
    return f.readAll();
  }

  // Name and content of every file in the labels directory.
  QMap<QString, QByteArray> Snapshot() const
  {
    QMap<QString, QByteArray> files;
    for (const QString& name : QDir(labels_).entryList(QDir::Files))
      files[name] = Read(name);
    return files;
  }

  // Project with classes 1, 2 and 3:
  //   a.txt     two polygons of 1, one of 2
  //   b.txt     one polygon of 1, one unreadable line
  //   c.txt     one polygon of 3
  //   b.meta    one detection of 1
  //   a.txt.bak a backup with a polygon of 1 (never touched)
  void WriteProject()
  {
    Write("a.txt", Line(1) + Line(2) + Line(1));
    Write("b.txt", Line(1) + "x 0.1 0.2 0.3\n");
    Write("c.txt", Line(3));
    Write("b.meta", Line(1));
    Write("a.txt.bak", Line(1));
  }

  QTemporaryDir dir_;
  QString labels_;
};

}  // namespace

TEST(ClassIdLineTest, ReadsTheLeadingIntegerOnly)
{
  EXPECT_EQ(classids::LineClassId("3 0.1 0.2"), 3);
  EXPECT_EQ(classids::LineClassId("  \t12 0.1 0.2\r"), 12);
  EXPECT_EQ(classids::LineClassId("+4 0.1"), 4);
  EXPECT_EQ(classids::LineClassId(""), -1);
  EXPECT_EQ(classids::LineClassId("   \r"), -1);
  EXPECT_EQ(classids::LineClassId("-1 0.1 0.2"), -1);
  EXPECT_EQ(classids::LineClassId("1.5 0.1 0.2"), -1);
  EXPECT_EQ(classids::LineClassId("x 0.1 0.2"), -1);
}

TEST_F(ClassIdRewriteTest, CountsPolygonsAndImagesPerClass)
{
  WriteProject();
  const classids::ClassUsage usage = classids::CountClassUsage(labels_);

  const classids::ClassCount one = classids::CountFor(usage, 1);
  EXPECT_EQ(one.label_polygons, 3);
  EXPECT_EQ(one.label_files, 2);
  EXPECT_EQ(one.meta_polygons, 1);
  EXPECT_EQ(one.meta_files, 1);
  EXPECT_TRUE(one.IsUsed());

  const classids::ClassCount two = classids::CountFor(usage, 2);
  EXPECT_EQ(two.label_polygons, 1);
  EXPECT_EQ(two.label_files, 1);
  EXPECT_EQ(two.meta_polygons, 0);

  EXPECT_FALSE(classids::CountFor(usage, 7).IsUsed());
}

TEST_F(ClassIdRewriteTest, CountMatchesLabelStoreStatistics)
{
  WriteProject();
  const LabelStore store(dir_.path());
  const LabelStore::Statistics stats = store.ComputeStatistics({"a.png", "b.png", "c.png"});
  const classids::ClassUsage usage = classids::CountClassUsage(labels_);
  for (const int class_id : {1, 2, 3})
  {
    const classids::ClassCount count = classids::CountFor(usage, class_id);
    EXPECT_EQ(count.label_polygons, stats.class_polygon_counts.value(class_id)) << class_id;
    EXPECT_EQ(count.label_files, stats.class_image_counts.value(class_id).size()) << class_id;
  }
}

TEST_F(ClassIdRewriteTest, MissingDirectoryCountsNothing)
{
  const classids::ClassUsage usage = classids::CountClassUsage(dir_.path() + "/none");
  EXPECT_TRUE(usage.label_polygons.isEmpty());
  EXPECT_TRUE(usage.meta_polygons.isEmpty());
  EXPECT_TRUE(classids::RewriteClassIds(dir_.path() + "/none", {{1, 2}}).errors.isEmpty());
}

TEST_F(ClassIdRewriteTest, CountForFollowsPendingMapping)
{
  WriteProject();
  const classids::ClassUsage usage = classids::CountClassUsage(labels_);
  const QMap<int, int> mapping = {{1, 2}};
  const classids::ClassCount two = classids::CountFor(usage, 2, mapping);
  EXPECT_EQ(two.label_polygons, 4);
  // a.txt holds both classes: it is one image, not two.
  EXPECT_EQ(two.label_files, 2);
  EXPECT_EQ(two.meta_polygons, 1);
  EXPECT_FALSE(classids::CountFor(usage, 1, mapping).IsUsed());
}

TEST(ClassIdMappingTest, ComposeRemovalRedirectsEarlierEntries)
{
  QMap<int, int> mapping = classids::ComposeRemoval({}, 1, 2);
  EXPECT_EQ(mapping, (QMap<int, int>{{1, 2}}));
  // Removing 2 into 3 moves the polygons that were going to 2 as well.
  mapping = classids::ComposeRemoval(mapping, 2, 3);
  EXPECT_EQ(mapping, (QMap<int, int>{{1, 3}, {2, 3}}));
  mapping = classids::ComposeRemoval(mapping, 3, classids::kDeletePolygons);
  EXPECT_EQ(mapping, (QMap<int, int>{{1, -1}, {2, -1}, {3, -1}}));
  EXPECT_EQ(classids::ResolveClassId(mapping, 1), classids::kDeletePolygons);
  EXPECT_EQ(classids::ResolveClassId(mapping, 4), 4);
}

TEST(ClassIdTextTest, RewriteKeepsEverythingButTheClassId)
{
  const QByteArray text = "1 0.1 0.2  0.3 0.4\r\n"
                          "  1\t0.5 0.6 0.7 0.8\n"
                          "x 0.1 0.2\n"
                          "\n"
                          "10 0.1 0.2 0.3 0.4\n"
                          "2 0.9 0.9 0.8 0.8";
  int reassigned = 0;
  int deleted = 0;
  const QByteArray out =
      classids::RewriteText(text, {{1, 12}, {2, classids::kDeletePolygons}}, &reassigned, &deleted);
  EXPECT_EQ(out, "12 0.1 0.2  0.3 0.4\r\n"
                 "  12\t0.5 0.6 0.7 0.8\n"
                 "x 0.1 0.2\n"
                 "\n"
                 "10 0.1 0.2 0.3 0.4\n");
  EXPECT_EQ(reassigned, 2);
  EXPECT_EQ(deleted, 1);
  EXPECT_EQ(classids::RewriteText(text, {}), text);
}

TEST_F(ClassIdRewriteTest, ReassignRoundTrip)
{
  WriteProject();
  const classids::RewriteResult result = classids::RewriteClassIds(labels_, {{1, 3}});
  EXPECT_TRUE(result.errors.isEmpty());
  EXPECT_EQ(result.files_changed, 3);  // a.txt, b.txt, b.meta
  EXPECT_EQ(result.polygons_reassigned, 4);
  EXPECT_EQ(result.polygons_deleted, 0);

  EXPECT_EQ(Read("a.txt"), Line(3) + Line(2) + Line(3));
  EXPECT_EQ(Read("b.txt"), Line(3) + "x 0.1 0.2 0.3\n");
  EXPECT_EQ(Read("c.txt"), Line(3));
  EXPECT_EQ(Read("b.meta"), Line(3));
  EXPECT_EQ(Read("a.txt.bak"), Line(1));

  // The rewritten files read back through LabelStore with the new class.
  const LabelStore store(dir_.path());
  const auto segments = store.ReadLabels("a.png", 100, 100);
  ASSERT_TRUE(segments.has_value());
  ASSERT_EQ(segments->size(), 3u);
  EXPECT_EQ((*segments)[0].class_id, 3);
  EXPECT_EQ((*segments)[1].class_id, 2);
  EXPECT_EQ((*segments)[2].class_id, 3);
  const classids::ClassUsage usage = classids::CountClassUsage(labels_);
  EXPECT_FALSE(classids::CountFor(usage, 1).IsUsed());
  EXPECT_EQ(classids::CountFor(usage, 3).label_polygons, 4);
}

TEST_F(ClassIdRewriteTest, DeleteRoundTrip)
{
  WriteProject();
  const classids::RewriteResult result =
      classids::RewriteClassIds(labels_, {{1, classids::kDeletePolygons}});
  EXPECT_TRUE(result.errors.isEmpty());
  EXPECT_EQ(result.files_changed, 3);
  EXPECT_EQ(result.polygons_deleted, 4);

  EXPECT_EQ(Read("a.txt"), Line(2));
  // The unreadable line is kept; it was never a polygon of class 1.
  EXPECT_EQ(Read("b.txt"), "x 0.1 0.2 0.3\n");
  EXPECT_EQ(Read("c.txt"), Line(3));
  // The only detection is gone, so is the .meta: nothing waits for review.
  EXPECT_FALSE(QFile::exists(labels_ + "/b.meta"));
  EXPECT_EQ(Read("a.txt.bak"), Line(1));

  const classids::ClassUsage usage = classids::CountClassUsage(labels_);
  EXPECT_FALSE(classids::CountFor(usage, 1).IsUsed());
  EXPECT_EQ(classids::CountFor(usage, 2).label_polygons, 1);
}

TEST_F(ClassIdRewriteTest, DeletingAllPolygonsKeepsImageReviewed)
{
  Write("only.txt", Line(4) + Line(4));
  classids::RewriteClassIds(labels_, {{4, classids::kDeletePolygons}});
  const LabelStore store(dir_.path());
  EXPECT_EQ(store.GetLabelState("only.png"), LabelStore::LabelState::kReviewedEmpty);
}

TEST_F(ClassIdRewriteTest, EmptyMappingChangesNothing)
{
  WriteProject();
  const QMap<QString, QByteArray> before = Snapshot();
  const classids::RewriteResult result = classids::RewriteClassIds(labels_, {});
  EXPECT_EQ(result.files_changed, 0);
  EXPECT_TRUE(result.errors.isEmpty());
  EXPECT_EQ(Snapshot(), before);
}

TEST_F(ClassIdRewriteTest, UnusedClassChangesNothing)
{
  WriteProject();
  const QMap<QString, QByteArray> before = Snapshot();
  const QDateTime modified = QFileInfo(labels_ + "/a.txt").lastModified();
  const classids::RewriteResult result =
      classids::RewriteClassIds(labels_, {{9, classids::kDeletePolygons}});
  EXPECT_EQ(result.files_changed, 0);
  EXPECT_EQ(Snapshot(), before);
  EXPECT_EQ(QFileInfo(labels_ + "/a.txt").lastModified(), modified);
}

TEST_F(ClassIdRewriteTest, UnreadableFileIsReportedAndOthersAreRewritten)
{
  WriteProject();
  // A dangling symbolic link is listed but cannot be read.
  ASSERT_TRUE(QFile::link(labels_ + "/gone/d.png", labels_ + "/d.txt"));

  const classids::RewriteResult result = classids::RewriteClassIds(labels_, {{1, 2}});
  ASSERT_EQ(result.errors.size(), 1);
  EXPECT_TRUE(result.errors[0].contains("d.txt")) << result.errors[0].toStdString();
  EXPECT_EQ(result.files_changed, 3);
  EXPECT_EQ(Read("a.txt"), Line(2) + Line(2) + Line(2));
}
