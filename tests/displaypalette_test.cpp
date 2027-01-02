// View > Colours: palettes for data files, on the screen only.
// main() lives in mainwindow_test.cpp (QSettings redirection).

#include "displaypalette.h"

#include <gtest/gtest.h>

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QMenu>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

#include <functional>
#include <memory>
#include <vector>

#include "colourbar.h"
#include "displayrangedialog.h"
#include "gradientedit.h"
#include "mainwindow.h"
#include "paletteeditor.h"
#include "polygoncanvas.h"
#include "rawdata.h"
#include "skiponwindows.h"
#include "temporaryconfigdir.h"
#include "tifffixture.h"

namespace
{

constexpr int kWidth = 40;
constexpr int kHeight = 30;

thermalpalette::Palette BuiltIn(const QString& name)
{
  return *thermalpalette::LoadPalettes({{":/palettes", "built-in"}}).Find(name);
}

QAction* FindChoice(const QMenu* menu, const QString& text)
{
  for (QAction* action : menu->actions())
  {
    if (action->text() == text)
      return action;
  }
  return nullptr;
}

class DisplayPaletteTest : public ::testing::Test
{
 protected:
  void SetUp() override
  {
    ASSERT_TRUE(root_.isValid());
    dir_ = root_.path() + "/Colours";
    for (const char* name : {"/images", "/labels", "/palettes"})
      ASSERT_TRUE(QDir().mkpath(dir_ + name));
    QByteArray frame = "40 30\n";
    std::vector<quint16> values;
    for (int y = 0; y < kHeight; ++y)
    {
      for (int x = 0; x < kWidth; ++x)
      {
        frame += x < kWidth / 2 ? "20.5 " : "35.25 ";
        values.push_back(static_cast<quint16>(y == 0 ? 0 : (x < kWidth / 2 ? 400 : 410)));
      }
      frame += "\n";
    }
    Write("images/a.txt", frame);
    Write("images/b.tif", tifffixture::Tiff(values, kWidth, kHeight, "0"));
    QImage photo(kWidth, kHeight, QImage::Format_RGB32);
    photo.fill(qRgb(90, 90, 90));
    ASSERT_TRUE(photo.save(Path("c.png")));
  }

  void Write(const QString& relative, const QByteArray& bytes)
  {
    QFile file(dir_ + "/" + relative);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(bytes);
  }

  QString Path(const QString& name) const { return dir_ + "/images/" + name; }

  TemporaryConfigDir config_dir_;
  QTemporaryDir root_;
  QString dir_;
  RawDataConfig raw_;
};

class MainWindowColoursTest : public DisplayPaletteTest
{
 protected:
  void SetUp() override
  {
    DisplayPaletteTest::SetUp();
    ProjectConfig config;
    config.SetProjectName("Colours");
    config.AddClass("Leg", QColor(10, 20, 30));
    config.SetDisplayPalette(project_palette_);
    ASSERT_TRUE(config.SaveToFile(dir_ + "/Colours.polyseg"));
    QSettings settings("PolySeg", "PolySeg");
    settings.clear();
    settings.setValue("lastProject", dir_ + "/Colours.polyseg");
    settings.sync();
    Open();
  }

  void TearDown() override
  {
    window_.reset();
    QSettings("PolySeg", "PolySeg").clear();
  }

  void Open()
  {
    window_.reset();
    window_ = std::make_unique<MainWindow>();
    canvas_ = window_->findChild<PolygonCanvas*>();
    menu_ = window_->findChild<QMenu*>("menuColours");
    ASSERT_TRUE(canvas_ != nullptr && menu_ != nullptr);
  }

  // Runs `act` on the dialog that `open` shows.
  template <typename Dialog>
  void InDialog(QAction* open, const std::function<void(Dialog*)>& act)
  {
    bool found = false;
    QTimer::singleShot(0, window_.get(),
                       [&]()
                       {
                         auto* dialog = qobject_cast<Dialog*>(QApplication::activeModalWidget());
                         ASSERT_NE(dialog, nullptr);
                         found = true;
                         act(dialog);
                       });
    open->trigger();
    EXPECT_TRUE(found);
  }

  const ColourBar* Bar() const { return window_->findChild<ColourBar*>(); }

  QAction* Choice(const QString& text) const { return FindChoice(menu_, text); }

  // Colour on the screen at the centre of an image pixel.
  QRgb Screen(int x, int y) const
  {
    const QImage image = canvas_->grab().toImage();
    return image.pixel(static_cast<int>((x + 0.5) * image.width() / kWidth),
                       static_cast<int>((y + 0.5) * image.height() / kHeight));
  }

  QString project_palette_;
  std::unique_ptr<MainWindow> window_;
  PolygonCanvas* canvas_ = nullptr;
  QMenu* menu_ = nullptr;
};

class MainWindowProjectColoursTest : public MainWindowColoursTest
{
 protected:
  void SetUp() override
  {
    project_palette_ = "Iron";
    MainWindowColoursTest::SetUp();
  }
};

}  // namespace

TEST_F(DisplayPaletteTest, TextFramesAndNumbersGetTheColoursOfTheRange)
{
  const auto rainbow = BuiltIn("Rainbow");
  const auto frame = rawdata::FrameValues(Path("a.txt"), raw_);
  ASSERT_NE(frame, nullptr);
  const QImage image = rawdata::ColourImage(*frame, rawdata::DisplayRange(*frame, raw_), rainbow);
  ASSERT_EQ(image.size(), QSize(kWidth, kHeight));
  EXPECT_EQ(image.pixel(5, 5), rainbow.stops.front().color);
  EXPECT_EQ(image.pixel(35, 5), rainbow.stops.back().color);
  const QImage middle = rawdata::ColourImage(*frame, {5.75, 35.25}, rainbow);
  EXPECT_EQ(middle.pixel(5, 5), rainbow.Map(20.5, 5.75, 35.25));

  QString error;
  std::shared_ptr<const PixelValues> values;
  ASSERT_FALSE(rawdata::LoadImage(Path("b.tif"), raw_, &error, &values).isNull());
  const QImage tiff = rawdata::ColourImage(*values, rawdata::DisplayRange(*values, raw_), rainbow);
  EXPECT_EQ(tiff.pixel(5, 0), rawdata::kNoDataColor);
  EXPECT_EQ(tiff.pixel(5, 5), rainbow.stops.front().color);
  EXPECT_EQ(tiff.pixel(35, 5), rainbow.stops.back().color);

  for (const char* name : {"b.tif", "c.png", "gone.txt"})
    EXPECT_EQ(rawdata::FrameValues(Path(name), raw_), nullptr) << name;
}

TEST_F(DisplayPaletteTest, PalettesThatNeedCelsius)
{
  EXPECT_TRUE(displaypalette::NeedsCelsius(BuiltIn("Body")));
  thermalpalette::Palette cut = BuiltIn("Rainbow");
  EXPECT_FALSE(displaypalette::NeedsCelsius(cut));
  cut.min_temperature = 30.0;
  EXPECT_TRUE(displaypalette::NeedsCelsius(cut));

  PixelValues values;
  for (const char* unit : {"\u00b0C", "C", "deg C", "Celsius"})
  {
    values.unit = QString::fromUtf8(unit);
    EXPECT_TRUE(displaypalette::IsCelsius(values)) << unit;
  }
  for (const char* unit : {"", "K", "m"})
  {
    values.unit = unit;
    EXPECT_FALSE(displaypalette::IsCelsius(values)) << unit;
  }
}

TEST_F(DisplayPaletteTest, RangeIsKeptPerProject)
{
  using displaypalette::RangeChoice;
  const QString one = root_.path() + "/one.polyseg";
  const QString two = root_.path() + "/two.polyseg";
  PixelValues values;
  values.width = 3;
  values.height = 1;
  values.values = {1.0f, 2.0f, 9.0f};
  raw_.auto_range = false;
  raw_.range_min = 0.0;
  raw_.range_max = 50.0;

  const RangeChoice fixed{RangeChoice::Mode::kFixed, 15.1, 40.0};
  fixed.Save(one);
  RangeChoice{RangeChoice::Mode::kAutomatic}.Save(two);
  const RangeChoice loaded = RangeChoice::Load(one);
  EXPECT_EQ(loaded.mode, RangeChoice::Mode::kFixed);
  EXPECT_EQ(loaded.from, 15.1);
  EXPECT_EQ(loaded.to, 40.0);
  EXPECT_EQ(loaded.Resolve(values, raw_).min, 15.1);
  EXPECT_EQ(RangeChoice::Load(two).Resolve(values, raw_).max, 9.0);

  RangeChoice().Save(one);
  EXPECT_EQ(RangeChoice::Load(one).mode, RangeChoice::Mode::kProject);
  EXPECT_EQ(RangeChoice::Load(one).Resolve(values, raw_).max, 50.0);
  EXPECT_EQ(RangeChoice::Load(QString()).mode, RangeChoice::Mode::kProject);
  QSettings("PolySeg", "PolySeg").clear();
}

TEST_F(MainWindowColoursTest, OnlyTheScreenChanges)
{
  const auto rainbow = BuiltIn("Rainbow");
  const QString plugin_png = dir_ + "/rendered/images/a.png";
  QString error;
  ASSERT_EQ(rawdata::PluginImagePath(dir_, Path("a.txt"), raw_, &error), plugin_png);
  const QImage plugin_input(plugin_png);
  const QImage image = canvas_->GetPixmap().toImage();
  const QRgb grey = Screen(35, 5);
  EXPECT_EQ(grey, qRgb(255, 255, 255));

  canvas_->ComputeEdges();
  const auto edges = canvas_->Edges().edge_map;
  ASSERT_NE(Choice("Rainbow"), nullptr);
  Choice("Rainbow")->trigger();
  EXPECT_EQ(Screen(5, 5), rainbow.stops.front().color);
  EXPECT_EQ(Screen(35, 5), rainbow.stops.back().color);
  EXPECT_EQ(canvas_->GetPixmap().toImage(), image);
  canvas_->ComputeEdges();
  EXPECT_EQ(canvas_->Edges().edge_map, edges);
  ASSERT_TRUE(QFile::remove(plugin_png));
  ASSERT_EQ(rawdata::PluginImagePath(dir_, Path("a.txt"), raw_, &error), plugin_png);
  EXPECT_EQ(QImage(plugin_png), plugin_input);

  window_->NextImage();  // b.tif
  EXPECT_EQ(Screen(5, 0), rawdata::kNoDataColor);
  EXPECT_EQ(Screen(35, 5), rainbow.stops.back().color);
  window_->NextImage();  // c.png
  EXPECT_EQ(Screen(35, 5), qRgb(90, 90, 90));
  window_->NextImage();
  EXPECT_EQ(Screen(35, 5), rainbow.stops.back().color);
  Choice("Grey")->trigger();
  EXPECT_EQ(Screen(35, 5), grey);
}

TEST_F(MainWindowColoursTest, ChoiceIsRemembered)
{
  EXPECT_TRUE(Choice("Grey")->isChecked());
  Choice("Iron")->trigger();
  Open();
  EXPECT_TRUE(Choice("Iron")->isChecked());
  EXPECT_FALSE(Choice("Grey")->isChecked());
  EXPECT_EQ(Screen(35, 5), BuiltIn("Iron").stops.back().color);
}

TEST_F(MainWindowColoursTest, PaletteInCelsiusIsOffForOtherUnits)
{
  Choice("Body")->trigger();
  EXPECT_EQ(Screen(5, 5), qRgb(0, 0, 0));
  EXPECT_EQ(Screen(35, 5), BuiltIn("Body").Map(35.25, 0.0, 1.0));
  window_->NextImage();  // b.tif has no unit
  EXPECT_FALSE(Choice("Body")->isEnabled());
  EXPECT_TRUE(Choice("Rainbow")->isEnabled());
  EXPECT_EQ(Screen(35, 5), qRgb(255, 255, 255));
  window_->PreviousImage();
  EXPECT_TRUE(Choice("Body")->isEnabled());
  EXPECT_EQ(Screen(35, 5), BuiltIn("Body").Map(35.25, 0.0, 1.0));
}

TEST_F(MainWindowColoursTest, OwnPalettesOfTheProject)
{
  EXPECT_EQ(Choice("Red & Blue (project)"), nullptr);
  Write("palettes/own.json",
        R"({"name": "Red & Blue", "mode": "relative", "stops": [
            {"position": 0, "color": "#0000FF"}, {"position": 1, "color": "#FF0000"}]})");
  Write("palettes/broken.json", "{");
  emit menu_->aboutToShow();
  QAction* own = Choice("Red && Blue (project)");
  ASSERT_NE(own, nullptr);
  EXPECT_NE(Choice("Skipped palette files: 1"), nullptr);
  own->trigger();
  EXPECT_EQ(Screen(5, 5), qRgb(0, 0, 255));
  EXPECT_EQ(Screen(35, 5), qRgb(255, 0, 0));

  ASSERT_TRUE(QFile::remove(dir_ + "/palettes/own.json"));
  emit menu_->aboutToShow();
  EXPECT_TRUE(Choice("Grey")->isChecked());
  EXPECT_EQ(Screen(35, 5), qRgb(255, 255, 255));
}

TEST_F(MainWindowColoursTest, RangeIsAppliedAtOnceAndRemembered)
{
  const QImage image = canvas_->GetPixmap().toImage();
  EXPECT_TRUE(Bar()->isHidden());
  InDialog<DisplayRangeDialog>(Choice("Range..."),
                               [&](DisplayRangeDialog* dialog)
                               {
                                 auto* from = dialog->findChild<QDoubleSpinBox*>("range_from");
                                 EXPECT_EQ(from->value(), 20.5);
                                 EXPECT_EQ(from->suffix(), QString::fromUtf8(" \u00b0C"));
                                 from->setValue(5.75);
                                 EXPECT_EQ(qRed(Screen(5, 5)), 128);
                                 EXPECT_FALSE(Bar()->isHidden());
                                 dialog->reject();
                               });
  EXPECT_EQ(qRed(Screen(5, 5)), 0);
  EXPECT_TRUE(Bar()->isHidden());

  Choice("Rainbow")->trigger();
  InDialog<DisplayRangeDialog>(Choice("Range..."),
                               [](DisplayRangeDialog* dialog)
                               {
                                 dialog->findChild<QDoubleSpinBox*>("range_from")->setValue(15.0);
                                 dialog->findChild<QDoubleSpinBox*>("range_to")->setValue(40.0);
                                 dialog->accept();
                               });
  const auto rainbow = BuiltIn("Rainbow");
  EXPECT_EQ(Screen(5, 5), rainbow.Map(20.5, 15.0, 40.0));
  EXPECT_EQ(Bar()->Scale().min, 15.0);
  EXPECT_EQ(Bar()->Scale().max, 40.0);
  EXPECT_EQ(canvas_->GetPixmap().toImage(), image);
  Open();
  EXPECT_EQ(Screen(35, 5), rainbow.Map(35.25, 15.0, 40.0));

  window_->NextImage();
  window_->NextImage();  // c.png has no values
  EXPECT_TRUE(Bar()->isHidden());
  EXPECT_FALSE(Choice("Range...")->isEnabled());
}

TEST_F(MainWindowColoursTest, NewPaletteIsPreviewedAndUsedAtOnce)
{
  SKIP_ON_WINDOWS("needs XDG_CONFIG_HOME, to leave the palettes of the user alone");
  ASSERT_TRUE(config_dir_.IsActive());
  Choice("Rainbow")->trigger();
  const QRgb last = BuiltIn("Rainbow").stops.back().color;
  const auto edit = [&](bool save)
  {
    InDialog<PaletteEditor>(Choice("Edit Palettes..."),
                            [&, save](PaletteEditor* editor)
                            {
                              editor->NewFromSelected();
                              auto* gradient = editor->findChild<GradientEdit*>();
                              gradient->Select(static_cast<int>(gradient->Stops().size()) - 1);
                              gradient->SetSelectedColor(qRgb(1, 2, 3));
                              QTest::qWait(80);
                              EXPECT_EQ(Screen(35, 5), qRgb(1, 2, 3));
                              QString error;
                              if (save)
                                EXPECT_TRUE(editor->SaveEdited(&error)) << error.toStdString();
                              editor->done(QDialog::Rejected);
                            });
  };
  edit(false);
  EXPECT_EQ(Screen(35, 5), last);
  EXPECT_TRUE(Choice("Rainbow")->isChecked());
  edit(true);
  EXPECT_EQ(Screen(35, 5), qRgb(1, 2, 3));
  EXPECT_TRUE(Choice("My Rainbow (user)")->isChecked());
}

TEST_F(MainWindowProjectColoursTest, PaletteOfTheProjectGoesFirst)
{
  const auto iron = BuiltIn("Iron");
  EXPECT_EQ(Screen(35, 5), iron.stops.back().color);
  Choice("Rainbow")->trigger();  // until the project is closed
  EXPECT_EQ(Screen(35, 5), BuiltIn("Rainbow").stops.back().color);
  EXPECT_FALSE(QSettings("PolySeg", "PolySeg").contains("View/displayPalette"));
  Choice("Grey")->trigger();
  EXPECT_EQ(Screen(35, 5), qRgb(255, 255, 255));
  Open();
  EXPECT_EQ(Screen(35, 5), iron.stops.back().color);
}
