#include <gtest/gtest.h>

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalSpy>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTest>

#include "edgeassistdialogs.h"

namespace
{

template <typename T>
T* Child(const QObject& parent, const char* name)
{
  T* child = parent.findChild<T*>(name);
  EXPECT_NE(child, nullptr) << name;
  return child;
}

}  // namespace

TEST(EdgeAssistSettingsDialogTest, GreyRangeStaysOrdered)
{
  EdgeAssistSettingsDialog dialog(EdgeAssistSettings{}, 320);
  auto* t_min = Child<QDoubleSpinBox>(dialog, "gray_t_min");
  auto* t_max = Child<QDoubleSpinBox>(dialog, "gray_t_max");
  ASSERT_TRUE(t_min && t_max);

  t_min->setValue(400.0);
  EXPECT_LT(dialog.GetSettings().gray_t_min, dialog.GetSettings().gray_t_max);
  t_max->setValue(-100.0);
  EXPECT_LT(dialog.GetSettings().gray_t_min, dialog.GetSettings().gray_t_max);
}

TEST(EdgeAssistSettingsDialogTest, EffectiveSigmaShowsTheCap)
{
  EdgeAssistSettings s;
  s.smoothing_sigma = 10.0;
  s.reference_width = 16;
  EdgeAssistSettingsDialog dialog(s, 4000);
  auto* effective = Child<QLabel>(dialog, "effective");
  ASSERT_NE(effective, nullptr);
  EXPECT_TRUE(effective->text().contains("sigma=20.00 (capped)")) << effective->text().toStdString();
}

TEST(EdgeAssistSettingsDialogTest, MissingFolderIsFlagged)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  EdgeAssistSettingsDialog dialog(EdgeAssistSettings{}, 320);
  auto* folder = Child<QLineEdit>(dialog, "temperature_dir");
  auto* warning = Child<QLabel>(dialog, "folder_warning");
  ASSERT_TRUE(folder && warning);

  EXPECT_TRUE(warning->isHidden());
  folder->setText(dir.filePath("missing"));
  EXPECT_FALSE(warning->isHidden());
  folder->setText(dir.path());
  EXPECT_TRUE(warning->isHidden());
}

TEST(EdgeAssistSettingsDialogTest, ApplyEmitsCurrentSettings)
{
  EdgeAssistSettingsDialog dialog(EdgeAssistSettings{}, 320);
  QSignalSpy applied(&dialog, &EdgeAssistSettingsDialog::Applied);
  auto* sigma = Child<QDoubleSpinBox>(dialog, "sigma");
  auto* buttons = dialog.findChild<QDialogButtonBox*>();
  ASSERT_TRUE(sigma && buttons);

  sigma->setValue(2.5);
  buttons->button(QDialogButtonBox::Apply)->click();
  ASSERT_EQ(applied.count(), 1);
  EXPECT_DOUBLE_EQ(applied.at(0).at(0).value<EdgeAssistSettings>().smoothing_sigma, 2.5);
}

TEST(EdgeAssistSettingsDialogTest, ShowsAllSettingsGiven)
{
  EdgeAssistSettings s;
  s.gray_t_min = 100.0;  // above the default grey 255 temperature
  s.gray_t_max = 200.0;
  s.smoothing_sigma = 2.5;
  s.temperature_dir = "/data/thermal";
  s.scale_with_image = false;
  s.reference_width = 640;
  s.stats_ring_gap = 3.5;
  s.stats_ring_width = 8.0;
  s.export_stats_csv = true;
  EdgeAssistSettingsDialog dialog(s, 320);
  EXPECT_EQ(dialog.GetSettings(), s);
}

TEST(EdgeAssistSettingsDialogTest, RestoreDefaultsKeepsTheFolder)
{
  EdgeAssistSettings s;
  s.gray_t_min = 100.0;
  s.gray_t_max = 200.0;
  s.snap_radius = 9.0;
  s.temperature_dir = "/data/thermal";
  EdgeAssistSettingsDialog dialog(s, 320);
  auto* buttons = dialog.findChild<QDialogButtonBox*>();
  ASSERT_NE(buttons, nullptr);
  QPushButton* restore = buttons->button(QDialogButtonBox::RestoreDefaults);
  EXPECT_EQ(restore->text(), "Restore Built-in Defaults");
  restore->click();

  EdgeAssistSettings expected;
  expected.temperature_dir = s.temperature_dir;
  EXPECT_EQ(dialog.GetSettings(), expected);
}

TEST(EdgeAssistSettingsDialogTest, GroupsScrollButtonsDoNot)
{
  EdgeAssistSettingsDialog dialog(EdgeAssistSettings{}, 320);
  auto* scroll = Child<QScrollArea>(dialog, "settings_scroll");
  auto* buttons = dialog.findChild<QDialogButtonBox*>();
  auto* sigma = Child<QDoubleSpinBox>(dialog, "sigma");
  ASSERT_TRUE(scroll && buttons && sigma);
  EXPECT_TRUE(scroll->widget()->isAncestorOf(sigma));
  EXPECT_FALSE(scroll->widget()->isAncestorOf(buttons));
}

TEST(EdgeAssistSettingsDialogTest, StorageNoteAndSaveAsDefaults)
{
  EdgeAssistSettingsDialog plain(EdgeAssistSettings{}, 320);
  EXPECT_EQ(plain.findChild<QLabel*>("storage_note"), nullptr);
  auto* hidden = Child<QCheckBox>(plain, "save_as_defaults");
  ASSERT_NE(hidden, nullptr);
  hidden->setChecked(true);
  EXPECT_FALSE(plain.SaveAsUserDefaults());  // not offered without a project

  EdgeAssistSettingsDialog project(EdgeAssistSettings{}, 320, nullptr, "Project settings", true);
  auto* note = Child<QLabel>(project, "storage_note");
  auto* save_as_defaults = Child<QCheckBox>(project, "save_as_defaults");
  ASSERT_TRUE(note && save_as_defaults);
  EXPECT_EQ(note->text(), "Project settings");
  EXPECT_FALSE(project.SaveAsUserDefaults());
  save_as_defaults->setChecked(true);
  EXPECT_TRUE(project.SaveAsUserDefaults());
}

namespace
{

edgefit::TemperatureStatsRow StatsRow(bool with_inside)
{
  edgefit::TemperatureStatsRow row;
  row.polygon_index = 0;
  row.class_id = 1;
  row.class_name = "leg";
  row.stats.covered_pixels = 9;
  if (with_inside)
  {
    row.stats.inside.count = 9;
    row.stats.inside.min = 30.0f;
    row.stats.inside.max = 34.0f;
    row.stats.inside.mean = 32.0f;
  }
  row.stats.ring.count = 20;
  row.stats.ring.mean = 25.0f;
  return row;
}

}  // namespace

TEST(TemperatureStatsDialogTest, RealTemperaturesHaveNoWarning)
{
  TemperatureStatsView view;
  view.real_temperatures = true;
  view.selected_row = 0;
  TemperatureStatsDialog dialog({StatsRow(true)}, view);
  EXPECT_EQ(dialog.findChild<QLabel*>("grey_warning"), nullptr);
  auto* table = Child<QTableWidget>(dialog, "stats_table");
  ASSERT_NE(table, nullptr);
  ASSERT_EQ(table->rowCount(), 1);
  EXPECT_EQ(table->item(0, 1)->text(), "leg (1)");
  EXPECT_EQ(table->item(0, 6)->text(), "32.00");
  EXPECT_EQ(table->item(0, 10)->text(), "7.00");  // delta-T = 32 - 25
  EXPECT_TRUE(table->horizontalHeaderItem(4)->text().contains(QChar(0x00B0)));
  EXPECT_TRUE(table->item(0, 0)->isSelected());
}

// Regression: the initial row selection followed the keyboard modifiers held while the dialog
// was built (QAbstractItemView::selectRow), so a held Ctrl toggled the row off and another test
// leaving a modifier pressed made RealTemperaturesHaveNoWarning fail under --gtest_shuffle.
TEST(TemperatureStatsDialogTest, SelectedRowDoesNotDependOnHeldModifiers)
{
  QWidget focus;
  focus.show();
  TemperatureStatsView view;
  view.real_temperatures = true;
  view.selected_row = 1;
  for (const auto& [key, modifier] :
       {std::pair{Qt::Key_Control, Qt::ControlModifier}, std::pair{Qt::Key_Shift, Qt::ShiftModifier}})
  {
    QTest::keyPress(&focus, key, modifier);
    ASSERT_TRUE(QGuiApplication::keyboardModifiers().testFlag(modifier));
    TemperatureStatsDialog dialog({StatsRow(true), StatsRow(true), StatsRow(true)}, view);
    QTest::keyRelease(&focus, key, Qt::NoModifier);
    auto* table = Child<QTableWidget>(dialog, "stats_table");
    ASSERT_NE(table, nullptr);
    const QModelIndexList rows = table->selectionModel()->selectedRows();
    ASSERT_EQ(rows.size(), 1) << "modifier " << modifier;
    EXPECT_EQ(rows[0].row(), 1);
    EXPECT_EQ(table->currentRow(), 1);
  }
}

TEST(TemperatureStatsDialogTest, GreyLevelsAreFlagged)
{
  TemperatureStatsView view;
  view.real_temperatures = false;
  view.fallback_reason = "no temperature file found";
  TemperatureStatsDialog dialog({StatsRow(false)}, view);
  auto* warning = Child<QLabel>(dialog, "grey_warning");
  auto* table = Child<QTableWidget>(dialog, "stats_table");
  ASSERT_TRUE(warning && table);
  EXPECT_TRUE(warning->text().contains("no temperature file found"));
  EXPECT_TRUE(table->horizontalHeaderItem(4)->text().contains("grey-derived"));
  // Without inside samples the ring mean is still shown, delta-T is blank
  EXPECT_EQ(table->item(0, 6)->text(), "");
  EXPECT_EQ(table->item(0, 9)->text(), "25.00");
  EXPECT_EQ(table->item(0, 10)->text(), "");
}

TEST(TemperatureStatsDialogTest, PixelValuesHaveTheirOwnWordsAndUnit)
{
  TemperatureStatsView view;
  view.real_temperatures = true;
  view.pixel_value_unit = "mm";
  edgefit::TemperatureStatsRow row = StatsRow(true);
  row.stats.inside.mean = 0.00125f;
  TemperatureStatsDialog dialog({row}, view);
  EXPECT_EQ(dialog.windowTitle(), "Pixel Value Statistics");
  auto* table = Child<QTableWidget>(dialog, "stats_table");
  ASSERT_NE(table, nullptr);
  EXPECT_EQ(table->horizontalHeaderItem(4)->text(), "Min [mm]");
  EXPECT_EQ(table->horizontalHeaderItem(10)->text(), "Delta [mm]");
  EXPECT_EQ(table->item(0, 6)->text(), "0.00125");  // two decimals would show 0.00
  for (int column = 0; column < table->columnCount(); ++column)
  {
    EXPECT_FALSE(table->horizontalHeaderItem(column)->text().contains(QChar(0x00B0)));
    EXPECT_FALSE(table->horizontalHeaderItem(column)->toolTip().contains("temperature"));
  }

  view.pixel_value_unit = "";
  TemperatureStatsDialog without_unit({row}, view);
  EXPECT_EQ(Child<QTableWidget>(without_unit, "stats_table")->horizontalHeaderItem(6)->text(),
            "Mean");
}

TEST(EdgeFitPreviewDialogTest, OpeningDoesNotRecomputeTheFit)
{
  QImage image(40, 30, QImage::Format_RGB32);
  image.fill(Qt::black);
  const EdgeFitPreviewDialog::Polygons before = {{{5, 5}, {20, 5}, {20, 20}}};
  const EdgeFitPreviewDialog::Polygons after = {{{6, 5}, {20, 5}, {20, 20}}};
  int recomputes = 0;
  EdgeFitPreviewDialog dialog(
      image, nullptr, before, after,
      [&](bool)
      {
        ++recomputes;
        return after;
      },
      QString());
  EXPECT_EQ(recomputes, 0);
  EXPECT_EQ(dialog.GetAfter(), after);
}
