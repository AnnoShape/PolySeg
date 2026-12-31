// MainWindow image navigation smoke test: a temporary project is
// opened offscreen and browsed with the navigation keys, which go through the
// application-wide key filter. Also checks that switching images saves an
// edited image exactly once and leaves unedited label files alone.
// main() lives in mainwindow_test.cpp (QSettings redirection).

#include <gtest/gtest.h>
#include <segcore/annotation_set.h>

#include <QApplication>
#include <QCheckBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

#include <memory>
#include <string>

#include "mainwindow.h"
#include "metadataimportsettingsdialog.h"
#include "polygoncanvas.h"
#include "skiponwindows.h"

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

  // Writes <root>/import/<relative> and returns its path.
  QString WriteImportFile(const QString& relative, const QByteArray& content) const
  {
    const QString path = root_.path() + "/import/" + relative;
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(content) != content.size())
      return {};
    return path;
  }

  // Runs Import Data as Image for `files` with the default settings for all files and returns
  // the text of the final message box (with its details).
  QString ImportData(const QStringList& files, bool replace)
  {
    QString summary;
    QTimer driver;
    driver.setInterval(10);
    QObject::connect(
        &driver, &QTimer::timeout,
        [&]()
        {
          QWidget* modal = QApplication::activeModalWidget();
          if (auto* dialog = qobject_cast<MetadataImportSettingsDialog*>(modal))
          {
            dialog->findChild<QCheckBox*>("replace_existing_checkbox_")->setChecked(replace);
            dialog->findChild<QPushButton*>("import_button_")->click();
          }
          else if (auto* box = qobject_cast<QMessageBox*>(modal))
          {
            summary = box->text() + "\n" + box->detailedText();
            box->done(QMessageBox::Ok);
          }
        });
    driver.start();
    window_->ImportDataFiles(files);
    driver.stop();
    return summary;
  }

  // Gray value of the canvas image at `pos`.
  int CanvasGray(const QPoint& pos) const
  {
    return qGray(canvas_->GetPixmap().toImage().pixel(pos));
  }

  // labels/b.txt with one valid polygon and one YOLO box line.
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

  // Runs `action`, confirms every message box it opens and returns "<title>: <text>" of each.
  template <typename Action>
  QStringList RecordMessageBoxes(Action action)
  {
    QStringList boxes;
    QTimer driver;
    driver.setInterval(10);
    QObject::connect(&driver, &QTimer::timeout,
                     [&]()
                     {
                       auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                       if (box == nullptr)
                         return;
                       boxes << box->windowTitle() + ": " + box->text();
                       box->done(QMessageBox::Ok);
                     });
    driver.start();
    action();
    driver.stop();
    return boxes;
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

// A label line the editor cannot load (here a YOLO box line) must not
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

// The scan uses the project's extension list and ignores case; changing the list in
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
// list is shown, so navigation and the status bar have a valid index.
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

// A project crop that does not fit an added image: the image is not added (kept uncropped,
// edge assist would read its temperatures shifted by the crop offset).
TEST_F(MainWindowNavigationTest, AddImagesRejectsImagesTheCropDoesNotFit)
{
  ProjectConfig config = window_->Config();
  CropConfig crop;
  crop.enabled = true;
  crop.x = 0;
  crop.y = 0;
  crop.width = 30;
  config.SetCropConfig(crop);
  ASSERT_TRUE(window_->ApplyProjectConfigEdits(config));

  const QString small = ImportImage("0.png");  // 20x10
  QDir().mkpath(root_.path() + "/import");
  QImage large(40, 20, QImage::Format_RGB32);
  large.fill(Qt::white);
  const QString large_path = root_.path() + "/import/1.png";
  ASSERT_TRUE(large.save(large_path));

  AddImages({small, large_path});
  EXPECT_EQ(window_->ImageList(), (QStringList{"1.png", "a.png", "b.png", "c.png"}));
  EXPECT_FALSE(QFileInfo::exists(dir_ + "/images/0.png"));
  EXPECT_EQ(QImage(dir_ + "/images/1.png").size(), QSize(30, 20));
}

// File > Import Data as Image with several thermal frames: one settings dialog, one summary,
// temperatures copied to <project>/thermal/, an unreadable file reported, not fatal.
TEST_F(MainWindowNavigationTest, ImportDataFilesImportsABatch)
{
  QDir().mkpath(root_.path() + "/import");
  const auto write = [&](const QString& name, const QByteArray& content)
  {
    const QString path = root_.path() + "/import/" + name;
    QFile file(path);
    EXPECT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(content);
    return path;
  };
  const QString bad = write("bad.txt", "no header\n");
  const QString t1 = write("t1.txt", "4 3\n30 31 32 33\n34 35 36 37\n38 39 40 41\n");
  const QString t2 = write("t2.txt", "4 3\n30,5 31 32 33\n34 35 36 37\n38 39 40 41\n");

  int settings_dialogs = 0;
  QString summary;
  QTimer driver;
  driver.setInterval(10);
  QObject::connect(&driver, &QTimer::timeout,
                   [&]()
                   {
                     QWidget* modal = QApplication::activeModalWidget();
                     if (auto* dialog = qobject_cast<MetadataImportSettingsDialog*>(modal))
                     {
                       ++settings_dialogs;
                       dialog->findChild<QPushButton*>("import_button_")->click();
                     }
                     else if (auto* box = qobject_cast<QMessageBox*>(modal))
                     {
                       summary = box->text() + "\n" + box->detailedText();
                       box->done(QMessageBox::Ok);
                     }
                   });
  driver.start();
  window_->ImportDataFiles({bad, t1, t2});
  driver.stop();

  EXPECT_EQ(settings_dialogs, 1);
  EXPECT_TRUE(summary.contains("Imported: 2")) << summary.toStdString();
  EXPECT_TRUE(summary.contains("Failed: 1"));
  EXPECT_TRUE(summary.contains("bad.txt: Header values must be integers"));
  EXPECT_TRUE(window_->ImageList().contains("metadata_t2_4x3.png"));
  EXPECT_EQ(Current(), "metadata_t1_4x3.png");
  EXPECT_EQ(ReadFile(dir_ + "/thermal/t2.txt"), ReadFile(t2));
}

// Per-file settings: Cancel in the second settings dialog stops the batch.
TEST_F(MainWindowNavigationTest, ImportDataFilesPerFileCancelStops)
{
  QDir().mkpath(root_.path() + "/import");
  QStringList files;
  for (const char* name : {"t1.txt", "t2.txt", "t3.txt"})
  {
    files << root_.path() + "/import/" + name;
    QFile file(files.last());
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write("2 2\n30 31\n32 33\n");
  }

  int settings_dialogs = 0;
  QString summary;
  QTimer driver;
  driver.setInterval(10);
  QObject::connect(
      &driver, &QTimer::timeout,
      [&]()
      {
        QWidget* modal = QApplication::activeModalWidget();
        if (auto* dialog = qobject_cast<MetadataImportSettingsDialog*>(modal))
        {
          if (++settings_dialogs == 1)
          {
            dialog->findChild<QCheckBox*>("same_settings_checkbox_")->setChecked(false);
            dialog->findChild<QCheckBox*>("copy_source_checkbox_")->setChecked(false);
            dialog->findChild<QPushButton*>("import_button_")->click();
          }
          else
          {
            dialog->reject();
          }
        }
        else if (auto* box = qobject_cast<QMessageBox*>(modal))
        {
          summary = box->text();
          box->done(QMessageBox::Ok);
        }
      });
  driver.start();
  window_->ImportDataFiles(files);
  driver.stop();

  EXPECT_EQ(settings_dialogs, 2);
  EXPECT_TRUE(summary.contains("Imported: 1")) << summary.toStdString();
  EXPECT_TRUE(summary.contains("Not processed (cancelled): 2"));
  EXPECT_FALSE(QFileInfo::exists(dir_ + "/thermal"));
}

// Replace rewrites the image that is shown: it is reloaded in place, not left stale.
TEST_F(MainWindowNavigationTest, ImportDataFilesReloadsTheShownImage)
{
  const QString t1 = WriteImportFile("t1.txt", "2 2\n30 30\n30 30\n");
  const QString t2 = WriteImportFile("t2.txt", "2 2\n30 30\n30 30\n");
  ImportData({t1, t2}, false);
  const int shown = window_->ImageList().indexOf("metadata_t2_2x2.png");
  ASSERT_GE(shown, 0);
  window_->LoadImageAtIndex(shown);
  ASSERT_EQ(CanvasGray(QPoint(0, 0)), 76);  // 30 in the default range 0..100

  WriteImportFile("t1.txt", "2 2\n80 80\n80 80\n");
  WriteImportFile("t2.txt", "2 2\n80 80\n80 80\n");
  const QString summary = ImportData({t1, t2}, true);
  EXPECT_TRUE(summary.contains("Imported: 2")) << summary.toStdString();
  EXPECT_EQ(Current(), "metadata_t2_2x2.png");
  EXPECT_EQ(CanvasGray(QPoint(0, 0)), 204);

  // Without the shown image in the batch the first imported image is shown, as before
  const QString t3 = WriteImportFile("t3.txt", "2 2\n30 30\n30 30\n");
  ImportData({t3}, false);
  EXPECT_EQ(Current(), "metadata_t3_2x2.png");
}

// Same file name in different folders: the Add Images folder prefix keeps them apart.
TEST_F(MainWindowNavigationTest, ImportDataFilesUsesTheFolderPrefix)
{
  const QString a = WriteImportFile("cam1/frame.txt", "2 2\n30 31\n32 33\n");
  const QString b = WriteImportFile("cam2/frame.txt", "2 2\n40 41\n42 43\n");
  const QString summary = ImportData({a, b}, false);

  EXPECT_TRUE(summary.contains("Imported: 2")) << summary.toStdString();
  EXPECT_TRUE(window_->ImageList().contains("metadata_cam1_frame_2x2.png"));
  EXPECT_TRUE(window_->ImageList().contains("metadata_cam2_frame_2x2.png"));
  EXPECT_EQ(ReadFile(dir_ + "/thermal/cam1_frame.txt"), ReadFile(a));
  EXPECT_EQ(ReadFile(dir_ + "/thermal/cam2_frame.txt"), ReadFile(b));
}

// An image already in the project without its temperature copy gets the copy.
TEST_F(MainWindowNavigationTest, ImportDataFilesAddsTheMissingCopyOfASkippedImage)
{
  const QString t1 = WriteImportFile("t1.txt", "2 2\n30 31\n32 33\n");
  ImportData({t1}, false);
  ASSERT_TRUE(QFile::remove(dir_ + "/thermal/t1.txt"));

  const QString message = ImportData({t1}, false);
  EXPECT_TRUE(message.contains("already in the project")) << message.toStdString();
  EXPECT_TRUE(message.contains("Note: temperature copy added.")) << message.toStdString();
  EXPECT_EQ(ReadFile(dir_ + "/thermal/t1.txt"), ReadFile(t1));
}

// With the default import path config (no base path) Add Images and Import Data as
// Image keep the plain names, and images added under the old names (Add Images: the whole
// folder path as prefix; Import Data: no prefix) are not added a second time.
TEST_F(MainWindowNavigationTest, DefaultImportPathsKeepPlainAndLegacyNames)
{
  ProjectConfig config = window_->Config();
  config.SetImportPathConfig(ImportPathConfig());
  ASSERT_TRUE(window_->ApplyProjectConfigEdits(config));

  const QString x = ImportImage("x.png");
  ASSERT_FALSE(x.isEmpty());
  AddImages({x});
  EXPECT_TRUE(window_->ImageList().contains("x.png"));

  // An image added by an old version with the folder path prefix is already in the project
  const QString y = ImportImage("y.png");
  ASSERT_FALSE(y.isEmpty());
  const QString legacy_y = ImportPathConfig().FolderPathPrefix(y) + "y.png";
  ASSERT_TRUE(QFile::copy(y, dir_ + "/images/" + legacy_y));
  AddImages({y});
  EXPECT_FALSE(window_->ImageList().contains("y.png"));
  EXPECT_TRUE(window_->ImageList().contains(legacy_y));

  const QString t = WriteImportFile("cam1/t.txt", "2 2\n30 31\n32 33\n");
  const QString first = ImportData({t}, false);
  EXPECT_TRUE(first.contains("Imported as metadata_t_2x2.png")) << first.toStdString();
  EXPECT_TRUE(window_->ImageList().contains("metadata_t_2x2.png"));
  EXPECT_EQ(ReadFile(dir_ + "/thermal/t.txt"), ReadFile(t));
}

// A data file imported before the folder prefix (plain image name) is skipped on a new
// import with a base path, and its missing temperature copy is added under the old name.
TEST_F(MainWindowNavigationTest, ImportDataFilesKeepsALegacyImage)
{
  const QString t = WriteImportFile("cam1/t.txt", "2 2\n30 31\n32 33\n");
  QImage legacy(2, 2, QImage::Format_Grayscale8);
  legacy.fill(0);
  ASSERT_TRUE(legacy.save(dir_ + "/images/metadata_t_2x2.png"));
  AddImages({});
  const int images_before = window_->ImageList().size();

  const QString message = ImportData({t}, false);
  EXPECT_TRUE(message.contains("already in the project")) << message.toStdString();
  EXPECT_TRUE(message.contains("Note: temperature copy added.")) << message.toStdString();
  EXPECT_EQ(window_->ImageList().size(), images_before);
  EXPECT_FALSE(window_->ImageList().contains("metadata_cam1_t_2x2.png"));
  EXPECT_EQ(ReadFile(dir_ + "/thermal/t.txt"), ReadFile(t));
  EXPECT_FALSE(QFileInfo::exists(dir_ + "/thermal/cam1_t.txt"));
}

// Without a base path two different files with the same name from two folders are both
// added (the second with the whole folder path prefix); adding the same file again is skipped.
TEST_F(MainWindowNavigationTest, DefaultImportPathsAddSameNamedFilesFromTwoFolders)
{
  ProjectConfig config = window_->Config();
  config.SetImportPathConfig(ImportPathConfig());
  ASSERT_TRUE(window_->ApplyProjectConfigEdits(config));

  QStringList sources;
  for (const QString& folder : {"a", "b"})
  {
    QDir().mkpath(root_.path() + "/import/" + folder);
    QImage image(20, 10, QImage::Format_RGB32);
    image.fill(folder == QString("a") ? Qt::white : Qt::black);
    sources << root_.path() + "/import/" + folder + "/same.png";
    ASSERT_TRUE(image.save(sources.last()));
  }
  const QString full_b = ImportPathConfig().FolderPathPrefix(sources[1]) + "same.png";
  AddImages({sources[0]});
  AddImages({sources[1]});
  EXPECT_TRUE(window_->ImageList().contains("same.png"));
  EXPECT_TRUE(window_->ImageList().contains(full_b));
  EXPECT_EQ(ReadFile(dir_ + "/images/same.png"), ReadFile(sources[0]));
  EXPECT_EQ(ReadFile(dir_ + "/images/" + full_b), ReadFile(sources[1]));

  const int images_before = window_->ImageList().size();
  AddImages(sources);
  EXPECT_EQ(window_->ImageList().size(), images_before);

  // Import Data as Image follows the same rule
  const QString t1 = WriteImportFile("cam1/t.txt", "2 2\n30 31\n32 33\n");
  const QString t2 = WriteImportFile("cam2/t.txt", "2 2\n33 32\n31 30\n");
  const QString full_t2 = ImportPathConfig().FolderPathPrefix(t2) + "t";
  ImportData({t1}, false);
  const QString message = ImportData({t2}, false);
  EXPECT_TRUE(message.contains("Imported as metadata_" + full_t2 + "_2x2.png"))
      << message.toStdString();
  EXPECT_EQ(ReadFile(dir_ + "/thermal/t.txt"), ReadFile(t1));
  EXPECT_EQ(ReadFile(dir_ + "/thermal/" + full_t2 + ".txt"), ReadFile(t2));
  const QString again = ImportData({t1, t2}, false);
  EXPECT_TRUE(again.contains("Skipped: 2")) << again.toStdString();
}

// Import Data as Image refuses a rendered image whose label file another image already uses,
// here an Add Images JPG of the same name.
TEST_F(MainWindowNavigationTest, ImportDataFilesRefusesSharedLabelFileNames)
{
  QImage jpg(2, 2, QImage::Format_RGB32);
  jpg.fill(Qt::gray);
  ASSERT_TRUE(jpg.save(dir_ + "/images/metadata_t_2x2.jpg", "JPG"));
  const QString t1 = WriteImportFile("t.txt", "2 2\n30 31\n32 33\n");
  const QString t2 = WriteImportFile("u.txt", "2 2\n30 31\n32 33\n");

  const QString message = ImportData({t1, t2}, true);
  EXPECT_TRUE(message.contains("Imported: 1")) << message.toStdString();
  EXPECT_TRUE(
      message.contains("t.txt: metadata_t_2x2.png would share its label file with "
                       "metadata_t_2x2.jpg"))
      << message.toStdString();
  EXPECT_FALSE(QFileInfo::exists(dir_ + "/images/metadata_t_2x2.png"));
  EXPECT_FALSE(QFileInfo::exists(dir_ + "/thermal/t.txt"));
  EXPECT_TRUE(window_->ImageList().contains("metadata_u_2x2.png"));
}

// A TIFF that is not numeric is listed only with tif in the image extensions: say so.
TEST_F(MainWindowNavigationTest, AddImagesNamesFilesThatAreNotListed)
{
  const QString source = root_.path() + "/broken.tif";
  QFile file(source);
  ASSERT_TRUE(file.open(QIODevice::WriteOnly));
  file.write("not a TIFF");
  file.close();
  const QStringList boxes = RecordMessageBoxes([&]() { window_->AddImageFiles({source}); });
  ASSERT_EQ(boxes.size(), 1);
  EXPECT_TRUE(boxes[0].contains("not shown in the image list:")) << boxes[0].toStdString();
  EXPECT_TRUE(boxes[0].contains("broken.tif")) << boxes[0].toStdString();
}

// The first polygon of an image changes the count in the title without a rescan.
TEST_F(MainWindowNavigationTest, TitleCountsLabeledImagesAfterAutoSave)
{
  ASSERT_TRUE(window_->windowTitle().contains("[1 labeled / "))
      << window_->windowTitle().toStdString();
  window_->NavigateToImage(2);
  ASSERT_EQ(Current(), "c.png");
  AddTriangle(2);
  canvas_->FinishCurrentPolygon();
  EXPECT_TRUE(window_->windowTitle().contains("[2 labeled / "))
      << window_->windowTitle().toStdString();
}

// Images that differ only in extension or case would share labels/<stem>.txt: Add
// Images refuses them and says why, also within one batch.
TEST_F(MainWindowNavigationTest, AddImagesRefusesSharedLabelFileNames)
{
  SKIP_ON_WINDOWS("A.png and a.png are one file");
  const QString png = ImportImage("x.png");
  const QString jpg = ImportImage("x.jpg");
  const QString upper = ImportImage("A.png");
  ASSERT_FALSE(png.isEmpty() || jpg.isEmpty() || upper.isEmpty());

  const QStringList boxes =
      RecordMessageBoxes([&]() { window_->AddImageFiles({png, jpg, upper}); });
  ASSERT_EQ(boxes.size(), 1);
  EXPECT_TRUE(boxes[0].startsWith("Add Images Complete: Images added: 1"))
      << boxes[0].toStdString();
  EXPECT_TRUE(boxes[0].contains("x.jpg (label file of x.png)")) << boxes[0].toStdString();
  EXPECT_TRUE(boxes[0].contains("A.png (label file of a.png)")) << boxes[0].toStdString();
  EXPECT_EQ(window_->ImageList(), (QStringList{"a.png", "b.png", "c.png", "x.png"}));
  EXPECT_FALSE(QFile::exists(dir_ + "/images/x.jpg"));
  EXPECT_FALSE(QFile::exists(dir_ + "/images/A.png"));
}

// A project that already holds such images warns on open, once per change, shows the image
// read-only and never writes the shared label file.
TEST_F(MainWindowNavigationTest, ExistingSharedLabelFileWarnsAndBlocksSave)
{
  QImage image(20, 10, QImage::Format_RGB32);
  image.fill(Qt::gray);
  ASSERT_TRUE(image.save(dir_ + "/images/a.jpg", "JPG"));
  const QByteArray meta = "0 0.1 0.1 0.9 0.1 0.9 0.9\n";
  QFile meta_file(dir_ + "/labels/a.meta");
  ASSERT_TRUE(meta_file.open(QIODevice::WriteOnly));
  ASSERT_EQ(meta_file.write(meta), meta.size());
  meta_file.close();

  const QStringList open_boxes = RecordMessageBoxes([&]() { OpenWindow(dir_ + "/Nav.polyseg"); });
  ASSERT_EQ(open_boxes.size(), 1);
  EXPECT_TRUE(open_boxes[0].startsWith("Images Share Label Files:")) << open_boxes[0].toStdString();
  EXPECT_TRUE(open_boxes[0].contains("a.jpg, a.png - labels not saved"))
      << open_boxes[0].toStdString();
  EXPECT_TRUE(open_boxes[0].contains("File > Open Project...")) << open_boxes[0].toStdString();
  ASSERT_EQ(window_->ImageList(), (QStringList{"a.jpg", "a.png", "b.png", "c.png"}));

  // A rescan with the same groups does not warn again
  const QStringList rescan = RecordMessageBoxes([&]() { window_->AddImageFiles({}); });
  ASSERT_EQ(rescan.size(), 1);
  EXPECT_TRUE(rescan[0].startsWith("Add Images Complete:")) << rescan[0].toStdString();

  ASSERT_EQ(Current(), "a.jpg");
  EXPECT_TRUE(canvas_->IsReadOnly());
  EXPECT_EQ(ImageStatus(),
            "Image 1/4 - Annotated - a.jpg (20x10) [labels not saved: shared "
            "name with a.png]");
  const QStringList save_boxes = RecordMessageBoxes([&]() { window_->Save(); });
  ASSERT_EQ(save_boxes.size(), 1);
  EXPECT_TRUE(save_boxes[0].startsWith("Save Failed:")) << save_boxes[0].toStdString();
  EXPECT_TRUE(save_boxes[0].contains("a.jpg shares the label file labels/a.txt with a.png"))
      << save_boxes[0].toStdString();
  // Approve neither writes the label nor removes the shared .meta
  EXPECT_TRUE(RecordMessageBoxes([&]() { window_->ApproveCurrentAnnotations(); }).isEmpty());
  EXPECT_EQ(ReadFile(LabelPath("a")), kLabelA);
  EXPECT_EQ(ReadFile(dir_ + "/labels/a.meta"), meta);
  Press(Qt::Key_Right);
  ASSERT_EQ(Current(), "a.png");
  EXPECT_TRUE(canvas_->IsReadOnly());
  EXPECT_EQ(RecordMessageBoxes([&]() { window_->Save(); }).size(), 1);
  EXPECT_EQ(ReadFile(LabelPath("a")), kLabelA);

  // Removing one image of the group lifts the block
  ASSERT_TRUE(QFile::remove(dir_ + "/images/a.jpg"));
  EXPECT_EQ(RecordMessageBoxes([&]() { window_->AddImageFiles({}); }).size(), 1);
  EXPECT_FALSE(canvas_->IsReadOnly());
  const QStringList saved = RecordMessageBoxes([&]() { window_->Save(); });
  ASSERT_EQ(saved.size(), 1);
  EXPECT_TRUE(saved[0].startsWith("Success:")) << saved[0].toStdString();
}

// Case-only groups use separate label files on this file system: warned about, still editable.
TEST_F(MainWindowNavigationTest, CaseOnlySharedNameWarnsButStaysEditable)
{
  QImage image(20, 10, QImage::Format_RGB32);
  image.fill(Qt::gray);
  ASSERT_TRUE(image.save(dir_ + "/images/B.png", "PNG"));
  const QStringList listed = QDir(dir_ + "/images").entryList(QDir::Files);
  if (!listed.contains("B.png") || !listed.contains("b.png"))
    GTEST_SKIP() << "case-insensitive file system";

  const QStringList boxes = RecordMessageBoxes([&]() { OpenWindow(dir_ + "/Nav.polyseg"); });
  ASSERT_EQ(boxes.size(), 1);
  EXPECT_TRUE(boxes[0].contains("B.png, b.png - differ only in case")) << boxes[0].toStdString();
  window_->LoadImageAtIndex(static_cast<int>(window_->ImageList().indexOf("B.png")));
  ASSERT_EQ(Current(), "B.png");
  EXPECT_FALSE(canvas_->IsReadOnly());
  const QStringList saved = RecordMessageBoxes([&]() { window_->Save(); });
  ASSERT_EQ(saved.size(), 1);
  EXPECT_TRUE(saved[0].startsWith("Success:")) << saved[0].toStdString();
  EXPECT_TRUE(QFile::exists(LabelPath("B")));
  EXPECT_FALSE(QFile::exists(LabelPath("b")));
}
