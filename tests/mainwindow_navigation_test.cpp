// MainWindow image navigation smoke test (PS-027): a temporary project is
// opened offscreen and browsed with the navigation keys, which go through the
// application-wide key filter. Also checks that switching images saves an
// edited image exactly once and leaves unedited label files alone.
// main() lives in mainwindow_test.cpp (QSettings redirection).

#include <gtest/gtest.h>

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QLabel>
#include <QMessageBox>
#include <QSettings>
#include <QSignalSpy>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

#include <memory>
#include <string>

#include <segcore/annotation_set.h>

#include "mainwindow.h"
#include "polygoncanvas.h"

namespace
{

// Not in the serializer's format (6 decimals): any rewrite changes these bytes.
const QByteArray kLabelA = "0 0.25 0.25 0.75 0.25 0.75 0.75\n";

// A polygon the serializer writes back unchanged, then a YOLO box line.
const QByteArray kLabelBUnreadable =
    "0 0.250000 0.250000 0.750000 0.250000 0.750000 0.750000\n1 0.5 0.5 0.2 0.3\n";

QByteArray ReadFile(const QString& path)
{
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) return {};
  return file.readAll();
}

}  // namespace

class MainWindowNavigationTest : public ::testing::Test
{
 protected:
  void SetUp() override
  {
    ASSERT_TRUE(root_.isValid());
    dir_ = root_.path() + "/Nav";
    ASSERT_TRUE(QDir().mkpath(dir_ + "/images"));
    ASSERT_TRUE(QDir().mkpath(dir_ + "/labels"));
    for (const char* name : {"a", "b", "c"})
    {
      QImage image(20, 10, QImage::Format_RGB32);
      image.fill(Qt::gray);
      ASSERT_TRUE(image.save(dir_ + "/images/" + name + ".png"));
    }
    QFile label(LabelPath("a"));
    ASSERT_TRUE(label.open(QIODevice::WriteOnly));
    ASSERT_EQ(label.write(kLabelA), kLabelA.size());
    label.close();

    ProjectConfig config;
    config.SetProjectName("Nav");
    config.AddClass("leg", QColor(10, 20, 30));
    // Images added from <root>/import keep their file names (no folder prefix).
    ImportPathConfig import_paths;
    import_paths.base_path = root_.path() + "/import";
    config.SetImportPathConfig(import_paths);
    ASSERT_TRUE(config.SaveToFile(dir_ + "/Nav.polyseg"));

    OpenWindow(dir_ + "/Nav.polyseg");
    ASSERT_NE(canvas_, nullptr);
    ASSERT_EQ(window_->ImageList(), (QStringList{"a.png", "b.png", "c.png"}));
    ASSERT_EQ(Current(), "a.png");
  }

  void TearDown() override { window_.reset(); }

  // Opens a new window that loads `project_file` as the last project.
  void OpenWindow(const QString& project_file)
  {
    window_.reset();
    QSettings settings("PolySeg", "PolySeg");
    settings.clear();
    settings.setValue("lastProject", project_file);
    settings.sync();

    window_ = std::make_unique<MainWindow>();
    window_->show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(window_.get()));
    canvas_ = window_->findChild<PolygonCanvas*>();
  }

  // Centre field of the status bar ("Image i/n ..." or "No image loaded").
  std::string ImageStatus() const
  {
    for (const QLabel* label : window_->statusBar()->findChildren<QLabel*>())
    {
      if (label->text().startsWith("Image ") || label->text() == "No image loaded")
        return label->text().toStdString();
    }
    return {};
  }

  // Writes a 20x10 image to <root>/import/<name> and returns its path.
  QString ImportImage(const QString& name) const
  {
    QDir().mkpath(root_.path() + "/import");
    QImage image(20, 10, QImage::Format_RGB32);
    image.fill(Qt::white);
    const QString path = root_.path() + "/import/" + name;
    return image.save(path) ? path : QString();
  }

  QString LabelPath(const QString& base) const { return dir_ + "/labels/" + base + ".txt"; }
  std::string Current() const
  {
    return QFileInfo(window_->CurrentImagePath()).fileName().toStdString();
  }

  // Keys go to the focused canvas, so they pass the qApp filter like real input.
  void Press(Qt::Key key, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
  {
    QTest::keyClick(canvas_, key, modifiers);
  }

  // Runs Add Images for `files` (empty: rescan only) and confirms the result box.
  void AddImages(const QStringList& files)
  {
    QTimer driver;
    driver.setInterval(10);
    QObject::connect(&driver, &QTimer::timeout,
                     [&]()
                     {
                       auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                       if (box == nullptr) return;
                       if (box->windowTitle() != "Add Images Complete")
                         ADD_FAILURE() << "unexpected box: " << box->windowTitle().toStdString();
                       box->done(QMessageBox::Ok);
                     });
    driver.start();
    window_->AddImageFiles(files);
    driver.stop();
  }

  // labels/b.txt with one valid polygon and one YOLO box line (PS-904).
  void WriteUnreadableLabelB()
  {
    QFile label(LabelPath("b"));
    ASSERT_TRUE(label.open(QIODevice::WriteOnly));
    ASSERT_EQ(label.write(kLabelBUnreadable), kLabelBUnreadable.size());
  }

  // Starts a triangle on the shown image; navigation or FinishCurrentPolygon commits it.
  void AddTriangle(int offset)
  {
    auto* set = dynamic_cast<segcore::AnnotationSet*>(canvas_->GetAnnotationSet());
    ASSERT_NE(set, nullptr);
    const segcore::SegmentId id = set->BeginSegment(0);
    set->AddPoint(id, {static_cast<double>(offset), 2});
    set->AddPoint(id, {10, 2});
    set->AddPoint(id, {10, 8});
  }

  QTemporaryDir root_;
  QString dir_;
  std::unique_ptr<MainWindow> window_;
  PolygonCanvas* canvas_ = nullptr;
};

TEST_F(MainWindowNavigationTest, ArrowKeysWrapAround)
{
  Press(Qt::Key_Right);
  EXPECT_EQ(Current(), "b.png");
  Press(Qt::Key_Right);
  EXPECT_EQ(Current(), "c.png");
  Press(Qt::Key_Right);
  EXPECT_EQ(Current(), "a.png");
  Press(Qt::Key_Left);
  EXPECT_EQ(Current(), "c.png");
  Press(Qt::Key_Left);
  EXPECT_EQ(Current(), "b.png");
}

TEST_F(MainWindowNavigationTest, HomeEndAndUnlabeledKeys)
{
  Press(Qt::Key_End);
  EXPECT_EQ(Current(), "c.png");
  Press(Qt::Key_Home);
  EXPECT_EQ(Current(), "a.png");
  Press(Qt::Key_L, Qt::ControlModifier);
  EXPECT_EQ(Current(), "b.png");
  Press(Qt::Key_L, Qt::ControlModifier | Qt::ShiftModifier);
  EXPECT_EQ(Current(), "c.png");  // a.png is labeled: skipped, wraps to c.png
}

TEST_F(MainWindowNavigationTest, SwitchingDoesNotSaveCleanImages)
{
  QSignalSpy changes(canvas_, &PolygonCanvas::PolygonsChanged);
  for (int i = 0; i < 6; ++i)
    Press(Qt::Key_Right);
  EXPECT_EQ(Current(), "a.png");
  EXPECT_EQ(changes.count(), 0);
  EXPECT_EQ(ReadFile(LabelPath("a")), kLabelA);
  EXPECT_FALSE(QFile::exists(LabelPath("b")));
  EXPECT_FALSE(QFile::exists(LabelPath("c")));
}

TEST_F(MainWindowNavigationTest, SwitchingSavesPolygonInProgressOnce)
{
  Press(Qt::Key_Right);
  ASSERT_EQ(Current(), "b.png");
  auto* set = dynamic_cast<segcore::AnnotationSet*>(canvas_->GetAnnotationSet());
  ASSERT_NE(set, nullptr);
  const segcore::SegmentId id = set->BeginSegment(0);
  set->AddPoint(id, {2, 2});
  set->AddPoint(id, {10, 2});
  set->AddPoint(id, {10, 8});

  // Each PolygonsChanged runs one auto-save.
  QSignalSpy changes(canvas_, &PolygonCanvas::PolygonsChanged);
  Press(Qt::Key_Right);
  EXPECT_EQ(Current(), "c.png");
  EXPECT_EQ(changes.count(), 1);
  const QByteArray saved = ReadFile(LabelPath("b"));
  EXPECT_TRUE(saved.startsWith("0 0.1")) << saved.toStdString();
  EXPECT_EQ(saved.count('\n'), 1);

  // Coming back and leaving again without edits writes nothing.
  Press(Qt::Key_Left);
  ASSERT_EQ(Current(), "b.png");
  Press(Qt::Key_Left);
  EXPECT_EQ(changes.count(), 1);
  EXPECT_EQ(ReadFile(LabelPath("b")), saved);
  EXPECT_EQ(ReadFile(LabelPath("a")), kLabelA);
}

// PS-904: a label line the editor cannot load (here a YOLO box line) must not
// vanish silently. Opening and leaving the image writes nothing; the first edit
// keeps the original file as labels/<name>.txt.bak before rewriting it.
TEST_F(MainWindowNavigationTest, UnreadableLabelLinesAreBackedUpBeforeRewrite)
{
  WriteUnreadableLabelB();
  const QString backup = LabelPath("b") + ".bak";

  Press(Qt::Key_Right);
  ASSERT_EQ(Current(), "b.png");
  const QString warning = window_->statusBar()->currentMessage();
  EXPECT_TRUE(warning.contains("1 label line(s) could not be read")) << warning.toStdString();
  EXPECT_TRUE(warning.contains(backup)) << warning.toStdString();
  window_->statusBar()->clearMessage();
  EXPECT_NE(ImageStatus().find("(1 unreadable label line(s))"), std::string::npos)
      << ImageStatus();
  Press(Qt::Key_Right);
  EXPECT_EQ(ImageStatus().find("unreadable"), std::string::npos) << ImageStatus();
  Press(Qt::Key_Left);
  ASSERT_EQ(Current(), "b.png");
  EXPECT_EQ(ReadFile(LabelPath("b")), kLabelBUnreadable);
  EXPECT_FALSE(QFile::exists(backup));

  AddTriangle(2);
  Press(Qt::Key_Right);  // commits the polygon and auto-saves b

  EXPECT_EQ(ReadFile(backup), kLabelBUnreadable);
  const QByteArray rewritten = ReadFile(LabelPath("b"));
  EXPECT_EQ(rewritten.count('\n'), 2) << rewritten.toStdString();
  EXPECT_TRUE(rewritten.startsWith("0 0.250000 0.250000 0.750000 0.250000 0.750000 0.750000\n"))
      << rewritten.toStdString();
  EXPECT_FALSE(rewritten.contains("0.2 0.3")) << rewritten.toStdString();

  // Later edits rewrite the file without another backup or marker
  Press(Qt::Key_Left);
  ASSERT_EQ(Current(), "b.png");
  EXPECT_EQ(ImageStatus().find("unreadable"), std::string::npos) << ImageStatus();
  AddTriangle(3);
  Press(Qt::Key_Right);
  EXPECT_EQ(ReadFile(LabelPath("b")).count('\n'), 3);
  EXPECT_FALSE(QFile::exists(backup + ".1"));
}

// When the backup cannot be written the label file is left as it is.
TEST_F(MainWindowNavigationTest, FailedBackupLeavesLabelFileUnchanged)
{
  WriteUnreadableLabelB();
  Press(Qt::Key_Right);
  ASSERT_EQ(Current(), "b.png");
  const QString labels = dir_ + "/labels";
  const auto permissions = QFile::permissions(labels);
  QFile::setPermissions(labels, QFileDevice::ReadOwner | QFileDevice::ExeOwner);
  QFile probe(labels + "/probe");
  if (probe.open(QIODevice::WriteOnly))
  {
    probe.close();
    probe.remove();
    QFile::setPermissions(labels, permissions);
    GTEST_SKIP() << "directory permissions not enforced";
  }

  AddTriangle(2);
  canvas_->FinishCurrentPolygon();
  const QString message = window_->statusBar()->currentMessage();
  QFile::setPermissions(labels, permissions);

  // The backup, not the label write, is what failed
  EXPECT_TRUE(message.startsWith("Annotations not saved: Cannot back up")) << message.toStdString();
  EXPECT_EQ(ReadFile(LabelPath("b")), kLabelBUnreadable);
  EXPECT_FALSE(QFile::exists(LabelPath("b") + ".bak"));
  EXPECT_NE(ImageStatus().find("(1 unreadable label line(s))"), std::string::npos)
      << ImageStatus();
}

// Adding images rescans the sorted image list; the index of the shown image must follow it,
// otherwise Right reloads the same image (or skips one) and the status bar shows a wrong number.
TEST_F(MainWindowNavigationTest, AddedImagesKeepTheCurrentPosition)
{
  Press(Qt::Key_Right);
  ASSERT_EQ(Current(), "b.png");
  ASSERT_EQ(ImageStatus(), "Image 2/3 - b.png (20x10)");
  const QString added = ImportImage("0.png");
  ASSERT_FALSE(added.isEmpty());

  AddImages({added});
  ASSERT_EQ(window_->ImageList(), (QStringList{"0.png", "a.png", "b.png", "c.png"}));
  ASSERT_EQ(Current(), "b.png");
  EXPECT_EQ(ImageStatus(), "Image 3/4 - b.png (20x10)");

  Press(Qt::Key_Right);
  EXPECT_EQ(Current(), "c.png");
  EXPECT_EQ(ImageStatus(), "Image 4/4 - c.png (20x10)");
  Press(Qt::Key_Left);
  Press(Qt::Key_Left);
  EXPECT_EQ(Current(), "a.png");
}

// The shown image's file is gone after a rescan: no index for it, navigation restarts at the
// first image instead of using a position in the old list.
TEST_F(MainWindowNavigationTest, RescanWithoutTheShownFileRestartsNavigation)
{
  Press(Qt::Key_End);
  ASSERT_EQ(Current(), "c.png");
  ASSERT_TRUE(QFile::remove(dir_ + "/images/c.png"));

  AddImages({});
  ASSERT_EQ(window_->ImageList(), (QStringList{"a.png", "b.png"}));
  EXPECT_EQ(ImageStatus(), "No image loaded");

  Press(Qt::Key_Right);
  EXPECT_EQ(Current(), "a.png");
  EXPECT_EQ(ImageStatus(), "Image 1/2 - Annotated - a.png (20x10)");
}

// A project without images shows nothing (index -1); a rescan that finds images keeps that
// state until Add Images loads the first one.
TEST_F(MainWindowNavigationTest, RescanWithNoImageShownKeepsNoIndex)
{
  const QString empty_dir = root_.path() + "/Empty";
  ASSERT_TRUE(QDir().mkpath(empty_dir + "/images"));
  ASSERT_TRUE(QDir().mkpath(empty_dir + "/labels"));
  ProjectConfig config;
  config.SetProjectName("Empty");
  config.AddClass("leg", QColor(10, 20, 30));
  ImportPathConfig import_paths;
  import_paths.base_path = root_.path() + "/import";
  config.SetImportPathConfig(import_paths);
  ASSERT_TRUE(config.SaveToFile(empty_dir + "/Empty.polyseg"));
  OpenWindow(empty_dir + "/Empty.polyseg");
  ASSERT_TRUE(window_->ImageList().isEmpty());
  ASSERT_EQ(Current(), "");
  ASSERT_EQ(ImageStatus(), "No image loaded");

  const QString first = ImportImage("x.png");
  const QString second = ImportImage("y.png");
  ASSERT_FALSE(first.isEmpty());
  ASSERT_FALSE(second.isEmpty());
  AddImages({second, first});
  ASSERT_EQ(window_->ImageList(), (QStringList{"x.png", "y.png"}));
  EXPECT_EQ(Current(), "x.png");
  EXPECT_EQ(ImageStatus(), "Image 1/2 - x.png (20x10)");
  Press(Qt::Key_Right);
  EXPECT_EQ(Current(), "y.png");
}

// The scan uses the project's extension list and ignores case (PS-500); changing the list in
// the settings rescans the images.
TEST_F(MainWindowNavigationTest, ScanUsesProjectImageExtensions)
{
  for (const char* name : {"d.PNG", "e.tif"})
  {
    QImage image(20, 10, QImage::Format_RGB32);
    image.fill(Qt::gray);
    ASSERT_TRUE(image.save(dir_ + "/images/" + name, "PNG"));
  }
  AddImages({});
  EXPECT_EQ(window_->ImageList(), (QStringList{"a.png", "b.png", "c.png", "d.PNG"}));

  ProjectConfig config = window_->Config();
  config.SetImageExtensions({"tif"});
  EXPECT_TRUE(window_->ApplyProjectConfigEdits(config));
  EXPECT_EQ(window_->ImageList(), QStringList{"e.tif"});
  EXPECT_EQ(window_->Config().GetTotalImages(), 1);

  OpenWindow(dir_ + "/Nav.polyseg");
  EXPECT_EQ(window_->ImageList(), QStringList{"e.tif"});
}

// The shown image is no longer listed after an extension change: the first image of the new
// list is shown, so navigation and the status bar have a valid index (PS-500 review).
TEST_F(MainWindowNavigationTest, ExtensionChangeShowsFirstImageOfNewList)
{
  for (const char* name : {"e.bmp", "d.bmp"})
  {
    QImage image(20, 10, QImage::Format_RGB32);
    image.fill(Qt::gray);
    ASSERT_TRUE(image.save(dir_ + "/images/" + name, "BMP"));
  }
  Press(Qt::Key_Right);
  ASSERT_EQ(Current(), "b.png");

  ProjectConfig config = window_->Config();
  config.SetImageExtensions({"bmp"});
  EXPECT_TRUE(window_->ApplyProjectConfigEdits(config));
  ASSERT_EQ(window_->ImageList(), (QStringList{"d.bmp", "e.bmp"}));
  EXPECT_EQ(Current(), "d.bmp");
  EXPECT_EQ(window_->CurrentImageIndex(), 0);
  EXPECT_EQ(ImageStatus(), "Image 1/2 - d.bmp (20x10)");
  EXPECT_EQ(window_->statusBar()->currentMessage(), "2 images found");

  Press(Qt::Key_Right);
  EXPECT_EQ(Current(), "e.bmp");
  EXPECT_EQ(window_->CurrentImageIndex(), 1);

  // The shown image stays listed: it stays shown, at its new position.
  config = window_->Config();
  config.SetImageExtensions({"bmp", "png"});
  EXPECT_TRUE(window_->ApplyProjectConfigEdits(config));
  EXPECT_EQ(Current(), "e.bmp");
  EXPECT_EQ(window_->CurrentImageIndex(), 4);
  EXPECT_EQ(window_->statusBar()->currentMessage(), "5 images found");
}

// No file matches the new list: the canvas is cleared (no image without an index) and the
// navigation keys only warn.
TEST_F(MainWindowNavigationTest, ExtensionChangeWithoutMatchesClearsCanvas)
{
  ASSERT_EQ(Current(), "a.png");
  ASSERT_FALSE(canvas_->pixmap().isNull());
  ProjectConfig config = window_->Config();
  config.SetImageExtensions({"webp"});
  EXPECT_TRUE(window_->ApplyProjectConfigEdits(config));

  EXPECT_TRUE(window_->ImageList().isEmpty());
  EXPECT_EQ(Current(), "");
  EXPECT_EQ(window_->CurrentImageIndex(), -1);
  EXPECT_TRUE(canvas_->pixmap().isNull());
  EXPECT_EQ(canvas_->GetAnnotationSet(), nullptr);
  EXPECT_EQ(ImageStatus(), "No image loaded");
  EXPECT_EQ(window_->statusBar()->currentMessage(), "0 images found");
  EXPECT_EQ(ReadFile(LabelPath("a")), kLabelA);

  int warnings = 0;
  QTimer driver;
  driver.setInterval(10);
  QObject::connect(&driver, &QTimer::timeout,
                   [&]()
                   {
                     auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                     if (box == nullptr) return;
                     ++warnings;
                     box->done(QMessageBox::Ok);
                   });
  driver.start();
  Press(Qt::Key_Right);
  driver.stop();
  EXPECT_EQ(warnings, 1);
  EXPECT_EQ(Current(), "");
  EXPECT_EQ(window_->CurrentImageIndex(), -1);

  // Back to the defaults: nothing was shown, so nothing is loaded until the user navigates.
  config = window_->Config();
  config.SetImageExtensions({});
  EXPECT_TRUE(window_->ApplyProjectConfigEdits(config));
  EXPECT_EQ(window_->ImageList(), (QStringList{"a.png", "b.png", "c.png"}));
  EXPECT_EQ(Current(), "");
  Press(Qt::Key_Right);
  EXPECT_EQ(Current(), "a.png");
}
