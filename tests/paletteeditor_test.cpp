// Own palettes: the editor, its gradient, the palette files it writes and the colour bar.
// main() lives in mainwindow_test.cpp (QSettings redirection).

#include "paletteeditor.h"

#include <gtest/gtest.h>

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "colourbar.h"
#include "gradientedit.h"
#include "projectconfig.h"
#include "projectsettingstab.h"
#include "skiponwindows.h"
#include "temporaryconfigdir.h"

using thermalpalette::Palette;
using thermalpalette::Stop;

namespace
{

class PaletteEditorTest : public ::testing::Test
{
 protected:
  void SetUp() override
  {
    ASSERT_TRUE(project_.isValid());
    SKIP_ON_WINDOWS("needs XDG_CONFIG_HOME, to leave the palettes of the user alone");
    ASSERT_TRUE(config_dir_.IsActive());
  }

  // The palettes as the program finds them.
  thermalpalette::Library Library() const
  {
    return thermalpalette::LoadPalettes(thermalpalette::DefaultSources(project_.path()));
  }

  static void SetName(PaletteEditor* editor, const QString& name)
  {
    editor->findChild<QLineEdit*>("palette_name")->setText(name);
  }
  static void SaveInProject(PaletteEditor* editor)
  {
    auto* location = editor->findChild<QComboBox*>("palette_location");
    location->setCurrentIndex(location->findData("project"));
  }

  TemporaryConfigDir config_dir_;  // first: the folder of the user's palettes is inside
  QTemporaryDir project_;
  QDir user_dir_{thermalpalette::UserPaletteDirectory()};
  QString error_;
};

}  // namespace

TEST_F(PaletteEditorTest, BuiltInPalettesAreCopiedNotChanged)
{
  PaletteEditor editor(project_.path(), "Rainbow", {15.0, 40.0});
  auto* save = editor.findChild<QPushButton*>("palette_save");
  EXPECT_FALSE(save->isEnabled());
  EXPECT_FALSE(editor.findChild<GradientEdit*>()->isEnabled());

  editor.NewFromSelected();
  EXPECT_TRUE(save->isEnabled());
  EXPECT_EQ(editor.Edited().name, "My Rainbow");
  SetName(&editor, "rainbow");
  EXPECT_FALSE(editor.SaveEdited(&error_));
  SetName(&editor, "Grey");
  EXPECT_FALSE(editor.SaveEdited(&error_));
  EXPECT_TRUE(editor.HasUnsavedEdits());

  SetName(&editor, "Cows / summer");
  QSignalSpy saved(&editor, &PaletteEditor::Saved);
  ASSERT_TRUE(editor.SaveEdited(&error_)) << error_.toStdString();
  EXPECT_EQ(saved.count(), 1);
  EXPECT_FALSE(editor.HasUnsavedEdits());
  EXPECT_TRUE(user_dir_.exists("cows_summer.json"));
  const auto library = Library();
  ASSERT_NE(library.Find("Cows / summer"), nullptr);
  EXPECT_EQ(library.Find("Cows / summer")->stops.size(), library.Find("Rainbow")->stops.size());
  EXPECT_TRUE(library.errors.isEmpty());
}

TEST_F(PaletteEditorTest, FixedTemperatures)
{
  PaletteEditor editor(project_.path(), "Rainbow", {15.0, 40.0});
  editor.NewFromSelected();
  editor.findChild<QRadioButton*>("palette_absolute")->setChecked(true);
  Palette palette = editor.Edited();
  EXPECT_EQ(palette.mode, Palette::Mode::kAbsolute);
  EXPECT_EQ(palette.stops.front().at, 15.0);
  EXPECT_EQ(palette.stops.back().at, 40.0);
  EXPECT_DOUBLE_EQ(palette.stops[1].at, 15.0 + 0.12 * 25.0);

  // The position is typed in degrees
  auto* gradient = editor.findChild<GradientEdit*>();
  gradient->Select(1);
  auto* position = editor.findChild<QDoubleSpinBox*>("stop_position");
  EXPECT_DOUBLE_EQ(position->value(), 18.0);
  position->setValue(20.0);
  EXPECT_DOUBLE_EQ(editor.Edited().stops[1].at, 20.0);

  editor.findChild<QDoubleSpinBox*>("palette_from")->setValue(50.0);
  EXPECT_FALSE(editor.findChild<QPushButton*>("palette_save")->isEnabled());
  editor.findChild<QDoubleSpinBox*>("palette_from")->setValue(10.0);
  SaveInProject(&editor);
  ASSERT_TRUE(editor.SaveEdited(&error_)) << error_.toStdString();
  const auto library = Library();
  const Palette* saved = library.Find("My Rainbow");
  ASSERT_NE(saved, nullptr);
  EXPECT_EQ(saved->origin, "project");
  EXPECT_EQ(saved->stops.front().at, 10.0);
  EXPECT_EQ(saved->stops.back().at, 40.0);
}

// Body hides everything under 28 C. A copy with a larger range must not keep that limit.
TEST_F(PaletteEditorTest, LimitAtTheEndOfTheRangeMovesWithIt)
{
  PaletteEditor editor(project_.path(), "Body", {15.0, 40.0});
  editor.NewFromSelected();
  editor.findChild<QDoubleSpinBox*>("palette_from")->setValue(10.0);
  const Palette palette = editor.Edited();
  EXPECT_FALSE(palette.min_temperature.has_value());
  EXPECT_EQ(palette.Map(9.0, 0.0, 0.0), qRgb(0, 0, 0));
  EXPECT_NE(palette.Map(20.0, 0.0, 0.0), qRgb(0, 0, 0));
}

TEST_F(PaletteEditorTest, LimitInsideTheRangeIsKeptUntilSwitchedOff)
{
  ASSERT_TRUE(user_dir_.mkpath("."));
  Palette cut = *Library().Find("Iron");
  cut.name = "Cut";
  cut.min_temperature = 20.0;
  QFile file(user_dir_.filePath("cut.json"));
  ASSERT_TRUE(file.open(QIODevice::WriteOnly));
  file.write(thermalpalette::ToJson(cut));
  file.close();
  PaletteEditor editor(project_.path(), "Cut", {15.0, 40.0});
  EXPECT_EQ(editor.Edited().min_temperature, 20.0);
  editor.findChild<QCheckBox*>("palette_limits")->setChecked(false);
  EXPECT_FALSE(editor.Edited().min_temperature.has_value());

  // The file keeps its name when the palette gets another one
  SetName(&editor, "Renamed");
  ASSERT_TRUE(editor.SaveEdited(&error_)) << error_.toStdString();
  EXPECT_EQ(user_dir_.entryList(QDir::Files), QStringList{"cut.json"});
  EXPECT_NE(Library().Find("Renamed"), nullptr);
}

TEST_F(PaletteEditorTest, FailedSaveKeepsTheEdits)
{
  // A file where the folder should be
  QFile blocker(project_.filePath("palettes"));
  ASSERT_TRUE(blocker.open(QIODevice::WriteOnly));
  blocker.close();
  PaletteEditor editor(project_.path(), "Iron", {15.0, 40.0});
  editor.NewFromSelected();
  editor.findChild<GradientEdit*>()->SetSelectedColor(qRgb(9, 9, 9));
  SaveInProject(&editor);
  EXPECT_FALSE(editor.SaveEdited(&error_));
  EXPECT_FALSE(error_.isEmpty());
  EXPECT_TRUE(editor.HasUnsavedEdits());
  EXPECT_EQ(editor.Edited().stops.front().color, qRgb(9, 9, 9));

  ASSERT_TRUE(blocker.remove());
  EXPECT_TRUE(editor.SaveEdited(&error_)) << error_.toStdString();
}

TEST_F(PaletteEditorTest, ImportsFilesAndPictures)
{
  Palette wanted = *Library().Find("Rainbow");
  const QString json = project_.filePath("other.json");
  QFile file(json);
  ASSERT_TRUE(file.open(QIODevice::WriteOnly));
  file.write(thermalpalette::ToJson(wanted));
  file.close();
  PaletteEditor editor(project_.path(), "Iron", {15.0, 40.0});
  ASSERT_TRUE(editor.ImportFile(json, &error_)) << error_.toStdString();
  EXPECT_EQ(editor.Edited().name, "Rainbow 2");
  EXPECT_TRUE(editor.HasUnsavedEdits());

  // A vertical bar: high values on top
  const QString png = project_.filePath("camera bar.png");
  const QImage bar = wanted.ColorBar(300, 20).transformed(QTransform().rotate(-90));
  ASSERT_TRUE(bar.save(png));
  ASSERT_TRUE(editor.ImportFile(png, &error_)) << error_.toStdString();
  const Palette read = editor.Edited();
  EXPECT_EQ(read.name, "camera bar");
  EXPECT_LE(read.stops.size(), 24u);
  for (double at = 0.0; at <= 1.0; at += 0.05)
  {
    EXPECT_NEAR(qRed(read.ColorAtStop(at)), qRed(wanted.ColorAtStop(at)), 10) << at;
    EXPECT_NEAR(qGreen(read.ColorAtStop(at)), qGreen(wanted.ColorAtStop(at)), 10) << at;
    EXPECT_NEAR(qBlue(read.ColorAtStop(at)), qBlue(wanted.ColorAtStop(at)), 10) << at;
  }

  QImage plain(50, 10, QImage::Format_RGB32);
  plain.fill(Qt::red);
  ASSERT_TRUE(plain.save(png));
  EXPECT_FALSE(editor.ImportFile(png, &error_));
  EXPECT_FALSE(editor.ImportFile(project_.filePath("none.png"), &error_));
  EXPECT_EQ(editor.Edited().name, "camera bar");
}

TEST_F(PaletteEditorTest, GradientStops)
{
  GradientEdit gradient;
  gradient.resize(212, 50);  // the bar is 200 pixels wide
  QSignalSpy changed(&gradient, &GradientEdit::Changed);
  QSignalSpy color(&gradient, &GradientEdit::ColorRequested);
  QTest::mouseDClick(&gradient, Qt::LeftButton, {}, QPoint(106, 10));
  ASSERT_EQ(gradient.Stops().size(), 3u);
  EXPECT_EQ(gradient.Selected(), 1);
  EXPECT_NEAR(gradient.Stops()[1].at, 0.5, 0.01);
  EXPECT_NEAR(qRed(gradient.Stops()[1].color), 128, 2);

  QTest::mousePress(&gradient, Qt::LeftButton, {}, QPoint(106, 42));
  QTest::mouseMove(&gradient, QPoint(56, 42));
  EXPECT_NEAR(gradient.Stops()[1].at, 0.25, 0.01);
  QTest::mouseMove(&gradient, QPoint(-100, 42));  // stays behind the first stop
  EXPECT_GT(gradient.Stops()[1].at, 0.0);
  QTest::mouseRelease(&gradient, Qt::LeftButton, {}, QPoint(56, 42));

  gradient.Reverse();
  EXPECT_EQ(gradient.Selected(), 1);
  EXPECT_EQ(gradient.Stops().front().color, qRgb(255, 255, 255));
  EXPECT_EQ(gradient.Stops().front().at, 0.0);
  QTest::keyClick(&gradient, Qt::Key_Delete);
  QTest::keyClick(&gradient, Qt::Key_Delete);  // two stops always stay
  EXPECT_EQ(gradient.Stops().size(), 2u);
  QTest::mouseDClick(&gradient, Qt::LeftButton, {}, QPoint(6, 42));
  EXPECT_EQ(color.count(), 1);
  gradient.Select(1);
  gradient.AddStopAfterSelected();
  EXPECT_EQ(gradient.Stops().size(), 3u);
  EXPECT_GT(changed.count(), 4);
}

TEST_F(PaletteEditorTest, ColourBarTicksAreRound)
{
  EXPECT_EQ(ColourBar::Ticks({15.0, 40.0}, 5), (std::vector<double>{15, 20, 25, 30, 35, 40}));
  EXPECT_EQ(ColourBar::Ticks({7.0, 7.0}, 5), std::vector<double>{7.0});
  const auto small = ColourBar::Ticks({0.0012, 0.0019}, 4);
  ASSERT_GE(small.size(), 2u);
  EXPECT_GE(small.front(), 0.0012);
  EXPECT_LE(small.back(), 0.0019);
}

TEST_F(PaletteEditorTest, ProjectSettingsKeepThePalette)
{
  ProjectConfig config;
  config.SetProjectName("P");
  const QString path = project_.filePath("p.polyseg");
  ASSERT_TRUE(config.SaveToFile(path));
  QFile written(path);
  ASSERT_TRUE(written.open(QIODevice::ReadOnly));
  EXPECT_FALSE(written.readAll().contains("display_palette"));
  written.close();
  ProjectSettingsTab tab(config, project_.path());
  tab.LoadFromConfig(config);
  auto* combo = tab.findChild<QComboBox*>("display_palette_combo_");
  ASSERT_NE(combo, nullptr);
  EXPECT_EQ(combo->currentData().toString(), "");
  combo->setCurrentIndex(combo->findData("Iron"));
  tab.SaveToConfig(config);
  ASSERT_TRUE(config.SaveToFile(path));
  ProjectConfig loaded;
  ASSERT_TRUE(loaded.LoadFromFile(path));
  EXPECT_EQ(loaded.GetDisplayPalette(), "Iron");

  // A palette that is missing here stays the palette of the project
  loaded.SetDisplayPalette("Elsewhere");
  tab.LoadFromConfig(loaded);
  tab.SaveToConfig(loaded);
  EXPECT_EQ(loaded.GetDisplayPalette(), "Elsewhere");
}
