// Image extension list of a project (Import/Export Settings) and the image
// scan that uses it (PS-500).

#include <gtest/gtest.h>

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include "imageextensions.h"

using imageextensions::DefaultExtensions;
using imageextensions::FileDialogFilter;
using imageextensions::ListImageFiles;
using imageextensions::Matches;
using imageextensions::Parse;
using imageextensions::RejectedEntriesWarning;

namespace
{

bool Touch(const QString& path)
{
  QFile file(path);
  return file.open(QIODevice::WriteOnly) && file.write("x") == 1;
}

}  // namespace

TEST(ImageExtensionsTest, ParseNormalizesEntries)
{
  EXPECT_EQ(Parse(" PNG, .Jpg ;*.TIFF  webp"), (QStringList{"png", "jpg", "tiff", "webp"}));
}

TEST(ImageExtensionsTest, ParseDropsEmptyEntriesAndDuplicates)
{
  EXPECT_EQ(Parse("png,, ,png, PNG, .png, *.png, jpg"), (QStringList{"png", "jpg"}));
}

TEST(ImageExtensionsTest, ParseRejectsInvalidEntries)
{
  QStringList rejected;
  EXPECT_EQ(Parse("png, *, j?g, a/b, ., *.tar.gz, bmp", &rejected), (QStringList{"png", "bmp"}));
  EXPECT_EQ(rejected, (QStringList{"*", "j?g", "a/b", "*.tar.gz"}));
}

TEST(ImageExtensionsTest, EmptyOrInvalidListYieldsDefaults)
{
  EXPECT_EQ(Parse(""), DefaultExtensions());
  EXPECT_EQ(Parse(" , ; "), DefaultExtensions());
  EXPECT_EQ(Parse("*, ???"), DefaultExtensions());
}

// The settings dialog shows this text so invalid entries do not vanish silently.
TEST(ImageExtensionsTest, WarningListsRejectedEntries)
{
  EXPECT_EQ(RejectedEntriesWarning("png, *.ti?f, j-pg, .webp"),
            "These image extensions were ignored (only letters and digits are allowed): "
            "*.ti?f, j-pg.");
}

TEST(ImageExtensionsTest, WarningSaysWhenDefaultsAreUsed)
{
  EXPECT_EQ(RejectedEntriesWarning("??"),
            "These image extensions were ignored (only letters and digits are allowed): ??.\n"
            "No valid extension is left, so the defaults are used: jpg, jpeg, png, bmp.");
}

TEST(ImageExtensionsTest, NoWarningForValidOrEmptyList)
{
  EXPECT_EQ(RejectedEntriesWarning("png, .JPG ,, *.tif"), "");
  EXPECT_EQ(RejectedEntriesWarning(""), "");
}

TEST(ImageExtensionsTest, FormatAndParseRoundTrip)
{
  const QStringList list{"png", "tif"};
  EXPECT_EQ(imageextensions::Format(list), "png, tif");
  EXPECT_EQ(Parse(imageextensions::Format(list)), list);
}

TEST(ImageExtensionsTest, MatchesIgnoresCase)
{
  EXPECT_TRUE(Matches("photo.PNG", {"png"}));
  EXPECT_TRUE(Matches("photo.Jpeg", {"jpeg"}));
  EXPECT_FALSE(Matches("photo.png.txt", {"png"}));
  EXPECT_FALSE(Matches("png", {"png"}));
}

TEST(ImageExtensionsTest, ScanFindsUpperCaseExtensionsSortedByName)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  for (const char* name : {"b.PNG", "a.jpg", "c.JPEG", "notes.txt", "d.tif"})
  {
    ASSERT_TRUE(Touch(dir.filePath(name)));
  }
  ASSERT_TRUE(QDir(dir.path()).mkdir("folder.png"));

  EXPECT_EQ(ListImageFiles(dir.path(), DefaultExtensions()),
            (QStringList{"a.jpg", "b.PNG", "c.JPEG"}));
}

TEST(ImageExtensionsTest, ScanUsesCustomList)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  for (const char* name : {"a.jpg", "b.tif", "c.TIFF", "d.png"})
  {
    ASSERT_TRUE(Touch(dir.filePath(name)));
  }
  EXPECT_EQ(ListImageFiles(dir.path(), Parse("tif, tiff")), (QStringList{"b.tif", "c.TIFF"}));
  EXPECT_TRUE(ListImageFiles(dir.filePath("missing"), DefaultExtensions()).isEmpty());
}

TEST(ImageExtensionsTest, FileDialogFilterListsBothCases)
{
  EXPECT_EQ(FileDialogFilter({"png", "jpg"}), "Images (*.png *.PNG *.jpg *.JPG)");
}
