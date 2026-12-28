// MainWindow image navigation smoke test (PS-027): a temporary project is
// opened offscreen and browsed with the navigation keys, which go through the
// application-wide key filter. Also checks that switching images saves an
// edited image exactly once and leaves unedited label files alone.
// main() lives in mainwindow_test.cpp (QSettings redirection).

#include <gtest/gtest.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

#include <segcore/annotation_set.h>

#include "mainwindow.h"
#include "polygoncanvas.h"

namespace
{

// Not in the serializer's format (6 decimals): any rewrite changes these bytes.
const QByteArray kLabelA = "0 0.25 0.25 0.75 0.25 0.75 0.75\n";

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
    ASSERT_TRUE(config.SaveToFile(dir_ + "/Nav.polyseg"));

    QSettings settings("PolySeg", "PolySeg");
    settings.clear();
    settings.setValue("lastProject", dir_ + "/Nav.polyseg");
    settings.sync();

    window_ = std::make_unique<MainWindow>();
    window_->show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(window_.get()));
    canvas_ = window_->findChild<PolygonCanvas*>();
    ASSERT_NE(canvas_, nullptr);
    ASSERT_EQ(window_->ImageList(), (QStringList{"a.png", "b.png", "c.png"}));
    ASSERT_EQ(Current(), "a.png");
  }

  void TearDown() override { window_.reset(); }

  QString LabelPath(const QString& base) const { return dir_ + "/labels/" + base + ".txt"; }
  QString Current() const { return QFileInfo(window_->CurrentImagePath()).fileName(); }

  // Keys go to the focused canvas, so they pass the qApp filter like real input.
  void Press(Qt::Key key, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
  {
    QTest::keyClick(canvas_, key, modifiers);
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
