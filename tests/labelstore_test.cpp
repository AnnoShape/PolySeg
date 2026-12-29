#include <gtest/gtest.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#include "labelstore.h"

namespace
{

// Label text as written by every PolySeg version since the segcore serializer:
// fixed notation, six decimals, single spaces, '\n' line endings.
constexpr char kLabelText[] =
    "0 0.100000 0.200000 0.300000 0.400000 0.500000 0.600000\n"
    "2 0.250000 0.250000 0.750000 0.250000 0.750000 0.750000 0.250000 0.750000\n";

class LabelStoreTest : public ::testing::Test
{
 protected:
  void SetUp() override
  {
    ASSERT_TRUE(dir_.isValid());
    project_ = dir_.path();
    ASSERT_TRUE(QDir().mkpath(project_ + "/images"));
    store_.SetProjectDirectory(project_);
  }

  void WriteFile(const QString& relative_path, const QByteArray& bytes)
  {
    const QString path = project_ + "/" + relative_path;
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write(bytes);
  }

  QByteArray ReadFile(const QString& relative_path) const
  {
    QFile f(project_ + "/" + relative_path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return f.readAll();
  }

  // Makes the labels directory read-only so that no file can be created in it.
  // Returns false when the permissions are not enforced (e.g. running as root),
  // in which case the caller skips the test.
  bool MakeLabelsDirectoryReadOnly()
  {
    const QString labels = project_ + "/labels";
    QDir().mkpath(labels);
    QFile::setPermissions(labels, QFileDevice::ReadOwner | QFileDevice::ExeOwner);
    QFile probe(labels + "/probe");
    if (probe.open(QIODevice::WriteOnly))
    {
      probe.close();
      probe.remove();
      RestoreLabelsDirectory();
      return false;
    }
    return true;
  }

  void RestoreLabelsDirectory()
  {
    QFile::setPermissions(project_ + "/labels", QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                                                    QFileDevice::ExeOwner);
  }

  QStringList LabelsDirectoryEntries() const
  {
    return QDir(project_ + "/labels").entryList(QDir::Files | QDir::Hidden | QDir::System);
  }

  bool Exists(const QString& relative_path) const
  {
    return QFile::exists(project_ + "/" + relative_path);
  }

  QTemporaryDir dir_;
  QString project_;
  LabelStore store_;
};

}  // namespace

TEST_F(LabelStoreTest, HasProjectFollowsDirectory)
{
  LabelStore empty;
  EXPECT_FALSE(empty.HasProject());
  EXPECT_TRUE(store_.HasProject());
  EXPECT_EQ(store_.ProjectDirectory(), project_);
}

TEST_F(LabelStoreTest, PathsUseProjectLayout)
{
  EXPECT_EQ(store_.LabelsDirectory(), project_ + "/labels");
  EXPECT_EQ(store_.ImagePath("img.png"), project_ + "/images/img.png");
  EXPECT_EQ(store_.LabelPath("img.png"), project_ + "/labels/img.txt");
  EXPECT_EQ(store_.LabelPath(project_ + "/images/img.png"), project_ + "/labels/img.txt");
  EXPECT_EQ(store_.RelativeLabelPath("/somewhere/img.png"), "labels/img.txt");
  EXPECT_EQ(store_.MetaPath("img.png"), project_ + "/labels/img.meta");
}

TEST_F(LabelStoreTest, PathsForNameWithoutExtension)
{
  EXPECT_EQ(store_.LabelPath("noext"), project_ + "/labels/noext.txt");
  EXPECT_EQ(store_.RelativeLabelPath("noext"), "labels/noext.txt");
  EXPECT_EQ(store_.MetaPath("noext"), project_ + "/labels/noext.meta");
  EXPECT_EQ(store_.ReadableMetaPath("noext"), project_ + "/labels/noext.meta");
}

TEST_F(LabelStoreTest, LabelAndMetaShareNameForMultiDotNames)
{
  // One rule (completeBaseName) for the editor and the AI review.
  EXPECT_EQ(store_.LabelPath("scan.01.png"), project_ + "/labels/scan.01.txt");
  EXPECT_EQ(store_.RelativeLabelPath("scan.01.png"), "labels/scan.01.txt");
  EXPECT_EQ(store_.MetaPath("scan.01.png"), project_ + "/labels/scan.01.meta");
  EXPECT_EQ(store_.ReadableMetaPath("scan.01.png"), project_ + "/labels/scan.01.meta");
}

TEST_F(LabelStoreTest, UpperCaseExtensionIsDropped)
{
  EXPECT_EQ(store_.LabelPath("A.PNG"), project_ + "/labels/A.txt");
  EXPECT_EQ(store_.LabelPath("b.JPEG"), project_ + "/labels/b.txt");
  EXPECT_EQ(store_.MetaPath("A.PNG"), project_ + "/labels/A.meta");
}

TEST_F(LabelStoreTest, ReviewOfMultiDotImageSeesEditorLabel)
{
  const QString image = store_.ImagePath("scan.01.png");
  WriteFile("images/scan.01.png", "x");
  ASSERT_TRUE(store_.WriteLabelText("scan.01.png", kLabelText));
  EXPECT_TRUE(store_.HasApprovedLabel(image));
  EXPECT_FALSE(store_.IsUnreviewed(image));
}

TEST_F(LabelStoreTest, PromoteAndDeleteUseMultiDotName)
{
  WriteFile("labels/scan.01.meta", kLabelText);
  EXPECT_TRUE(store_.HasMeta("scan.01.png"));
  EXPECT_EQ(store_.PromoteMetaToApproved("scan.01.png"), LabelStore::PromoteResult::kPromoted);
  EXPECT_EQ(LabelsDirectoryEntries(), QStringList{"scan.01.txt"});
  EXPECT_EQ(store_.ReadLabelText("scan.01.png"), std::string(kLabelText));

  WriteFile("labels/scan.01.meta", kLabelText);
  EXPECT_TRUE(store_.DeleteMeta("scan.01.png"));
  EXPECT_EQ(LabelsDirectoryEntries(), QStringList{"scan.01.txt"});
}

// .meta files written by the AI review before PS-015 used baseName().
TEST_F(LabelStoreTest, LegacyMetaIsReadWhenUnambiguous)
{
  WriteFile("images/scan.01.png", "x");
  WriteFile("labels/scan.meta", kLabelText);
  EXPECT_TRUE(store_.HasMeta("scan.01.png"));
  EXPECT_EQ(store_.ReadableMetaPath(store_.ImagePath("scan.01.png")),
            project_ + "/labels/scan.meta");
  EXPECT_EQ(store_.MetaPath("scan.01.png"), project_ + "/labels/scan.01.meta");

  EXPECT_EQ(store_.PromoteMetaToApproved("scan.01.png"), LabelStore::PromoteResult::kPromoted);
  EXPECT_EQ(LabelsDirectoryEntries(), QStringList{"scan.01.txt"});
  EXPECT_EQ(ReadFile("labels/scan.01.txt"), QByteArray(kLabelText));
}

TEST_F(LabelStoreTest, LegacyMetaIsDeletedOnReject)
{
  WriteFile("images/scan.01.png", "x");
  WriteFile("labels/scan.meta", kLabelText);
  EXPECT_TRUE(store_.DeleteMeta("scan.01.png"));
  EXPECT_FALSE(Exists("labels/scan.meta"));
  EXPECT_FALSE(store_.HasMeta("scan.01.png"));
}

TEST_F(LabelStoreTest, CurrentMetaWinsOverLegacyAndBothAreRemoved)
{
  WriteFile("images/scan.01.png", "x");
  WriteFile("labels/scan.meta", "1 0.1 0.1 0.2 0.2 0.3 0.3\n");
  WriteFile("labels/scan.01.meta", kLabelText);
  EXPECT_EQ(store_.ReadableMetaPath("scan.01.png"), project_ + "/labels/scan.01.meta");

  EXPECT_EQ(store_.PromoteMetaToApproved("scan.01.png"), LabelStore::PromoteResult::kPromoted);
  EXPECT_EQ(ReadFile("labels/scan.01.txt"), QByteArray(kLabelText));
  EXPECT_EQ(LabelsDirectoryEntries(), QStringList{"scan.01.txt"});
}

TEST_F(LabelStoreTest, LegacyMetaIgnoredWhenAnotherImageOwnsTheName)
{
  // labels/scan.meta is the current .meta of scan.png.
  WriteFile("images/scan.01.png", "x");
  WriteFile("images/scan.png", "x");
  WriteFile("labels/scan.meta", kLabelText);
  EXPECT_FALSE(store_.HasMeta("scan.01.png"));
  EXPECT_TRUE(store_.HasMeta("scan.png"));
  EXPECT_FALSE(store_.DeleteMeta("scan.01.png"));
  EXPECT_TRUE(Exists("labels/scan.meta"));
}

TEST_F(LabelStoreTest, LegacyMetaIgnoredWhenSharedByMultiDotImages)
{
  // Under the old rule both images wrote labels/scan.meta.
  WriteFile("images/scan.01.png", "x");
  WriteFile("images/scan.02.png", "x");
  WriteFile("labels/scan.meta", kLabelText);
  EXPECT_FALSE(store_.HasMeta("scan.01.png"));
  EXPECT_FALSE(store_.HasMeta("scan.02.png"));
  EXPECT_EQ(store_.PromoteMetaToApproved("scan.01.png"), LabelStore::PromoteResult::kNoMeta);
  EXPECT_TRUE(Exists("labels/scan.meta"));
}

TEST_F(LabelStoreTest, ReadMissingLabelIsEmpty)
{
  EXPECT_FALSE(store_.HasLabel("img.png"));
  EXPECT_TRUE(store_.ReadLabelText("img.png").empty());
  EXPECT_FALSE(store_.ReadLabels("img.png", 100, 100).has_value());
}

TEST_F(LabelStoreTest, ReadEmptyLabelFileIsNullopt)
{
  WriteFile("labels/img.txt", QByteArray());
  EXPECT_TRUE(store_.HasLabel("img.png"));
  EXPECT_FALSE(store_.ReadLabels("img.png", 100, 100).has_value());
}

TEST_F(LabelStoreTest, ReadLabelsReportsUnreadableLines)
{
  WriteFile("labels/img.txt", QByteArray(kLabelText) + "0 0.5 0.5 0.2 0.3\n");
  segcore::NormalizedParseReport report;
  const auto segments = store_.ReadLabels("img.png", 100, 100, &report);
  ASSERT_TRUE(segments.has_value());
  EXPECT_EQ(segments->size(), 2u);
  ASSERT_EQ(report.diagnostics.size(), 1u);
  EXPECT_EQ(report.diagnostics[0].line_number, 3);
  EXPECT_EQ(report.diagnostics[0].issue, segcore::NormalizedLineIssue::kTooFewPoints);
}

TEST_F(LabelStoreTest, BackupLabelFileNeverOverwritesABackup)
{
  WriteFile("labels/img.txt", "first\n");
  QString error;
  EXPECT_EQ(store_.NextBackupPath("img.png"), project_ + "/labels/img.txt.bak");
  EXPECT_EQ(store_.BackupLabelFile("img.png", &error), project_ + "/labels/img.txt.bak");
  EXPECT_EQ(store_.NextBackupPath("img.png"), project_ + "/labels/img.txt.bak.1");
  WriteFile("labels/img.txt", "second\n");
  EXPECT_EQ(store_.BackupLabelFile("img.png", &error), project_ + "/labels/img.txt.bak.1");
  EXPECT_EQ(ReadFile("labels/img.txt.bak"), "first\n");
  EXPECT_EQ(ReadFile("labels/img.txt.bak.1"), "second\n");
  EXPECT_EQ(ReadFile("labels/img.txt"), "second\n");
  // A backup is not a label file of another image
  EXPECT_EQ(store_.LabeledImages({"img.png", "img.txt.png"}), QStringList{"img.png"});
}

TEST_F(LabelStoreTest, BackupOfMissingLabelFails)
{
  QString error;
  EXPECT_TRUE(store_.BackupLabelFile("img.png", &error).isEmpty());
  EXPECT_FALSE(error.isEmpty());
}

TEST_F(LabelStoreTest, BackupLabelTextKeepsLabelFileAndOlderBackups)
{
  WriteFile("labels/img.txt", "disk\n");
  WriteFile("labels/img.txt.bak", "older\n");
  QString error;
  EXPECT_EQ(store_.BackupLabelText("img.png", "mine\n", &error),
            project_ + "/labels/img.txt.bak.1");
  EXPECT_EQ(ReadFile("labels/img.txt.bak.1"), "mine\n");
  EXPECT_EQ(ReadFile("labels/img.txt.bak"), "older\n");
  EXPECT_EQ(ReadFile("labels/img.txt"), "disk\n");
}

TEST_F(LabelStoreTest, BackupLabelTextCreatesLabelsDirectory)
{
  EXPECT_EQ(store_.BackupLabelText("img.png", ""), project_ + "/labels/img.txt.bak");
  EXPECT_TRUE(QFile::exists(project_ + "/labels/img.txt.bak"));
  EXPECT_FALSE(QFile::exists(project_ + "/labels/img.txt"));
}

TEST_F(LabelStoreTest, WriteCreatesLabelsDirectory)
{
  ASSERT_FALSE(QDir(project_ + "/labels").exists());
  EXPECT_TRUE(store_.WriteLabelText("img.png", kLabelText));
  EXPECT_TRUE(QDir(project_ + "/labels").exists());
  EXPECT_EQ(ReadFile("labels/img.txt"), QByteArray(kLabelText));
}

// PS-002: auto-save never deletes a label file. Emptying a reviewed image
// keeps it reviewed (empty .txt) instead of making it untouched again.
TEST_F(LabelStoreTest, AutoSaveOfEmptyTextEmptiesExistingLabelFile)
{
  WriteFile("labels/img.txt", kLabelText);
  EXPECT_TRUE(store_.WriteLabelText("img.png", ""));
  EXPECT_TRUE(Exists("labels/img.txt"));
  EXPECT_EQ(ReadFile("labels/img.txt"), QByteArray());
  EXPECT_EQ(store_.GetLabelState("img.png"), LabelStore::LabelState::kReviewedEmpty);
}

TEST_F(LabelStoreTest, AutoSaveOfEmptyTextDoesNotCreateLabelsDirectory)
{
  EXPECT_TRUE(store_.WriteLabelText("img.png", ""));
  EXPECT_FALSE(QDir(project_ + "/labels").exists());
  EXPECT_EQ(store_.GetLabelState("img.png"), LabelStore::LabelState::kUntouched);
}

TEST_F(LabelStoreTest, AutoSaveOfSegmentsWithoutPolygonsKeepsEmptyLabelFile)
{
  WriteFile("labels/img.txt", kLabelText);
  segcore::Segment too_small;
  too_small.points = {{1, 1}, {2, 2}};
  EXPECT_TRUE(store_.WriteLabels("img.png", {too_small}, 100, 100));
  EXPECT_TRUE(Exists("labels/img.txt"));
  EXPECT_EQ(ReadFile("labels/img.txt"), QByteArray());
}

// --- PS-002: "reviewed, empty" state ---------------------------------------

TEST_F(LabelStoreTest, LabelStateDistinguishesUntouchedEmptyAndAnnotated)
{
  WriteFile("labels/empty.txt", QByteArray());
  WriteFile("labels/blank.txt", " \n\t\r\n");
  WriteFile("labels/full.txt", kLabelText);
  EXPECT_EQ(store_.GetLabelState("none.png"), LabelStore::LabelState::kUntouched);
  EXPECT_EQ(store_.GetLabelState("empty.png"), LabelStore::LabelState::kReviewedEmpty);
  EXPECT_EQ(store_.GetLabelState("blank.png"), LabelStore::LabelState::kReviewedEmpty);
  EXPECT_EQ(store_.GetLabelState("full.png"), LabelStore::LabelState::kAnnotated);
  // Full paths resolve to the same label files.
  EXPECT_EQ(store_.GetLabelState(store_.ImagePath("empty.png")),
            LabelStore::LabelState::kReviewedEmpty);
}

TEST_F(LabelStoreTest, ExplicitSaveWithoutPolygonsWritesEmptyLabelFile)
{
  ASSERT_FALSE(QDir(project_ + "/labels").exists());
  QString error;
  ASSERT_TRUE(store_.WriteLabels("img.png", {}, 320, 240, LabelStore::SaveKind::kExplicit, &error))
      << error.toStdString();
  EXPECT_TRUE(Exists("labels/img.txt"));
  EXPECT_EQ(ReadFile("labels/img.txt"), QByteArray());
  EXPECT_EQ(LabelsDirectoryEntries(), QStringList{"img.txt"});
  EXPECT_EQ(store_.GetLabelState("img.png"), LabelStore::LabelState::kReviewedEmpty);
}

TEST_F(LabelStoreTest, ExplicitSaveOfEmptyTextReplacesAnnotations)
{
  WriteFile("labels/img.txt", kLabelText);
  EXPECT_TRUE(store_.WriteLabelText("img.png", "", LabelStore::SaveKind::kExplicit));
  EXPECT_EQ(ReadFile("labels/img.txt"), QByteArray());
}

TEST_F(LabelStoreTest, ExplicitSaveWithPolygonsMatchesAutoSave)
{
  segcore::Segment seg;
  seg.class_id = 1;
  seg.points = {{0, 0}, {160, 0}, {160, 120}};
  ASSERT_TRUE(store_.WriteLabels("a.png", {seg}, 320, 240, LabelStore::SaveKind::kExplicit));
  ASSERT_TRUE(store_.WriteLabels("b.png", {seg}, 320, 240, LabelStore::SaveKind::kAutoSave));
  EXPECT_EQ(ReadFile("labels/a.txt"), ReadFile("labels/b.txt"));
  EXPECT_EQ(store_.GetLabelState("a.png"), LabelStore::LabelState::kAnnotated);
}

TEST_F(LabelStoreTest, EmptyLabelRoundTripIsZeroSegmentsButReviewed)
{
  // Write: zero segments, explicit save -> empty file (zero lines of the format).
  ASSERT_TRUE(store_.WriteLabels("img.png", {}, 320, 240, LabelStore::SaveKind::kExplicit));
  EXPECT_EQ(ReadFile("labels/img.txt"), QByteArray());

  // Read: no segments to load, but the image is reviewed everywhere.
  EXPECT_FALSE(store_.ReadLabels("img.png", 320, 240).has_value());
  EXPECT_TRUE(store_.ReadLabelText("img.png").empty());
  EXPECT_TRUE(store_.HasLabel("img.png"));
  EXPECT_TRUE(store_.HasApprovedLabel(store_.ImagePath("img.png")));
  EXPECT_FALSE(store_.IsUnreviewed(store_.ImagePath("img.png")));

  // Saving the loaded (empty) state again, as auto-save does on the next edit,
  // keeps the file empty and present.
  ASSERT_TRUE(store_.WriteLabels("img.png", {}, 320, 240));
  EXPECT_TRUE(Exists("labels/img.txt"));
  EXPECT_EQ(ReadFile("labels/img.txt"), QByteArray());
  EXPECT_EQ(store_.GetLabelState("img.png"), LabelStore::LabelState::kReviewedEmpty);
}

TEST_F(LabelStoreTest, AnnotateThenDeleteLastPolygonKeepsReviewedState)
{
  segcore::Segment seg;
  seg.points = {{10, 10}, {50, 10}, {50, 50}};
  // Untouched image: auto-save of an empty canvas (e.g. on navigation) writes nothing.
  ASSERT_TRUE(store_.WriteLabels("img.png", {}, 100, 100));
  EXPECT_EQ(store_.GetLabelState("img.png"), LabelStore::LabelState::kUntouched);
  // Drawing a polygon creates the label.
  ASSERT_TRUE(store_.WriteLabels("img.png", {seg}, 100, 100));
  EXPECT_EQ(store_.GetLabelState("img.png"), LabelStore::LabelState::kAnnotated);
  // Deleting the last polygon keeps the image reviewed.
  ASSERT_TRUE(store_.WriteLabels("img.png", {}, 100, 100));
  EXPECT_EQ(store_.GetLabelState("img.png"), LabelStore::LabelState::kReviewedEmpty);
  // Drawing again annotates it.
  ASSERT_TRUE(store_.WriteLabels("img.png", {seg}, 100, 100));
  EXPECT_EQ(store_.GetLabelState("img.png"), LabelStore::LabelState::kAnnotated);
}

TEST_F(LabelStoreTest, FailedEmptyAutoSaveKeepsPreviousLabelAndReportsError)
{
  WriteFile("labels/img.txt", kLabelText);
  if (!MakeLabelsDirectoryReadOnly()) GTEST_SKIP() << "directory permissions not enforced";

  QString error;
  const bool ok = store_.WriteLabelText("img.png", "", LabelStore::SaveKind::kAutoSave, &error);
  RestoreLabelsDirectory();

  EXPECT_FALSE(ok);
  EXPECT_FALSE(error.isEmpty());
  EXPECT_EQ(ReadFile("labels/img.txt"), QByteArray(kLabelText));
}

TEST_F(LabelStoreTest, EmptyLabelCountsAsReviewedInQueries)
{
  const QStringList images = {"a.png", "empty.png", "c.png", "d.png"};
  WriteFile("labels/a.txt", kLabelText);
  WriteFile("labels/empty.txt", QByteArray());
  WriteFile("labels/c.meta", kLabelText);

  // Next Unreviewed (AI review queue) skips it too.
  EXPECT_EQ(store_.FindNextUnreviewed(images, 0), 2);
  EXPECT_EQ(store_.LabeledImages(images), QStringList({"a.png", "empty.png"}));
  EXPECT_EQ(store_.CountLabeled(images), 2);
  EXPECT_EQ(store_.CountApproved(images), 2);
  EXPECT_EQ(store_.CountUnreviewed(images), 2);

  const LabelStore::Statistics stats = store_.ComputeStatistics(images);
  EXPECT_EQ(stats.labeled_images, store_.CountLabeled(images));
  EXPECT_EQ(stats.empty_images, 1);
  EXPECT_EQ(stats.unlabeled_images, 2);
  EXPECT_EQ(stats.labeled_images + stats.unlabeled_images, images.size());
}

TEST_F(LabelStoreTest, PromotingEmptyMetaApprovesImageAsEmpty)
{
  // A detection run that found nothing, approved by the user.
  WriteFile("labels/img.meta", QByteArray());
  EXPECT_EQ(store_.PromoteMetaToApproved("img.png"), LabelStore::PromoteResult::kPromoted);
  EXPECT_EQ(store_.GetLabelState("img.png"), LabelStore::LabelState::kReviewedEmpty);
  EXPECT_FALSE(store_.IsUnreviewed(store_.ImagePath("img.png")));
}

TEST_F(LabelStoreTest, ReadLabelsReturnsPixelCoordinates)
{
  WriteFile("labels/img.txt", kLabelText);
  auto segments = store_.ReadLabels("img.png", 1000, 500);
  ASSERT_TRUE(segments.has_value());
  ASSERT_EQ(segments->size(), 2u);
  EXPECT_EQ((*segments)[0].class_id, 0);
  ASSERT_EQ((*segments)[0].points.size(), 3u);
  EXPECT_EQ((*segments)[0].points[0].x, 100);
  EXPECT_EQ((*segments)[0].points[0].y, 100);
  EXPECT_EQ((*segments)[1].class_id, 2);
  EXPECT_EQ((*segments)[1].points.size(), 4u);
}

// The label format is a contract: reading a file and writing it back must
// reproduce it byte for byte.
TEST_F(LabelStoreTest, RoundTripIsByteForByte)
{
  WriteFile("labels/img.txt", kLabelText);

  auto segments = store_.ReadLabels("img.png", 1000, 1000);
  ASSERT_TRUE(segments.has_value());
  store_.WriteLabels("img.png", *segments, 1000, 1000);

  EXPECT_EQ(ReadFile("labels/img.txt"), QByteArray(kLabelText));
}

TEST_F(LabelStoreTest, WriteThenReadKeepsSegments)
{
  segcore::Segment seg;
  seg.class_id = 3;
  seg.points = {{10, 20}, {300, 20}, {300, 200}, {10, 200}};
  store_.WriteLabels("img.png", {seg}, 320, 240);

  EXPECT_EQ(ReadFile("labels/img.txt"),
            QByteArray("3 0.031250 0.083333 0.937500 0.083333 0.937500 0.833333 "
                       "0.031250 0.833333\n"));

  auto segments = store_.ReadLabels("img.png", 320, 240);
  ASSERT_TRUE(segments.has_value());
  ASSERT_EQ(segments->size(), 1u);
  EXPECT_EQ((*segments)[0].class_id, 3);
  ASSERT_EQ((*segments)[0].points.size(), seg.points.size());
  for (size_t i = 0; i < seg.points.size(); ++i)
  {
    // Up to the resolution of the 6 decimals in the file
    EXPECT_NEAR((*segments)[0].points[i].x, seg.points[i].x, 0.5e-6 * 320);
    EXPECT_NEAR((*segments)[0].points[i].y, seg.points[i].y, 0.5e-6 * 240);
  }
}

TEST_F(LabelStoreTest, ReviewStateFollowsFiles)
{
  const QString image = store_.ImagePath("img.png");
  EXPECT_FALSE(store_.HasMeta(image));
  EXPECT_FALSE(store_.HasApprovedLabel(image));
  EXPECT_TRUE(store_.IsUnreviewed(image));

  WriteFile("labels/img.meta", kLabelText);
  EXPECT_TRUE(store_.HasMeta(image));
  EXPECT_TRUE(store_.IsUnreviewed(image));

  WriteFile("labels/img.txt", kLabelText);
  EXPECT_TRUE(store_.HasApprovedLabel(image));
  EXPECT_FALSE(store_.IsUnreviewed(image));
}

TEST_F(LabelStoreTest, PromoteWithoutMetaTouchesNothing)
{
  WriteFile("labels/img.txt", "old\n");
  EXPECT_EQ(store_.PromoteMetaToApproved("img.png"), LabelStore::PromoteResult::kNoMeta);
  EXPECT_EQ(ReadFile("labels/img.txt"), QByteArray("old\n"));
}

TEST_F(LabelStoreTest, PromoteReplacesApprovedLabel)
{
  WriteFile("labels/img.txt", "old\n");
  WriteFile("labels/img.meta", kLabelText);
  EXPECT_EQ(store_.PromoteMetaToApproved("img.png"), LabelStore::PromoteResult::kPromoted);
  EXPECT_FALSE(Exists("labels/img.meta"));
  EXPECT_EQ(ReadFile("labels/img.txt"), QByteArray(kLabelText));
}

TEST_F(LabelStoreTest, DeleteMetaReportsWhetherFileExisted)
{
  EXPECT_FALSE(store_.DeleteMeta("img.png"));
  WriteFile("labels/img.meta", kLabelText);
  WriteFile("labels/img.txt", "keep\n");
  EXPECT_TRUE(store_.DeleteMeta("img.png"));
  EXPECT_FALSE(Exists("labels/img.meta"));
  EXPECT_EQ(ReadFile("labels/img.txt"), QByteArray("keep\n"));
}

TEST_F(LabelStoreTest, RemoveMetaReportsWhatWasRemoved)
{
  bool removed = true;
  QString error;
  EXPECT_TRUE(store_.RemoveMeta("img.png", &removed, &error));
  EXPECT_FALSE(removed);

  WriteFile("labels/img.meta", kLabelText);
  EXPECT_TRUE(store_.RemoveMeta("img.png", &removed, &error));
  EXPECT_TRUE(removed);
  EXPECT_FALSE(Exists("labels/img.meta"));
  EXPECT_TRUE(error.isEmpty());
}

TEST_F(LabelStoreTest, RemoveMetaFailureInReadOnlyDirectoryIsReported)
{
  WriteFile("labels/img.meta", kLabelText);
  if (!MakeLabelsDirectoryReadOnly())
    GTEST_SKIP() << "directory permissions not enforced";

  bool removed = true;
  QString error;
  const bool ok = store_.RemoveMeta("img.png", &removed, &error);
  const bool existed = store_.DeleteMeta("img.png");  // same outcome, old contract
  RestoreLabelsDirectory();

  EXPECT_FALSE(ok);
  EXPECT_FALSE(removed);
  EXPECT_TRUE(error.contains("img.meta")) << error.toStdString();
  EXPECT_TRUE(existed);
  EXPECT_EQ(ReadFile("labels/img.meta"), QByteArray(kLabelText));
}

// Runs as root too: a directory is never removed as a .meta file.
TEST_F(LabelStoreTest, RemoveMetaFailureOnDirectoryIsReported)
{
  ASSERT_TRUE(QDir().mkpath(project_ + "/labels/img.meta"));
  bool removed = true;
  QString error;
  EXPECT_FALSE(store_.RemoveMeta("img.png", &removed, &error));
  EXPECT_FALSE(removed);
  EXPECT_TRUE(error.contains("img.meta")) << error.toStdString();
  EXPECT_TRUE(QFileInfo(project_ + "/labels/img.meta").isDir());
}

TEST_F(LabelStoreTest, FindNextUnreviewedSkipsApproved)
{
  const QStringList images = {"a.png", "b.png", "c.png"};
  WriteFile("labels/a.txt", kLabelText);
  WriteFile("labels/b.txt", kLabelText);
  WriteFile("labels/c.meta", kLabelText);
  EXPECT_EQ(store_.FindNextUnreviewed(images, 0), 2);
  EXPECT_EQ(store_.FindNextUnreviewed(images, -1), 2);

  WriteFile("labels/c.txt", kLabelText);
  EXPECT_EQ(store_.FindNextUnreviewed(images, 0), -1);
}

TEST_F(LabelStoreTest, CountsUseOneNamingRule)
{
  const QStringList images = {"a.png", "b.png", "scan.01.png", "d.png", "E.JPG"};
  WriteFile("labels/a.txt", kLabelText);
  WriteFile("labels/scan.01.txt", kLabelText);
  WriteFile("labels/d.meta", kLabelText);
  WriteFile("labels/E.txt", kLabelText);
  WriteFile("labels/scan.txt", kLabelText);  // must not count for scan.01.png twice

  EXPECT_EQ(store_.LabeledImages(images), QStringList({"a.png", "scan.01.png", "E.JPG"}));
  EXPECT_EQ(store_.CountLabeled(images), 3);
  EXPECT_EQ(store_.CountApproved(images), 3);
  EXPECT_EQ(store_.CountUnreviewed(images), 2);
}

TEST_F(LabelStoreTest, ApprovedLabelOfBaseNameDoesNotMarkMultiDotImage)
{
  // labels/scan.txt belongs to scan.png, not to scan.01.png.
  WriteFile("labels/scan.txt", kLabelText);
  EXPECT_FALSE(store_.HasApprovedLabel(store_.ImagePath("scan.01.png")));
  EXPECT_EQ(store_.FindNextUnreviewed({"scan.png", "scan.01.png"}, 0), 1);
}

TEST_F(LabelStoreTest, StatisticsCountClassesAndImages)
{
  const QStringList images = {"a.png", "b.jpg", "c.bmp", "d.png"};
  WriteFile("labels/a.txt", kLabelText);
  WriteFile("labels/b.txt", "2 0.1 0.1 0.2 0.2 0.3 0.3\n\n  \n");
  WriteFile("labels/c.txt", "\n   \n");  // whitespace only: reviewed, no objects

  const LabelStore::Statistics stats = store_.ComputeStatistics(images);
  EXPECT_EQ(stats.labeled_images, 3);
  EXPECT_EQ(stats.empty_images, 1);
  EXPECT_EQ(stats.unlabeled_images, 1);
  EXPECT_EQ(stats.class_polygon_counts.value(0), 1);
  EXPECT_EQ(stats.class_polygon_counts.value(2), 2);
  EXPECT_EQ(stats.class_image_counts.value(0).size(), 1);
  EXPECT_EQ(stats.class_image_counts.value(2).size(), 2);
  EXPECT_TRUE(stats.class_image_counts.value(2).contains("b.jpg"));
  EXPECT_EQ(stats.TotalPolygons(), 3);
}

TEST_F(LabelStoreTest, StatisticsSkipLinesWithoutClassId)
{
  WriteFile("labels/a.txt", "x 0.1 0.1 0.2 0.1 0.2 0.2\n-1 0.1 0.1 0.2 0.1 0.2 0.2\n"
                            "2 0.1 0.1 0.2 0.1 0.2 0.2\n");
  const LabelStore::Statistics stats = store_.ComputeStatistics({"a.png"});
  EXPECT_EQ(stats.class_polygon_counts.value(0, 0), 0);
  EXPECT_EQ(stats.class_polygon_counts.value(2, 0), 1);
  EXPECT_EQ(stats.class_polygon_counts.size(), 1);
  EXPECT_EQ(stats.labeled_images, 1);
  EXPECT_EQ(stats.TotalPolygons(), 1);
}

TEST_F(LabelStoreTest, StatisticsFindUpperCaseExtensions)
{
  WriteFile("labels/A.txt", kLabelText);
  WriteFile("labels/B.txt", "1 0.1 0.1 0.2 0.2 0.3 0.3\n");
  const LabelStore::Statistics stats = store_.ComputeStatistics({"A.PNG", "B.JPG", "C.TIFF"});
  EXPECT_EQ(stats.labeled_images, 2);
  EXPECT_EQ(stats.unlabeled_images, 1);
  EXPECT_EQ(stats.class_polygon_counts.value(1), 1);
  EXPECT_TRUE(stats.class_image_counts.value(1).contains("B.JPG"));
}

TEST_F(LabelStoreTest, StatisticsUseEditorNameForMultiDotImages)
{
  // The old extension replacement turned "x.png.png" into "x.txt.txt".
  WriteFile("labels/scan.01.txt", kLabelText);
  WriteFile("labels/x.png.txt", kLabelText);
  WriteFile("labels/scan.txt", kLabelText);  // belongs to scan.png only
  const LabelStore::Statistics stats =
      store_.ComputeStatistics({"scan.01.png", "x.png.png", "scan.02.png"});
  EXPECT_EQ(stats.labeled_images, 2);
  EXPECT_EQ(stats.unlabeled_images, 1);
  EXPECT_EQ(stats.class_image_counts.value(0), QSet<QString>({"scan.01.png", "x.png.png"}));
}

TEST_F(LabelStoreTest, StatisticsAgreeWithCountLabeled)
{
  const QStringList images = {"a.png", "B.PNG", "c.d.jpg", "e.webp", "f.png"};
  WriteFile("labels/a.txt", kLabelText);
  WriteFile("labels/B.txt", kLabelText);
  WriteFile("labels/c.d.txt", kLabelText);
  WriteFile("labels/e.txt", kLabelText);
  EXPECT_EQ(store_.ComputeStatistics(images).labeled_images, store_.CountLabeled(images));
  EXPECT_EQ(store_.CountLabeled(images), 4);
}

TEST_F(LabelStoreTest, WriteReplacesLabelWithoutLeavingTemporaryFiles)
{
  WriteFile("labels/img.txt", "old\n");
  QString error;
  ASSERT_TRUE(
      store_.WriteLabelText("img.png", kLabelText, LabelStore::SaveKind::kAutoSave, &error))
      << error.toStdString();
  EXPECT_EQ(ReadFile("labels/img.txt"), QByteArray(kLabelText));
  EXPECT_EQ(LabelsDirectoryEntries(), QStringList{"img.txt"});
}

TEST_F(LabelStoreTest, FailedWriteKeepsPreviousLabelAndReportsError)
{
  WriteFile("labels/img.txt", kLabelText);
  if (!MakeLabelsDirectoryReadOnly()) GTEST_SKIP() << "directory permissions not enforced";

  QString error;
  const bool ok = store_.WriteLabelText("img.png", "1 0.5 0.5 0.6 0.6 0.7 0.5\n",
                                        LabelStore::SaveKind::kAutoSave, &error);
  RestoreLabelsDirectory();

  EXPECT_FALSE(ok);
  EXPECT_TRUE(error.contains("img.txt")) << error.toStdString();
  EXPECT_EQ(ReadFile("labels/img.txt"), QByteArray(kLabelText));
  EXPECT_EQ(LabelsDirectoryEntries(), QStringList{"img.txt"});
}

// Runs as root too: QSaveFile cannot replace a directory with the label file.
TEST_F(LabelStoreTest, WriteOverDirectoryFailsAndReportsError)
{
  ASSERT_TRUE(QDir().mkpath(project_ + "/labels/img.txt"));

  QString error;
  EXPECT_FALSE(
      store_.WriteLabelText("img.png", kLabelText, LabelStore::SaveKind::kExplicit, &error));
  EXPECT_TRUE(error.contains("img.txt")) << error.toStdString();
  EXPECT_TRUE(QFileInfo(project_ + "/labels/img.txt").isDir());
  EXPECT_TRUE(LabelsDirectoryEntries().isEmpty());
}

TEST_F(LabelStoreTest, PromoteOverDirectoryFailsAndKeepsMeta)
{
  WriteFile("labels/img.meta", kLabelText);
  ASSERT_TRUE(QDir().mkpath(project_ + "/labels/img.txt"));

  QString error;
  EXPECT_EQ(store_.PromoteMetaToApproved("img.png", &error), LabelStore::PromoteResult::kFailed);
  EXPECT_FALSE(error.isEmpty());
  EXPECT_EQ(ReadFile("labels/img.meta"), QByteArray(kLabelText));
}

TEST_F(LabelStoreTest, PromoteCopiesMetaBytesUnchanged)
{
  const QByteArray meta_bytes("0 0.1 0.2 0.3 0.4 0.5 0.6\r\n1 0.7 0.8 0.9 0.1 0.2 0.3");
  WriteFile("labels/img.meta", meta_bytes);
  EXPECT_EQ(store_.PromoteMetaToApproved("img.png"), LabelStore::PromoteResult::kPromoted);
  EXPECT_EQ(ReadFile("labels/img.txt"), meta_bytes);
  EXPECT_EQ(LabelsDirectoryEntries(), QStringList{"img.txt"});
}

TEST_F(LabelStoreTest, FailedPromoteKeepsBothFiles)
{
  WriteFile("labels/img.txt", "old\n");
  WriteFile("labels/img.meta", kLabelText);
  if (!MakeLabelsDirectoryReadOnly()) GTEST_SKIP() << "directory permissions not enforced";

  QString error;
  const LabelStore::PromoteResult result = store_.PromoteMetaToApproved("img.png", &error);
  RestoreLabelsDirectory();

  EXPECT_EQ(result, LabelStore::PromoteResult::kFailed);
  EXPECT_FALSE(error.isEmpty());
  EXPECT_EQ(ReadFile("labels/img.txt"), QByteArray("old\n"));
  EXPECT_EQ(ReadFile("labels/img.meta"), QByteArray(kLabelText));
}

TEST_F(LabelStoreTest, ExistingLabelFilesListsLabelBackupsAndMeta)
{
  WriteFile("images/scan.01.png", "x");
  WriteFile("labels/scan.01.txt", kLabelText);
  WriteFile("labels/scan.01.txt.bak", kLabelText);
  WriteFile("labels/scan.01.txt.bak.2", kLabelText);
  WriteFile("labels/scan.01.meta", kLabelText);
  WriteFile("labels/scan.meta", kLabelText);  // legacy .meta, unambiguous
  // Not files of scan.01.png: another image's label, and names that only share a prefix.
  WriteFile("labels/scan.02.txt", kLabelText);
  WriteFile("labels/scan.01.txt.bak.old", kLabelText);
  WriteFile("labels/scan.01.txt.bakery", kLabelText);
  WriteFile("labels/scan.01.stats.csv", "a,b\n");

  const QString labels = project_ + "/labels/";
  EXPECT_EQ(
      store_.ExistingLabelFiles("scan.01.png"),
      (QStringList{labels + "scan.01.txt", labels + "scan.01.txt.bak", labels + "scan.01.txt.bak.2",
                   labels + "scan.01.meta", labels + "scan.meta"}));
}

TEST_F(LabelStoreTest, ExistingLabelFilesOfUntouchedImageIsEmpty)
{
  WriteFile("images/img.png", "x");
  EXPECT_TRUE(store_.ExistingLabelFiles("img.png").isEmpty());
  WriteFile("labels/other.txt", kLabelText);
  EXPECT_TRUE(store_.ExistingLabelFiles(store_.ImagePath("img.png")).isEmpty());
}

TEST(LabelStoreStemTest, KeyIgnoresExtensionAndCase)
{
  EXPECT_EQ(LabelStore::LabelStemKey("x.png"), LabelStore::LabelStemKey("x.jpg"));
  EXPECT_EQ(LabelStore::LabelStemKey("X.PNG"), LabelStore::LabelStemKey("x.png"));
  EXPECT_EQ(LabelStore::LabelStemKey("a.b.png"), "a.b");
  EXPECT_NE(LabelStore::LabelStemKey("a.b.png"), LabelStore::LabelStemKey("a.png"));
}

TEST(LabelStoreStemTest, FindsCollisionsByExtensionAndCase)
{
  const QStringList images{"a.png", "x.jpg", "b.png", "X.PNG", "x.png", "a.b.png", "B.bmp"};
  const QList<QStringList> groups = LabelStore::FindLabelStemCollisions(images);
  ASSERT_EQ(groups.size(), 2);
  EXPECT_EQ(groups[0], (QStringList{"x.jpg", "X.PNG", "x.png"}));
  EXPECT_EQ(groups[1], (QStringList{"b.png", "B.bmp"}));
}

TEST(LabelStoreStemTest, NoCollisionsForDistinctStems)
{
  EXPECT_TRUE(LabelStore::FindLabelStemCollisions({"a.png", "a.b.png", "b.jpg"}).isEmpty());
  EXPECT_TRUE(LabelStore::FindLabelStemCollisions({}).isEmpty());
}

TEST(LabelStoreStemTest, OwnerIsAnotherImageWithTheSameStem)
{
  const QStringList images{"a.png", "x.png"};
  EXPECT_EQ(LabelStore::FindLabelStemOwner("x.jpg", images), "x.png");
  EXPECT_EQ(LabelStore::FindLabelStemOwner("X.JPG", images), "x.png");
  // The image itself and full paths: only the file name counts
  EXPECT_TRUE(LabelStore::FindLabelStemOwner("x.png", images).isEmpty());
  EXPECT_TRUE(LabelStore::FindLabelStemOwner("/p/images/x.png", images).isEmpty());
  EXPECT_TRUE(LabelStore::FindLabelStemOwner("b.png", images).isEmpty());
}

TEST(LabelStoreStemTest, CaseSensitiveFindsOnlyExactStems)
{
  const QStringList images{"x.jpg", "X.PNG", "x.png", "b.png", "B.bmp"};
  EXPECT_EQ(LabelStore::LabelStemKey("X.PNG", Qt::CaseSensitive), "X");
  const QList<QStringList> groups =
      LabelStore::FindLabelStemCollisions(images, Qt::CaseSensitive);
  ASSERT_EQ(groups.size(), 1);
  EXPECT_EQ(groups[0], (QStringList{"x.jpg", "x.png"}));
}

// Import Data as Image checks its generated name against every file in images/
TEST_F(LabelStoreTest, StemOwnerInProjectChecksEveryImageFile)
{
  WriteFile("images/metadata_a_4x2.jpg", "x");
  WriteFile("images/b.tif", "x");
  EXPECT_EQ(store_.FindLabelStemOwnerInProject("metadata_a_4x2.png"), "metadata_a_4x2.jpg");
  EXPECT_EQ(store_.FindLabelStemOwnerInProject("B.png"), "b.tif");
  // Replacing the same file is not a collision
  EXPECT_TRUE(store_.FindLabelStemOwnerInProject("metadata_a_4x2.jpg").isEmpty());
  EXPECT_TRUE(store_.FindLabelStemOwnerInProject("metadata_c_4x2.png").isEmpty());
}
