// Interpolation between annotated images: files, range and dialog. main() lives in
// mainwindow_test.cpp.

#include "labelinterpolation.h"

#include <gtest/gtest.h>

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QTimer>

#include <memory>

#include "interpolationdialog.h"
#include "mainwindow.h"
#include "polygoncanvas.h"

namespace
{

constexpr int kWidth = 100;
constexpr int kHeight = 50;

// A square of class 0, 20 pixels wide, with its corner at (x, 10).
QByteArray SquareLabel(double x, int class_id = 0)
{
  const auto n = [](double value) { return QByteArray::number(value, 'f', 6); };
  const QByteArray left = n(x / kWidth);
  const QByteArray right = n((x + 20) / kWidth);
  return QByteArray::number(class_id) + " " + left + " 0.200000 " + right + " 0.200000 " + right +
         " 0.600000 " + left + " 0.600000\n";
}

}  // namespace

class LabelInterpolationTest : public ::testing::Test
{
 protected:
  void SetUp() override
  {
    ASSERT_TRUE(root_.isValid());
    dir_ = root_.path() + "/Sequence";
    ASSERT_TRUE(QDir().mkpath(dir_ + "/images"));
    ASSERT_TRUE(QDir().mkpath(dir_ + "/labels"));
    QImage image(kWidth, kHeight, QImage::Format_RGB32);
    image.fill(Qt::gray);
    for (const char* name : {"f0", "f1", "f2", "f3", "f4", "f5"})
    {
      ASSERT_TRUE(image.save(dir_ + "/images/" + name + ".png"));
      images_ << QString(name) + ".png";
    }
  }

  void Write(const QString& file, const QByteArray& text) const
  {
    QFile out(dir_ + "/labels/" + file);
    ASSERT_TRUE(out.open(QIODevice::WriteOnly));
    ASSERT_EQ(out.write(text), text.size());
  }
  // "missing" without a file
  QByteArray Read(const QString& file) const
  {
    QFile in(dir_ + "/labels/" + file);
    return in.open(QIODevice::ReadOnly) ? in.readAll() : QByteArray("missing");
  }

  labelinterpolation::Request MakeRequest() const
  {
    labelinterpolation::Request request;
    request.labels = LabelStore(dir_);
    request.images = images_;
    request.last = static_cast<int>(images_.size()) - 1;
    request.image_size = [](const QString& path) { return QImage(path).size(); };
    return request;
  }

  QTemporaryDir root_;
  QString dir_;
  QStringList images_;
};

TEST_F(LabelInterpolationTest, FillsEveryGapWithDetectionsToReview)
{
  Write("f0.txt", SquareLabel(0));
  Write("f2.txt", SquareLabel(20));
  Write("f5.txt", SquareLabel(50));

  const labelinterpolation::Result preview = labelinterpolation::Preview(MakeRequest());
  EXPECT_EQ(preview.written, 3);
  EXPECT_EQ(Read("f1.meta"), "missing");

  const labelinterpolation::Result result = labelinterpolation::Run(MakeRequest());
  EXPECT_EQ(result.key_frames, 3);
  EXPECT_EQ(result.written, 3);
  EXPECT_EQ(result.polygons, 3);
  EXPECT_EQ(result.unmatched, 0);
  EXPECT_TRUE(result.errors.isEmpty());
  EXPECT_EQ(Read("f1.meta"), SquareLabel(10));
  EXPECT_EQ(Read("f3.meta"), SquareLabel(30));
  EXPECT_EQ(Read("f4.meta"), SquareLabel(40));
  // Key frames are not touched
  EXPECT_EQ(Read("f2.txt"), SquareLabel(20));
  EXPECT_EQ(Read("f2.meta"), "missing");
  EXPECT_EQ(Read("f1.txt"), "missing");
}

TEST_F(LabelInterpolationTest, KeepsPendingDetectionsUnlessAsked)
{
  Write("f0.txt", SquareLabel(0));
  Write("f1.meta", SquareLabel(77));
  Write("f3.txt", SquareLabel(30));

  labelinterpolation::Request request = MakeRequest();
  labelinterpolation::Result result = labelinterpolation::Run(request);
  EXPECT_EQ(result.written, 1);
  EXPECT_EQ(result.kept_pending, 1);
  EXPECT_EQ(Read("f1.meta"), SquareLabel(77));
  EXPECT_EQ(Read("f2.meta"), SquareLabel(20));

  request.replace_pending = true;
  result = labelinterpolation::Run(request);
  EXPECT_EQ(result.written, 2);
  EXPECT_EQ(Read("f1.meta"), SquareLabel(10));
}

TEST_F(LabelInterpolationTest, ObjectMissingInTheNextKeyFrameIsReported)
{
  Write("f0.txt", SquareLabel(0) + SquareLabel(60, 1));
  Write("f2.txt", SquareLabel(20));
  Write("f4.txt", "");  // reviewed, no objects

  const labelinterpolation::Result result = labelinterpolation::Run(MakeRequest());
  EXPECT_EQ(result.written, 1);
  EXPECT_EQ(result.polygons, 1);
  EXPECT_EQ(result.unmatched, 2);
  EXPECT_EQ(result.without_object, 1);
  EXPECT_EQ(Read("f1.meta"), SquareLabel(10));
  EXPECT_EQ(Read("f3.meta"), "missing");
}

TEST_F(LabelInterpolationTest, LeavesOutTheRestOfTheListAndBlockedImages)
{
  Write("f0.txt", SquareLabel(0));
  Write("f3.txt", SquareLabel(30));
  Write("f5.txt", SquareLabel(50));
  labelinterpolation::Request request = MakeRequest();
  request.last = 3;
  request.blocked_images = {"f1.png"};
  const labelinterpolation::Result result = labelinterpolation::Run(request);
  EXPECT_EQ(result.key_frames, 2);
  EXPECT_EQ(result.written, 1);
  EXPECT_EQ(Read("f1.meta"), "missing");
  EXPECT_EQ(Read("f2.meta"), SquareLabel(20));
  EXPECT_EQ(Read("f4.meta"), "missing");
}

TEST_F(LabelInterpolationTest, UnreadableImageSizeIsAnError)
{
  Write("f0.txt", SquareLabel(0));
  Write("f2.txt", SquareLabel(20));
  labelinterpolation::Request request = MakeRequest();
  request.image_size = [](const QString&) { return QSize(); };
  const labelinterpolation::Result result = labelinterpolation::Run(request);
  EXPECT_EQ(result.written, 0);
  EXPECT_EQ(result.errors.size(), 1);
  EXPECT_EQ(Read("f1.meta"), "missing");
}

TEST_F(LabelInterpolationTest, SuggestsTheGapAroundTheImage)
{
  Write("f0.txt", SquareLabel(0));
  Write("f3.txt", SquareLabel(30));
  Write("f4.txt", SquareLabel(40));
  const LabelStore labels(dir_);
  const auto range = [&](int current)
  {
    const labelinterpolation::Range r = labelinterpolation::SuggestRange(labels, images_, current);
    return std::pair(r.first, r.last);
  };
  EXPECT_EQ(range(1), std::pair(0, 3));
  EXPECT_EQ(range(3), std::pair(0, 3));
  EXPECT_EQ(range(0), std::pair(0, 3));
  EXPECT_EQ(range(4), std::pair(0, 5));   // no gap next to it
  EXPECT_EQ(range(5), std::pair(0, 5));   // no key frame after it
  EXPECT_EQ(range(-1), std::pair(0, 5));  // no image shown
}

TEST_F(LabelInterpolationTest, DialogShowsWhatWillHappen)
{
  Write("f0.txt", SquareLabel(0));
  Write("f1.meta", SquareLabel(77));
  Write("f3.txt", SquareLabel(30));
  labelinterpolation::Request request = MakeRequest();
  request.last = 3;
  InterpolationDialog dialog(request);
  auto* summary = dialog.findChild<QLabel*>("interpolationSummary");
  auto* last = dialog.findChild<QSpinBox*>("interpolationLast");
  auto* buttons = dialog.findChild<QDialogButtonBox*>();
  QPushButton* create = nullptr;
  for (QAbstractButton* button : buttons->buttons())
  {
    if (buttons->buttonRole(button) == QDialogButtonBox::AcceptRole)
      create = qobject_cast<QPushButton*>(button);
  }
  ASSERT_NE(create, nullptr);
  EXPECT_TRUE(summary->text().startsWith("1 image gets 1 polygon between 2 key frames."))
      << summary->text().toStdString();
  EXPECT_TRUE(summary->text().contains("1 image already waiting for review"));
  EXPECT_TRUE(create->isEnabled());

  dialog.findChild<QCheckBox*>("interpolationReplace")->setChecked(true);
  EXPECT_TRUE(summary->text().startsWith("2 images get 2 polygons"));
  EXPECT_TRUE(dialog.GetRequest().replace_pending);

  last->setValue(2);
  EXPECT_FALSE(create->isEnabled());
  EXPECT_TRUE(summary->text().contains("at least two images"));
  dialog.findChild<QPushButton*>("interpolationAll")->click();
  EXPECT_EQ(dialog.GetRequest().first, 0);
  EXPECT_EQ(dialog.GetRequest().last, 5);
  EXPECT_TRUE(create->isEnabled());
}

TEST_F(LabelInterpolationTest, MenuActionCreatesDetectionsThatCanBeReviewed)
{
  Write("f0.txt", SquareLabel(0));
  Write("f2.txt", SquareLabel(20));
  ProjectConfig config;
  config.SetProjectName("Sequence");
  config.AddClass("leg", QColor(10, 20, 30));
  ASSERT_TRUE(config.SaveToFile(dir_ + "/Sequence.polyseg"));
  QSettings settings("PolySeg", "PolySeg");
  settings.clear();
  settings.setValue("lastProject", dir_ + "/Sequence.polyseg");
  settings.sync();
  MainWindow window;
  window.LoadImageAtIndex(0);

  QStringList shown;
  QTimer driver;
  driver.setInterval(10);
  QObject::connect(&driver, &QTimer::timeout,
                   [&]()
                   {
                     QWidget* modal = QApplication::activeModalWidget();
                     if (auto* dialog = qobject_cast<InterpolationDialog*>(modal))
                     {
                       shown << "dialog";
                       dialog->accept();
                     }
                     else if (auto* box = qobject_cast<QMessageBox*>(modal))
                     {
                       shown << box->text();
                       box->accept();
                     }
                   });
  driver.start();
  window.findChild<QAction*>("actionInterpolate")->trigger();
  driver.stop();

  ASSERT_EQ(shown.size(), 2);
  EXPECT_EQ(shown[0], "dialog");
  EXPECT_TRUE(shown[1].startsWith("1 image got 1 polygon")) << shown[1].toStdString();
  EXPECT_EQ(Read("f1.meta"), SquareLabel(10));

  window.NextUnreviewedImage();
  EXPECT_TRUE(window.CurrentImagePath().endsWith("/f1.png"));
  EXPECT_EQ(window.findChild<PolygonCanvas*>()->GetAnnotationCount(), 1);
  EXPECT_TRUE(window.findChild<QAction*>("actionRejectAnnotations")->isEnabled());
  EXPECT_EQ(Read("f1.txt"), "missing");
}
