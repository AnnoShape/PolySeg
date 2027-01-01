#include "datafileimport.h"

#include <edgefit/temperature_file.h>
#include <gtest/gtest.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QTemporaryDir>

#include "edgeassist.h"
#include "importedimagename.h"
#include "skiponwindows.h"

namespace
{

using datafileimport::Batch;
using datafileimport::Options;
using datafileimport::Status;

// 3 x 2 frame, values 30..35 (degrees C)
const QByteArray kFrame = "3 2\n30 31 32\n33 34 35\n";

MetadataImporter::ImportSettings Settings(double min = 30.0, double max = 40.0)
{
  MetadataImporter::ImportSettings settings{};
  settings.range_min = min;
  settings.range_max = max;
  settings.out_of_range_handling = MetadataImporter::ImportSettings::CLAMP_TO_BOUNDS;
  settings.enable_cropping = false;
  return settings;
}

QByteArray ReadFile(const QString& path)
{
  QFile file(path);
  return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

class DataFileImportTest : public ::testing::Test
{
 protected:
  void SetUp() override
  {
    ASSERT_TRUE(dir_.isValid());
    ASSERT_TRUE(QDir().mkpath(Path("src")));
    ASSERT_TRUE(QDir().mkpath(Path("project")));
  }

  QString Path(const QString& relative) const { return dir_.filePath(relative); }

  QString WriteSource(const QString& relative, const QByteArray& content)
  {
    const QString path = Path(relative);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    EXPECT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(content);
    return path;
  }

  Options ProjectOptions() const
  {
    Options options;
    options.settings = Settings();
    options.images_dir = Path("project/images");
    options.thermal_dir = Path("project/thermal");
    return options;
  }

  QTemporaryDir dir_;
};

}  // namespace

TEST(MetadataImporterDecimalCommaTest, AcceptsDecimalCommaAndTabs)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = dir.filePath("comma.txt");
  QFile file(path);
  ASSERT_TRUE(file.open(QIODevice::WriteOnly));
  file.write("2\t2\n36,5 37,0\n35,0\t38,25\n");
  file.close();

  MetadataImporter::ImportError error;
  const QImage image = MetadataImporter::ImportMetadataFileWithError(path, Settings(), error);
  ASSERT_FALSE(image.isNull()) << error.message.toStdString();
  EXPECT_EQ(image.size(), QSize(2, 2));
  EXPECT_EQ(qGray(image.pixel(0, 0)), 165);  // (36.5 - 30) / 10 * 255
  EXPECT_EQ(qGray(image.pixel(1, 1)), 210);  // 38.25
}

TEST(MetadataImporterDecimalCommaTest, RejectsCommaSeparatedValuesInOneToken)
{
  bool ok = true;
  MetadataImporter::ParseValue("1,5,2", &ok);
  EXPECT_FALSE(ok);
  MetadataImporter::ParseValue("1.5,2", &ok);
  EXPECT_FALSE(ok);
  EXPECT_DOUBLE_EQ(MetadataImporter::ParseValue("-0,25", &ok), -0.25);
  EXPECT_TRUE(ok);
}

TEST_F(DataFileImportTest, ImportsSequenceWithSharedSettingsAndCopiesSources)
{
  const QString first = WriteSource("src/frame.0001.txt", kFrame);
  const QString second = WriteSource("src/frame.0002.txt", "3 2\n40 40 40\n40 40 40\n");

  Batch batch(ProjectOptions());
  const auto a = batch.Import(first);
  const auto b = batch.Import(second);

  ASSERT_EQ(a.status, Status::kImported) << a.reason.toStdString();
  ASSERT_EQ(b.status, Status::kImported) << b.reason.toStdString();
  // The complete base name keeps the frame number, so the frames do not collide
  EXPECT_EQ(a.image_path, Path("project/images/metadata_frame.0001_3x2.png"));
  EXPECT_EQ(b.image_path, Path("project/images/metadata_frame.0002_3x2.png"));
  EXPECT_EQ(a.temperature_path, Path("project/thermal/frame.0001.txt"));
  EXPECT_EQ(ReadFile(a.temperature_path), kFrame);

  // Same settings for both files: 40 C is white in the second one with range 30..40
  const QImage saved(b.image_path);
  ASSERT_FALSE(saved.isNull());
  EXPECT_EQ(qGray(saved.pixel(0, 0)), 255);
  EXPECT_EQ(batch.Count(Status::kImported), 2);
  EXPECT_FALSE(a.image.isNull());
  EXPECT_TRUE(batch.Results().first().image.isNull());
}

TEST_F(DataFileImportTest, SourceCopyCanBeTurnedOff)
{
  Options options = ProjectOptions();
  options.thermal_dir.clear();
  Batch batch(options);
  const auto result = batch.Import(WriteSource("src/a.txt", kFrame));

  ASSERT_EQ(result.status, Status::kImported);
  EXPECT_TRUE(result.temperature_path.isEmpty());
  EXPECT_FALSE(QFileInfo::exists(Path("project/thermal")));
}

TEST_F(DataFileImportTest, AscSourceKeepsItsExtension)
{
  Batch batch(ProjectOptions());
  const auto result = batch.Import(WriteSource("src/cam.ASC", kFrame));
  ASSERT_EQ(result.status, Status::kImported);
  EXPECT_EQ(result.temperature_path, Path("project/thermal/cam.asc"));
}

TEST_F(DataFileImportTest, DataCropIsAppliedToTheSourceCopy)
{
  Options options = ProjectOptions();
  options.settings.enable_cropping = true;
  options.settings.crop_start_x = 1;
  options.settings.crop_start_y = 0;
  options.settings.crop_end_x = 4;
  options.settings.crop_end_y = 2;
  Batch batch(options);
  const auto result =
      batch.Import(WriteSource("src/a.txt", "4 3\n30 31,5 32 33\n34\t35 36 37\n38 39 40 41\n"));

  ASSERT_EQ(result.status, Status::kImported) << result.reason.toStdString();
  EXPECT_EQ(QImage(result.image_path).size(), QSize(3, 2));
  EXPECT_EQ(ReadFile(result.temperature_path), QByteArray("3 2\n31,5 32 33\n35 36 37\n"));
  // The cropped copy is still a valid temperature matrix of the image size
  const auto matrix = edgefit::LoadTemperatureFile(result.temperature_path.toStdString(), 3, 2);
  ASSERT_TRUE(matrix.IsValid());
  EXPECT_FLOAT_EQ(matrix.values[0], 31.5f);
}

// Four lines of three values under the header "4 3": the lines are the columns of the image.
TEST_F(DataFileImportTest, FileWithOneLinePerColumn)
{
  const QByteArray frame = "4 3\n30 34 38\n31,5 35 39\n32 36 40\n33 37 41\n";
  const QString source = WriteSource("src/a.txt", frame);
  MetadataImporter::ImportError error;
  const QImage image = MetadataImporter::ImportMetadataFileWithError(source, Settings(), error);
  ASSERT_EQ(image.size(), QSize(4, 3)) << error.message.toStdString();
  EXPECT_EQ(qGray(image.pixel(1, 0)), 38);   // 31.5
  EXPECT_EQ(qGray(image.pixel(0, 1)), 102);  // 34

  // The copy of a crop is written by rows
  Options options = ProjectOptions();
  options.settings.enable_cropping = true;
  options.settings.crop_start_x = 1;
  options.settings.crop_start_y = 0;
  options.settings.crop_end_x = 4;
  options.settings.crop_end_y = 2;
  Batch batch(options);
  const auto result = batch.Import(source);
  ASSERT_EQ(result.status, Status::kImported) << result.reason.toStdString();
  EXPECT_EQ(QImage(result.image_path).size(), QSize(3, 2));
  EXPECT_EQ(ReadFile(result.temperature_path), QByteArray("3 2\n31.5 32 33\n35 36 37\n"));

  // A later line of another length is reported as before
  const QString broken = WriteSource("src/b.txt", "4 3\n30 34 38\n31 35\n32 36 40\n33 37 41\n");
  EXPECT_TRUE(MetadataImporter::ImportMetadataFileWithError(broken, Settings(), error).isNull());
  EXPECT_EQ(error.type, MetadataImporter::ImportError::DATA_MISMATCH);
}

TEST_F(DataFileImportTest, ExistingImageIsSkippedUnlessReplaceIsOn)
{
  const QString source = WriteSource("src/a.txt", kFrame);
  {
    Batch batch(ProjectOptions());
    ASSERT_EQ(batch.Import(source).status, Status::kImported);
  }
  {
    Batch batch(ProjectOptions());
    const auto result = batch.Import(source);
    EXPECT_EQ(result.status, Status::kSkipped);
    EXPECT_TRUE(result.reason.contains("already in the project"));
  }
  {
    Options options = ProjectOptions();
    options.replace_existing = true;
    options.settings = Settings(0.0, 100.0);
    Batch batch(options);
    const auto result = batch.Import(source);
    ASSERT_EQ(result.status, Status::kImported);
    EXPECT_EQ(qGray(QImage(result.image_path).pixel(0, 0)), 76);  // re-rendered, 30 / 100
  }
}

TEST_F(DataFileImportTest, OutOfBoundsProjectCropFailsAndWritesNothing)
{
  Options options = ProjectOptions();
  options.project_crop.enabled = true;
  options.project_crop.x = 2;
  options.project_crop.y = 0;
  options.project_crop.width = 2;
  options.project_crop.height = 0;
  Batch batch(options);
  const auto result = batch.Import(WriteSource("src/a.txt", kFrame));

  EXPECT_EQ(result.status, Status::kFailed);
  EXPECT_TRUE(result.reason.contains("project crop")) << result.reason.toStdString();
  EXPECT_FALSE(QFileInfo::exists(Path("project/images")));
  EXPECT_FALSE(QFileInfo::exists(Path("project/thermal")));
}

TEST_F(DataFileImportTest, ProjectCropKeepsTheUncroppedNameAndMatrix)
{
  Options options = ProjectOptions();
  options.project_crop.enabled = true;
  options.project_crop.x = 1;
  options.project_crop.y = 1;
  Batch batch(options);
  const auto result = batch.Import(WriteSource("src/a.txt", kFrame));

  ASSERT_EQ(result.status, Status::kImported) << result.reason.toStdString();
  EXPECT_EQ(QFileInfo(result.image_path).fileName(), "metadata_a_3x2.png");
  EXPECT_EQ(QImage(result.image_path).size(), QSize(2, 1));
  // LoadImageAtIndex applies the crop offset to the full matrix
  EXPECT_EQ(ReadFile(result.temperature_path), kFrame);
}

TEST_F(DataFileImportTest, SameNameFromTwoFoldersDoesNotOverwrite)
{
  Options options = ProjectOptions();
  options.replace_existing = true;
  Batch batch(options);
  const auto first = batch.Import(WriteSource("src/p1/frame.txt", kFrame));
  const auto second = batch.Import(WriteSource("src/p2/frame.txt", "3 2\n1 1 1\n1 1 1\n"));

  ASSERT_EQ(first.status, Status::kImported);
  EXPECT_EQ(second.status, Status::kFailed);
  EXPECT_TRUE(second.reason.contains("same image name")) << second.reason.toStdString();
  EXPECT_EQ(ReadFile(first.temperature_path), kFrame);
}

TEST_F(DataFileImportTest, DifferentSizeSameNameCollidesOnTheTemperatureCopy)
{
  Batch batch(ProjectOptions());
  ASSERT_EQ(batch.Import(WriteSource("src/p1/frame.txt", kFrame)).status, Status::kImported);
  const auto second = batch.Import(WriteSource("src/p2/frame.txt", "2 2\n1 1\n1 1\n"));
  EXPECT_EQ(second.status, Status::kFailed);
  EXPECT_TRUE(second.reason.contains("same temperature file name"));
  EXPECT_FALSE(QFileInfo::exists(Path("project/images/metadata_frame_2x2.png")));
}

// labels/<stem>.txt is shared by images that differ only in extension or case, so a
// project import refuses an image whose stem is already used by another file in images/.
TEST_F(DataFileImportTest, LabelStemOfAnotherExtensionIsRefused)
{
  WriteSource("project/images/metadata_a_3x2.jpg", "not decoded");
  const QString source = WriteSource("src/a.txt", kFrame);
  for (const bool replace : {false, true})
  {
    Options options = ProjectOptions();
    options.refuse_label_stem_collisions = true;
    options.replace_existing = replace;
    Batch batch(options);
    const auto result = batch.Import(source);

    EXPECT_EQ(result.status, Status::kFailed);
    EXPECT_TRUE(
        result.reason.contains("metadata_a_3x2.png would share its label file with "
                               "metadata_a_3x2.jpg"))
        << result.reason.toStdString();
    EXPECT_FALSE(QFileInfo::exists(Path("project/images/metadata_a_3x2.png")));
    EXPECT_FALSE(QFileInfo::exists(Path("project/thermal/a.txt")));
    EXPECT_TRUE(batch.Details().contains("a.txt: metadata_a_3x2.png would share"));
  }
}

TEST_F(DataFileImportTest, LabelStemCollisionInOneBatchIsRefused)
{
  SKIP_ON_WINDOWS("T.png and t.png are one file");
  Options options = ProjectOptions();
  options.refuse_label_stem_collisions = true;
  options.thermal_dir.clear();
  Batch batch(options);
  const auto first = batch.Import(WriteSource("src/p1/T.txt", kFrame));
  const auto second = batch.Import(WriteSource("src/p2/t.txt", kFrame));
  const auto other = batch.Import(WriteSource("src/p2/u.txt", kFrame));

  ASSERT_EQ(first.status, Status::kImported) << first.reason.toStdString();
  EXPECT_EQ(second.status, Status::kFailed);
  EXPECT_TRUE(second.reason.contains("share its label file with metadata_T_3x2.png"))
      << second.reason.toStdString();
  EXPECT_FALSE(QFileInfo::exists(Path("project/images/metadata_t_3x2.png")));
  EXPECT_EQ(other.status, Status::kImported) << other.reason.toStdString();
}

TEST_F(DataFileImportTest, LabelStemCheckKeepsTheSameImageReplaceable)
{
  const QString source = WriteSource("src/a.txt", kFrame);
  Options options = ProjectOptions();
  options.refuse_label_stem_collisions = true;
  ASSERT_EQ(Batch(options).Import(source).status, Status::kImported);

  options.replace_existing = true;
  Batch batch(options);
  const auto result = batch.Import(source);
  EXPECT_EQ(result.status, Status::kImported) << result.reason.toStdString();
}

TEST_F(DataFileImportTest, LabelStemCheckIsOffByDefault)
{
  // Without a project the image goes to a scratch folder that has no labels.
  WriteSource("project/images/metadata_a_3x2.jpg", "not decoded");
  Batch batch(ProjectOptions());
  const auto result = batch.Import(WriteSource("src/a.txt", kFrame));
  EXPECT_EQ(result.status, Status::kImported) << result.reason.toStdString();
}

TEST_F(DataFileImportTest, DifferentExistingTemperatureFileIsNotOverwritten)
{
  WriteSource("project/thermal/a.txt", "3 2\n0 0 0\n0 0 0\n");
  WriteSource("project/thermal/b.txt", kFrame);
  Batch batch(ProjectOptions());

  const auto a = batch.Import(WriteSource("src/a.txt", kFrame));
  EXPECT_EQ(a.status, Status::kFailed);
  EXPECT_TRUE(a.reason.contains("different content")) << a.reason.toStdString();
  EXPECT_FALSE(QFileInfo::exists(Path("project/images/metadata_a_3x2.png")));

  // An identical copy is reused
  EXPECT_EQ(batch.Import(WriteSource("src/b.txt", kFrame)).status, Status::kImported);
}

TEST_F(DataFileImportTest, FailedImageSaveRemovesTheNewTemperatureCopy)
{
  WriteSource("project/images", "not a folder");
  Batch batch(ProjectOptions());
  const auto result = batch.Import(WriteSource("src/a.txt", kFrame));
  EXPECT_EQ(result.status, Status::kFailed);
  EXPECT_FALSE(QFileInfo::exists(Path("project/thermal/a.txt")));
}

TEST_F(DataFileImportTest, FailedImageSaveKeepsTheReplacedTemperatureCopy)
{
  const QByteArray old_copy = "3 2\n0 0 0\n0 0 0\n";
  WriteSource("project/thermal/a.txt", old_copy);
  WriteSource("project/images", "not a folder");
  Options options = ProjectOptions();
  options.replace_existing = true;
  Batch batch(options);
  const auto result = batch.Import(WriteSource("src/a.txt", kFrame));

  EXPECT_EQ(result.status, Status::kFailed);
  EXPECT_EQ(ReadFile(Path("project/thermal/a.txt")), old_copy);
  // No staged copy is left behind
  EXPECT_EQ(QDir(Path("project/thermal")).entryList(QDir::Files | QDir::Hidden),
            QStringList{"a.txt"});
}

TEST_F(DataFileImportTest, ReplaceOverwritesADifferentTemperatureCopy)
{
  WriteSource("project/thermal/a.txt", "3 2\n0 0 0\n0 0 0\n");
  Options options = ProjectOptions();
  options.replace_existing = true;
  Batch batch(options);
  const auto result = batch.Import(WriteSource("src/a.txt", kFrame));

  ASSERT_EQ(result.status, Status::kImported) << result.reason.toStdString();
  EXPECT_EQ(ReadFile(Path("project/thermal/a.txt")), kFrame);
  EXPECT_EQ(QDir(Path("project/thermal")).entryList(QDir::Files | QDir::Hidden),
            QStringList{"a.txt"});
  EXPECT_TRUE(result.note.isEmpty());
}

TEST_F(DataFileImportTest, CopyOffReportsAStaleTemperatureCopy)
{
  const QByteArray stale = "3 2\n0 0 0\n0 0 0\n";
  WriteSource("project/thermal/a.txt", stale);
  Options options = ProjectOptions();
  options.thermal_dir.clear();
  Batch batch(options);
  const auto a = batch.Import(WriteSource("src/a.txt", kFrame));
  const auto b = batch.Import(WriteSource("src/b.txt", kFrame));

  ASSERT_EQ(a.status, Status::kImported) << a.reason.toStdString();
  ASSERT_EQ(b.status, Status::kImported) << b.reason.toStdString();
  EXPECT_EQ(a.note, "existing thermal/a.txt kept; it may not match this import");
  EXPECT_TRUE(b.note.isEmpty());
  EXPECT_EQ(ReadFile(Path("project/thermal/a.txt")), stale);
  EXPECT_TRUE(batch.Summary(0).contains("With notes (see details): 1"));
  EXPECT_EQ(batch.Details(),
            "Notes:\n  a.txt: existing thermal/a.txt kept; it may not match this import\n");
}

TEST_F(DataFileImportTest, InvalidDataIsReportedWithTheReason)
{
  Batch batch(ProjectOptions());
  const auto result = batch.Import(WriteSource("src/bad.txt", "3 2\n1 2 3\n"));
  EXPECT_EQ(result.status, Status::kFailed);
  EXPECT_TRUE(result.reason.contains("Expected 2 data rows")) << result.reason.toStdString();

  batch.AddFailure(Path("src/missing.txt"), "cannot read header");
  const QString summary = batch.Summary(3);
  EXPECT_TRUE(summary.contains("Imported: 0"));
  EXPECT_TRUE(summary.contains("Failed: 2"));
  EXPECT_TRUE(summary.contains("Not processed (cancelled): 3"));
  const QString details = batch.Details();
  EXPECT_TRUE(details.startsWith("Failed:\n"));
  EXPECT_TRUE(details.contains("bad.txt: Expected 2 data rows"));
  EXPECT_TRUE(details.contains("missing.txt: cannot read header"));
}

TEST_F(DataFileImportTest, EdgeAssistFindsTheCopyAfterTheProjectIsMoved)
{
  Batch batch(ProjectOptions());
  const auto result = batch.Import(WriteSource("src/cam_7.txt", kFrame));
  ASSERT_EQ(result.status, Status::kImported);
  ASSERT_TRUE(QFile::remove(Path("src/cam_7.txt")));  // the original is gone
  ASSERT_TRUE(QDir().rename(Path("project"), Path("moved")));

  const QString image = Path("moved/images/") + QFileInfo(result.image_path).fileName();
  QString found;
  for (const auto& candidate : EdgeAssist::TemperatureFileCandidates(image, QString()))
  {
    if (QFileInfo::exists(candidate))
    {
      found = candidate;
      break;
    }
  }
  EXPECT_EQ(found, QDir::cleanPath(Path("moved/thermal/cam_7.txt")));
  const auto matrix = edgefit::LoadTemperatureFile(found.toStdString(), 3, 2);
  EXPECT_TRUE(matrix.IsValid());
}

// ESRI ASCII grid and "[Settings]" exports: read with edgefit like edge assist does.
TEST(MetadataImporterTextHeaderTest, ReadsEsriGridWithNoData)
{
  const QString path = QString(POLYSEG_TEST_DATA_DIR) + "/thermal/esri_4x3.asc";
  int width = 0;
  int height = 0;
  MetadataImporter::ImportError error;
  ASSERT_TRUE(MetadataImporter::ParseHeaderWithError(path, width, height, error))
      << error.message.toStdString();
  EXPECT_EQ(QSize(width, height), QSize(4, 3));

  const QImage image = MetadataImporter::ImportMetadataFileWithError(path, Settings(), error);
  ASSERT_FALSE(image.isNull()) << error.message.toStdString();
  EXPECT_EQ(image.size(), QSize(4, 3));
  EXPECT_EQ(qGray(image.pixel(0, 0)), 0);    // 30
  EXPECT_EQ(qGray(image.pixel(3, 2)), 255);  // 41, clamped to 40
  // NODATA takes the nearest valid value (31), as edge assist reads it
  EXPECT_EQ(qGray(image.pixel(1, 1)), 25);
  const auto matrix = edgefit::LoadTemperatureFile(path.toStdString(), 4, 3);
  ASSERT_TRUE(matrix.IsValid());
  EXPECT_FLOAT_EQ(matrix.values[5], 31.0f);
}

TEST(MetadataImporterTextHeaderTest, ReadsSettingsBlockWithDecimalComma)
{
  const QString path = QString(POLYSEG_TEST_DATA_DIR) + "/thermal/settings_3x2.txt";
  MetadataImporter::ImportError error;
  const QImage image = MetadataImporter::ImportMetadataFileWithError(path, Settings(), error);
  ASSERT_FALSE(image.isNull()) << error.message.toStdString();
  EXPECT_EQ(image.size(), QSize(3, 2));
  EXPECT_EQ(qGray(image.pixel(1, 0)), 63);  // 32,5
  EXPECT_EQ(qGray(image.pixel(2, 1)), 255);

  MetadataImporter::ImportSettings cropped = Settings();
  cropped.enable_cropping = true;
  cropped.crop_start_x = 1;
  cropped.crop_start_y = 0;
  cropped.crop_end_x = 4;  // outside the 3 x 2 matrix
  cropped.crop_end_y = 2;
  EXPECT_TRUE(MetadataImporter::ImportMetadataFileWithError(path, cropped, error).isNull());
  EXPECT_EQ(error.type, MetadataImporter::ImportError::CROP_BOUNDARY_ERROR);
}

TEST(MetadataImporterTextHeaderTest, OnlyKnownHeadersAreText)
{
  EXPECT_TRUE(HasTextHeader("ncols 320"));
  EXPECT_TRUE(HasTextHeader("NODATA_value -9999"));
  EXPECT_TRUE(HasTextHeader("[Settings]"));
  EXPECT_TRUE(HasTextHeader(QString(QChar(0xFEFF)) + "[Settings]"));
  EXPECT_FALSE(HasTextHeader("320 240"));
  EXPECT_FALSE(HasTextHeader("abc def"));
  EXPECT_FALSE(HasTextHeader(""));
}

TEST_F(DataFileImportTest, TextHeaderFileWithoutDataIsReported)
{
  Batch batch(ProjectOptions());
  const auto result = batch.Import(WriteSource("src/empty.asc", "ncols 2\nnrows 2\n"));
  EXPECT_EQ(result.status, Status::kFailed);
  EXPECT_TRUE(result.reason.contains("No 'width height' header")) << result.reason.toStdString();
}

TEST_F(DataFileImportTest, EsriFileIsImportedAndCopiedUnchanged)
{
  const QString fixture = QString(POLYSEG_TEST_DATA_DIR) + "/thermal/esri_4x3.asc";
  Batch batch(ProjectOptions());
  const auto result = batch.Import(WriteSource("src/esri.asc", ReadFile(fixture)));

  ASSERT_EQ(result.status, Status::kImported) << result.reason.toStdString();
  EXPECT_EQ(QFileInfo(result.image_path).fileName(), "metadata_esri_4x3.png");
  EXPECT_EQ(result.temperature_path, Path("project/thermal/esri.asc"));
  EXPECT_EQ(ReadFile(result.temperature_path), ReadFile(fixture));
}

TEST_F(DataFileImportTest, DataCropOfATextHeaderFileWritesTheParsedMatrix)
{
  Options options = ProjectOptions();
  options.settings.enable_cropping = true;
  options.settings.crop_start_x = 1;
  options.settings.crop_start_y = 1;
  options.settings.crop_end_x = 3;
  options.settings.crop_end_y = 3;
  Batch batch(options);
  const QString fixture = QString(POLYSEG_TEST_DATA_DIR) + "/thermal/esri_4x3.asc";
  const auto result = batch.Import(WriteSource("src/esri.asc", ReadFile(fixture)));

  ASSERT_EQ(result.status, Status::kImported) << result.reason.toStdString();
  EXPECT_EQ(QImage(result.image_path).size(), QSize(2, 2));
  // NODATA is already filled with the nearest value (31)
  EXPECT_EQ(ReadFile(result.temperature_path), QByteArray("2 2\n31 36\n39 40\n"));

  // Decimal comma in the source: the copy is written with '.'
  MetadataImporter::ImportSettings first_row = Settings();
  first_row.enable_cropping = true;
  first_row.crop_start_x = 0;
  first_row.crop_start_y = 0;
  first_row.crop_end_x = 2;
  first_row.crop_end_y = 1;
  QByteArray decimal;
  QString error;
  ASSERT_TRUE(datafileimport::CropDataText("[Settings]\n[Data]\n30,25;31\n32;33,5\n", first_row,
                                           &decimal, &error))
      << error.toStdString();
  EXPECT_EQ(decimal, QByteArray("2 1\n30.25 31\n"));
}

TEST_F(DataFileImportTest, FolderPrefixSeparatesSameNamesFromDifferentFolders)
{
  Options options = ProjectOptions();
  ImportPathConfig paths;
  paths.base_path = Path("src");
  options.folder_prefix = paths;
  Batch batch(options);
  const auto first = batch.Import(WriteSource("src/p1/frame.txt", kFrame));
  const auto second = batch.Import(WriteSource("src/p2/BMP/frame.txt", "3 2\n1 1 1\n1 1 1\n"));
  const auto top = batch.Import(WriteSource("src/top.txt", kFrame));

  ASSERT_EQ(first.status, Status::kImported) << first.reason.toStdString();
  ASSERT_EQ(second.status, Status::kImported) << second.reason.toStdString();
  ASSERT_EQ(top.status, Status::kImported) << top.reason.toStdString();
  // Same prefix as Add Images: folders below the base path, skip folders (BMP) dropped
  EXPECT_EQ(first.image_path, Path("project/images/metadata_p1_frame_3x2.png"));
  EXPECT_EQ(second.image_path, Path("project/images/metadata_p2_frame_3x2.png"));
  EXPECT_EQ(top.image_path, Path("project/images/metadata_top_3x2.png"));
  EXPECT_EQ(first.temperature_path, Path("project/thermal/p1_frame.txt"));
  EXPECT_EQ(ReadFile(second.temperature_path), QByteArray("3 2\n1 1 1\n1 1 1\n"));

  // Edge assist finds the prefixed copy for the prefixed image name
  QString found;
  for (const auto& candidate : EdgeAssist::TemperatureFileCandidates(second.image_path, QString()))
  {
    if (QFileInfo::exists(candidate))
    {
      found = candidate;
      break;
    }
  }
  EXPECT_EQ(found, QDir::cleanPath(Path("project/thermal/p2_frame.txt")));
}

// The default import path config (no base path) adds no prefix, not the whole
// absolute source folder.
TEST_F(DataFileImportTest, DefaultFolderPrefixKeepsThePlainName)
{
  Options options = ProjectOptions();
  options.folder_prefix = ImportPathConfig();
  Batch batch(options);
  const auto result = batch.Import(WriteSource("src/cam1/frame.txt", kFrame));

  ASSERT_EQ(result.status, Status::kImported) << result.reason.toStdString();
  EXPECT_EQ(result.image_path, Path("project/images/metadata_frame_3x2.png"));
  EXPECT_EQ(result.temperature_path, Path("project/thermal/frame.txt"));
}

// Without a base path a different file with the same name gets the whole folder path
// name instead of being skipped as "already in the project"; the same file is skipped.
TEST_F(DataFileImportTest, DefaultFolderPrefixFallsBackToTheFolderPathForAnotherFile)
{
  Options options = ProjectOptions();
  options.folder_prefix = ImportPathConfig();
  const QString cam1 = WriteSource("src/cam1/frame.txt", kFrame);
  const QString cam2 = WriteSource("src/cam2/frame.txt", "3 2\n31 31 31\n31 31 31\n");
  const QString cam3 = WriteSource("src/cam3/frame.txt", "3 2\n32 32 32\n32 32 32\n");
  const QString full2 = ImportPathConfig().FolderPathPrefix(cam2) + "frame";
  ASSERT_EQ(Batch(options).Import(cam1).status, Status::kImported);

  Batch batch(options);
  const auto second = batch.Import(cam2);
  ASSERT_EQ(second.status, Status::kImported) << second.reason.toStdString();
  EXPECT_EQ(second.image_path, Path("project/images/" + ImportedImageFileName(full2, 3, 2)));
  EXPECT_EQ(second.temperature_path, Path("project/thermal/" + full2 + ".txt"));
  EXPECT_EQ(ReadFile(Path("project/thermal/frame.txt")), kFrame);

  // The same files again: both are already in the project, under their own names
  Batch again(options);
  const auto first_again = again.Import(cam1);
  const auto second_again = again.Import(cam2);
  EXPECT_EQ(first_again.status, Status::kSkipped) << first_again.reason.toStdString();
  EXPECT_EQ(first_again.image_path, Path("project/images/metadata_frame_3x2.png"));
  EXPECT_EQ(second_again.status, Status::kSkipped) << second_again.reason.toStdString();
  EXPECT_EQ(second_again.image_path, second.image_path);
  EXPECT_EQ(QDir(Path("project/images")).entryList(QDir::Files).size(), 2);

  // A third file whose folder path name is taken by another file (cam2's copy moved there)
  // fails without Replace and replaces that name with it
  const QString full3 = ImportPathConfig().FolderPathPrefix(cam3) + "frame";
  ASSERT_TRUE(
      QFile::copy(second.image_path, Path("project/images/" + ImportedImageFileName(full3, 3, 2))));
  ASSERT_TRUE(QFile::copy(second.temperature_path, Path("project/thermal/" + full3 + ".txt")));
  const auto third = Batch(options).Import(cam3);
  EXPECT_EQ(third.status, Status::kFailed);
  EXPECT_TRUE(third.reason.contains("already in the project from other files"))
      << third.reason.toStdString();
  options.replace_existing = true;
  const auto replaced = Batch(options).Import(cam3);
  EXPECT_EQ(replaced.status, Status::kImported) << replaced.reason.toStdString();
  EXPECT_EQ(replaced.image_path, Path("project/images/" + ImportedImageFileName(full3, 3, 2)));
  EXPECT_EQ(ReadFile(replaced.temperature_path), ReadFile(cam3));
  EXPECT_EQ(ReadFile(Path("project/thermal/frame.txt")), kFrame);
}

// Same rule in one batch and without temperature copies (the image pixels are compared).
TEST_F(DataFileImportTest, DefaultFolderPrefixWithoutCopiesComparesThePixels)
{
  Options options = ProjectOptions();
  options.thermal_dir.clear();
  options.folder_prefix = ImportPathConfig();
  const QString cam1 = WriteSource("src/cam1/frame.txt", kFrame);
  const QString cam2 = WriteSource("src/cam2/frame.txt", "3 2\n31 31 31\n31 31 31\n");
  Batch batch(options);
  const auto first = batch.Import(cam1);
  const auto second = batch.Import(cam2);
  ASSERT_EQ(first.status, Status::kImported) << first.reason.toStdString();
  ASSERT_EQ(second.status, Status::kImported) << second.reason.toStdString();
  EXPECT_EQ(first.image_path, Path("project/images/metadata_frame_3x2.png"));
  EXPECT_EQ(second.image_path,
            Path("project/images/" +
                 ImportedImageFileName(ImportPathConfig().FolderPathPrefix(cam2) + "frame", 3, 2)));

  Batch again(options);
  EXPECT_EQ(again.Import(cam1).status, Status::kSkipped);
  EXPECT_EQ(again.Import(cam2).status, Status::kSkipped);
  EXPECT_EQ(QDir(Path("project/images")).entryList(QDir::Files).size(), 2);
}

// An image imported before the folder prefix (plain name) is the image of that file:
// it is skipped under its old name and gets its missing copy under the old name too.
TEST_F(DataFileImportTest, LegacyUnprefixedImageIsAlreadyInTheProject)
{
  const QString source = WriteSource("src/cam1/frame.txt", kFrame);
  {
    Options legacy = ProjectOptions();
    legacy.thermal_dir.clear();
    ASSERT_EQ(Batch(legacy).Import(source).status, Status::kImported);
  }
  const QString legacy_image = Path("project/images/metadata_frame_3x2.png");
  const QByteArray image_bytes = ReadFile(legacy_image);
  ASSERT_FALSE(image_bytes.isEmpty());

  Options options = ProjectOptions();
  ImportPathConfig paths;
  paths.base_path = Path("src");
  options.folder_prefix = paths;
  Batch batch(options);
  const auto result = batch.Import(source);

  EXPECT_EQ(result.status, Status::kSkipped) << result.reason.toStdString();
  EXPECT_EQ(result.image_path, legacy_image);
  EXPECT_EQ(result.note, "temperature copy added");
  EXPECT_EQ(result.temperature_path, Path("project/thermal/frame.txt"));
  EXPECT_FALSE(QFileInfo::exists(Path("project/images/metadata_cam1_frame_3x2.png")));
  EXPECT_EQ(QDir(Path("project/images")).entryList(QDir::Files),
            QStringList{"metadata_frame_3x2.png"});
  EXPECT_EQ(ReadFile(legacy_image), image_bytes);

  // Replace rewrites the old image in place
  options.replace_existing = true;
  Batch replace(options);
  const auto replaced = replace.Import(source);
  EXPECT_EQ(replaced.status, Status::kImported) << replaced.reason.toStdString();
  EXPECT_EQ(replaced.image_path, legacy_image);
  EXPECT_EQ(QDir(Path("project/images")).entryList(QDir::Files),
            QStringList{"metadata_frame_3x2.png"});
}

// A plain name written by this batch (a file directly in the base path) is not taken for a
// legacy image of a same-named file in a subfolder.
TEST_F(DataFileImportTest, PlainNameFromThisBatchIsNotLegacy)
{
  Options options = ProjectOptions();
  ImportPathConfig paths;
  paths.base_path = Path("src");
  options.folder_prefix = paths;
  Batch batch(options);
  const auto top = batch.Import(WriteSource("src/frame.txt", kFrame));
  const auto sub = batch.Import(WriteSource("src/cam1/frame.txt", kFrame));

  ASSERT_EQ(top.status, Status::kImported) << top.reason.toStdString();
  ASSERT_EQ(sub.status, Status::kImported) << sub.reason.toStdString();
  EXPECT_EQ(top.image_path, Path("project/images/metadata_frame_3x2.png"));
  EXPECT_EQ(sub.image_path, Path("project/images/metadata_cam1_frame_3x2.png"));
}

TEST_F(DataFileImportTest, SkippedImageGetsTheMissingTemperatureCopy)
{
  const QString source = WriteSource("src/a.txt", "4 2\n30 31 32 33\n34 35 36 37\n");
  Options options = ProjectOptions();
  options.settings.enable_cropping = true;
  options.settings.crop_start_x = 1;
  options.settings.crop_start_y = 0;
  options.settings.crop_end_x = 3;
  options.settings.crop_end_y = 2;
  {
    Options no_copy = options;
    no_copy.thermal_dir.clear();
    Batch batch(no_copy);
    ASSERT_EQ(batch.Import(source).status, Status::kImported);
  }
  const QString image_path = Path("project/images/metadata_a_2x2.png");
  const QByteArray image_bytes = ReadFile(image_path);
  ASSERT_FALSE(image_bytes.isEmpty());

  options.settings.range_max = 100.0;  // would render differently: the image must stay
  Batch batch(options);
  const auto result = batch.Import(source);
  EXPECT_EQ(result.status, Status::kSkipped);
  EXPECT_EQ(result.note, "temperature copy added");
  EXPECT_EQ(result.temperature_path, Path("project/thermal/a.txt"));
  EXPECT_EQ(ReadFile(result.temperature_path), QByteArray("2 2\n31 32\n35 36\n"));
  EXPECT_EQ(ReadFile(image_path), image_bytes);
  EXPECT_TRUE(batch.Summary(0).contains("Skipped: 1"));
  EXPECT_TRUE(batch.Summary(0).contains("With notes (see details): 1"));
  EXPECT_TRUE(batch.Details().contains("a.txt: temperature copy added"));

  // A copy that exists (even a different one) is left alone
  WriteSource("project/thermal/a.txt", "2 2\n0 0\n0 0\n");
  Batch again(options);
  const auto skipped = again.Import(source);
  EXPECT_EQ(skipped.status, Status::kSkipped);
  EXPECT_TRUE(skipped.note.isEmpty());
  EXPECT_EQ(ReadFile(Path("project/thermal/a.txt")), QByteArray("2 2\n0 0\n0 0\n"));
}

TEST_F(DataFileImportTest, SkippedImageWithoutCopyOptionGetsNoCopy)
{
  const QString source = WriteSource("src/a.txt", kFrame);
  Options options = ProjectOptions();
  options.thermal_dir.clear();
  ASSERT_EQ(Batch(options).Import(source).status, Status::kImported);
  Batch batch(options);
  const auto result = batch.Import(source);
  EXPECT_EQ(result.status, Status::kSkipped);
  EXPECT_TRUE(result.note.isEmpty());
  EXPECT_FALSE(QFileInfo::exists(Path("project/thermal")));
}

TEST(ApplyProjectCropTest, ZeroSizeMeansToTheEdge)
{
  QImage image(4, 3, QImage::Format_Grayscale8);
  CropConfig crop;
  crop.enabled = true;
  crop.x = 1;
  crop.y = 2;
  QImage out;
  QString error;
  ASSERT_TRUE(datafileimport::ApplyProjectCrop(image, crop, &out, &error));
  EXPECT_EQ(out.size(), QSize(3, 1));
  crop.x = 4;
  EXPECT_FALSE(datafileimport::ApplyProjectCrop(image, crop, &out, &error));
  EXPECT_FALSE(error.isEmpty());
}
