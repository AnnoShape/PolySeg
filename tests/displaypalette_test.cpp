// View > Colours: palettes for data files, on the screen only.
// main() lives in mainwindow_test.cpp (QSettings redirection).

#include "displaypalette.h"

#include <gtest/gtest.h>

#include <QAction>
#include <QDir>
#include <QFile>
#include <QMenu>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>

#include <memory>
#include <vector>

#include "mainwindow.h"
#include "polygoncanvas.h"
#include "rawdata.h"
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

  QAction* Choice(const QString& text) const { return FindChoice(menu_, text); }

  // Colour on the screen at the centre of an image pixel.
  QRgb Screen(int x, int y) const
  {
    const QImage image = canvas_->grab().toImage();
    return image.pixel(static_cast<int>((x + 0.5) * image.width() / kWidth),
                       static_cast<int>((y + 0.5) * image.height() / kHeight));
  }

  std::unique_ptr<MainWindow> window_;
  PolygonCanvas* canvas_ = nullptr;
  QMenu* menu_ = nullptr;
};

}  // namespace

TEST_F(DisplayPaletteTest, TextFramesAndNumbersGetTheColoursOfTheRange)
{
  const auto rainbow = BuiltIn("Rainbow");
  const QImage frame = displaypalette::Render(Path("a.txt"), raw_, nullptr, &rainbow);
  ASSERT_EQ(frame.size(), QSize(kWidth, kHeight));
  EXPECT_EQ(frame.pixel(5, 5), rainbow.stops.front().color);
  EXPECT_EQ(frame.pixel(35, 5), rainbow.stops.back().color);

  QString error;
  std::shared_ptr<const PixelValues> values;
  ASSERT_FALSE(rawdata::LoadImage(Path("b.tif"), raw_, &error, &values).isNull());
  const QImage tiff = displaypalette::Render(Path("b.tif"), raw_, values.get(), &rainbow);
  ASSERT_EQ(tiff.size(), QSize(kWidth, kHeight));
  EXPECT_EQ(tiff.pixel(5, 0), rawdata::kNoDataColor);
  EXPECT_EQ(tiff.pixel(5, 5), rainbow.stops.front().color);
  EXPECT_EQ(tiff.pixel(35, 5), rainbow.stops.back().color);
}

TEST_F(DisplayPaletteTest, GreyForPicturesAndForPalettesInOtherUnits)
{
  const auto rainbow = BuiltIn("Rainbow");
  const auto body = BuiltIn("Body");
  EXPECT_TRUE(displaypalette::Render(Path("c.png"), raw_, nullptr, &rainbow).isNull());
  EXPECT_TRUE(displaypalette::Render(Path("a.txt"), raw_, nullptr, nullptr).isNull());
  EXPECT_TRUE(displaypalette::Render(Path("gone.txt"), raw_, nullptr, &rainbow).isNull());

  const QImage frame = displaypalette::Render(Path("a.txt"), raw_, nullptr, &body);
  ASSERT_FALSE(frame.isNull());
  EXPECT_EQ(frame.pixel(5, 5), qRgb(0, 0, 0));  // 20.5 C is under the palette
  EXPECT_EQ(frame.pixel(35, 5), body.Map(35.25, 0.0, 1.0));

  PixelValues values;
  values.width = 1;
  values.height = 1;
  values.values = {35.0f};
  values.unit = "K";
  EXPECT_TRUE(displaypalette::Render(Path("b.tif"), raw_, &values, &body).isNull());
  values.unit = QStringLiteral("\u00b0C");
  EXPECT_EQ(displaypalette::Render(Path("b.tif"), raw_, &values, &body).pixel(0, 0),
            body.Map(35.0, 0.0, 1.0));

  thermalpalette::Palette cut = rainbow;
  EXPECT_FALSE(displaypalette::NeedsCelsius(cut));
  cut.min_temperature = 30.0;
  EXPECT_TRUE(displaypalette::NeedsCelsius(cut));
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
