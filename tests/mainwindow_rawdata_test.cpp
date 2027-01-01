// Project with raw thermal TXT frames in images/: listing, rendering, labels, edge
// assist temperatures and files that cannot be read.
// main() lives in mainwindow_test.cpp (QSettings redirection).

#include <gtest/gtest.h>

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QMessageBox>
#include <QMouseEvent>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

#include <limits>
#include <memory>
#include <vector>

#include "imagelistmodel.h"
#include "mainwindow.h"
#include "npyfixture.h"
#include "pngfixture.h"
#include "polygoncanvas.h"
#include "projectconfig.h"
#include "rawdata.h"
#include "tifffixture.h"

namespace
{

class MainWindowRawDataTest : public ::testing::Test
{
 protected:
  void SetUp() override
  {
    ASSERT_TRUE(root_.isValid());
    dir_ = root_.path() + "/Raw";
    ASSERT_TRUE(QDir().mkpath(dir_ + "/images"));
    ASSERT_TRUE(QDir().mkpath(dir_ + "/labels"));
    WriteImages();

    ProjectConfig config;
    config.SetProjectName("Raw");
    config.AddClass("Leg", QColor(10, 20, 30));
    CropConfig crop;  // for imported images only
    crop.enabled = true;
    crop.x = 5;
    crop.y = 5;
    crop.width = 10;
    crop.height = 10;
    config.SetCropConfig(crop);
    Configure(&config);
    ASSERT_TRUE(config.SaveToFile(dir_ + "/Raw.polyseg"));
    QSettings settings("PolySeg", "PolySeg");
    settings.clear();
    settings.setValue("lastProject", dir_ + "/Raw.polyseg");
    settings.sync();

    QObject::connect(
        &timer_, &QTimer::timeout,
        [this]()
        {
          if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
          {
            boxes_ << box->text();
            box->done(QMessageBox::Ok);
          }
        });
    timer_.start(1);
    window_ = std::make_unique<MainWindow>();
    canvas_ = window_->findChild<PolygonCanvas*>();
    ASSERT_NE(canvas_, nullptr);
  }

  virtual void WriteImages()
  {
    QByteArray frame = "40 30\n";
    for (int y = 0; y < 30; ++y)
    {
      for (int x = 0; x < 40; ++x)
        frame += x < 20 ? "20.5 " : "35.25 ";
      frame += "\n";
    }
    Write("images/a_names.txt", "leg\nfoot\n");  // not a thermal frame
    Write("images/f1.txt", frame);
    Write("images/f2.txt", frame);
    Write("images/f3.txt", "40 30\n1 2 3\n");  // good header, values missing
  }

  virtual void Configure(ProjectConfig* /*config*/) {}

  void Write(const QString& relative, const QByteArray& bytes)
  {
    QFile file(dir_ + "/" + relative);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(bytes);
  }

  QString Shown() const { return QFileInfo(window_->CurrentImagePath()).fileName(); }

  QTemporaryDir root_;
  QString dir_;
  QTimer timer_;
  QStringList boxes_;
  std::unique_ptr<MainWindow> window_;
  PolygonCanvas* canvas_ = nullptr;
};

// Numeric TIFF files (uint16, NoData 0): left half 40000, right half 41000, first row NoData.
class MainWindowNumericTiffTest : public MainWindowRawDataTest
{
 protected:
  static constexpr int kWidth = 40;
  static constexpr int kHeight = 30;

  static QByteArray TiffBytes()
  {
    std::vector<quint16> values(static_cast<size_t>(kWidth) * kHeight);
    for (int y = 0; y < kHeight; ++y)
    {
      for (int x = 0; x < kWidth; ++x)
        values[static_cast<size_t>(y) * kWidth + x] =
            static_cast<quint16>(y == 0 ? 0 : (x < kWidth / 2 ? 40000 : 41000));
    }
    return tifffixture::Tiff(values, kWidth, kHeight, "0");
  }

  void WriteImages() override
  {
    Write("images/a.tif", TiffBytes());
    Write("images/b.tif", TiffBytes());
    Write("images/cut.tif", TiffBytes().left(300));
    Write("images/wide.tif", tifffixture::Tiff(std::vector<double>(4), 2, 2));
  }

  void Configure(ProjectConfig* config) override
  {
    config->SetImageExtensions({"png", "tif"});
    RawDataConfig raw;
    raw.scale = 0.01;
    raw.offset = -100.0;
    raw.unit = "K";
    config->SetRawDataConfig(raw);
  }
};

// A 16-bit PNG in a project saved before such files could be shown as values.
class MainWindowPng16Test : public MainWindowRawDataTest
{
 protected:
  void WriteImages() override
  {
    std::vector<quint16> values(1200, 4000);
    values.back() = 6000;
    Write("images/a.png", pngfixture::Grey16(values, 40, 30));
    Write("labels/a.txt", "0 0.1 0.1 0.9 0.1 0.9 0.9\n");
  }
};

// NumPy arrays in a project whose raw data extensions have npy.
class MainWindowNpyTest : public MainWindowRawDataTest
{
 protected:
  static QByteArray NpyBytes()
  {
    std::vector<float> values(1200, 1.5f);
    values[0] = std::numeric_limits<float>::quiet_NaN();
    values[1199] = 2.5f;
    return npyfixture::Npy(values, 40, 30);
  }

  void WriteImages() override
  {
    Write("images/a.npy", NpyBytes());
    Write("images/object.npy", npyfixture::Header(npyfixture::Dict("|O", "(2, 2)")));
  }

  void Configure(ProjectConfig* config) override
  {
    RawDataConfig raw;
    raw.extensions = QStringList{"npy"};
    raw.unit = "mm";
    config->SetRawDataConfig(raw);
  }
};

}  // namespace

TEST_F(MainWindowRawDataTest, FramesAreShownWithTheirTemperatures)
{
  EXPECT_EQ(window_->ImageList(), (QStringList{"a_names.txt", "f1.txt", "f2.txt", "f3.txt"}));
  EXPECT_EQ(Shown(), "f1.txt");  // the first one that can be read, without an error box
  EXPECT_TRUE(boxes_.isEmpty()) << boxes_.join("|").toStdString();
  EXPECT_EQ(canvas_->GetPixmap().size(), QSize(40, 30));

  EdgeAssist assist;
  assist.SetImage(canvas_->GetPixmap().toImage(), window_->CurrentImagePath(), std::nullopt);
  ASSERT_TRUE(assist.EnsureField());
  EXPECT_TRUE(assist.UsesTemperatureFile());
}

TEST_F(MainWindowRawDataTest, LabelsUseTheStemAndTheSourceStaysUnchanged)
{
  QFile source(dir_ + "/images/f1.txt");
  ASSERT_TRUE(source.open(QIODevice::ReadOnly));
  const QByteArray before = source.readAll();
  source.close();

  window_->Save();
  EXPECT_TRUE(QFile::exists(dir_ + "/labels/f1.txt"));
  ASSERT_TRUE(source.open(QIODevice::ReadOnly));
  EXPECT_EQ(source.readAll(), before);
  EXPECT_EQ(QDir(dir_ + "/images").entryList(QDir::Files).size(), 4);  // no PNG copy
}

TEST_F(MainWindowRawDataTest, UnreadableFilesAreMarkedAndSkipped)
{
  auto* model = window_->findChild<ImageListModel*>();
  ASSERT_NE(model, nullptr);
  EXPECT_EQ(model->StateAt(0), ImageState::kUnreadable);
  EXPECT_EQ(model->StateAt(3), ImageState::kUntouched);  // seen only when it is opened

  window_->NextImage();
  EXPECT_EQ(Shown(), "f2.txt");
  window_->NextImage();  // f3: the values are missing
  EXPECT_EQ(Shown(), "f2.txt");
  ASSERT_EQ(boxes_.size(), 1);
  EXPECT_TRUE(boxes_.first().contains("f3.txt")) << boxes_.first().toStdString();
  EXPECT_EQ(model->StateAt(3), ImageState::kUnreadable);

  window_->NextImage();  // past f3 and a_names
  EXPECT_EQ(Shown(), "f1.txt");
  window_->PreviousImage();
  EXPECT_EQ(Shown(), "f2.txt");
  window_->NextUnlabeledImage();
  EXPECT_EQ(Shown(), "f1.txt");
  EXPECT_EQ(boxes_.size(), 1);
}

TEST_F(MainWindowNumericTiffTest, ShownWithAUsefulRangeAndRefusedWithAReason)
{
  EXPECT_EQ(window_->ImageList(), (QStringList{"a.tif", "b.tif", "cut.tif", "wide.tif"}));
  EXPECT_EQ(Shown(), "a.tif");
  EXPECT_TRUE(boxes_.isEmpty()) << boxes_.join("|").toStdString();
  // The project crop is for imported pictures: the file is shown whole
  const QImage shown = canvas_->GetPixmap().toImage();
  ASSERT_EQ(shown.size(), QSize(kWidth, kHeight));
  EXPECT_EQ(shown.pixel(5, 0), rawdata::kNoDataColor);
  EXPECT_EQ(qGray(shown.pixel(5, 5)), 0);
  EXPECT_EQ(qGray(shown.pixel(35, 5)), 255);

  auto* model = window_->findChild<ImageListModel*>();
  ASSERT_NE(model, nullptr);
  EXPECT_EQ(model->StateAt(2), ImageState::kUnreadable);
  EXPECT_EQ(model->StateAt(3), ImageState::kUnreadable);
  EXPECT_EQ(QDir(dir_ + "/images").entryList(QDir::Files).size(), 4);  // no PNG copy
}

// The crop would load the file as a picture and write 8 or 16-bit grey levels back.
TEST_F(MainWindowNumericTiffTest, ImportKeepsTheFileAsItIs)
{
  const QString source = root_.path() + "/new.tif";
  Write("../new.tif", TiffBytes());
  for (int run = 0; run < 2; ++run)  // the second time it is recognised as already added
  {
    window_->AddImageFiles({source});
    QFile added(dir_ + "/images/new.tif");
    ASSERT_TRUE(added.open(QIODevice::ReadOnly));
    EXPECT_EQ(added.readAll(), TiffBytes());
  }
  EXPECT_EQ(window_->ImageList().size(), 5);
}

// Value under the cursor, polygon statistics and edges come from the file, in its unit.
TEST_F(MainWindowNumericTiffTest, ValuesOfTheFileAreUsedEverywhere)
{
  auto* cursor = window_->findChild<QLabel*>("cursor_temperature_label");
  auto* polygon = window_->findChild<QLabel*>("polygon_temperature_label");
  ASSERT_TRUE(cursor != nullptr && polygon != nullptr);
  EdgeAssist& assist = canvas_->GetEdgeAssist();
  ASSERT_NE(assist.ImagePixelValues(), nullptr);
  EXPECT_EQ(assist.FieldSourceDescription(), "pixel values: a.tif");

  const float zoom = static_cast<float>(canvas_->width()) / kWidth;
  const auto move = [this, zoom](double x, double y)
  {
    const QPointF pos(x * zoom, y * zoom);
    QMouseEvent event(QEvent::MouseMove, pos, canvas_->mapToGlobal(pos), Qt::NoButton, Qt::NoButton,
                      Qt::NoModifier);
    QApplication::sendEvent(canvas_, &event);
  };
  // Without isotherms: 40000 * 0.01 - 100
  move(5.5, 5.5);
  EXPECT_EQ(cursor->text(), "(5, 5)  value = 300 K");
  move(35.5, 5.5);
  EXPECT_EQ(cursor->text(), "(35, 5)  value = 310 K");
  move(5.5, 0.5);
  EXPECT_EQ(cursor->text(), "(5, 0)  no data");

  // A polygon over the NoData row and four valid rows of the right half
  auto* set = canvas_->GetAnnotationSet();
  ASSERT_NE(set, nullptr);
  set->AddSegment(0, {{25, 0}, {30, 0}, {30, 5}, {25, 5}});
  move(27.5, 3.5);
  canvas_->grab();  // paints, which starts the update
  ASSERT_TRUE(QTest::qWaitFor([polygon] { return !polygon->text().isEmpty(); }, 5000));
  EXPECT_TRUE(polygon->text().startsWith("Polygon mean 310 K (min 310, max 310, std 0)"))
      << polygon->text().toStdString();
  EXPECT_FALSE(polygon->text().contains(" C"));

  // Both edge algorithms run on the values: one vertical edge, none along the NoData row
  for (const int algorithm : {EdgeAssistSettings::kEdgeCanny, EdgeAssistSettings::kEdgeLoG})
  {
    EdgeAssistSettings settings = assist.Settings();
    settings.edge_algorithm = algorithm;
    settings.edges_on_temperature = false;
    canvas_->SetEdgeAssistSettings(settings);
    canvas_->SetEdgesVisible(true);
    const EdgeDetector::Result& edges = canvas_->Edges();
    ASSERT_TRUE(edges.isValid());
    EXPECT_TRUE(edges.from_temperature);
    int count = 0;
    for (size_t i = 0; i < edges.edge_map.size(); ++i)
    {
      if (edges.edge_map[i] == 0)
        continue;
      ++count;
      EXPECT_NEAR(static_cast<int>(i % kWidth), 19.5, 2.5) << algorithm;
    }
    EXPECT_GT(count, kHeight / 2) << algorithm;
  }

  QSignalSpy messages(canvas_, &PolygonCanvas::EdgeAssistMessage);
  canvas_->SetGradientSnapEnabled(true);
  ASSERT_GE(messages.count(), 1);
  bool named = false;
  for (const auto& message : messages)
    named = named || message.at(0).toString().startsWith("Snap to value edge: on");
  EXPECT_TRUE(named);
}

// A polygon on NoData only says so instead of showing nothing.
TEST_F(MainWindowNumericTiffTest, PolygonWithoutValidPixels)
{
  auto* polygon = window_->findChild<QLabel*>("polygon_temperature_label");
  ASSERT_NE(polygon, nullptr);
  auto* set = canvas_->GetAnnotationSet();
  set->SelectSegment(set->AddSegment(0, {{5, 0}, {15, 0}, {15, 1}, {5, 1}}));
  canvas_->grab();  // paints, which starts the update
  EXPECT_TRUE(QTest::qWaitFor([polygon] { return polygon->text() == "Polygon: no data"; }, 5000))
      << polygon->text().toStdString();
}

// New settings reach the image on the screen; the label file format has nothing to do with them.
TEST_F(MainWindowNumericTiffTest, SettingsAndLabels)
{
  Write("labels/b.txt", "0 0.1 0.1 0.9 0.1 0.9 0.9\n");
  window_->NextImage();
  ASSERT_EQ(Shown(), "b.tif");
  EXPECT_EQ(canvas_->GetAnnotationSet()->GetSegments().size(), 1u);
  window_->Save();
  QFile label(dir_ + "/labels/b.txt");
  ASSERT_TRUE(label.open(QIODevice::ReadOnly));
  const QByteArray before = label.readAll();
  EXPECT_TRUE(before.startsWith("0 0.1")) << before.toStdString();
  label.close();

  ProjectConfig config;
  ASSERT_TRUE(config.LoadFromFile(dir_ + "/Raw.polyseg"));
  RawDataConfig raw = config.GetRawDataConfig();
  raw.scale = 1.0;
  raw.offset = 0.0;
  raw.unit = "DN";
  config.SetRawDataConfig(raw);
  EXPECT_TRUE(window_->ApplyProjectConfigEdits(config));
  ASSERT_NE(canvas_->GetEdgeAssist().ImagePixelValues(), nullptr);
  EXPECT_EQ(canvas_->GetEdgeAssist().ImagePixelValues()->At(0, 5), 40000.0f);
  EXPECT_EQ(canvas_->GetEdgeAssist().ImagePixelValues()->unit, "DN");
  window_->Save();
  ASSERT_TRUE(label.open(QIODevice::ReadOnly));
  EXPECT_EQ(label.readAll(), before);
}

// Switching the setting changes what is shown at once, and keeps the labels.
TEST_F(MainWindowPng16Test, SettingSwitchesBetweenPictureAndValues)
{
  ASSERT_EQ(Shown(), "a.png");
  const EdgeAssist& assist = canvas_->GetEdgeAssist();
  EXPECT_EQ(assist.ImagePixelValues(), nullptr);

  ProjectConfig config;
  ASSERT_TRUE(config.LoadFromFile(dir_ + "/Raw.polyseg"));
  RawDataConfig raw = config.GetRawDataConfig();
  for (const bool on : {true, false})
  {
    raw.png16 = on;
    config.SetRawDataConfig(raw);
    EXPECT_TRUE(window_->ApplyProjectConfigEdits(config));
    EXPECT_EQ(assist.ImagePixelValues() != nullptr, on);
    EXPECT_EQ(window_->ImageList(), (QStringList{"a.png"}));
    EXPECT_EQ(canvas_->GetPixmap().size(), QSize(40, 30));
    EXPECT_EQ(canvas_->GetAnnotationSet()->GetSegments().size(), 1u);
    if (on)
      EXPECT_EQ(assist.ImagePixelValues()->At(39, 29), 6000.0f);
  }
  EXPECT_TRUE(boxes_.isEmpty()) << boxes_.join("|").toStdString();
}

// Shown with its numbers, labelled under its stem, refused with the reason, imported unchanged
// although the project crops pictures.
TEST_F(MainWindowNpyTest, ShownLabelledAndImported)
{
  EXPECT_EQ(window_->ImageList(), (QStringList{"a.npy", "object.npy"}));
  EXPECT_EQ(Shown(), "a.npy");
  EXPECT_TRUE(boxes_.isEmpty()) << boxes_.join("|").toStdString();
  const QImage shown = canvas_->GetPixmap().toImage();
  ASSERT_EQ(shown.size(), QSize(40, 30));
  EXPECT_EQ(shown.pixel(0, 0), rawdata::kNoDataColor);
  const PixelValues* pixels = canvas_->GetEdgeAssist().ImagePixelValues();
  ASSERT_NE(pixels, nullptr);
  EXPECT_EQ(pixels->At(39, 29), 2.5f);
  EXPECT_EQ(pixels->unit, "mm");
  EXPECT_EQ(canvas_->GetEdgeAssist().FieldSourceDescription(), "pixel values: a.npy");

  auto* model = window_->findChild<ImageListModel*>();
  ASSERT_NE(model, nullptr);
  EXPECT_EQ(model->StateAt(1), ImageState::kUnreadable);

  window_->Save();
  EXPECT_TRUE(QFile::exists(dir_ + "/labels/a.txt"));

  Write("../new.npy", NpyBytes());
  for (int run = 0; run < 2; ++run)  // the second time it is recognised as already added
    window_->AddImageFiles({root_.path() + "/new.npy"});
  QFile added(dir_ + "/images/new.npy");
  ASSERT_TRUE(added.open(QIODevice::ReadOnly));
  EXPECT_EQ(added.readAll(), NpyBytes());
  EXPECT_EQ(window_->ImageList(), (QStringList{"a.npy", "new.npy", "object.npy"}));
}
