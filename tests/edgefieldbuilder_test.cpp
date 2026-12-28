// Background edge field building: generations, stale results, the builder's single in-flight
// build. Runs without a display (QGuiApplication on the offscreen platform).

#include "edgefieldbuilder.h"

#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QTemporaryDir>
#include <QTextStream>

namespace
{

QImage Gray(int w, int h, int value)
{
  QImage image(w, h, QImage::Format_Grayscale8);
  image.fill(value);
  return image;
}

// Processes events until the builder is idle (its finished signal was handled).
bool WaitIdle(const EdgeFieldBuilder& builder)
{
  QDeadlineTimer deadline(10000);
  while (builder.IsBuilding() && !deadline.hasExpired())
    QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
  return !builder.IsBuilding();
}

TEST(EdgeAssistGeneration, ImageAndFieldSettingsBumpGeneration)
{
  EdgeAssist assist;
  const uint64_t g0 = assist.Generation();
  assist.SetImage(Gray(8, 6, 10), QString());
  const uint64_t g1 = assist.Generation();
  EXPECT_GT(g1, g0);

  EdgeAssistSettings s = assist.Settings();
  s.isotherm_step = 2.0;  // isolines only: the field stays current
  assist.SetSettings(s);
  EXPECT_EQ(assist.Generation(), g1);
  s.smoothing_sigma = 3.0;
  assist.SetSettings(s);
  EXPECT_GT(assist.Generation(), g1);
}

TEST(EdgeAssistGeneration, StaleResultIsDropped)
{
  EdgeAssist assist;
  assist.SetBuildFieldOnDemand(false);
  assist.SetImage(Gray(8, 6, 10), QString());
  const EdgeAssist::FieldInputs old_inputs = assist.CurrentFieldInputs();
  assist.SetImage(Gray(5, 4, 10), QString());

  EXPECT_FALSE(assist.AdoptField(EdgeAssist::BuildField(old_inputs)));
  EXPECT_FALSE(assist.FieldCurrent());
  EXPECT_FALSE(assist.EnsureField());  // no on-demand build

  EXPECT_TRUE(assist.AdoptField(EdgeAssist::BuildField(assist.CurrentFieldInputs())));
  EXPECT_TRUE(assist.FieldCurrent());
  EXPECT_TRUE(assist.EnsureField());
  EXPECT_EQ(assist.Field().width, 5);
  // A second result for the same generation changes nothing
  EXPECT_FALSE(assist.AdoptField(EdgeAssist::BuildField(assist.CurrentFieldInputs())));
}

TEST(EdgeAssistGeneration, SettingsChangeKeepsOldFieldUntilAdopted)
{
  EdgeAssist assist;
  assist.SetBuildFieldOnDemand(false);
  assist.SetImage(Gray(8, 6, 100), QString());
  ASSERT_TRUE(assist.AdoptField(EdgeAssist::BuildField(assist.CurrentFieldInputs())));
  const float before = *assist.TemperatureAt(QPointF(1.5, 1.5));

  EdgeAssistSettings s = assist.Settings();
  s.gray_t_max = s.gray_t_max + 10.0;
  assist.SetSettings(s);
  EXPECT_FALSE(assist.FieldCurrent());
  // Snap, livewire and the readout keep working on the previous field meanwhile
  EXPECT_TRUE(assist.EnsureField());
  EXPECT_FLOAT_EQ(*assist.TemperatureAt(QPointF(1.5, 1.5)), before);

  ASSERT_TRUE(assist.AdoptField(EdgeAssist::BuildField(assist.CurrentFieldInputs())));
  EXPECT_GT(*assist.TemperatureAt(QPointF(1.5, 1.5)), before);
}

bool WriteConstantMatrix(const QString& path, int w, int h, float value)
{
  QFile file(path);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) return false;
  QTextStream out(&file);
  for (int y = 0; y < h; ++y)
  {
    for (int x = 0; x < w; ++x) out << (x > 0 ? " " : "") << value;
    out << '\n';
  }
  return true;
}

TEST(EdgeAssistGeneration, FieldSettingsKeepOldFieldUntilAdopted)
{
  EdgeAssist assist;
  assist.SetBuildFieldOnDemand(false);
  assist.SetImage(Gray(8, 6, 100), QString());
  ASSERT_TRUE(assist.AdoptField(EdgeAssist::BuildField(assist.CurrentFieldInputs())));

  using Change = void (*)(EdgeAssistSettings&);
  const Change changes[] = {
      [](EdgeAssistSettings& s) { s.temperature_dir = "/nonexistent/thermal"; },
      [](EdgeAssistSettings& s) { s.scale_with_image = !s.scale_with_image; },
      [](EdgeAssistSettings& s) { s.reference_width = s.reference_width + 1; },
  };
  for (const Change change : changes)
  {
    const uint64_t before = assist.Generation();
    EdgeAssistSettings s = assist.Settings();
    change(s);
    assist.SetSettings(s);
    EXPECT_GT(assist.Generation(), before);
    EXPECT_FALSE(assist.FieldCurrent());
    EXPECT_TRUE(assist.EnsureField());  // the old field stays in use
    EXPECT_EQ(assist.Field().width, 8);
    ASSERT_TRUE(assist.AdoptField(EdgeAssist::BuildField(assist.CurrentFieldInputs())));
  }
}

TEST(EdgeAssistGeneration, BuildFieldUsesTemperatureFile)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString image_path = dir.filePath("frame.png");
  ASSERT_TRUE(WriteConstantMatrix(dir.filePath("frame.txt"), 8, 6, 33.5f));

  EdgeAssist assist;
  assist.SetBuildFieldOnDemand(false);
  assist.SetImage(Gray(8, 6, 100), image_path);
  EdgeAssist::FieldResult result = EdgeAssist::BuildField(assist.CurrentFieldInputs());
  EXPECT_TRUE(result.uses_temperature_file);
  EXPECT_EQ(result.temperature_path, QDir::cleanPath(dir.filePath("frame.txt")));
  ASSERT_EQ(result.temperature.size(), 48u);
  EXPECT_FLOAT_EQ(result.temperature[0], 33.5f);

  ASSERT_TRUE(assist.AdoptField(std::move(result)));
  EXPECT_TRUE(assist.UsesTemperatureFile());
  EXPECT_FLOAT_EQ(*assist.TemperatureAt(QPointF(2.5, 2.5)), 33.5f);
}

TEST(EdgeFieldBuilder, BuildsInBackgroundAndSignals)
{
  EdgeAssist assist;
  EdgeFieldBuilder builder(&assist);
  int adopted = 0;
  QObject::connect(&builder, &EdgeFieldBuilder::FieldAdopted, [&adopted] { ++adopted; });
  EXPECT_FALSE(builder.Request());  // no image

  assist.SetImage(Gray(64, 48, 50), QString());
  EXPECT_FALSE(assist.EnsureField());  // never built on the calling thread
  EXPECT_FALSE(builder.Request());
  EXPECT_TRUE(builder.IsBuilding());
  ASSERT_TRUE(WaitIdle(builder));
  EXPECT_EQ(adopted, 1);
  EXPECT_TRUE(assist.FieldCurrent());
  EXPECT_TRUE(builder.Request());  // current: nothing to do
  EXPECT_FALSE(builder.IsBuilding());
}

TEST(EdgeFieldBuilder, ImageChangeDuringBuildRebuildsForNewImage)
{
  EdgeAssist assist;
  EdgeFieldBuilder builder(&assist);
  int adopted = 0;
  QObject::connect(&builder, &EdgeFieldBuilder::FieldAdopted, [&adopted] { ++adopted; });

  assist.SetImage(Gray(64, 48, 50), QString());
  builder.Request();
  // Next image while the first build runs: only one build in flight, the request is queued
  assist.SetImage(Gray(30, 20, 50), QString());
  builder.Request();
  assist.SetImage(Gray(31, 21, 50), QString());
  builder.Request();
  ASSERT_TRUE(WaitIdle(builder));

  EXPECT_TRUE(assist.FieldCurrent());
  EXPECT_EQ(assist.Field().width, 31);
  EXPECT_EQ(assist.Field().height, 21);
  EXPECT_EQ(adopted, 1);  // the result for the first image was dropped
}

TEST(EdgeFieldBuilder, ImageChangeWithoutRequestDoesNotRebuild)
{
  EdgeAssist assist;
  EdgeFieldBuilder builder(&assist);
  assist.SetImage(Gray(64, 48, 50), QString());
  builder.Request();
  assist.SetImage(Gray(30, 20, 50), QString());  // edge assist off: nobody asks for the field
  ASSERT_TRUE(WaitIdle(builder));
  EXPECT_FALSE(assist.FieldCurrent());
  EXPECT_FALSE(assist.Field().IsValid());
}

TEST(EdgeFieldBuilder, WaitForCurrentBlocksUntilAdopted)
{
  EdgeAssist assist;
  EdgeFieldBuilder builder(&assist);
  int adopted = 0;
  QObject::connect(&builder, &EdgeFieldBuilder::FieldAdopted, [&adopted] { ++adopted; });
  EXPECT_FALSE(builder.WaitForCurrent());  // no image

  assist.SetImage(Gray(64, 48, 50), QString());
  builder.Request();
  assist.SetImage(Gray(30, 20, 50), QString());  // the running build becomes stale
  EXPECT_TRUE(builder.WaitForCurrent());
  EXPECT_TRUE(assist.FieldCurrent());
  EXPECT_EQ(assist.Field().width, 30);
  EXPECT_FALSE(builder.IsBuilding());
  // The queued finished signal of the waited build does not adopt again
  QCoreApplication::processEvents();
  EXPECT_EQ(adopted, 1);
}

}  // namespace
