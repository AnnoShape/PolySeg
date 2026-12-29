#include "imageresume.h"

#include <gtest/gtest.h>

#include <QDir>
#include <QFile>
#include <QSettings>
#include <QTemporaryDir>

namespace
{

const QStringList kImages{"a.png", "b.png", "c.png"};

}  // namespace

// Each test uses its own INI file: the user's settings are never read or written.
class ImageResumeTest : public ::testing::Test
{
 protected:
  void SetUp() override
  {
    ASSERT_TRUE(dir_.isValid());
    project_ = dir_.path() + "/P.polyseg";
    QFile file(project_);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
  }

  QTemporaryDir dir_;
  QString project_;
};

TEST_F(ImageResumeTest, RoundTripThroughTheSettingsFile)
{
  {
    QSettings settings(dir_.path() + "/settings.ini", QSettings::IniFormat);
    imageresume::Store(settings, project_, "c.png");
    settings.sync();
    ASSERT_EQ(settings.status(), QSettings::NoError);
  }
  QSettings reopened(dir_.path() + "/settings.ini", QSettings::IniFormat);
  EXPECT_EQ(imageresume::Restore(reopened, project_, kImages), 2);
}

TEST_F(ImageResumeTest, NothingStoredStartsAtTheFirstImage)
{
  QSettings settings(dir_.path() + "/settings.ini", QSettings::IniFormat);
  EXPECT_EQ(imageresume::Restore(settings, project_, kImages), 0);
}

TEST_F(ImageResumeTest, RemovedImageFallsBackToTheFirst)
{
  QSettings settings(dir_.path() + "/settings.ini", QSettings::IniFormat);
  imageresume::Store(settings, project_, "gone.png");
  EXPECT_EQ(imageresume::Restore(settings, project_, kImages), 0);
}

TEST_F(ImageResumeTest, StoresTheNameNotTheIndex)
{
  QSettings settings(dir_.path() + "/settings.ini", QSettings::IniFormat);
  imageresume::Store(settings, project_, "b.png");
  // An image added before "b.png" shifts its index.
  EXPECT_EQ(imageresume::Restore(settings, project_, {"a.png", "a2.png", "b.png"}), 2);
}

TEST_F(ImageResumeTest, ProjectsAreKeptApart)
{
  QSettings settings(dir_.path() + "/settings.ini", QSettings::IniFormat);
  const QString other = dir_.path() + "/Other.polyseg";
  imageresume::Store(settings, project_, "b.png");
  imageresume::Store(settings, other, "c.png");
  EXPECT_EQ(imageresume::Restore(settings, project_, kImages), 1);
  EXPECT_EQ(imageresume::Restore(settings, other, kImages), 2);
  EXPECT_NE(imageresume::SettingsKey(project_), imageresume::SettingsKey(other));
}

TEST_F(ImageResumeTest, EquivalentPathsShareTheKey)
{
  ASSERT_TRUE(QDir().mkpath(dir_.path() + "/sub"));
  const QString detour = dir_.path() + "/sub/../P.polyseg";
  EXPECT_EQ(imageresume::SettingsKey(detour), imageresume::SettingsKey(project_));
  EXPECT_TRUE(imageresume::SettingsKey(project_).startsWith("LastImage/"));
}
