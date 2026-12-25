#include <gtest/gtest.h>

#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalSpy>
#include <QTemporaryDir>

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
