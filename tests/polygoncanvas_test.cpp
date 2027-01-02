#include "polygoncanvas.h"

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <segcore/annotation_set.h>
#include <segcore/geometry.h>
#include <segcore/iannotation_set.h>
#include <segcore/normalized_format_serializer.h>
#include <segcore/rings.h>
#include <segcore/segment.h>
#include <segcore/types.h>

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <string>
#include <utility>

#include "polygoncanvas.h"

// Suppress gmock warnings from -Wshadow and -Wold-style-cast in generated code
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wshadow"
#pragma GCC diagnostic ignored "-Wold-style-cast"

class MockAnnotationSet : public segcore::IAnnotationSet
{
 public:
  MOCK_METHOD(segcore::SegmentId, BeginSegment, (int), (override));
  MOCK_METHOD(void, AddPoint, (segcore::SegmentId, segcore::Point2D), (override));
  MOCK_METHOD(void, InsertPoint, (segcore::SegmentId, int, segcore::Point2D), (override));
  MOCK_METHOD(void, MovePoint, (segcore::SegmentId, int, segcore::Point2D), (override));
  MOCK_METHOD(void, RemovePoint, (segcore::SegmentId, int), (override));
  MOCK_METHOD(void, ReplacePoints, (const std::vector<segcore::PointsUpdate>&), (override));
  MOCK_METHOD(bool, RegroupSegments,
              (segcore::SegmentId, const std::vector<std::vector<segcore::Point2D>>&,
               const std::vector<segcore::SegmentId>&),
              (override));
  MOCK_METHOD(bool, CommitSegment, (segcore::SegmentId), (override));
  MOCK_METHOD(bool, CommitSegmentWithPoints,
              (segcore::SegmentId, const std::vector<segcore::Point2D>&), (override));
  MOCK_METHOD(segcore::SegmentId, AddSegment, (int, const std::vector<segcore::Point2D>&),
              (override));
  MOCK_METHOD(void, LoadSegments, (const std::vector<segcore::Segment>&), (override));
  MOCK_METHOD(void, DeleteSegment, (segcore::SegmentId), (override));
  MOCK_METHOD(void, DeleteAllSegments, (), (override));
  MOCK_METHOD(bool, SetSegmentClass, (segcore::SegmentId, int), (override));
  MOCK_METHOD(void, ClearAll, (), (override));
  MOCK_METHOD(const segcore::Segment*, GetSegment, (segcore::SegmentId), (const, override));
  MOCK_METHOD(const std::vector<segcore::Segment>&, GetSegments, (), (const, override));
  MOCK_METHOD(const segcore::Segment*, GetInProgress, (), (const, override));
  MOCK_METHOD(void, SelectSegment, (segcore::SegmentId), (override));
  MOCK_METHOD(void, DeselectAll, (), (override));
  MOCK_METHOD(segcore::SegmentId, GetSelectedSegmentId, (), (const, override));
  MOCK_METHOD(void, CopySegment, (segcore::SegmentId), (override));
  MOCK_METHOD(segcore::SegmentId, PasteSegment, (), (override));
  MOCK_METHOD(bool, HasClipboard, (), (const, override));
  MOCK_METHOD(void, CancelInProgress, (), (override));
  MOCK_METHOD(void, Undo, (), (override));
  MOCK_METHOD(void, Redo, (), (override));
  MOCK_METHOD(bool, CanUndo, (), (const, override));
  MOCK_METHOD(bool, CanRedo, (), (const, override));
};

#pragma GCC diagnostic pop

class PolygonCanvasTest : public testing::Test
{
 protected:
  void SetUp() override
  {
    canvas_ = new PolygonCanvas(nullptr);
    canvas_->resize(200, 200);
    canvas_->show();

    ON_CALL(mock_, GetSegments()).WillByDefault(testing::ReturnRef(empty_segments_));
    ON_CALL(mock_, GetInProgress()).WillByDefault(testing::Return(nullptr));
    ON_CALL(mock_, GetSelectedSegmentId())
        .WillByDefault(testing::Return(segcore::kInvalidSegmentId));
    ON_CALL(mock_, CanUndo()).WillByDefault(testing::Return(false));
    ON_CALL(mock_, CanRedo()).WillByDefault(testing::Return(false));
    ON_CALL(mock_, HasClipboard()).WillByDefault(testing::Return(false));
  }

  void TearDown() override { delete canvas_; }

  PolygonCanvas* canvas_;
  testing::NiceMock<MockAnnotationSet> mock_;
  std::vector<segcore::Segment> empty_segments_;
};

TEST_F(PolygonCanvasTest, SetAnnotationSetDelegatesToMock)
{
  canvas_->SetAnnotationSet(&mock_);
  EXPECT_CALL(mock_, CanUndo()).WillOnce(testing::Return(true));
  EXPECT_TRUE(canvas_->CanUndo());
}

TEST_F(PolygonCanvasTest, PaintsCompletedAndInProgressPolygons)
{
  // Regression: DisplayPoint() called itself when no vertex was dragged, so painting any
  // polygon never returned.
  std::vector<segcore::Segment> segments(1);
  segments[0].id = 1;
  segments[0].points = {{10, 10}, {60, 10}, {60, 60}, {10, 60}};
  segcore::Segment in_progress;
  in_progress.id = 2;
  in_progress.points = {{100, 100}, {150, 100}};
  ON_CALL(mock_, GetSegments()).WillByDefault(testing::ReturnRef(segments));
  ON_CALL(mock_, GetInProgress()).WillByDefault(testing::Return(&in_progress));
  canvas_->SetAnnotationSet(&mock_);
  QPixmap image(200, 200);
  image.fill(Qt::black);
  canvas_->setPixmap(image);

  const QImage frame = canvas_->grab().toImage();
  ASSERT_FALSE(frame.isNull());
  // Something other than the black image was drawn along the first polygon's top edge.
  bool drawn = false;
  for (int x = 15; x < 55 && !drawn; ++x)
    for (int y = 8; y <= 12 && !drawn; ++y)
      drawn = frame.pixelColor(x, y) != QColor(Qt::black);
  EXPECT_TRUE(drawn);
}

TEST_F(PolygonCanvasTest, MouseReleaseInDrawingModeCallsAddPoint)
{
  canvas_->SetAnnotationSet(&mock_);
  canvas_->SetDrawingMode(0);

  EXPECT_CALL(mock_, BeginSegment(0)).WillOnce(testing::Return(segcore::SegmentId{1}));
  EXPECT_CALL(mock_, AddPoint(segcore::SegmentId{1}, segcore::Point2D{10, 20}));

  QTest::mouseClick(canvas_, Qt::LeftButton, Qt::NoModifier, QPoint(10, 20));
}

// An image whose labels cannot be saved is shown read-only
TEST_F(PolygonCanvasTest, ReadOnlyCanvasIgnoresEdits)
{
  canvas_->SetAnnotationSet(&mock_);
  canvas_->SetDrawingMode(0);
  QPixmap image(200, 200);
  image.fill(Qt::black);
  canvas_->setPixmap(image);
  canvas_->SetReadOnly(true);
  ASSERT_TRUE(canvas_->IsReadOnly());
  ON_CALL(mock_, CanUndo()).WillByDefault(testing::Return(true));
  ON_CALL(mock_, CanRedo()).WillByDefault(testing::Return(true));
  ON_CALL(mock_, GetSelectedSegmentId()).WillByDefault(testing::Return(segcore::SegmentId{1}));

  EXPECT_CALL(mock_, BeginSegment(testing::_)).Times(0);
  EXPECT_CALL(mock_, AddPoint(testing::_, testing::_)).Times(0);
  EXPECT_CALL(mock_, AddSegment(testing::_, testing::_)).Times(0);
  EXPECT_CALL(mock_, CommitSegment(testing::_)).Times(0);
  EXPECT_CALL(mock_, DeleteSegment(testing::_)).Times(0);
  EXPECT_CALL(mock_, PasteSegment()).Times(0);
  EXPECT_CALL(mock_, Undo()).Times(0);
  EXPECT_CALL(mock_, Redo()).Times(0);
  EXPECT_CALL(mock_, ClearAll()).Times(0);
  EXPECT_CALL(mock_, DeleteAllSegments()).Times(0);
  EXPECT_CALL(mock_, SetSegmentClass(testing::_, testing::_)).Times(0);
  QSignalSpy changes(canvas_, &PolygonCanvas::PolygonsChanged);

  QTest::mouseClick(canvas_, Qt::LeftButton, Qt::NoModifier, QPoint(10, 20));
  QTest::mouseClick(canvas_, Qt::RightButton, Qt::NoModifier, QPoint(10, 20));
  QTest::keyClick(canvas_, Qt::Key_Delete);
  QTest::keyClick(canvas_, Qt::Key_Z, Qt::ControlModifier);
  canvas_->Undo();
  canvas_->Redo();
  canvas_->PastePolygon();
  canvas_->DeleteSelectedPolygon();
  canvas_->ClearAllPolygons();
  canvas_->DeleteAllPolygons();
  EXPECT_FALSE(canvas_->SetSelectedPolygonClass(3));
  EXPECT_FALSE(canvas_->AddPolygonFromNormalized({{0.1, 0.1}, {0.5, 0.1}, {0.5, 0.5}}, 0));
  EXPECT_EQ(changes.count(), 0);

  // Editable again once the flag is cleared
  canvas_->SetReadOnly(false);
  testing::Mock::VerifyAndClearExpectations(&mock_);
  EXPECT_CALL(mock_, Undo());
  canvas_->Undo();
}

TEST_F(PolygonCanvasTest, MouseReleaseRightButtonCallsCommitSegment)
{
  canvas_->SetAnnotationSet(&mock_);
  canvas_->SetDrawingMode(0);

  segcore::Segment ip;
  ip.id = 1;
  ip.points = {{0, 0}, {10, 0}, {5, 10}};

  ON_CALL(mock_, GetInProgress()).WillByDefault(testing::Return(&ip));
  EXPECT_CALL(mock_, CommitSegment(segcore::SegmentId{1})).WillOnce(testing::Return(true));

  QTest::mouseClick(canvas_, Qt::RightButton, Qt::NoModifier, QPoint(50, 50));
}

TEST_F(PolygonCanvasTest, DragMoveSetsStateThenCallsMovePoint)
{
  canvas_->SetAnnotationSet(&mock_);

  segcore::Segment ip;
  ip.id = 1;
  ip.points = {{10, 20}, {50, 20}, {30, 50}};

  ON_CALL(mock_, GetInProgress()).WillByDefault(testing::Return(&ip));
  EXPECT_CALL(mock_, MovePoint(segcore::SegmentId{1}, 0, segcore::Point2D{15, 25}));

  QTest::mousePress(canvas_, Qt::LeftButton, Qt::NoModifier, QPoint(10, 20));
  QTest::mouseMove(canvas_, QPoint(15, 25));
  QTest::mouseRelease(canvas_, Qt::LeftButton, Qt::NoModifier, QPoint(15, 25));
}

TEST_F(PolygonCanvasTest, ClickNearInProgressVertexAddsPoint)
{
  canvas_->SetAnnotationSet(&mock_);
  canvas_->SetDrawingMode(0);

  segcore::Segment ip;
  ip.id = 1;
  ip.points = {{10, 20}, {50, 20}, {30, 50}};

  // 7 px from a vertex: inside the selected-polygon tolerance, outside the drawing one
  ON_CALL(mock_, GetInProgress()).WillByDefault(testing::Return(&ip));
  EXPECT_CALL(mock_, AddPoint(segcore::SegmentId{1}, segcore::Point2D{57, 20}));

  QTest::mouseClick(canvas_, Qt::LeftButton, Qt::NoModifier, QPoint(57, 20));
}

TEST_F(PolygonCanvasTest, PressNearSelectedVertexGrabsIt)
{
  canvas_->SetAnnotationSet(&mock_);

  segcore::Segment seg;
  seg.id = 2;
  seg.points = {{10, 20}, {50, 20}, {30, 50}};
  ON_CALL(mock_, GetSelectedSegmentId()).WillByDefault(testing::Return(segcore::SegmentId{2}));
  ON_CALL(mock_, GetSegment(segcore::SegmentId{2})).WillByDefault(testing::Return(&seg));

  EXPECT_CALL(mock_, MovePoint(segcore::SegmentId{2}, 1, segcore::Point2D{60, 30}));
  QTest::mousePress(canvas_, Qt::LeftButton, Qt::NoModifier, QPoint(57, 20));
  QTest::mouseMove(canvas_, QPoint(60, 30));
  QTest::mouseRelease(canvas_, Qt::LeftButton, Qt::NoModifier, QPoint(60, 30));
}

TEST_F(PolygonCanvasTest, ClickOnVertexWithoutMoveDoesNotMovePoint)
{
  canvas_->SetAnnotationSet(&mock_);

  segcore::Segment ip;
  ip.id = 1;
  ip.points = {{10, 20}, {50, 20}, {30, 50}};

  ON_CALL(mock_, GetInProgress()).WillByDefault(testing::Return(&ip));
  EXPECT_CALL(mock_, MovePoint(testing::_, testing::_, testing::_)).Times(0);
  EXPECT_CALL(mock_, AddPoint(testing::_, testing::_)).Times(0);

  QTest::mouseClick(canvas_, Qt::LeftButton, Qt::NoModifier, QPoint(50, 20));
}

TEST_F(PolygonCanvasTest, ClickOnFirstVertexWhileDrawingCommitsPolygon)
{
  canvas_->SetAnnotationSet(&mock_);
  canvas_->SetDrawingMode(0);

  segcore::Segment ip;
  ip.id = 1;
  ip.points = {{10, 20}, {50, 20}, {30, 50}};

  ON_CALL(mock_, GetInProgress()).WillByDefault(testing::Return(&ip));
  EXPECT_CALL(mock_, AddPoint(testing::_, testing::_)).Times(0);
  EXPECT_CALL(mock_, CommitSegment(segcore::SegmentId{1})).WillOnce(testing::Return(true));

  QTest::mouseClick(canvas_, Qt::LeftButton, Qt::NoModifier, QPoint(11, 21));
}

class PolygonCanvasCloseClickTest : public PolygonCanvasTest
{
 protected:
  void SetUp() override
  {
    PolygonCanvasTest::SetUp();
    canvas_->SetAnnotationSet(&mock_);
    canvas_->SetDrawingMode(0);
    ip_.id = 1;
    ON_CALL(mock_, GetInProgress()).WillByDefault(testing::Return(&ip_));
  }

  // Clicks next to a vertex; no point may be added and nothing committed
  void ExpectClickChangesNothing(const QPoint& pos, Qt::KeyboardModifiers modifiers)
  {
    EXPECT_CALL(mock_, AddPoint(testing::_, testing::_)).Times(0);
    EXPECT_CALL(mock_, CommitSegment(testing::_)).Times(0);
    EXPECT_CALL(mock_, CommitSegmentWithPoints(testing::_, testing::_)).Times(0);
    QTest::mouseClick(canvas_, Qt::LeftButton, modifiers, pos);
  }

  segcore::Segment ip_;
};

TEST_F(PolygonCanvasCloseClickTest, FirstVertexOfTwoPointPolygonDoesNotCommit)
{
  ip_.points = {{10, 20}, {50, 20}};
  ExpectClickChangesNothing(QPoint(11, 21), Qt::NoModifier);
}

TEST_F(PolygonCanvasCloseClickTest, OtherVertexDoesNotCommit)
{
  ip_.points = {{10, 20}, {50, 20}, {30, 50}};
  ExpectClickChangesNothing(QPoint(51, 21), Qt::NoModifier);
}

TEST_F(PolygonCanvasCloseClickTest, ShiftClickOnFirstVertexDoesNotCommit)
{
  ip_.points = {{10, 20}, {50, 20}, {30, 50}};
  ExpectClickChangesNothing(QPoint(11, 21), Qt::ShiftModifier);
}

TEST_F(PolygonCanvasTest, RightClickNearVertexCommitsInsteadOfDragging)
{
  canvas_->SetAnnotationSet(&mock_);
  canvas_->SetDrawingMode(0);

  segcore::Segment ip;
  ip.id = 1;
  ip.points = {{10, 20}, {50, 20}, {30, 50}};

  ON_CALL(mock_, GetInProgress()).WillByDefault(testing::Return(&ip));
  EXPECT_CALL(mock_, MovePoint(testing::_, testing::_, testing::_)).Times(0);
  EXPECT_CALL(mock_, CommitSegment(segcore::SegmentId{1})).WillOnce(testing::Return(true));

  QTest::mouseClick(canvas_, Qt::RightButton, Qt::NoModifier, QPoint(50, 20));
}

TEST_F(PolygonCanvasTest, CtrlClickOnInProgressVertexRemovesPoint)
{
  canvas_->SetAnnotationSet(&mock_);
  canvas_->SetDrawingMode(0);

  segcore::Segment ip;
  ip.id = 1;
  ip.points = {{10, 20}, {50, 20}, {30, 50}};

  ON_CALL(mock_, GetInProgress()).WillByDefault(testing::Return(&ip));
  EXPECT_CALL(mock_, RemovePoint(segcore::SegmentId{1}, 1));

  QTest::mouseClick(canvas_, Qt::LeftButton, Qt::ControlModifier, QPoint(50, 20));
}

class PolygonCanvasDragTest : public PolygonCanvasTest
{
 protected:
  void SetUp() override
  {
    PolygonCanvasTest::SetUp();
    canvas_->SetAnnotationSet(&mock_);
    canvas_->setFocus();
    ip_.id = 1;
    ip_.points = {{10, 20}, {50, 20}, {30, 50}};
    ON_CALL(mock_, GetInProgress()).WillByDefault(testing::Return(&ip_));
  }

  // Presses the left button on vertex 0 and moves the mouse to `to`
  void StartDrag(const QPoint& to)
  {
    QTest::mousePress(canvas_, Qt::LeftButton, Qt::NoModifier, QPoint(10, 20));
    QTest::mouseMove(canvas_, to);
  }

  segcore::Segment ip_;
};

TEST_F(PolygonCanvasDragTest, MoveBelowThresholdDoesNotMoveVertex)
{
  EXPECT_CALL(mock_, MovePoint(testing::_, testing::_, testing::_)).Times(0);
  StartDrag(QPoint(12, 20));  // 2 px < DRAG_START_DISTANCE
  QTest::mouseRelease(canvas_, Qt::LeftButton, Qt::NoModifier, QPoint(12, 20));
}

TEST_F(PolygonCanvasDragTest, MoveAtThresholdMovesVertex)
{
  EXPECT_CALL(mock_, MovePoint(segcore::SegmentId{1}, 0, segcore::Point2D{13, 20}));
  StartDrag(QPoint(13, 20));  // 3 px == DRAG_START_DISTANCE
  QTest::mouseRelease(canvas_, Qt::LeftButton, Qt::NoModifier, QPoint(13, 20));
}

TEST_F(PolygonCanvasDragTest, CtrlPressedDuringDragMovesInsteadOfDeleting)
{
  EXPECT_CALL(mock_, RemovePoint(testing::_, testing::_)).Times(0);
  EXPECT_CALL(mock_, MovePoint(segcore::SegmentId{1}, 0, segcore::Point2D{20, 30}));
  StartDrag(QPoint(20, 30));
  QTest::mouseRelease(canvas_, Qt::LeftButton, Qt::ControlModifier, QPoint(20, 30));
}

TEST_F(PolygonCanvasDragTest, EscapeCancelsOnlyTheDrag)
{
  EXPECT_CALL(mock_, CancelInProgress()).Times(0);
  EXPECT_CALL(mock_, MovePoint(testing::_, testing::_, testing::_)).Times(0);
  StartDrag(QPoint(20, 30));
  QTest::keyClick(canvas_, Qt::Key_Escape);
  QTest::mouseRelease(canvas_, Qt::LeftButton, Qt::NoModifier, QPoint(20, 30));
}

TEST_F(PolygonCanvasDragTest, UndoDuringDragDropsPendingMove)
{
  ON_CALL(mock_, CanUndo()).WillByDefault(testing::Return(true));
  EXPECT_CALL(mock_, Undo());
  EXPECT_CALL(mock_, MovePoint(testing::_, testing::_, testing::_)).Times(0);
  StartDrag(QPoint(20, 30));
  QTest::keyClick(canvas_, Qt::Key_Z, Qt::ControlModifier);
  QTest::mouseRelease(canvas_, Qt::LeftButton, Qt::NoModifier, QPoint(20, 30));
}

TEST_F(PolygonCanvasDragTest, RightButtonDuringDragKeepsTheDrag)
{
  EXPECT_CALL(mock_, CommitSegment(testing::_)).Times(0);
  EXPECT_CALL(mock_, MovePoint(segcore::SegmentId{1}, 0, segcore::Point2D{20, 30}));
  StartDrag(QPoint(20, 30));
  QTest::mousePress(canvas_, Qt::RightButton, Qt::NoModifier, QPoint(20, 30));
  QTest::mouseRelease(canvas_, Qt::RightButton, Qt::NoModifier, QPoint(20, 30));
  QTest::mouseRelease(canvas_, Qt::LeftButton, Qt::NoModifier, QPoint(20, 30));
}

TEST_F(PolygonCanvasDragTest, CtrlClickEmitsChangeOnlyWhenPointIsRemoved)
{
  QSignalSpy spy(canvas_, &PolygonCanvas::PolygonsChanged);

  // Removal refused (e.g. polygon at its minimum size): no signal
  EXPECT_CALL(mock_, RemovePoint(segcore::SegmentId{1}, 1)).WillOnce(testing::Return());
  QTest::mouseClick(canvas_, Qt::LeftButton, Qt::ControlModifier, QPoint(50, 20));
  EXPECT_EQ(spy.count(), 0);

  // Removal done: one signal
  EXPECT_CALL(mock_, RemovePoint(segcore::SegmentId{1}, 1))
      .WillOnce([this](segcore::SegmentId, int index)
                { ip_.points.erase(ip_.points.begin() + index); });
  QTest::mouseClick(canvas_, Qt::LeftButton, Qt::ControlModifier, QPoint(50, 20));
  EXPECT_EQ(spy.count(), 1);
}

TEST_F(PolygonCanvasTest, KeyPressCtrlZCallsUndo)
{
  canvas_->SetAnnotationSet(&mock_);
  canvas_->setFocus();
  ON_CALL(mock_, CanUndo()).WillByDefault(testing::Return(true));
  EXPECT_CALL(mock_, Undo());
  QTest::keyClick(canvas_, Qt::Key_Z, Qt::ControlModifier);
}

TEST_F(PolygonCanvasTest, UndoSkippedWhenCanUndoFalse)
{
  canvas_->SetAnnotationSet(&mock_);
  canvas_->setFocus();
  ON_CALL(mock_, CanUndo()).WillByDefault(testing::Return(false));
  EXPECT_CALL(mock_, Undo()).Times(0);
  QTest::keyClick(canvas_, Qt::Key_Z, Qt::ControlModifier);
}

TEST_F(PolygonCanvasTest, RedoSkippedWhenCanRedoFalse)
{
  canvas_->SetAnnotationSet(&mock_);
  canvas_->setFocus();
  ON_CALL(mock_, CanRedo()).WillByDefault(testing::Return(false));
  EXPECT_CALL(mock_, Redo()).Times(0);
  QTest::keyClick(canvas_, Qt::Key_Y, Qt::ControlModifier);
}

TEST_F(PolygonCanvasTest, PasteEmitsPolygonsChangedOnSuccess)
{
  canvas_->SetAnnotationSet(&mock_);
  canvas_->setFocus();
  ON_CALL(mock_, PasteSegment()).WillByDefault(testing::Return(segcore::SegmentId{7}));
  ON_CALL(mock_, GetSegments()).WillByDefault(testing::ReturnRef(empty_segments_));

  QSignalSpy spy(canvas_, &PolygonCanvas::PolygonsChanged);
  QTest::keyClick(canvas_, Qt::Key_V, Qt::ControlModifier);

  EXPECT_EQ(spy.count(), 1);
}

TEST_F(PolygonCanvasTest, PasteDoesNotEmitPolygonsChangedWhenClipboardEmpty)
{
  canvas_->SetAnnotationSet(&mock_);
  canvas_->setFocus();
  ON_CALL(mock_, PasteSegment()).WillByDefault(testing::Return(segcore::kInvalidSegmentId));

  QSignalSpy spy(canvas_, &PolygonCanvas::PolygonsChanged);
  QTest::keyClick(canvas_, Qt::Key_V, Qt::ControlModifier);

  EXPECT_EQ(spy.count(), 0);
}

TEST_F(PolygonCanvasTest, DeleteAllPolygonsKeepsUndoHistory)
{
  canvas_->SetAnnotationSet(&mock_);
  EXPECT_CALL(mock_, DeleteAllSegments()).Times(1);
  EXPECT_CALL(mock_, ClearAll()).Times(0);

  QSignalSpy spy(canvas_, &PolygonCanvas::PolygonsChanged);
  canvas_->DeleteAllPolygons();

  EXPECT_EQ(spy.count(), 1);
}

TEST_F(PolygonCanvasTest, DeleteAllPolygonsWithoutAnnotationSetDoesNothing)
{
  QSignalSpy spy(canvas_, &PolygonCanvas::PolygonsChanged);
  canvas_->DeleteAllPolygons();

  EXPECT_EQ(spy.count(), 0);
}

TEST_F(PolygonCanvasTest, KeyPressDeleteCallsDeleteSegment)
{
  canvas_->SetAnnotationSet(&mock_);
  canvas_->setFocus();

  ON_CALL(mock_, GetSelectedSegmentId()).WillByDefault(testing::Return(segcore::SegmentId{42}));
  EXPECT_CALL(mock_, DeleteSegment(segcore::SegmentId{42}));

  QTest::keyClick(canvas_, Qt::Key_Delete);
}

TEST_F(PolygonCanvasTest, KeyPressCtrlCCallsCopySegment)
{
  canvas_->SetAnnotationSet(&mock_);
  canvas_->setFocus();

  ON_CALL(mock_, GetSelectedSegmentId()).WillByDefault(testing::Return(segcore::SegmentId{5}));
  EXPECT_CALL(mock_, CopySegment(segcore::SegmentId{5}));

  QTest::keyClick(canvas_, Qt::Key_C, Qt::ControlModifier);
}

TEST_F(PolygonCanvasTest, KeyPressCtrlVCallsPasteSegment)
{
  canvas_->SetAnnotationSet(&mock_);
  canvas_->setFocus();

  EXPECT_CALL(mock_, PasteSegment()).WillOnce(testing::Return(segcore::kInvalidSegmentId));

  QTest::keyClick(canvas_, Qt::Key_V, Qt::ControlModifier);
}

TEST_F(PolygonCanvasTest, CanUndoDelegatesToMock)
{
  canvas_->SetAnnotationSet(&mock_);
  EXPECT_CALL(mock_, CanUndo()).WillOnce(testing::Return(true));
  EXPECT_TRUE(canvas_->CanUndo());
}

TEST_F(PolygonCanvasTest, CanRedoDelegatesToMock)
{
  canvas_->SetAnnotationSet(&mock_);
  EXPECT_CALL(mock_, CanRedo()).WillOnce(testing::Return(false));
  EXPECT_FALSE(canvas_->CanRedo());
}

namespace
{

QByteArray ReadAll(const QString& path)
{
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly)) return {};
  return f.readAll();
}

// Delivers a mouse move even if the cursor is already there (QTest::mouseMove drops such a
// move, which makes a test depend on where the previous test left the cursor)
void SendMove(QWidget* widget, const QPointF& pos, Qt::KeyboardModifiers modifiers = Qt::NoModifier,
              Qt::MouseButtons buttons = Qt::NoButton)
{
  QMouseEvent ev(QEvent::MouseMove, pos, widget->mapToGlobal(pos), Qt::NoButton, buttons,
                 modifiers);
  QApplication::sendEvent(widget, &ev);
}

}  // namespace

TEST_F(PolygonCanvasTest, ExportWithoutAnnotationSetFails)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  QString error;
  EXPECT_FALSE(canvas_->ExportAnnotations(dir.filePath("a.txt"), 0, &error));
  EXPECT_FALSE(error.isEmpty());
  EXPECT_FALSE(QFile::exists(dir.filePath("a.txt")));
}

TEST_F(PolygonCanvasTest, ExportWithoutImageFails)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  canvas_->SetAnnotationSet(&mock_);
  QString error;
  EXPECT_FALSE(canvas_->ExportAnnotations(dir.filePath("a.txt"), 0, &error));
  EXPECT_FALSE(error.isEmpty());
  EXPECT_FALSE(QFile::exists(dir.filePath("a.txt")));
}

TEST_F(PolygonCanvasTest, ExportWritesNormalizedFormatByteForByte)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = dir.filePath("a.txt");
  {
    QFile f(path);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write("stale content that is longer than the new label file ...............\n");
  }

  segcore::Segment seg;
  seg.class_id = 2;
  seg.points = {{10, 20}, {80, 20}, {80, 60}};
  std::vector<segcore::Segment> segments{seg};
  ON_CALL(mock_, GetSegments()).WillByDefault(testing::ReturnRef(segments));

  QPixmap pixmap(100, 80);
  pixmap.fill(Qt::black);
  canvas_->setPixmap(pixmap);
  canvas_->SetAnnotationSet(&mock_);

  QString error;
  ASSERT_TRUE(canvas_->ExportAnnotations(path, 0, &error)) << error.toStdString();
  EXPECT_EQ(ReadAll(path),
            QByteArray::fromStdString(segcore::SegmentsToNormalizedFormat(segments, 100, 80)));
  EXPECT_EQ(QDir(dir.path()).entryList(QDir::Files | QDir::Hidden), QStringList{"a.txt"});
}

TEST_F(PolygonCanvasTest, ExportFailureReportsError)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  QPixmap pixmap(100, 80);
  pixmap.fill(Qt::black);
  canvas_->setPixmap(pixmap);
  canvas_->SetAnnotationSet(&mock_);

  const QString path = dir.filePath("missing/a.txt");
  QString error;
  EXPECT_FALSE(canvas_->ExportAnnotations(path, 0, &error));
  EXPECT_TRUE(error.contains(path)) << error.toStdString();
}

int main(int argc, char** argv)
{
  QApplication app(argc, argv);
  testing::InitGoogleMock(&argc, argv);
  return RUN_ALL_TESTS();
}

class PolygonCanvasIsothermTest : public PolygonCanvasTest
{
 protected:
  void SetUp() override
  {
    PolygonCanvasTest::SetUp();
    canvas_->SetAnnotationSet(&mock_);
    QPixmap pixmap(20, 20);
    pixmap.fill(Qt::black);
    canvas_->setPixmap(pixmap);
    // The field is built in the background; tests need it now
    ASSERT_TRUE(canvas_->WaitForEdgeField());
  }
};

TEST_F(PolygonCanvasIsothermTest, ReadoutGoesToItsOwnSignalOncePerPixel)
{
  QSignalSpy readout(canvas_, &PolygonCanvas::CursorTemperatureChanged);
  QSignalSpy messages(canvas_, &PolygonCanvas::EdgeAssistMessage);
  canvas_->SetIsothermsVisible(true);
  const qsizetype messages_after_toggle = messages.count();

  SendMove(canvas_, QPointF(3, 4));
  ASSERT_GE(readout.count(), 1);
  const QString text = readout.last().at(0).toString();
  EXPECT_TRUE(text.startsWith("(3, 4)")) << text.toStdString();
  // No temperature file: the value is marked as an estimate
  EXPECT_TRUE(text.contains("~")) << text.toStdString();
  EXPECT_TRUE(text.contains("grey estimate")) << text.toStdString();

  const qsizetype count = readout.count();
  SendMove(canvas_, QPointF(3, 4));
  EXPECT_EQ(readout.count(), count);
  EXPECT_EQ(messages.count(), messages_after_toggle);
}

TEST_F(PolygonCanvasIsothermTest, HidingIsothermsClearsReadout)
{
  canvas_->SetIsothermsVisible(true);
  SendMove(canvas_, QPointF(7, 8));
  QSignalSpy readout(canvas_, &PolygonCanvas::CursorTemperatureChanged);
  canvas_->SetIsothermsVisible(false);
  ASSERT_EQ(readout.count(), 1);
  EXPECT_TRUE(readout.last().at(0).toString().isEmpty());

  // Showing them again restores the readout for the same pixel without a mouse move
  canvas_->SetIsothermsVisible(true);
  ASSERT_EQ(readout.count(), 2);
  EXPECT_TRUE(readout.last().at(0).toString().startsWith("(7, 8)"));
}

// Status bar line for the polygon under the cursor or the selected one.
class PolygonCanvasPolygonTemperatureTest : public testing::Test
{
 protected:
  void SetUp() override
  {
    ASSERT_TRUE(dir_.isValid());
    // 40 x 20: 20 degrees, with a warm 10 x 10 square at (5, 5) of 30 degrees
    QByteArray text = "40 20\n";
    for (int y = 0; y < 20; ++y)
      for (int x = 0; x < 40; ++x)
        text += (x >= 5 && x < 15 && y >= 5 && y < 15) ? "30 " : (x == 39 ? "20\n" : "20 ");
    QFile file(dir_.filePath("a.txt"));
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(text);
    file.close();

    canvas_.resize(200, 200);
    canvas_.show();
    QImage image(40, 20, QImage::Format_Grayscale8);
    image.fill(100);
    canvas_.setPixmap(QPixmap::fromImage(image), dir_.filePath("a.png"));
    warm_ = set_.AddSegment(0, {{5, 5}, {15, 5}, {15, 15}, {5, 15}});
    cold_ = set_.AddSegment(0, {{25, 5}, {35, 5}, {35, 15}, {25, 15}});
    set_.DeselectAll();
    canvas_.SetAnnotationSet(&set_);
  }

  // The last text after the pending repaint and update.
  std::string Text()
  {
    canvas_.repaint();
    QTest::qWait(150);
    return spy_.isEmpty() ? std::string() : spy_.last().at(0).toString().toStdString();
  }

  QTemporaryDir dir_;
  segcore::AnnotationSet set_;
  segcore::SegmentId warm_ = segcore::kInvalidSegmentId;
  segcore::SegmentId cold_ = segcore::kInvalidSegmentId;
  PolygonCanvas canvas_;
  QSignalSpy spy_{&canvas_, &PolygonCanvas::PolygonTemperatureChanged};
};

TEST_F(PolygonCanvasPolygonTemperatureTest, HoveredPolygonElseTheSelectedOne)
{
  EXPECT_EQ(Text(), "");
  set_.SelectSegment(cold_);
  // The background ring is scaled away on an image this small, so there is no delta-T
  EXPECT_EQ(Text(), "Polygon T mean 20.00 C (min 20.00, max 20.00, std 0.00)");
  EdgeAssistSettings settings;
  settings.scale_with_image = false;
  canvas_.SetEdgeAssistSettings(settings);
  EXPECT_EQ(Text(), "Polygon T mean 20.00 C (min 20.00, max 20.00, std 0.00), delta-T +0.00 C");
  SendMove(&canvas_, QPointF(10, 10));
  EXPECT_EQ(Text(), "Polygon T mean 30.00 C (min 30.00, max 30.00, std 0.00), delta-T +10.00 C");
  SendMove(&canvas_, QPointF(20, 2));  // outside: the selected polygon again
  EXPECT_TRUE(QString::fromStdString(Text()).startsWith("Polygon T mean 20.00 C")) << Text();
  set_.DeselectAll();
  EXPECT_EQ(Text(), "");

  SendMove(&canvas_, QPointF(10, 10));
  EXPECT_NE(Text(), "");
  QEvent leave(QEvent::Leave);
  QApplication::sendEvent(&canvas_, &leave);
  EXPECT_EQ(Text(), "");
}

TEST_F(PolygonCanvasPolygonTemperatureTest, FollowsEditsAndEmitsOnlyChanges)
{
  set_.SelectSegment(warm_);
  EXPECT_TRUE(QString::fromStdString(Text()).contains("mean 30.00"));
  const qsizetype emitted = spy_.count();
  Text();
  EXPECT_EQ(spy_.count(), emitted);

  // Twice as wide: half of the pixels are at 20 degrees
  set_.ReplacePoints({{warm_, {{5, 5}, {25, 5}, {25, 15}, {5, 15}}}});
  EXPECT_TRUE(
      QString::fromStdString(Text()).contains("mean 25.00 C (min 20.00, max 30.00, std 5.00)"))
      << Text();
  set_.Undo();
  set_.SelectSegment(warm_);
  EXPECT_TRUE(QString::fromStdString(Text()).contains("mean 30.00"));
}

// Grey levels of a photo are not temperatures.
TEST_F(PolygonCanvasPolygonTemperatureTest, NothingWithoutATemperatureFile)
{
  QImage image(40, 20, QImage::Format_Grayscale8);
  image.fill(100);
  canvas_.setPixmap(QPixmap::fromImage(image), dir_.filePath("other.png"));
  set_.SelectSegment(warm_);
  EXPECT_EQ(Text(), "");
}

class PolygonCanvasGradientSnapTest : public PolygonCanvasTest
{
 protected:
  void SetUp() override
  {
    PolygonCanvasTest::SetUp();
    canvas_->SetAnnotationSet(&mock_);
    // Vertical step edge between x = 19 and x = 20
    QImage image(40, 20, QImage::Format_Grayscale8);
    for (int y = 0; y < image.height(); ++y)
      for (int x = 0; x < image.width(); ++x) image.scanLine(y)[x] = x < 20 ? 0 : 255;
    canvas_->setPixmap(QPixmap::fromImage(image));
    EdgeAssistSettings settings;
    settings.scale_with_image = false;
    settings.snap_radius = 6.0;
    canvas_->SetEdgeAssistSettings(settings);
    ASSERT_TRUE(canvas_->WaitForEdgeField());
    canvas_->SetDrawingMode(0);
  }

  // Clicks at (15, 10) and returns the point passed to AddPoint
  segcore::Point2D ClickAndCapture(Qt::KeyboardModifiers modifiers)
  {
    segcore::Point2D added{-1, -1};
    EXPECT_CALL(mock_, AddPoint(testing::_, testing::_))
        .WillOnce(testing::SaveArg<1>(&added));
    QTest::mouseClick(canvas_, Qt::LeftButton, modifiers, QPoint(15, 10));
    testing::Mock::VerifyAndClearExpectations(&mock_);
    return added;
  }
};

TEST_F(PolygonCanvasGradientSnapTest, EnabledSnapMovesPointToEdge)
{
  canvas_->SetGradientSnapEnabled(true);
  const segcore::Point2D p = ClickAndCapture(Qt::NoModifier);
  // Snapped points lie on pixel centres (pixel-edge convention)
  EXPECT_GE(p.x, 19.5);
  EXPECT_LE(p.x, 20.5);
  EXPECT_EQ(p.y, 10.5);
}

TEST_F(PolygonCanvasGradientSnapTest, ShiftInvertsSnapForOneClick)
{
  canvas_->SetGradientSnapEnabled(true);
  EXPECT_EQ(ClickAndCapture(Qt::ShiftModifier).x, 15);

  canvas_->SetGradientSnapEnabled(false);
  EXPECT_EQ(ClickAndCapture(Qt::NoModifier).x, 15);
  const segcore::Point2D p = ClickAndCapture(Qt::ShiftModifier);
  EXPECT_GE(p.x, 19.5);
  EXPECT_LE(p.x, 20.5);
}

TEST_F(PolygonCanvasGradientSnapTest, ToggleReportsStateInStatus)
{
  QSignalSpy messages(canvas_, &PolygonCanvas::EdgeAssistMessage);
  canvas_->SetGradientSnapEnabled(true);
  canvas_->SetGradientSnapEnabled(false);
  QStringList texts;
  for (const auto& args : messages) texts << args.at(0).toString();
  EXPECT_TRUE(texts.filter("thermal edge: on").size() == 1) << texts.join('|').toStdString();
  EXPECT_TRUE(texts.filter("thermal edge: off").size() == 1) << texts.join('|').toStdString();
}

TEST_F(PolygonCanvasGradientSnapTest, LivewireCloseCommitsInOneStep)
{
  canvas_->SetLiveWireEnabled(true);
  segcore::Segment ip;
  ip.id = 1;
  ip.points = {{5, 5}, {35, 5}, {35, 15}};
  ON_CALL(mock_, GetInProgress()).WillByDefault(testing::Return(&ip));

  // The closing edge is traced and committed with the polygon, not applied separately
  EXPECT_CALL(mock_, ReplacePoints(testing::_)).Times(0);
  EXPECT_CALL(mock_, CommitSegment(testing::_)).Times(0);
  EXPECT_CALL(mock_, CommitSegmentWithPoints(segcore::SegmentId{1}, testing::_))
      .WillOnce(testing::Return(true));
  canvas_->FinishCurrentPolygon();
}

TEST_F(PolygonCanvasTest, ApplyFitProposalSkipsUnchangedPolygons)
{
  canvas_->SetAnnotationSet(&mock_);
  PolygonCanvas::FitProposal proposal;
  proposal.ids = {1, 2};
  proposal.before = {{{0, 0}, {10, 0}, {10, 10}}, {{20, 20}, {30, 20}, {30, 30}}};
  proposal.after = {proposal.before[0], {{21, 20}, {30, 20}, {30, 30}}};

  std::vector<segcore::PointsUpdate> applied;
  EXPECT_CALL(mock_, ReplacePoints(testing::_)).WillOnce(testing::SaveArg<0>(&applied));
  EXPECT_EQ(canvas_->ApplyFitProposal(proposal), 1);
  ASSERT_EQ(applied.size(), 1u);
  EXPECT_EQ(applied[0].id, segcore::SegmentId{2});

  // Nothing changed: no undo step, no change signal
  proposal.after = proposal.before;
  QSignalSpy changed(canvas_, &PolygonCanvas::PolygonsChanged);
  EXPECT_CALL(mock_, ReplacePoints(testing::_)).Times(0);
  EXPECT_EQ(canvas_->ApplyFitProposal(proposal), 0);
  EXPECT_EQ(changed.count(), 0);
}

class PolygonCanvasVertexMoveTest : public PolygonCanvasTest
{
 protected:
  void SetUp() override
  {
    PolygonCanvasTest::SetUp();
    canvas_->SetAnnotationSet(&mock_);
    seg_.id = 1;
    seg_.points = {{10, 10}, {100, 10}, {100, 100}};
    ON_CALL(mock_, GetSelectedSegmentId()).WillByDefault(testing::Return(segcore::SegmentId{1}));
    ON_CALL(mock_, GetSegment(segcore::SegmentId{1})).WillByDefault(testing::Return(&seg_));
  }
  segcore::Segment seg_;
};

TEST_F(PolygonCanvasVertexMoveTest, ShiftReleasedFirstDoesNotInsertExtraVertex)
{
  EXPECT_CALL(mock_, MovePoint(segcore::SegmentId{1}, 0, segcore::Point2D{15, 12}));
  EXPECT_CALL(mock_, InsertPoint(testing::_, testing::_, testing::_)).Times(0);
  QTest::mousePress(canvas_, Qt::LeftButton, Qt::ControlModifier | Qt::ShiftModifier,
                    QPoint(15, 12));
  QTest::mouseRelease(canvas_, Qt::LeftButton, Qt::ControlModifier, QPoint(15, 12));
}

TEST_F(PolygonCanvasVertexMoveTest, FarClickDoesNotMoveAVertex)
{
  EXPECT_CALL(mock_, MovePoint(testing::_, testing::_, testing::_)).Times(0);
  QTest::mouseClick(canvas_, Qt::LeftButton, Qt::ControlModifier | Qt::ShiftModifier,
                    QPoint(55, 160));
}

TEST_F(PolygonCanvasGradientSnapTest, LivewireClosingPreviewMatchesCommit)
{
  canvas_->SetLiveWireEnabled(true);
  segcore::Segment ip;
  ip.id = 1;
  ip.points = {{5, 5}, {35, 5}, {35, 15}};
  ON_CALL(mock_, GetInProgress()).WillByDefault(testing::Return(&ip));

  // The first move is computed at once; only later moves are throttled
  SendMove(canvas_, QPointF(12, 16));
  const QVector<QPointF>& preview = canvas_->LiveWirePreview();
  ASSERT_GE(preview.size(), 2);
  EXPECT_EQ(preview.front(), QPoint(35, 15));
  EXPECT_EQ(preview.back(), QPoint(12, 16));

  // The closing edge runs from the last vertex to the first, not through the cursor
  const QVector<QPointF> closing = canvas_->LiveWireClosingPreview();
  ASSERT_GE(closing.size(), 2);
  EXPECT_EQ(closing.front(), QPoint(35, 15));
  EXPECT_EQ(closing.back(), QPoint(5, 5));
  EXPECT_FALSE(closing.contains(QPoint(12, 16)));

  // Enter commits exactly the previewed closing edge (without its end points, which are
  // already vertices)
  std::vector<segcore::Point2D> committed;
  EXPECT_CALL(mock_, CommitSegmentWithPoints(segcore::SegmentId{1}, testing::_))
      .WillOnce(testing::DoAll(testing::SaveArg<1>(&committed), testing::Return(true)));
  QTest::keyClick(canvas_, Qt::Key_Return);
  std::vector<segcore::Point2D> expected = ip.points;
  for (qsizetype i = 1; i + 1 < closing.size(); ++i)
    expected.push_back({closing[i].x(), closing[i].y()});
  EXPECT_EQ(committed, expected);
}

TEST_F(PolygonCanvasGradientSnapTest, LivewirePreviewWithTwoPointsEndsAtCursor)
{
  canvas_->SetLiveWireEnabled(true);
  segcore::Segment ip;
  ip.id = 1;
  ip.points = {{5, 5}, {35, 5}};
  ON_CALL(mock_, GetInProgress()).WillByDefault(testing::Return(&ip));

  SendMove(canvas_, QPointF(13, 17));
  const QVector<QPointF>& preview = canvas_->LiveWirePreview();
  ASSERT_GE(preview.size(), 2);
  EXPECT_EQ(preview.front(), QPoint(35, 5));
  EXPECT_EQ(preview.back(), QPoint(13, 17));
  EXPECT_TRUE(canvas_->LiveWireClosingPreview().isEmpty());
}

class PolygonCanvasLiveWireThrottleTest : public PolygonCanvasGradientSnapTest
{
 protected:
  void SetUp() override
  {
    PolygonCanvasGradientSnapTest::SetUp();
    canvas_->SetLiveWireEnabled(true);
    ip_.id = 1;
    ip_.points = {{5, 5}, {35, 5}, {35, 15}};
    ON_CALL(mock_, GetInProgress()).WillByDefault(testing::Return(&ip_));
  }

  // Sends the move directly: QTest::mouseMove runs the event loop, which could fire the
  // throttle timer depending on wall time
  void Move(const QPoint& pos)
  {
    QMouseEvent ev(QEvent::MouseMove, QPointF(pos), canvas_->mapToGlobal(QPointF(pos)),
                   Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(canvas_, &ev);
  }

  segcore::Segment ip_;
};

TEST_F(PolygonCanvasLiveWireThrottleTest, MoveWithinIntervalWaitsForTimer)
{
  Move(QPoint(12, 16));
  ASSERT_FALSE(canvas_->LiveWirePreview().isEmpty());
  EXPECT_EQ(canvas_->LiveWirePreview().back(), QPoint(12, 16));

  // The timer started by the first move has not fired: the preview keeps the old cursor
  Move(QPoint(14, 17));
  ASSERT_FALSE(canvas_->LiveWirePreview().isEmpty());
  EXPECT_EQ(canvas_->LiveWirePreview().back(), QPoint(12, 16));

  canvas_->FlushLiveWirePreviewForTest();
  ASSERT_FALSE(canvas_->LiveWirePreview().isEmpty());
  EXPECT_EQ(canvas_->LiveWirePreview().front(), QPoint(35, 15));
  EXPECT_EQ(canvas_->LiveWirePreview().back(), QPoint(14, 17));
}

TEST_F(PolygonCanvasLiveWireThrottleTest, UndoDropsStalePendingPreview)
{
  Move(QPoint(12, 16));
  ASSERT_FALSE(canvas_->LiveWirePreview().isEmpty());
  ASSERT_FALSE(canvas_->LiveWireClosingPreview().isEmpty());

  // Undo removes the last vertex while the timer runs: paths from the removed vertex go
  ON_CALL(mock_, CanUndo()).WillByDefault(testing::Return(true));
  EXPECT_CALL(mock_, Undo()).WillOnce([this]() { ip_.points.pop_back(); });
  canvas_->Undo();
  EXPECT_TRUE(canvas_->LiveWirePreview().isEmpty());
  EXPECT_TRUE(canvas_->LiveWireClosingPreview().isEmpty());

  // Undo uses the global keyboard modifiers (Ctrl hides the preview); a move without
  // modifiers makes the rest independent of them
  Move(QPoint(12, 16));
  canvas_->FlushLiveWirePreviewForTest();
  ASSERT_FALSE(canvas_->LiveWirePreview().isEmpty());
  EXPECT_EQ(canvas_->LiveWirePreview().front(), QPoint(35, 5));
  EXPECT_EQ(canvas_->LiveWirePreview().back(), QPoint(12, 16));
  EXPECT_TRUE(canvas_->LiveWireClosingPreview().isEmpty());
}

TEST_F(PolygonCanvasLiveWireThrottleTest, ClickAppendsTracedPathWithoutDuplicates)
{
  // From a vertex on the step edge the path follows the edge before leaving it, so it has
  // points between its ends
  ip_.points = {{5, 5}, {35, 5}, {20, 2}};
  const QPoint target(12, 15);
  Move(target);
  const QVector<QPointF> path = canvas_->LiveWirePreview();
  ASSERT_GT(path.size(), 2);
  ASSERT_EQ(path.front(), QPoint(20, 2));
  ASSERT_EQ(path.back(), target);

  std::vector<segcore::PointsUpdate> applied;
  EXPECT_CALL(mock_, AddPoint(testing::_, testing::_)).Times(0);
  EXPECT_CALL(mock_, ReplacePoints(testing::_)).WillOnce(testing::SaveArg<0>(&applied));
  QTest::mouseClick(canvas_, Qt::LeftButton, Qt::NoModifier, target);

  // The last vertex (path start) is not repeated and the clicked point is added once, at the end
  std::vector<segcore::Point2D> expected = ip_.points;
  for (qsizetype i = 1; i + 1 < path.size(); ++i)
    expected.push_back({path[i].x(), path[i].y()});
  expected.push_back({target.x(), target.y()});
  ASSERT_EQ(applied.size(), 1u);
  EXPECT_EQ(applied[0].id, segcore::SegmentId{1});
  EXPECT_EQ(applied[0].points, expected);
}

TEST_F(PolygonCanvasLiveWireThrottleTest, NewAnnotationSetDropsPreview)
{
  Move(QPoint(12, 16));
  Move(QPoint(14, 17));  // pending until the timer fires
  ASSERT_FALSE(canvas_->LiveWirePreview().isEmpty());

  testing::NiceMock<MockAnnotationSet> other;
  segcore::Segment other_ip;
  other_ip.id = 2;
  other_ip.points = {{2, 2}, {30, 2}, {30, 12}};
  ON_CALL(other, GetSegments()).WillByDefault(testing::ReturnRef(empty_segments_));
  ON_CALL(other, GetInProgress()).WillByDefault(testing::Return(&other_ip));
  canvas_->SetAnnotationSet(&other);
  EXPECT_TRUE(canvas_->LiveWirePreview().isEmpty());
  EXPECT_TRUE(canvas_->LiveWireClosingPreview().isEmpty());

  // The pending move of the previous set is not applied to the new set's polygon
  canvas_->FlushLiveWirePreviewForTest();
  EXPECT_TRUE(canvas_->LiveWirePreview().isEmpty());
  EXPECT_TRUE(canvas_->LiveWireClosingPreview().isEmpty());
  canvas_->SetAnnotationSet(nullptr);
}

TEST_F(PolygonCanvasGradientSnapTest, LivewireToggleReportsStateInStatus)
{
  QSignalSpy messages(canvas_, &PolygonCanvas::EdgeAssistMessage);
  canvas_->SetLiveWireEnabled(true);
  canvas_->SetLiveWireEnabled(false);
  QStringList texts;
  for (const auto& args : messages)
    texts << args.at(0).toString();
  // One message per toggle: the field source is part of the "on" message, not a second one
  ASSERT_EQ(texts.size(), 2) << texts.join('|').toStdString();
  EXPECT_TRUE(texts[0].startsWith("Livewire edges: on (source: grey levels"))
      << texts[0].toStdString();
  EXPECT_EQ(texts[1], "Livewire edges: off");
}

TEST_F(PolygonCanvasTest, ApplyFitProposalRejectsMismatchedSizes)
{
  canvas_->SetAnnotationSet(&mock_);
  PolygonCanvas::FitProposal proposal;
  proposal.ids = {1, 2};
  proposal.before = {{{0, 0}, {10, 0}, {10, 10}}, {{20, 20}, {30, 20}, {30, 30}}};
  proposal.after = {{{1, 0}, {10, 0}, {10, 10}}};

  QSignalSpy changed(canvas_, &PolygonCanvas::PolygonsChanged);
  EXPECT_CALL(mock_, ReplacePoints(testing::_)).Times(0);
  EXPECT_EQ(canvas_->ApplyFitProposal(proposal), 0);
  EXPECT_EQ(changed.count(), 0);
}

class PolygonCanvasVertexMoveUndoTest : public PolygonCanvasTest
{
 protected:
  void SetUp() override
  {
    PolygonCanvasTest::SetUp();
    canvas_->SetAnnotationSet(&set_);
  }

  void CtrlShiftClick(const QPoint& pos)
  {
    QTest::mouseClick(canvas_, Qt::LeftButton, Qt::ControlModifier | Qt::ShiftModifier, pos);
  }

  segcore::AnnotationSet set_;
  const std::vector<segcore::Point2D> points_{{10, 10}, {100, 10}, {100, 100}};
};

TEST_F(PolygonCanvasVertexMoveUndoTest, MovesVertexOfSelectedPolygon)
{
  const segcore::SegmentId id = set_.AddSegment(0, points_);
  set_.SelectSegment(id);

  CtrlShiftClick(QPoint(15, 12));
  const segcore::Segment* seg = set_.GetSegment(id);
  ASSERT_NE(seg, nullptr);
  ASSERT_EQ(seg->points.size(), 3u);
  EXPECT_EQ(seg->points[0], (segcore::Point2D{15, 12}));

  set_.Undo();
  EXPECT_EQ(set_.GetSegment(id)->points, points_);
}

TEST_F(PolygonCanvasVertexMoveUndoTest, MovesVertexOfPolygonBeingDrawn)
{
  const segcore::SegmentId id = set_.BeginSegment(0);
  for (const auto& p : points_)
    set_.AddPoint(id, p);

  CtrlShiftClick(QPoint(97, 104));
  const segcore::Segment* ip = set_.GetInProgress();
  ASSERT_NE(ip, nullptr);
  ASSERT_EQ(ip->points.size(), 3u);
  EXPECT_EQ(ip->points[2], (segcore::Point2D{97, 104}));

  set_.Undo();
  ASSERT_NE(set_.GetInProgress(), nullptr);
  EXPECT_EQ(set_.GetInProgress()->points, points_);
}

class PolygonCanvasRingTest : public PolygonCanvasTest
{
 protected:
  void SetUp() override
  {
    PolygonCanvasTest::SetUp();
    canvas_->SetAnnotationSet(&mock_);
    canvas_->SetClassColors({Qt::blue});
    ip_.id = 1;
    ip_.class_id = 0;
    ip_.points = {{50, 50}, {150, 50}, {150, 150}};
    ON_CALL(mock_, GetInProgress()).WillByDefault(testing::Return(&ip_));
    // Events are sent directly: no event loop, so no enter or leave changes underMouse()
    QMouseEvent move(QEvent::MouseMove, QPointF(50, 50), canvas_->mapToGlobal(QPointF(50, 50)),
                     Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(canvas_, &move);
  }

  void SendCtrl(QEvent::Type type)
  {
    QKeyEvent ev(type, Qt::Key_Control,
                 type == QEvent::KeyPress ? Qt::ControlModifier : Qt::NoModifier);
    QApplication::sendEvent(canvas_, &ev);
  }

  // The Ctrl delete ring is the only red in the picture (the polygon is blue)
  bool ShowsRing() const
  {
    const QImage image = canvas_->grab().toImage().convertToFormat(QImage::Format_RGB32);
    for (int y = 0; y < image.height(); ++y)
      for (int x = 0; x < image.width(); ++x)
        if (image.pixel(x, y) == qRgb(255, 0, 0))
          return true;
    return false;
  }

  segcore::Segment ip_;
};

TEST_F(PolygonCanvasRingTest, CtrlShowsRingUnderMouse)
{
  canvas_->setAttribute(Qt::WA_UnderMouse, true);
  SendCtrl(QEvent::KeyPress);
  EXPECT_TRUE(ShowsRing());
  SendCtrl(QEvent::KeyRelease);
  EXPECT_FALSE(ShowsRing());
}

TEST_F(PolygonCanvasRingTest, CtrlShowsNoRingOutsideCanvas)
{
  // The cursor left the canvas: its last position must not get a ring
  canvas_->setAttribute(Qt::WA_UnderMouse, false);
  SendCtrl(QEvent::KeyPress);
  EXPECT_FALSE(ShowsRing());
}

// ---------------------------------------------------------------------------
// Zoom, pan and display options
// ---------------------------------------------------------------------------

namespace {

QPixmap GrayPixmap(int width, int height)
{
  QPixmap pm(width, height);
  pm.fill(Qt::gray);
  return pm;
}

void SendWheel(QWidget* widget, const QPoint& pos, int angle_delta, Qt::KeyboardModifiers mods)
{
  QWheelEvent ev(QPointF(pos), QPointF(widget->mapToGlobal(pos)), QPoint(),
                 QPoint(0, angle_delta), Qt::NoButton, mods, Qt::NoScrollPhase, false);
  QApplication::sendEvent(widget, &ev);
}

// Left click at an exact widget position (QTest maps QPoint(0, 0) to the widget centre).
void ClickAt(QWidget* widget, const QPointF& pos)
{
  const QPointF global = QPointF(widget->mapToGlobal(QPoint(0, 0))) + pos;
  QMouseEvent press(QEvent::MouseButtonPress, pos, global, Qt::LeftButton, Qt::LeftButton,
                    Qt::NoModifier);
  QApplication::sendEvent(widget, &press);
  QMouseEvent release(QEvent::MouseButtonRelease, pos, global, Qt::LeftButton, Qt::NoButton,
                      Qt::NoModifier);
  QApplication::sendEvent(widget, &release);
}

}  // namespace

TEST_F(PolygonCanvasTest, ClickAtNonIntegerZoomMapsToImagePoint)
{
  canvas_->setPixmap(GrayPixmap(100, 100));
  canvas_->SetAnnotationSet(&mock_);
  canvas_->SetDrawingMode(0);
  canvas_->SetZoom(2.5);
  EXPECT_EQ(canvas_->size(), QSize(250, 250));

  EXPECT_CALL(mock_, BeginSegment(0)).WillOnce(testing::Return(segcore::SegmentId{1}));
  EXPECT_CALL(mock_, AddPoint(segcore::SegmentId{1}, segcore::Point2D{10, 20}));

  QTest::mouseClick(canvas_, Qt::LeftButton, Qt::NoModifier, QPoint(25, 50));
}

TEST_F(PolygonCanvasTest, DragBackToStartDoesNotDriftAtNonIntegerZoom)
{
  canvas_->setPixmap(GrayPixmap(100, 100));
  canvas_->SetAnnotationSet(&mock_);

  segcore::Segment ip;
  ip.id = 1;
  ip.points = {{13, 27}, {50, 20}, {30, 50}};
  ON_CALL(mock_, GetInProgress()).WillByDefault(testing::Return(&ip));

  for (double scale : {1.25, 1.5625, 3.3, 7.45})
  {
    canvas_->SetZoom(scale);
    const QPointF view = canvas_->GetViewTransform().ImageToView(QPoint(13, 27));
    const QPoint press(qRound(view.x()), qRound(view.y()));
    EXPECT_CALL(mock_, MovePoint(segcore::SegmentId{1}, 0, segcore::Point2D{13, 27}));
    QTest::mousePress(canvas_, Qt::LeftButton, Qt::NoModifier, press);
    QTest::mouseMove(canvas_, press + QPoint(10, 10));
    QTest::mouseMove(canvas_, press);
    QTest::mouseRelease(canvas_, Qt::LeftButton, Qt::NoModifier, press);
    testing::Mock::VerifyAndClearExpectations(&mock_);
  }
}

TEST_F(PolygonCanvasTest, ZoomIsClampedAndEmitsSignal)
{
  canvas_->setPixmap(GrayPixmap(10, 10));
  QSignalSpy spy(canvas_, &PolygonCanvas::ZoomChanged);
  canvas_->SetZoom(1000.0);
  EXPECT_DOUBLE_EQ(canvas_->GetZoom(), ViewTransform::MAX_SCALE);
  EXPECT_EQ(canvas_->size(), QSize(320, 320));
  canvas_->SetZoom(1000.0);  // unchanged: no second signal
  canvas_->SetZoom(0.0);
  EXPECT_DOUBLE_EQ(canvas_->GetZoom(), ViewTransform::MIN_SCALE);
  EXPECT_EQ(canvas_->size(), QSize(1, 1));
  EXPECT_EQ(spy.count(), 2);
}

TEST_F(PolygonCanvasTest, ZoomActionsUseSmoothStep)
{
  canvas_->setPixmap(GrayPixmap(100, 100));
  canvas_->Increase();
  EXPECT_DOUBLE_EQ(canvas_->GetZoom(), 1.25);
  canvas_->Decrease();
  canvas_->Decrease();
  EXPECT_DOUBLE_EQ(canvas_->GetZoom(), 0.8);
  canvas_->ResetZoom();
  EXPECT_DOUBLE_EQ(canvas_->GetZoom(), 1.0);
}

TEST_F(PolygonCanvasTest, NewImageKeepsZoomAndResizesCanvas)
{
  canvas_->setPixmap(GrayPixmap(100, 100));
  canvas_->SetZoom(2.0);
  canvas_->setPixmap(GrayPixmap(30, 40));
  EXPECT_EQ(canvas_->size(), QSize(60, 80));
}

TEST_F(PolygonCanvasTest, WheelWithoutCtrlDoesNotZoom)
{
  canvas_->setPixmap(GrayPixmap(100, 100));
  SendWheel(canvas_, QPoint(50, 50), 120, Qt::NoModifier);
  EXPECT_DOUBLE_EQ(canvas_->GetZoom(), 1.0);
  SendWheel(canvas_, QPoint(50, 50), 120, Qt::ControlModifier);
  EXPECT_DOUBLE_EQ(canvas_->GetZoom(), 1.25);
}

TEST_F(PolygonCanvasTest, HiddenPolygonsAreNotDrawnOrSelectable)
{
  std::vector<segcore::Segment> segments(1);
  segments[0].id = 3;
  segments[0].class_id = 1;
  segments[0].points = {{10, 10}, {60, 10}, {60, 60}, {10, 60}};
  ON_CALL(mock_, GetSegments()).WillByDefault(testing::ReturnRef(segments));
  ON_CALL(mock_, GetSegment(segcore::SegmentId{3})).WillByDefault(testing::Return(&segments[0]));
  canvas_->SetAnnotationSet(&mock_);

  canvas_->SetPolygonsHidden(true);
  EXPECT_FALSE(canvas_->IsSegmentVisible(segments[0]));
  EXPECT_CALL(mock_, SelectSegment(testing::_)).Times(0);
  canvas_->SelectPolygon(QPoint(30, 30));
  testing::Mock::VerifyAndClearExpectations(&mock_);

  canvas_->SetPolygonsHidden(false);
  EXPECT_CALL(mock_, SelectSegment(segcore::SegmentId{3}));
  canvas_->SelectPolygon(QPoint(30, 30));
}

TEST_F(PolygonCanvasTest, CurrentClassOnlyFiltersByLastChosenClass)
{
  segcore::Segment a;
  a.class_id = 0;
  segcore::Segment b;
  b.class_id = 1;

  canvas_->SetCurrentClassOnly(true);
  EXPECT_TRUE(canvas_->IsSegmentVisible(a));  // no class chosen yet: everything visible
  canvas_->StartNewPolygon(1, Qt::blue);
  EXPECT_FALSE(canvas_->IsSegmentVisible(a));
  EXPECT_TRUE(canvas_->IsSegmentVisible(b));
  canvas_->SetCurrentClassOnly(false);
  EXPECT_TRUE(canvas_->IsSegmentVisible(a));
}

TEST_F(PolygonCanvasTest, HidingSelectedPolygonDeselectsIt)
{
  segcore::Segment seg;
  seg.id = 4;
  seg.class_id = 0;
  ON_CALL(mock_, GetSelectedSegmentId()).WillByDefault(testing::Return(segcore::SegmentId{4}));
  ON_CALL(mock_, GetSegment(segcore::SegmentId{4})).WillByDefault(testing::Return(&seg));
  canvas_->SetAnnotationSet(&mock_);

  EXPECT_CALL(mock_, DeselectAll());
  canvas_->SetPolygonsHidden(true);
}

class PolygonCanvasScrollTest : public testing::Test
{
 protected:
  void SetUp() override
  {
    // Same structure as in mainwindow.ui: resizable scroll area, layout, canvas
    area_ = new QScrollArea();
    area_->setWidgetResizable(true);
    auto* contents = new QWidget();
    auto* layout = new QVBoxLayout(contents);
    canvas_ = new PolygonCanvas(contents);
    layout->addWidget(canvas_);
    area_->setWidget(contents);
    area_->resize(200, 200);
    area_->show();
    canvas_->setPixmap(GrayPixmap(200, 200));
    QApplication::processEvents();
  }

  void TearDown() override { delete area_; }

  QScrollArea* area_;
  PolygonCanvas* canvas_;
};

TEST_F(PolygonCanvasScrollTest, CtrlWheelKeepsImagePointUnderCursor)
{
  canvas_->SetZoom(2.0);
  area_->horizontalScrollBar()->setValue(100);
  area_->verticalScrollBar()->setValue(120);

  const QPoint cursor(250, 260);  // canvas coordinates, image point (125, 130)
  const QPoint before = canvas_->mapTo(area_->viewport(), cursor);
  SendWheel(canvas_, cursor, 120, Qt::ControlModifier);

  ASSERT_DOUBLE_EQ(canvas_->GetZoom(), 2.5);
  const QPointF moved = canvas_->GetViewTransform().ImageToView(QPointF(125.0, 130.0));
  const QPoint after = canvas_->mapTo(area_->viewport(), moved.toPoint());
  EXPECT_LE((after - before).manhattanLength(), 2)
      << "before " << before.x() << "," << before.y() << " after " << after.x() << ","
      << after.y();
}

TEST_F(PolygonCanvasScrollTest, FitToWindowShowsWholeImage)
{
  canvas_->SetZoom(8.0);
  canvas_->FitToWindow();
  EXPECT_LT(canvas_->GetZoom(), 1.0);
  QApplication::processEvents();
  const QSize viewport = area_->viewport()->size();
  EXPECT_LE(canvas_->width(), viewport.width());
  EXPECT_LE(canvas_->height(), viewport.height());
  EXPECT_EQ(area_->horizontalScrollBar()->value(), 0);
  EXPECT_EQ(area_->verticalScrollBar()->value(), 0);
}

TEST_F(PolygonCanvasScrollTest, SpaceDragPansWithoutEditing)
{
  testing::NiceMock<MockAnnotationSet> mock;
  std::vector<segcore::Segment> none;
  ON_CALL(mock, GetSegments()).WillByDefault(testing::ReturnRef(none));
  canvas_->SetAnnotationSet(&mock);
  canvas_->SetDrawingMode(0);
  canvas_->SetZoom(4.0);
  area_->horizontalScrollBar()->setValue(300);
  area_->verticalScrollBar()->setValue(300);

  EXPECT_CALL(mock, BeginSegment(testing::_)).Times(0);
  EXPECT_CALL(mock, AddPoint(testing::_, testing::_)).Times(0);

  QTest::keyPress(canvas_, Qt::Key_Space);
  QTest::mousePress(canvas_, Qt::LeftButton, Qt::NoModifier, QPoint(400, 400));
  QTest::mouseMove(canvas_, QPoint(380, 370));
  EXPECT_EQ(area_->horizontalScrollBar()->value(), 320);
  EXPECT_EQ(area_->verticalScrollBar()->value(), 330);
  QTest::mouseRelease(canvas_, Qt::LeftButton, Qt::NoModifier, QPoint(400, 400));
  QTest::keyRelease(canvas_, Qt::Key_Space);
}

TEST_F(PolygonCanvasScrollTest, MiddleDragPans)
{
  canvas_->SetZoom(4.0);
  area_->horizontalScrollBar()->setValue(300);
  QTest::mousePress(canvas_, Qt::MiddleButton, Qt::NoModifier, QPoint(400, 400));
  QTest::mouseMove(canvas_, QPoint(450, 400));
  EXPECT_EQ(area_->horizontalScrollBar()->value(), 250);
  QTest::mouseRelease(canvas_, Qt::MiddleButton, Qt::NoModifier, QPoint(450, 400));
}

// ---------------------------------------------------------------------------
// Continuous image coordinates
// ---------------------------------------------------------------------------

TEST_F(PolygonCanvasTest, ClickAtZoomAboveOneGivesSubPixelPosition)
{
  canvas_->setPixmap(GrayPixmap(100, 100));
  canvas_->SetAnnotationSet(&mock_);
  canvas_->SetDrawingMode(0);
  canvas_->SetZoom(4.0);

  EXPECT_CALL(mock_, BeginSegment(0)).WillOnce(testing::Return(segcore::SegmentId{1}));
  EXPECT_CALL(mock_, AddPoint(segcore::SegmentId{1}, segcore::Point2D{10.25, 20.75}));

  QTest::mouseClick(canvas_, Qt::LeftButton, Qt::NoModifier, QPoint(41, 83));
}

TEST_F(PolygonCanvasTest, ClickOnLastScreenPixelReachesRightAndBottomEdge)
{
  // Pixel-edge convention: the image spans [0, w] x [0, h]. The last screen pixel column/row
  // (centre within half a screen pixel of the border) maps to the edge itself (x = w), which
  // exports as 1.0; the one before it keeps its exact sub-pixel position.
  canvas_->setPixmap(GrayPixmap(100, 50));
  canvas_->SetAnnotationSet(&mock_);
  canvas_->SetDrawingMode(0);
  canvas_->SetZoom(2.0);
  ASSERT_EQ(canvas_->size(), QSize(200, 100));

  EXPECT_CALL(mock_, BeginSegment(0)).WillOnce(testing::Return(segcore::SegmentId{1}));
  EXPECT_CALL(mock_, AddPoint(segcore::SegmentId{1}, segcore::Point2D{100, 50}));
  QTest::mouseClick(canvas_, Qt::LeftButton, Qt::NoModifier, QPoint(199, 99));
  testing::Mock::VerifyAndClearExpectations(&mock_);

  segcore::Segment ip;
  ip.id = 1;
  ip.points = {{10, 10}};  // far from the clicks: a click on a vertex would not add a point
  ON_CALL(mock_, GetInProgress()).WillByDefault(testing::Return(&ip));
  EXPECT_CALL(mock_, AddPoint(segcore::SegmentId{1}, segcore::Point2D{99, 49}));
  QTest::mouseClick(canvas_, Qt::LeftButton, Qt::NoModifier, QPoint(198, 98));
}

TEST_F(PolygonCanvasTest, ClickOnLastScreenPixelAtFractionalViewSize)
{
  // 100 px at zoom 2.5 -> 250 view px; at zoom 1.25 an 81 px image is 101.25 view px wide and the
  // border lies inside screen pixel 101.
  canvas_->setPixmap(GrayPixmap(81, 81));
  canvas_->SetAnnotationSet(&mock_);
  canvas_->SetDrawingMode(0);
  canvas_->SetZoom(1.25);

  EXPECT_CALL(mock_, BeginSegment(0)).WillOnce(testing::Return(segcore::SegmentId{1}));
  EXPECT_CALL(mock_, AddPoint(segcore::SegmentId{1}, segcore::Point2D{81, 80}));
  QTest::mouseClick(canvas_, Qt::LeftButton, Qt::NoModifier, QPoint(101, 100));
}

TEST_F(PolygonCanvasTest, ClickOnFirstScreenPixelIsLeftAndTopEdge)
{
  canvas_->setPixmap(GrayPixmap(100, 50));
  canvas_->SetAnnotationSet(&mock_);
  canvas_->SetDrawingMode(0);
  canvas_->SetZoom(2.0);

  EXPECT_CALL(mock_, BeginSegment(0)).WillOnce(testing::Return(segcore::SegmentId{1}));
  EXPECT_CALL(mock_, AddPoint(segcore::SegmentId{1}, segcore::Point2D{0, 0}));
  // QTest::mouseClick treats QPoint(0, 0) as "centre of the widget": send the events directly
  ClickAt(canvas_, QPointF(0.0, 0.0));
  testing::Mock::VerifyAndClearExpectations(&mock_);

  segcore::Segment ip;
  ip.id = 1;
  ip.points = {{50, 25}};
  ON_CALL(mock_, GetInProgress()).WillByDefault(testing::Return(&ip));
  EXPECT_CALL(mock_, AddPoint(segcore::SegmentId{1}, segcore::Point2D{0.5, 0}));
  QTest::mouseClick(canvas_, Qt::LeftButton, Qt::NoModifier, QPoint(1, 0));
}

TEST_F(PolygonCanvasTest, DragAtZoomAboveOneMovesToSubPixelPosition)
{
  canvas_->setPixmap(GrayPixmap(100, 100));
  canvas_->SetAnnotationSet(&mock_);
  canvas_->SetZoom(4.0);

  segcore::Segment ip;
  ip.id = 1;
  ip.points = {{10.5, 20.25}, {50, 20}, {30, 50}};
  ON_CALL(mock_, GetInProgress()).WillByDefault(testing::Return(&ip));
  EXPECT_CALL(mock_, MovePoint(segcore::SegmentId{1}, 0, segcore::Point2D{12.75, 21.5}));

  QTest::mousePress(canvas_, Qt::LeftButton, Qt::NoModifier, QPoint(42, 81));
  QTest::mouseMove(canvas_, QPoint(51, 86));
  QTest::mouseRelease(canvas_, Qt::LeftButton, Qt::NoModifier, QPoint(51, 86));
}

TEST_F(PolygonCanvasTest, DragBackToStartKeepsSubPixelVertexExactly)
{
  canvas_->setPixmap(GrayPixmap(100, 100));
  canvas_->SetAnnotationSet(&mock_);

  segcore::Segment ip;
  ip.id = 1;
  ip.points = {{13.37, 27.81}, {50, 20}, {30, 50}};
  ON_CALL(mock_, GetInProgress()).WillByDefault(testing::Return(&ip));

  for (double scale : {1.0, 1.25, 3.3, 7.45})
  {
    canvas_->SetZoom(scale);
    const QPointF view = canvas_->GetViewTransform().ImageToView(QPointF(13.37, 27.81));
    const QPoint press(qRound(view.x()), qRound(view.y()));
    EXPECT_CALL(mock_, MovePoint(segcore::SegmentId{1}, 0, segcore::Point2D{13.37, 27.81}));
    QTest::mousePress(canvas_, Qt::LeftButton, Qt::NoModifier, press);
    QTest::mouseMove(canvas_, press + QPoint(10, 10));
    QTest::mouseMove(canvas_, press);
    QTest::mouseRelease(canvas_, Qt::LeftButton, Qt::NoModifier, press);
    testing::Mock::VerifyAndClearExpectations(&mock_);
  }
}

TEST_F(PolygonCanvasTest, VertexPickToleranceIsInScreenPixels)
{
  // DRAWING_POINT_TOLERANCE (polygon being drawn) is 5 screen pixels at every zoom: at zoom 4
  // that is 1.25 image pixels.
  canvas_->setPixmap(GrayPixmap(100, 100));
  canvas_->SetAnnotationSet(&mock_);
  canvas_->SetDrawingMode(0);
  canvas_->SetZoom(4.0);

  segcore::Segment ip;
  ip.id = 1;
  ip.points = {{10.25, 10.25}, {50, 20}, {30, 50}};
  ON_CALL(mock_, GetInProgress()).WillByDefault(testing::Return(&ip));

  // Vertex at view (41, 41): 4 screen pixels away removes it, 6 pixels away does not
  EXPECT_CALL(mock_, RemovePoint(segcore::SegmentId{1}, 0)).Times(1);
  QTest::mouseClick(canvas_, Qt::LeftButton, Qt::ControlModifier, QPoint(45, 41));
  testing::Mock::VerifyAndClearExpectations(&mock_);

  EXPECT_CALL(mock_, RemovePoint(testing::_, testing::_)).Times(0);
  QTest::mouseClick(canvas_, Qt::LeftButton, Qt::ControlModifier, QPoint(47, 41));
}

TEST_F(PolygonCanvasTest, SelectedPolygonPickToleranceIsInScreenPixels)
{
  // POINT_SELECT_TOLERANCE (selected polygon) is 8 screen pixels at every zoom
  canvas_->setPixmap(GrayPixmap(100, 100));
  canvas_->SetAnnotationSet(&mock_);
  segcore::Segment seg;
  seg.id = 5;
  ON_CALL(mock_, GetSelectedSegmentId()).WillByDefault(testing::Return(segcore::SegmentId{5}));
  ON_CALL(mock_, GetSegment(segcore::SegmentId{5})).WillByDefault(testing::Return(&seg));
  EXPECT_CALL(mock_, InsertPoint(testing::_, testing::_, testing::_)).Times(testing::AnyNumber());

  struct Case
  {
    double zoom;
    segcore::Point2D vertex;  // drawn at view (41, 41) and (26, 26)
    QPoint view;
  };
  for (const Case& c :
       {Case{4.0, {10.25, 10.25}, QPoint(41, 41)}, Case{2.5, {10.4, 10.4}, QPoint(26, 26)}})
  {
    canvas_->SetZoom(c.zoom);
    seg.points = {c.vertex, {60, 10}, {60, 60}, {10, 60}};
    // 7 screen pixels away removes the vertex, 9 pixels away does not
    EXPECT_CALL(mock_, RemovePoint(segcore::SegmentId{5}, 0)).Times(1);
    QTest::mouseClick(canvas_, Qt::LeftButton, Qt::ControlModifier, c.view + QPoint(7, 0));
    testing::Mock::VerifyAndClearExpectations(&mock_);
    EXPECT_CALL(mock_, RemovePoint(testing::_, testing::_)).Times(0);
    EXPECT_CALL(mock_, InsertPoint(testing::_, testing::_, testing::_)).Times(testing::AnyNumber());
    QTest::mouseClick(canvas_, Qt::LeftButton, Qt::ControlModifier, c.view + QPoint(9, 0));
    testing::Mock::VerifyAndClearExpectations(&mock_);
    EXPECT_CALL(mock_, InsertPoint(testing::_, testing::_, testing::_)).Times(testing::AnyNumber());
  }
}

TEST_F(PolygonCanvasTest, DragOutsideWidgetClampsToImageEdges)
{
  canvas_->setPixmap(GrayPixmap(100, 50));
  canvas_->SetAnnotationSet(&mock_);
  canvas_->SetZoom(2.0);
  segcore::Segment seg;
  seg.id = 5;
  seg.points = {{10.25, 10.25}, {60, 10}, {60, 40}, {10, 40}};
  ON_CALL(mock_, GetSelectedSegmentId()).WillByDefault(testing::Return(segcore::SegmentId{5}));
  ON_CALL(mock_, GetSegment(segcore::SegmentId{5})).WillByDefault(testing::Return(&seg));

  // Beyond the right/bottom border: the image edge (w, h); beyond the left/top: 0
  EXPECT_CALL(mock_, MovePoint(segcore::SegmentId{5}, 0, segcore::Point2D{100, 50}));
  QTest::mousePress(canvas_, Qt::LeftButton, Qt::NoModifier, QPoint(21, 21));
  QTest::mouseMove(canvas_, QPoint(500, 600));
  QTest::mouseRelease(canvas_, Qt::LeftButton, Qt::NoModifier, QPoint(500, 600));
  testing::Mock::VerifyAndClearExpectations(&mock_);

  EXPECT_CALL(mock_, MovePoint(segcore::SegmentId{5}, 0, segcore::Point2D{0, 0}));
  QTest::mousePress(canvas_, Qt::LeftButton, Qt::NoModifier, QPoint(21, 21));
  QTest::mouseMove(canvas_, QPoint(-40, -30));
  QTest::mouseRelease(canvas_, Qt::LeftButton, Qt::NoModifier, QPoint(-40, -30));
}

TEST_F(PolygonCanvasTest, SelectPolygonUsesSubPixelHitTest)
{
  canvas_->setPixmap(GrayPixmap(100, 100));
  canvas_->SetAnnotationSet(&mock_);
  segcore::Segment seg;
  seg.id = 7;
  seg.points = {{10, 10}, {10.5, 10}, {10.5, 20}, {10, 20}};  // half a pixel wide
  std::vector<segcore::Segment> segs = {seg};
  ON_CALL(mock_, GetSegments()).WillByDefault(testing::ReturnRef(segs));

  EXPECT_CALL(mock_, SelectSegment(segcore::SegmentId{7})).Times(1);
  canvas_->SelectPolygon(QPointF(10.25, 15.0));
  testing::Mock::VerifyAndClearExpectations(&mock_);
  EXPECT_CALL(mock_, SelectSegment(testing::_)).Times(0);
  canvas_->SelectPolygon(QPointF(10.75, 15.0));
}

TEST(PolygonCanvasSelectionTest, ClickOnOverlapSelectsTopmostPolygon)
{
  // The polygon added last is drawn on top and is the one a click where both overlap selects,
  // also when only polygons of the current class are shown
  PolygonCanvas canvas;
  canvas.setPixmap(GrayPixmap(200, 200));
  segcore::AnnotationSet set;
  canvas.SetAnnotationSet(&set);
  const segcore::SegmentId a = set.AddSegment(0, {{10, 10}, {100, 10}, {100, 100}, {10, 100}});
  const segcore::SegmentId b = set.AddSegment(0, {{50, 50}, {150, 50}, {150, 150}, {50, 150}});
  const segcore::SegmentId c = set.AddSegment(1, {{60, 60}, {90, 60}, {90, 90}, {60, 90}});

  canvas.SelectPolygon(QPointF(55, 55));  // a and b
  EXPECT_EQ(set.GetSelectedSegmentId(), b);
  canvas.SelectPolygon(QPointF(75, 75));  // a, b and c
  EXPECT_EQ(set.GetSelectedSegmentId(), c);
  canvas.SelectPolygon(QPointF(20, 20));  // a only
  EXPECT_EQ(set.GetSelectedSegmentId(), a);

  canvas.StartNewPolygon(0, Qt::blue);
  canvas.SetCurrentClassOnly(true);  // c is hidden: the topmost visible one is b
  canvas.SelectPolygon(QPointF(75, 75));
  EXPECT_EQ(set.GetSelectedSegmentId(), b);
  canvas.SetAnnotationSet(nullptr);
}

TEST(PolygonCanvasFileTest, OldLabelFileLoadsAndSavesUnchanged)
{
  // Label file as written by the integer-pixel version: old -> new -> old is identical.
  const QByteArray old_text =
      "0 0.164062 0.208333 0.267188 0.333333 0.500000 0.831250\n"
      "1 0.000000 0.000000 0.996875 0.000000 0.996875 0.995833 0.000000 0.995833\n";
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString in_path = dir.filePath("in.txt");
  const QString out_path = dir.filePath("out.txt");
  {
    QFile f(in_path);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write(old_text);
  }
  PolygonCanvas canvas;
  canvas.setPixmap(GrayPixmap(320, 240));
  segcore::AnnotationSet set;
  canvas.SetAnnotationSet(&set);
  canvas.LoadAnnotations(in_path, {});
  ASSERT_EQ(canvas.GetAnnotationCount(), 2);
  canvas.ExportAnnotations(out_path);
  QFile out(out_path);
  ASSERT_TRUE(out.open(QIODevice::ReadOnly));
  EXPECT_EQ(out.readAll(), old_text);
}

TEST(PolygonCanvasFileTest, ChangedClassOfSelectedPolygonRoundTrips)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString path = dir.filePath("labels.txt");
  PolygonCanvas canvas;
  canvas.setPixmap(GrayPixmap(320, 240));
  segcore::AnnotationSet set;
  canvas.SetAnnotationSet(&set);
  const segcore::SegmentId a = set.AddSegment(0, {{10, 10}, {100, 10}, {100, 100}, {10, 100}});
  const segcore::SegmentId b = set.AddSegment(0, {{200, 10}, {300, 10}, {300, 100}});

  // Without a selection nothing changes and nothing is recorded
  QSignalSpy spy(&canvas, &PolygonCanvas::PolygonsChanged);
  EXPECT_FALSE(canvas.SetSelectedPolygonClass(3));
  EXPECT_EQ(spy.count(), 0);

  canvas.SelectPolygon(QPointF(250, 30));
  ASSERT_EQ(set.GetSelectedSegmentId(), b);
  EXPECT_TRUE(canvas.SetSelectedPolygonClass(3));
  EXPECT_EQ(spy.count(), 1);
  EXPECT_FALSE(canvas.SetSelectedPolygonClass(3));  // unchanged class
  EXPECT_EQ(spy.count(), 1);
  EXPECT_EQ(set.GetSegment(a)->class_id, 0);
  EXPECT_EQ(set.GetSegment(b)->class_id, 3);

  ASSERT_TRUE(canvas.ExportAnnotations(path));
  segcore::AnnotationSet loaded;
  canvas.SetAnnotationSet(&loaded);
  canvas.LoadAnnotations(path, {});
  ASSERT_EQ(loaded.GetSegments().size(), 2u);
  EXPECT_EQ(loaded.GetSegments()[0].class_id, 0);
  EXPECT_EQ(loaded.GetSegments()[1].class_id, 3);
  EXPECT_EQ(loaded.GetSegments()[1].points.size(), 3u);

  // The change is one undo step on the edited set
  canvas.SetAnnotationSet(&set);
  canvas.Undo();
  EXPECT_EQ(set.GetSegment(b)->class_id, 0);
  canvas.Redo();
  EXPECT_EQ(set.GetSegment(b)->class_id, 3);
  canvas.SetAnnotationSet(nullptr);
}

TEST(PolygonCanvasFileTest, PolygonHiddenByClassChangeIsNotEditedAgain)
{
  // With "current class only" a polygon moved to another class disappears: Delete or another
  // class change must not act on the invisible polygon
  PolygonCanvas canvas;
  canvas.setPixmap(GrayPixmap(200, 200));
  segcore::AnnotationSet set;
  canvas.SetAnnotationSet(&set);
  const segcore::SegmentId a = set.AddSegment(0, {{10, 10}, {100, 10}, {100, 100}, {10, 100}});
  canvas.StartNewPolygon(0, Qt::blue);
  canvas.SetCurrentClassOnly(true);
  canvas.SelectPolygon(QPointF(50, 50));
  ASSERT_EQ(set.GetSelectedSegmentId(), a);
  EXPECT_TRUE(canvas.SetSelectedPolygonClass(1));
  EXPECT_EQ(set.GetSegment(a)->class_id, 1);
  EXPECT_FALSE(canvas.SetSelectedPolygonClass(2));
  canvas.DeleteSelectedPolygon();
  ASSERT_NE(set.GetSegment(a), nullptr);
  EXPECT_EQ(set.GetSegment(a)->class_id, 1);

  // Making the new class current (what MainWindow does) keeps the polygon selected
  set.SelectSegment(a);
  canvas.StartNewPolygon(1, Qt::green);
  EXPECT_EQ(set.GetSelectedSegmentId(), a);
  canvas.SetAnnotationSet(nullptr);
}

TEST(PolygonCanvasFileTest, ImageEdgeExportsAsOne)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PolygonCanvas canvas;
  canvas.setPixmap(GrayPixmap(320, 240));
  segcore::AnnotationSet set;
  canvas.SetAnnotationSet(&set);
  set.AddSegment(0, {{0, 0}, {320, 0}, {320, 240}, {10.25, 239.5}});
  const QString path = dir.filePath("edge.txt");
  canvas.ExportAnnotations(path);
  QFile f(path);
  ASSERT_TRUE(f.open(QIODevice::ReadOnly));
  EXPECT_EQ(f.readAll(),
            QByteArray("0 0.000000 0.000000 1.000000 0.000000 1.000000 1.000000 0.032031 "
                       "0.997917\n"));
}

TEST(PolygonCanvasFileTest, PluginPolygonReachesLabelFileWithoutQuantization)
{
  // Plugins report normalized floats. AddPolygonFromNormalized scales them to the image without
  // rounding, so the label file reproduces them at 6 decimals (the old int cast wrote 0.121875
  // for 0.123457 at w = 320). Values outside [0, 1] are clamped to the image edge.
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PolygonCanvas canvas;
  canvas.setPixmap(GrayPixmap(320, 240));
  segcore::AnnotationSet set;
  canvas.SetAnnotationSet(&set);
  ASSERT_TRUE(canvas.AddPolygonFromNormalized(
      {QPointF(0.123457, 0.654321), QPointF(0.5, -0.0001), QPointF(1.0001, 0.999999)}, 2));
  ASSERT_EQ(set.GetSegments().size(), 1u);
  EXPECT_DOUBLE_EQ(set.GetSegments()[0].points[0].x, 0.123457 * 320);
  const QString path = dir.filePath("plugin.txt");
  canvas.ExportAnnotations(path);
  QFile f(path);
  ASSERT_TRUE(f.open(QIODevice::ReadOnly));
  EXPECT_EQ(f.readAll(), QByteArray("2 0.123457 0.654321 0.500000 0.000000 1.000000 0.999999\n"));
}

TEST(PolygonCanvasFileTest, NormalizedPluginPolygonNeedsImageAndThreeValidPoints)
{
  PolygonCanvas canvas;
  segcore::AnnotationSet set;
  canvas.SetAnnotationSet(&set);
  const QVector<QPointF> tri = {QPointF(0.1, 0.1), QPointF(0.9, 0.1), QPointF(0.5, 0.9)};
  EXPECT_FALSE(canvas.AddPolygonFromNormalized(tri, 0));  // no image
  canvas.setPixmap(GrayPixmap(100, 100));
  const double nan = std::numeric_limits<double>::quiet_NaN();
  EXPECT_FALSE(canvas.AddPolygonFromNormalized({tri[0], QPointF(nan, 0.5), tri[1]}, 0));
  EXPECT_TRUE(set.GetSegments().empty());
  EXPECT_TRUE(canvas.AddPolygonFromNormalized(tri, 0));
  EXPECT_EQ(set.GetSegments().size(), 1u);
}

TEST(PolygonCanvasFileTest, NormalizedPluginPolygonIsOneUndoableStep)
{
  PolygonCanvas canvas;
  segcore::AnnotationSet set;
  canvas.SetAnnotationSet(&set);
  canvas.setPixmap(GrayPixmap(100, 100));
  QSignalSpy changed(&canvas, &PolygonCanvas::PolygonsChanged);
  // Outside the image: nothing added, no change signal
  EXPECT_FALSE(canvas.AddPolygonFromNormalized(
      {QPointF(1.2, 0.1), QPointF(1.5, 0.2), QPointF(1.3, 0.6)}, 0));
  EXPECT_EQ(changed.count(), 0);
  ASSERT_TRUE(canvas.AddPolygonFromNormalized(
      {QPointF(0.1, 0.1), QPointF(0.9, 0.1), QPointF(0.5, 0.9)}, 2));
  EXPECT_EQ(changed.count(), 1);
  ASSERT_EQ(set.GetSegments().size(), 1u);
  EXPECT_EQ(set.GetSegments().front().class_id, 2);
  set.Undo();
  EXPECT_TRUE(set.GetSegments().empty());
}

class PolygonCanvasPanTest : public PolygonCanvasTest
{
 protected:
  void SetUp() override
  {
    PolygonCanvasTest::SetUp();
    in_progress_.id = 1;
    in_progress_.points = {{20, 20}, {100, 20}, {100, 100}};
    ON_CALL(mock_, GetInProgress()).WillByDefault(testing::Return(&in_progress_));
    canvas_->setPixmap(GrayPixmap(200, 200));
    canvas_->SetAnnotationSet(&mock_);
    canvas_->SetDrawingMode(0);
  }

  segcore::Segment in_progress_;
};

TEST_F(PolygonCanvasPanTest, LeftPressDuringMiddlePanDoesNotEdit)
{
  EXPECT_CALL(mock_, MovePoint(testing::_, testing::_, testing::_)).Times(0);
  EXPECT_CALL(mock_, AddPoint(testing::_, testing::_)).Times(0);

  // Left click on a vertex while a middle-button pan is active
  QTest::mousePress(canvas_, Qt::MiddleButton, Qt::NoModifier, QPoint(150, 150));
  QTest::mousePress(canvas_, Qt::LeftButton, Qt::NoModifier, QPoint(100, 20));
  QTest::mouseMove(canvas_, QPoint(140, 60));
  QTest::mouseRelease(canvas_, Qt::LeftButton, Qt::NoModifier, QPoint(140, 60));
  QTest::mouseRelease(canvas_, Qt::MiddleButton, Qt::NoModifier, QPoint(140, 60));
  QTest::mouseMove(canvas_, QPoint(60, 150));
  testing::Mock::VerifyAndClearExpectations(&mock_);

  // No stale vertex press: a right click still finishes the polygon
  EXPECT_CALL(mock_, CommitSegment(segcore::SegmentId{1}));
  QTest::mouseClick(canvas_, Qt::RightButton, Qt::NoModifier, QPoint(60, 150));
  testing::Mock::VerifyAndClearExpectations(&mock_);

  // ...and the next click adds a point instead of moving the vertex
  EXPECT_CALL(mock_, MovePoint(testing::_, testing::_, testing::_)).Times(0);
  EXPECT_CALL(mock_, AddPoint(segcore::SegmentId{1}, segcore::Point2D{60, 150}));
  QTest::mouseClick(canvas_, Qt::LeftButton, Qt::NoModifier, QPoint(60, 150));
}

TEST_F(PolygonCanvasPanTest, CtrlShiftPressDuringMiddlePanDoesNotMoveVertex)
{
  EXPECT_CALL(mock_, MovePoint(testing::_, testing::_, testing::_)).Times(0);
  QTest::mousePress(canvas_, Qt::MiddleButton, Qt::NoModifier, QPoint(150, 150));
  QTest::mouseClick(canvas_, Qt::LeftButton, Qt::ControlModifier | Qt::ShiftModifier,
                    QPoint(102, 22));
  QTest::mouseRelease(canvas_, Qt::MiddleButton, Qt::NoModifier, QPoint(150, 150));
}

// ---------------------------------------------------------------------------
// Sub-pixel drawing, editing and edge assist paths
// ---------------------------------------------------------------------------

namespace
{

// 64x48 image: pixels x < 32 black, x >= 32 white; the edge lies at image x = 32.
QPixmap StepPixmap()
{
  QImage image(64, 48, QImage::Format_RGB32);
  for (int y = 0; y < image.height(); ++y)
    for (int x = 0; x < image.width(); ++x)
      image.setPixel(x, y, x < 32 ? qRgb(0, 0, 0) : qRgb(255, 255, 255));
  return QPixmap::fromImage(image);
}

bool IsPixelCentre(double v)
{
  return v - std::floor(v) == 0.5;
}

EdgeAssistSettings SharpEdgeAssistSettings()
{
  EdgeAssistSettings settings;
  settings.scale_with_image = false;
  settings.smoothing_sigma = 0.0;
  settings.temperature_dir.clear();
  settings.simplify_tolerance = 0.5;  // the traced paths differ from a straight line by less than 1
  return settings;
}

}  // namespace

TEST_F(PolygonCanvasTest, SecondDrawingPointKeepsSubPixelPosition)
{
  canvas_->setPixmap(GrayPixmap(100, 100));
  canvas_->SetAnnotationSet(&mock_);
  canvas_->SetDrawingMode(0);
  canvas_->SetZoom(4.0);

  segcore::Segment ip;
  ip.id = 1;
  ip.points = {{10.25, 10.25}};
  ON_CALL(mock_, GetInProgress()).WillByDefault(testing::Return(&ip));
  EXPECT_CALL(mock_, AddPoint(segcore::SegmentId{1}, segcore::Point2D{20.5, 20.75}));
  QTest::mouseClick(canvas_, Qt::LeftButton, Qt::NoModifier, QPoint(82, 83));
}

TEST_F(PolygonCanvasTest, CtrlClickInsertsSubPixelPointOnNearestEdge)
{
  canvas_->setPixmap(GrayPixmap(100, 100));
  canvas_->SetAnnotationSet(&mock_);
  canvas_->SetZoom(4.0);

  segcore::Segment seg;
  seg.id = 5;
  seg.points = {{0, 0}, {100, 0}, {100, 100}, {0, 100}};
  ON_CALL(mock_, GetSelectedSegmentId()).WillByDefault(testing::Return(segcore::SegmentId{5}));
  ON_CALL(mock_, GetSegment(segcore::SegmentId{5})).WillByDefault(testing::Return(&seg));
  EXPECT_CALL(mock_, InsertPoint(segcore::SegmentId{5}, 1, segcore::Point2D{40.5, 0.75}));
  QTest::mouseClick(canvas_, Qt::LeftButton, Qt::ControlModifier, QPoint(162, 3));
}

TEST_F(PolygonCanvasTest, CtrlShiftClickMovesNearestVertexToSubPixelPosition)
{
  canvas_->setPixmap(GrayPixmap(100, 100));
  canvas_->SetAnnotationSet(&mock_);
  canvas_->SetZoom(4.0);

  segcore::Segment ip;
  ip.id = 1;
  ip.points = {{10, 10}, {50.25, 20.5}, {30, 50}};
  ON_CALL(mock_, GetInProgress()).WillByDefault(testing::Return(&ip));
  // (48.5, 21.25) is nearest to vertex 1 (FindNearestPointIndex on doubles)
  EXPECT_CALL(mock_, MovePoint(segcore::SegmentId{1}, 1, segcore::Point2D{48.5, 21.25}));
  QTest::mouseClick(canvas_, Qt::LeftButton, Qt::ControlModifier | Qt::ShiftModifier,
                    QPoint(194, 85));
}

TEST_F(PolygonCanvasTest, CannySnapMovesToEdgePixelCentre)
{
  canvas_->setPixmap(StepPixmap());
  canvas_->SetAnnotationSet(&mock_);
  canvas_->SetDrawingMode(0);
  canvas_->SetZoom(4.0);
  canvas_->SetSnapToEdges(true);

  segcore::Point2D added;
  EXPECT_CALL(mock_, BeginSegment(0)).WillOnce(testing::Return(segcore::SegmentId{1}));
  EXPECT_CALL(mock_, AddPoint(segcore::SegmentId{1}, testing::_))
      .WillOnce(testing::SaveArg<1>(&added));
  QTest::mouseClick(canvas_, Qt::LeftButton, Qt::NoModifier, QPoint(117, 81));  // (29.25, 20.25)
  EXPECT_TRUE(IsPixelCentre(added.x)) << added.x;
  EXPECT_TRUE(IsPixelCentre(added.y)) << added.y;
  EXPECT_NEAR(added.x, 32.0, 1.5);
  EXPECT_NEAR(added.y, 20.5, 1.0);
}

TEST(PolygonCanvasEdgeAssistTest, LiveWireSplicesPathBetweenExactSubPixelClicks)
{
  PolygonCanvas canvas;
  canvas.SetEdgeAssistSettings(SharpEdgeAssistSettings());
  canvas.setPixmap(StepPixmap());
  ASSERT_TRUE(canvas.WaitForEdgeField());
  segcore::AnnotationSet set;
  canvas.SetAnnotationSet(&set);
  canvas.show();
  canvas.SetZoom(4.0);
  canvas.SetLiveWireEnabled(true);
  canvas.SetDrawingMode(0);

  QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, QPoint(127, 21));   // (31.75, 5.25)
  QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, QPoint(129, 161));  // (32.25, 40.25)
  const segcore::Segment* ip = set.GetInProgress();
  ASSERT_NE(ip, nullptr);
  ASSERT_GE(ip->points.size(), 3u);
  EXPECT_EQ(ip->points.front(), (segcore::Point2D{31.75, 5.25}));
  EXPECT_EQ(ip->points.back(), (segcore::Point2D{32.25, 40.25}));
  for (size_t i = 1; i + 1 < ip->points.size(); ++i)
  {
    EXPECT_TRUE(IsPixelCentre(ip->points[i].x)) << i << ": " << ip->points[i].x;
    EXPECT_NEAR(ip->points[i].x, 32.0, 0.5);
  }
}

TEST(PolygonCanvasEdgeAssistTest, FitKeepsImageBorderPolygonUnchanged)
{
  PolygonCanvas canvas;
  canvas.SetEdgeAssistSettings(SharpEdgeAssistSettings());
  canvas.setPixmap(StepPixmap());
  ASSERT_TRUE(canvas.WaitForEdgeField());
  segcore::AnnotationSet set;
  canvas.SetAnnotationSet(&set);
  // Vertices on the image border (pixel-edge convention: 0 and w/h), one sub-pixel
  set.AddSegment(0, {{0, 0}, {31.75, 0}, {64, 0}, {64, 48}, {0, 48}});
  const PolygonCanvas::FitProposal proposal = canvas.ComputeFitProposal(false, false);
  ASSERT_EQ(proposal.after.size(), 1u);
  for (const auto& v : proposal.before[0])
    EXPECT_NE(std::find(proposal.after[0].begin(), proposal.after[0].end(), v),
              proposal.after[0].end())
        << v.x << "," << v.y;
  EXPECT_EQ(canvas.ApplyFitProposal(proposal), 0);
}

TEST(PolygonCanvasEdgeAssistTest, LiveWireCommitKeepsVerticesAndTracesClosingEdge)
{
  PolygonCanvas canvas;
  canvas.SetEdgeAssistSettings(SharpEdgeAssistSettings());
  canvas.setPixmap(StepPixmap());
  ASSERT_TRUE(canvas.WaitForEdgeField());
  segcore::AnnotationSet set;
  canvas.SetAnnotationSet(&set);
  canvas.show();
  canvas.SetZoom(4.0);
  canvas.SetDrawingMode(0);

  // Two vertices away from the edge (no livewire yet), then livewire on for the last vertex
  QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, QPoint(129, 161));  // (32.25, 40.25)
  QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, QPoint(201, 89));   // (50.25, 22.25)
  QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, QPoint(127, 21));   // (31.75, 5.25)
  ASSERT_NE(set.GetInProgress(), nullptr);
  ASSERT_EQ(set.GetInProgress()->points.size(), 3u);
  canvas.SetLiveWireEnabled(true);

  // Right click commits; the closing edge (31.75, 5.25) -> (32.25, 40.25) follows the step
  QTest::mouseClick(&canvas, Qt::RightButton, Qt::NoModifier, QPoint(300, 100));
  ASSERT_EQ(set.GetInProgress(), nullptr);
  ASSERT_EQ(set.GetSegments().size(), 1u);
  const auto& pts = set.GetSegments()[0].points;
  ASSERT_GT(pts.size(), 3u);
  EXPECT_EQ(pts[0], (segcore::Point2D{32.25, 40.25}));
  EXPECT_EQ(pts[1], (segcore::Point2D{50.25, 22.25}));
  EXPECT_EQ(pts[2], (segcore::Point2D{31.75, 5.25}));
  for (size_t i = 3; i < pts.size(); ++i)
  {
    EXPECT_TRUE(IsPixelCentre(pts[i].x)) << i << ": " << pts[i].x;
    EXPECT_NEAR(pts[i].x, 32.0, 0.5);
  }
}

TEST_F(PolygonCanvasPanTest, ReleaseAfterFocusLossDuringPanIsSwallowed)
{
  EXPECT_CALL(mock_, AddPoint(testing::_, testing::_)).Times(0);
  QTest::keyPress(canvas_, Qt::Key_Space);
  QTest::mousePress(canvas_, Qt::LeftButton, Qt::NoModifier, QPoint(60, 150));
  QFocusEvent focus_out(QEvent::FocusOut, Qt::ActiveWindowFocusReason);
  QApplication::sendEvent(canvas_, &focus_out);
  QTest::mouseRelease(canvas_, Qt::LeftButton, Qt::NoModifier, QPoint(60, 150));
  testing::Mock::VerifyAndClearExpectations(&mock_);

  // Only that one release is swallowed
  EXPECT_CALL(mock_, AddPoint(segcore::SegmentId{1}, segcore::Point2D{70, 150}));
  QTest::mouseClick(canvas_, Qt::LeftButton, Qt::NoModifier, QPoint(70, 150));
}

TEST_F(PolygonCanvasPanTest, CtrlWheelDuringDragKeepsTheDrag)
{
  EXPECT_CALL(mock_, AddPoint(testing::_, testing::_)).Times(0);
  EXPECT_CALL(mock_, MovePoint(segcore::SegmentId{1}, 1, segcore::Point2D{40, 40}));

  QTest::mousePress(canvas_, Qt::LeftButton, Qt::NoModifier, QPoint(100, 20));
  QTest::mouseMove(canvas_, QPoint(30, 30));
  SendWheel(canvas_, QPoint(30, 30), 120, Qt::ControlModifier);
  ASSERT_DOUBLE_EQ(canvas_->GetZoom(), 1.25);
  QTest::mouseMove(canvas_, QPoint(50, 50));
  QTest::mouseRelease(canvas_, Qt::LeftButton, Qt::NoModifier, QPoint(50, 50));
}

class PolygonCanvasHiddenSelectionTest : public PolygonCanvasTest
{
 protected:
  void SetUp() override
  {
    PolygonCanvasTest::SetUp();
    canvas_->setPixmap(GrayPixmap(200, 200));
    canvas_->SetAnnotationSet(&set_);
  }

  segcore::SegmentId Selected() const { return set_.GetSelectedSegmentId(); }

  segcore::AnnotationSet set_;
  const std::vector<segcore::Point2D> points_{{10, 10}, {100, 10}, {100, 100}};
};

TEST_F(PolygonCanvasHiddenSelectionTest, PasteUndoRedoNeverSelectHiddenPolygon)
{
  const segcore::SegmentId id = set_.AddSegment(0, points_);
  set_.SelectSegment(id);
  canvas_->CopySelectedPolygon();
  canvas_->SetPolygonsHidden(true);
  ASSERT_EQ(Selected(), segcore::kInvalidSegmentId);

  canvas_->PastePolygon();
  ASSERT_EQ(set_.GetSegments().size(), 2u);
  EXPECT_EQ(Selected(), segcore::kInvalidSegmentId);
  canvas_->DeleteSelectedPolygon();
  EXPECT_EQ(set_.GetSegments().size(), 2u);

  canvas_->Undo();
  EXPECT_EQ(Selected(), segcore::kInvalidSegmentId);
  canvas_->Redo();
  EXPECT_EQ(Selected(), segcore::kInvalidSegmentId);
  canvas_->DeleteSelectedPolygon();
  EXPECT_EQ(set_.GetSegments().size(), 2u);
}

TEST_F(PolygonCanvasHiddenSelectionTest, UndoOfDeleteDoesNotSelectHiddenPolygon)
{
  const segcore::SegmentId id = set_.AddSegment(0, points_);
  set_.SelectSegment(id);
  canvas_->DeleteSelectedPolygon();
  ASSERT_TRUE(set_.GetSegments().empty());
  canvas_->SetPolygonsHidden(true);

  canvas_->Undo();
  ASSERT_EQ(set_.GetSegments().size(), 1u);
  EXPECT_EQ(Selected(), segcore::kInvalidSegmentId);
  canvas_->DeleteSelectedPolygon();
  EXPECT_EQ(set_.GetSegments().size(), 1u);
}

TEST_F(PolygonCanvasHiddenSelectionTest, FinishDoesNotSelectHiddenPolygon)
{
  canvas_->SetPolygonsHidden(true);
  const segcore::SegmentId id = set_.BeginSegment(0);
  for (const auto& p : points_)
    set_.AddPoint(id, p);

  canvas_->FinishCurrentPolygon();
  ASSERT_EQ(set_.GetSegments().size(), 1u);
  EXPECT_EQ(Selected(), segcore::kInvalidSegmentId);
  canvas_->DeleteSelectedPolygon();
  EXPECT_EQ(set_.GetSegments().size(), 1u);
}

TEST_F(PolygonCanvasHiddenSelectionTest, FinishSelectsVisiblePolygon)
{
  const segcore::SegmentId id = set_.BeginSegment(0);
  for (const auto& p : points_)
    set_.AddPoint(id, p);
  canvas_->FinishCurrentPolygon();
  EXPECT_EQ(Selected(), id);
}

// The edge field is built in a worker: enabling livewire on a new image does not block, says
// the field is being prepared, and reports the source once it is ready.
TEST(PolygonCanvasEdgeAssistTest, FieldIsBuiltInBackgroundAndReportedWhenReady)
{
  PolygonCanvas canvas;
  canvas.SetEdgeAssistSettings(SharpEdgeAssistSettings());
  canvas.setPixmap(StepPixmap());
  QSignalSpy messages(&canvas, &PolygonCanvas::EdgeAssistMessage);
  canvas.SetLiveWireEnabled(true);
  ASSERT_EQ(messages.count(), 1);
  EXPECT_EQ(messages.last().at(0).toString(), "Livewire edges: on (preparing edge field)");
  EXPECT_FALSE(canvas.GetEdgeAssist().FieldCurrent());

  ASSERT_TRUE(QTest::qWaitFor([&canvas] { return canvas.GetEdgeAssist().FieldCurrent(); }, 10000));
  ASSERT_EQ(messages.count(), 2);
  EXPECT_TRUE(messages.last().at(0).toString().startsWith("Edge assist source: grey levels"))
      << messages.last().at(0).toString().toStdString();
}

// A colour (palette) image without a temperature file: edge assist warns once per image that it
// is off instead of tracing false edges in the grey levels.
TEST(PolygonCanvasEdgeAssistTest, ColourImageWithoutTemperaturesWarnsOnce)
{
  PolygonCanvas canvas;
  QPixmap palette_image(16, 12);
  palette_image.fill(QColor(200, 60, 0));
  canvas.setPixmap(palette_image);
  QSignalSpy messages(&canvas, &PolygonCanvas::EdgeAssistMessage);
  const auto warnings = [&messages]()
  {
    int count = 0;
    for (const auto& args : messages)
    {
      if (args.at(0).toString().startsWith("Edge assist off: colour image"))
        ++count;
    }
    return count;
  };
  canvas.SetIsothermsVisible(true);
  ASSERT_TRUE(QTest::qWaitFor([&canvas] { return canvas.GetEdgeAssist().FieldCurrent(); }, 10000));
  EXPECT_EQ(warnings(), 1);
  EXPECT_FALSE(canvas.GetEdgeAssist().Field().IsValid());
  canvas.SetLiveWireEnabled(true);
  canvas.SetGradientSnapEnabled(true);
  EXPECT_EQ(warnings(), 1);

  // A new colour image warns again
  canvas.setPixmap(palette_image);
  ASSERT_TRUE(QTest::qWaitFor([&canvas] { return canvas.GetEdgeAssist().FieldCurrent(); }, 10000));
  EXPECT_EQ(warnings(), 2);
}

// A new image while the previous one's field is building: the old result is dropped and the
// field that arrives belongs to the new image.
TEST(PolygonCanvasEdgeAssistTest, ImageChangeDropsFieldOfPreviousImage)
{
  PolygonCanvas canvas;
  canvas.SetLiveWireEnabled(true);
  canvas.setPixmap(StepPixmap());
  // The first image's build is still running (its finished signal needs the event loop)
  ASSERT_TRUE(canvas.IsEdgeFieldBuilding());
  ASSERT_FALSE(canvas.GetEdgeAssist().FieldCurrent());
  QPixmap small(10, 8);
  // A true grey (Qt::gray is #a0a0a4, a colour without a temperature file has no field)
  small.fill(QColor(160, 160, 160));
  canvas.setPixmap(small);
  ASSERT_TRUE(canvas.IsEdgeFieldBuilding());
  ASSERT_TRUE(QTest::qWaitFor([&canvas] { return canvas.GetEdgeAssist().FieldCurrent(); }, 10000));
  EXPECT_EQ(canvas.GetEdgeAssist().Field().width, 10);
  EXPECT_EQ(canvas.GetEdgeAssist().Field().height, 8);
}

// Fit to edges right after loading an image, with no edge assist mode on and no earlier wait:
// the proposal waits for the field instead of coming back empty.
TEST(PolygonCanvasEdgeAssistTest, FitRightAfterImageLoadWaitsForField)
{
  PolygonCanvas canvas;
  canvas.SetEdgeAssistSettings(SharpEdgeAssistSettings());
  canvas.setPixmap(StepPixmap());
  segcore::AnnotationSet set;
  canvas.SetAnnotationSet(&set);
  set.AddSegment(0, {{28.5, 10.5}, {28.5, 30.5}, {40.5, 30.5}, {40.5, 10.5}});
  ASSERT_FALSE(canvas.GetEdgeAssist().FieldCurrent());

  const PolygonCanvas::FitProposal proposal = canvas.ComputeFitProposal(false, false);
  EXPECT_TRUE(canvas.GetEdgeAssist().FieldCurrent());
  EXPECT_FALSE(proposal.IsEmpty());
  ASSERT_EQ(proposal.after.size(), 1u);
  canvas.SetAnnotationSet(nullptr);
}

// ---------------------------------------------------------------------------
// Interactions on a real annotation set: drawing, selection, editing, display modes
// ---------------------------------------------------------------------------

namespace
{

constexpr QRgb kGray = 0xffa0a0a4;  // Qt::gray, the background of GrayPixmap

void SendButton(QWidget* widget, QEvent::Type type, const QPointF& pos, Qt::MouseButton button,
                Qt::KeyboardModifiers modifiers = Qt::NoModifier)
{
  const Qt::MouseButtons buttons = type == QEvent::MouseButtonPress ? button : Qt::NoButton;
  QMouseEvent ev(type, pos, widget->mapToGlobal(pos), button, buttons, modifiers);
  QApplication::sendEvent(widget, &ev);
}

void Click(QWidget* widget, const QPointF& pos, Qt::KeyboardModifiers modifiers = Qt::NoModifier,
           Qt::MouseButton button = Qt::LeftButton)
{
  SendButton(widget, QEvent::MouseButtonPress, pos, button, modifiers);
  SendButton(widget, QEvent::MouseButtonRelease, pos, button, modifiers);
}

void SendKey(QWidget* widget, int key, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
{
  QKeyEvent press(QEvent::KeyPress, key, modifiers);
  QApplication::sendEvent(widget, &press);
  QKeyEvent release(QEvent::KeyRelease, key, modifiers);
  QApplication::sendEvent(widget, &release);
}

QImage Render(QWidget* widget)
{
  return widget->grab().toImage().convertToFormat(QImage::Format_RGB32);
}

int CountPixels(const QImage& image, QRgb color)
{
  int count = 0;
  for (int y = 0; y < image.height(); ++y)
    for (int x = 0; x < image.width(); ++x)
      if (image.pixel(x, y) == color)
        ++count;
  return count;
}

}  // namespace

class PolygonCanvasInteractionTest : public testing::Test
{
 protected:
  void SetUp() override
  {
    canvas_.setPixmap(GrayPixmap(200, 200));
    canvas_.SetAnnotationSet(&set_);
    canvas_.SetClassColors({Qt::blue, Qt::magenta});
    canvas_.show();
  }

  void TearDown() override { canvas_.SetAnnotationSet(nullptr); }

  segcore::SegmentId AddTriangle(int class_id = 0)
  {
    return set_.AddSegment(class_id, triangle_);
  }

  segcore::SegmentId Selected() const { return set_.GetSelectedSegmentId(); }

  PolygonCanvas canvas_;
  segcore::AnnotationSet set_;
  const std::vector<segcore::Point2D> triangle_{{10, 10}, {100, 10}, {100, 100}};
};

TEST_F(PolygonCanvasInteractionTest, ClicksAndEnterCommitAndSelectPolygon)
{
  QSignalSpy class_changed(&canvas_, &PolygonCanvas::CurrentClassChanged);
  QSignalSpy changed(&canvas_, &PolygonCanvas::PolygonsChanged);
  canvas_.SetDrawingMode(1);
  for (const auto& p : triangle_)
    Click(&canvas_, QPointF(p.x, p.y));
  ASSERT_NE(set_.GetInProgress(), nullptr);
  EXPECT_EQ(set_.GetInProgress()->points, triangle_);
  EXPECT_EQ(set_.GetInProgress()->class_id, 1);

  SendKey(&canvas_, Qt::Key_Return);
  EXPECT_EQ(set_.GetInProgress(), nullptr);
  ASSERT_EQ(set_.GetSegments().size(), 1u);
  EXPECT_EQ(set_.GetSegments()[0].points, triangle_);
  EXPECT_EQ(Selected(), set_.GetSegments()[0].id);
  ASSERT_EQ(class_changed.count(), 1);
  EXPECT_EQ(class_changed.last().at(0).toInt(), -1);
  EXPECT_EQ(changed.count(), 1);

  // Drawing mode ended with the commit: the next click selects instead of drawing
  Click(&canvas_, QPointF(150, 180));
  EXPECT_EQ(set_.GetInProgress(), nullptr);
  EXPECT_EQ(Selected(), segcore::kInvalidSegmentId);
}

TEST_F(PolygonCanvasInteractionTest, EnterWithTwoPointsKeepsDrawing)
{
  canvas_.SetDrawingMode(0);
  Click(&canvas_, QPointF(10, 10));
  Click(&canvas_, QPointF(100, 10));
  SendKey(&canvas_, Qt::Key_Enter);
  ASSERT_NE(set_.GetInProgress(), nullptr);
  EXPECT_EQ(set_.GetInProgress()->points.size(), 2u);
  EXPECT_TRUE(set_.GetSegments().empty());
}

TEST_F(PolygonCanvasInteractionTest, EscapeCancelsPolygonBeingDrawn)
{
  QSignalSpy class_changed(&canvas_, &PolygonCanvas::CurrentClassChanged);
  canvas_.SetDrawingMode(0);
  Click(&canvas_, QPointF(10, 10));
  Click(&canvas_, QPointF(100, 10));
  ASSERT_NE(set_.GetInProgress(), nullptr);

  SendKey(&canvas_, Qt::Key_Escape);
  EXPECT_EQ(set_.GetInProgress(), nullptr);
  EXPECT_TRUE(set_.GetSegments().empty());
  ASSERT_EQ(class_changed.count(), 1);
  EXPECT_EQ(class_changed.last().at(0).toInt(), -1);

  // Drawing mode is off: a click does not start a new polygon
  Click(&canvas_, QPointF(50, 50));
  EXPECT_EQ(set_.GetInProgress(), nullptr);
}

TEST_F(PolygonCanvasInteractionTest, EscapeWithoutPolygonBeingDrawnDeselects)
{
  set_.SelectSegment(AddTriangle());
  QSignalSpy class_changed(&canvas_, &PolygonCanvas::CurrentClassChanged);
  SendKey(&canvas_, Qt::Key_Escape);
  EXPECT_EQ(Selected(), segcore::kInvalidSegmentId);
  EXPECT_EQ(set_.GetSegments().size(), 1u);
  EXPECT_EQ(class_changed.count(), 0);
}

TEST_F(PolygonCanvasInteractionTest, ClickSelectsAndClickOutsideDeselects)
{
  const segcore::SegmentId id = AddTriangle();
  Click(&canvas_, QPointF(80, 30));
  EXPECT_EQ(Selected(), id);
  EXPECT_EQ(canvas_.GetSelectedPolygonIndex(), 0);
  Click(&canvas_, QPointF(20, 80));  // below the diagonal: outside the triangle
  EXPECT_EQ(Selected(), segcore::kInvalidSegmentId);
  EXPECT_EQ(canvas_.GetSelectedPolygonIndex(), -1);
}

TEST_F(PolygonCanvasInteractionTest, OverlappingPolygonsSelectTopmostOnly)
{
  const segcore::SegmentId a = set_.AddSegment(0, {{10, 10}, {100, 10}, {100, 100}, {10, 100}});
  const segcore::SegmentId b = set_.AddSegment(1, {{50, 50}, {150, 50}, {150, 150}, {50, 150}});

  Click(&canvas_, QPointF(75, 75));  // inside both
  EXPECT_EQ(Selected(), b);  // b is drawn last, on top
  EXPECT_NE(Selected(), a);
  int selected = 0;
  for (const auto& seg : set_.GetSegments())
    selected += seg.selected ? 1 : 0;
  EXPECT_EQ(selected, 1);

  Click(&canvas_, QPointF(130, 130));  // inside b only
  EXPECT_EQ(Selected(), b);
  Click(&canvas_, QPointF(20, 20));  // inside a only
  EXPECT_EQ(Selected(), a);
}

TEST_F(PolygonCanvasInteractionTest, ClickSelectsAtSeveralZoomLevels)
{
  const segcore::SegmentId id = AddTriangle();
  for (double zoom : {0.5, 1.25, 2.0, 4.0})
  {
    canvas_.SetZoom(zoom);
    const QPointF inside = canvas_.GetViewTransform().ImageToView(QPointF(90, 12));
    const QPointF outside = canvas_.GetViewTransform().ImageToView(QPointF(90, 8));
    Click(&canvas_, inside);
    EXPECT_EQ(Selected(), id) << "zoom " << zoom;
    Click(&canvas_, outside);
    EXPECT_EQ(Selected(), segcore::kInvalidSegmentId) << "zoom " << zoom;
  }
}

TEST_F(PolygonCanvasInteractionTest, CurrentClassOnlyIgnoresOtherClassesWhenSelecting)
{
  AddTriangle(0);
  canvas_.StartNewPolygon(1, Qt::magenta);
  canvas_.SetDrawingMode(-1);  // choose the class without drawing
  canvas_.SetCurrentClassOnly(true);
  Click(&canvas_, QPointF(80, 30));
  EXPECT_EQ(Selected(), segcore::kInvalidSegmentId);
  canvas_.SetCurrentClassOnly(false);
  Click(&canvas_, QPointF(80, 30));
  EXPECT_NE(Selected(), segcore::kInvalidSegmentId);
}

TEST_F(PolygonCanvasInteractionTest, CtrlClickOnEdgeInsertsAndCtrlClickOnVertexDeletes)
{
  const segcore::SegmentId id = set_.AddSegment(0, {{10, 10}, {100, 10}, {100, 100}, {10, 100}});
  set_.SelectSegment(id);
  QSignalSpy changed(&canvas_, &PolygonCanvas::PolygonsChanged);

  Click(&canvas_, QPointF(55, 12), Qt::ControlModifier);
  const std::vector<segcore::Point2D> inserted{
      {10, 10}, {55, 12}, {100, 10}, {100, 100}, {10, 100}};
  EXPECT_EQ(set_.GetSegment(id)->points, inserted);
  EXPECT_EQ(changed.count(), 1);

  Click(&canvas_, QPointF(101, 99), Qt::ControlModifier);
  const std::vector<segcore::Point2D> deleted{{10, 10}, {55, 12}, {100, 10}, {10, 100}};
  EXPECT_EQ(set_.GetSegment(id)->points, deleted);
  EXPECT_EQ(changed.count(), 2);

  canvas_.Undo();
  EXPECT_EQ(set_.GetSegment(id)->points, inserted);
}

TEST_F(PolygonCanvasInteractionTest, DeleteKeyRemovesSelectedPolygonAndUndoRestoresIt)
{
  const segcore::SegmentId id = AddTriangle();
  set_.SelectSegment(id);
  SendKey(&canvas_, Qt::Key_Delete);
  EXPECT_TRUE(set_.GetSegments().empty());
  EXPECT_FALSE(canvas_.HasAnnotations());

  SendKey(&canvas_, Qt::Key_Z, Qt::ControlModifier);
  ASSERT_EQ(set_.GetSegments().size(), 1u);
  EXPECT_TRUE(canvas_.HasAnnotations());
  EXPECT_TRUE(canvas_.CanRedo());

  canvas_.Redo();
  EXPECT_TRUE(set_.GetSegments().empty());
  EXPECT_FALSE(canvas_.CanRedo());
}

TEST_F(PolygonCanvasInteractionTest, CopyPasteKeysDuplicateAndSelectPolygon)
{
  const segcore::SegmentId id = AddTriangle();
  EXPECT_FALSE(canvas_.HasClipboard());
  SendKey(&canvas_, Qt::Key_C, Qt::ControlModifier);
  EXPECT_FALSE(canvas_.HasClipboard());  // nothing selected: nothing copied

  set_.SelectSegment(id);
  SendKey(&canvas_, Qt::Key_C, Qt::ControlModifier);
  EXPECT_TRUE(canvas_.HasClipboard());
  SendKey(&canvas_, Qt::Key_V, Qt::ControlModifier);
  ASSERT_EQ(canvas_.GetAnnotationCount(), 2);
  EXPECT_NE(Selected(), id);
  EXPECT_EQ(set_.GetSegment(Selected())->points.size(), triangle_.size());
}

TEST_F(PolygonCanvasInteractionTest, UnhandledKeyChangesNothing)
{
  set_.SelectSegment(AddTriangle());
  QSignalSpy changed(&canvas_, &PolygonCanvas::PolygonsChanged);
  SendKey(&canvas_, Qt::Key_A);
  EXPECT_EQ(changed.count(), 0);
  EXPECT_EQ(set_.GetSegments().size(), 1u);
  EXPECT_NE(Selected(), segcore::kInvalidSegmentId);
}

TEST_F(PolygonCanvasInteractionTest, ClearAllPolygonsEndsDrawingAndEmitsChange)
{
  AddTriangle();
  canvas_.SetDrawingMode(0);
  QSignalSpy changed(&canvas_, &PolygonCanvas::PolygonsChanged);
  canvas_.ClearAllPolygons();
  EXPECT_EQ(canvas_.GetAnnotationCount(), 0);
  EXPECT_EQ(changed.count(), 1);
  Click(&canvas_, QPointF(50, 50));
  EXPECT_EQ(set_.GetInProgress(), nullptr);
}

TEST_F(PolygonCanvasInteractionTest, QueriesWithoutAnnotationSet)
{
  canvas_.SetAnnotationSet(nullptr);
  EXPECT_FALSE(canvas_.HasAnnotations());
  EXPECT_EQ(canvas_.GetAnnotationCount(), 0);
  EXPECT_EQ(canvas_.GetSelectedPolygonIndex(), -1);
  EXPECT_FALSE(canvas_.HasClipboard());
  EXPECT_FALSE(canvas_.CanUndo());
  EXPECT_FALSE(canvas_.CanRedo());
  EXPECT_FALSE(canvas_.AddPolygonFromNormalized(
      {QPointF(0.1, 0.1), QPointF(0.9, 0.1), QPointF(0.5, 0.9)}, 0));
  QSignalSpy changed(&canvas_, &PolygonCanvas::PolygonsChanged);
  canvas_.ClearCurrentPolygon();
  canvas_.DeselectAll();
  canvas_.CopySelectedPolygon();
  canvas_.PastePolygon();
  canvas_.DeleteSelectedPolygon();
  canvas_.Undo();
  canvas_.Redo();
  EXPECT_EQ(changed.count(), 0);
}

TEST_F(PolygonCanvasInteractionTest, LoadAnnotationsFromMissingFileKeepsPolygons)
{
  AddTriangle();
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  canvas_.LoadAnnotations(dir.filePath("missing.txt"), {});
  EXPECT_EQ(canvas_.GetAnnotationCount(), 1);
}

// --- Painting per display mode ---

TEST_F(PolygonCanvasInteractionTest, FillModeTintsPolygonInterior)
{
  AddTriangle();
  const QPoint inside(80, 30);
  EXPECT_EQ(Render(&canvas_).pixel(inside), kGray);

  canvas_.SetFillPolygons(true);
  canvas_.SetFillOpacity(0.5);
  const QColor tinted = QColor(Render(&canvas_).pixel(inside));
  EXPECT_GT(tinted.blue(), tinted.red());
  EXPECT_EQ(Render(&canvas_).pixel(QPoint(20, 80)), kGray);  // outside stays untouched

  // Opacity is clamped: above 1 paints the class colour itself
  canvas_.SetFillOpacity(5.0);
  EXPECT_DOUBLE_EQ(canvas_.GetFillOpacity(), 1.0);
  EXPECT_EQ(Render(&canvas_).pixel(inside), QColor(Qt::blue).rgb());
  canvas_.SetFillOpacity(-1.0);
  EXPECT_DOUBLE_EQ(canvas_.GetFillOpacity(), 0.0);
}

TEST_F(PolygonCanvasInteractionTest, OutlinesOnlyHidesVertexMarkersExceptOnSelected)
{
  const segcore::SegmentId id = AddTriangle();
  // (8, 12) is inside the 5x5 marker of vertex (10, 10) and on none of the edges
  const QPoint marker(8, 12);
  EXPECT_NE(Render(&canvas_).pixel(marker), kGray);

  canvas_.SetOutlinesOnly(true);
  EXPECT_EQ(Render(&canvas_).pixel(marker), kGray);
  EXPECT_NE(Render(&canvas_).pixel(QPoint(55, 10)), kGray);  // the outline is still drawn

  set_.SelectSegment(id);
  EXPECT_NE(Render(&canvas_).pixel(marker), kGray);
}

TEST_F(PolygonCanvasInteractionTest, SelectedPolygonIsDrawnWiderAndLighter)
{
  const segcore::SegmentId id = AddTriangle();
  const QImage normal = Render(&canvas_);
  set_.SelectSegment(id);
  const QImage selected = Render(&canvas_);
  // The top edge (y = 10) is two pixels wide when selected
  int normal_rows = 0;
  int selected_rows = 0;
  for (int y = 7; y <= 13; ++y)
  {
    normal_rows += normal.pixel(55, y) != kGray ? 1 : 0;
    selected_rows += selected.pixel(55, y) != kGray ? 1 : 0;
  }
  EXPECT_EQ(normal_rows, 1);
  EXPECT_EQ(selected_rows, 2);
  EXPECT_NE(normal.pixel(55, 10), selected.pixel(55, 10));
}

TEST_F(PolygonCanvasInteractionTest, HiddenPolygonsAreNotPaintedButPolygonBeingDrawnIs)
{
  AddTriangle();
  canvas_.SetPolygonsHidden(true);
  canvas_.SetDrawingMode(0);
  Click(&canvas_, QPointF(150, 150));
  Click(&canvas_, QPointF(190, 150));
  const QImage image = Render(&canvas_);
  EXPECT_EQ(image.pixel(55, 10), kGray);
  EXPECT_NE(image.pixel(170, 150), kGray);
}

TEST_F(PolygonCanvasInteractionTest, DraggedVertexIsPaintedAtCursor)
{
  set_.SelectSegment(AddTriangle());
  SendButton(&canvas_, QEvent::MouseButtonPress, QPointF(10, 10), Qt::LeftButton);
  SendMove(&canvas_, QPointF(40, 70), Qt::NoModifier, Qt::LeftButton);

  // Before the release the annotation is unchanged but the contour follows the cursor
  EXPECT_EQ(set_.GetSegments()[0].points, triangle_);
  const QImage image = Render(&canvas_);
  EXPECT_NE(image.pixel(40, 70), kGray);
  EXPECT_EQ(image.pixel(8, 12), kGray);

  SendButton(&canvas_, QEvent::MouseButtonRelease, QPointF(40, 70), Qt::LeftButton);
  EXPECT_EQ(set_.GetSegments()[0].points[0], (segcore::Point2D{40, 70}));
}

TEST_F(PolygonCanvasInteractionTest, EdgeMapOnlyShowsEdgesOnBlack)
{
  canvas_.setPixmap(StepPixmap());
  canvas_.SetEdgeMapOnly(true);
  const QImage image = Render(&canvas_);
  EXPECT_EQ(image.pixel(50, 20), qRgb(0, 0, 0));  // white image area is blanked
  EXPECT_GT(CountPixels(image, qRgb(255, 255, 255)), 0);
  for (int x = 0; x < image.width(); ++x)
    if (image.pixel(x, 20) == qRgb(255, 255, 255))
      EXPECT_NEAR(x, 32, 2);

  // Without edge map only the image is back; Snap to Edges alone draws no overlay
  canvas_.SetEdgeMapOnly(false);
  EXPECT_EQ(Render(&canvas_).pixel(50, 20), qRgb(255, 255, 255));
  canvas_.SetSnapToEdges(true);
  const QImage snap = Render(&canvas_);
  for (int x = 0; x < 64; ++x)
    EXPECT_EQ(snap.pixel(x, 20), x < 32 ? qRgb(0, 0, 0) : qRgb(255, 255, 255)) << x;
}

// Pixels of row y in [x0, x1] that are neither black nor white (an overlay was blended in)
int TintedPixels(const QImage& image, int y, int x0, int x1)
{
  int n = 0;
  for (int x = x0; x <= x1; ++x)
  {
    const QRgb p = image.pixel(x, y);
    if (p != qRgb(0, 0, 0) && p != qRgb(255, 255, 255))
      ++n;
  }
  return n;
}

TEST_F(PolygonCanvasInteractionTest, ShowEdgesDrawsTheOverlayWithIsothermOpacity)
{
  canvas_.setPixmap(StepPixmap());
  EXPECT_FALSE(canvas_.Edges().isValid());  // nothing needs the edge map yet
  EXPECT_EQ(TintedPixels(Render(&canvas_), 20, 0, 63), 0);

  canvas_.SetEdgesVisible(true);
  ASSERT_TRUE(canvas_.Edges().isValid());
  const QImage shown = Render(&canvas_);
  // One thin line at the step, nothing elsewhere
  EXPECT_EQ(TintedPixels(shown, 20, 0, 63), 1);
  EXPECT_EQ(TintedPixels(shown, 20, 30, 33), 1);
  // Partly transparent (default opacity 0.6): blended, not pure magenta
  bool blended = false;
  for (int x = 30; x <= 33; ++x)
    blended = blended ||
              (shown.pixel(x, 20) != qRgb(0, 0, 0) && shown.pixel(x, 20) != qRgb(255, 255, 255) &&
               shown.pixel(x, 20) != (EdgeDetector::OVERLAY_COLOR | 0xff000000));
  EXPECT_TRUE(blended);

  EdgeAssistSettings opaque;
  opaque.opacity = 1.0;
  canvas_.SetEdgeAssistSettings(opaque);
  EXPECT_GT(CountPixels(Render(&canvas_), EdgeDetector::OVERLAY_COLOR), 0);

  canvas_.SetEdgesVisible(false);
  EXPECT_EQ(TintedPixels(Render(&canvas_), 20, 0, 63), 0);
}

TEST_F(PolygonCanvasInteractionTest, EdgeMapIsCachedPerImageAndSettings)
{
  canvas_.setPixmap(StepPixmap());
  canvas_.SetEdgesVisible(true);
  const uint8_t* cached = canvas_.Edges().edge_map.data();
  // Painting and the other edge modes reuse the map
  Render(&canvas_);
  canvas_.SetSnapToEdges(true);
  canvas_.SetEdgeMapOnly(true);
  Render(&canvas_);
  canvas_.SetEdgeMapOnly(false);
  EXPECT_EQ(canvas_.Edges().edge_map.data(), cached);

  // A setting the edges do not depend on keeps it
  EdgeAssistSettings settings;
  settings.isotherm_step = 2.0;
  canvas_.SetEdgeAssistSettings(settings);
  EXPECT_EQ(canvas_.Edges().edge_map.data(), cached);

  // An edge parameter recomputes it at once
  settings.edge_algorithm = EdgeAssistSettings::kEdgeLoG;
  canvas_.SetEdgeAssistSettings(settings);
  ASSERT_TRUE(canvas_.Edges().isValid());
  EXPECT_NE(canvas_.Edges().edge_map.data(), cached);
  cached = canvas_.Edges().edge_map.data();

  // So does a new image
  canvas_.setPixmap(GrayPixmap(40, 30));
  ASSERT_TRUE(canvas_.Edges().isValid());
  EXPECT_NE(canvas_.Edges().edge_map.data(), cached);
  EXPECT_EQ(canvas_.Edges().width, 40);
  EXPECT_EQ(std::count(canvas_.Edges().edge_map.begin(), canvas_.Edges().edge_map.end(), 1), 0);

  // Without a mode that needs it a new image leaves it empty
  canvas_.SetEdgesVisible(false);
  canvas_.SetSnapToEdges(false);
  canvas_.setPixmap(StepPixmap());
  EXPECT_FALSE(canvas_.Edges().isValid());
}

TEST_F(PolygonCanvasInteractionTest, CannyEdgesUseTheTemperatureFileWhenEnabled)
{
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  // Uniform grey image; its temperature matrix has a step between columns 19 and 20
  const QString image_path = dir.filePath("frame.png");
  QImage grey(48, 32, QImage::Format_Grayscale8);
  grey.fill(128);
  ASSERT_TRUE(grey.save(image_path));
  QFile file(dir.filePath("frame.txt"));
  ASSERT_TRUE(file.open(QIODevice::WriteOnly | QIODevice::Text));
  for (int y = 0; y < grey.height(); ++y)
  {
    QByteArray line;
    for (int x = 0; x < grey.width(); ++x)
      line += (x < 20 ? "25.0" : "31.5") + QByteArray(" ");
    file.write(line.trimmed() + "\n");
  }
  file.close();

  EdgeAssistSettings settings = SharpEdgeAssistSettings();
  canvas_.SetEdgeAssistSettings(settings);
  canvas_.SetEdgesVisible(true);
  canvas_.setPixmap(QPixmap::fromImage(grey), image_path);
  const EdgeDetector::Result& edges = canvas_.Edges();
  ASSERT_TRUE(edges.isValid());
  EXPECT_TRUE(edges.from_temperature);
  for (int y = 0; y < edges.height; ++y)
  {
    int in_row = 0;
    for (int x = 0; x < edges.width; ++x)
      if (edges.edge_map[static_cast<size_t>(y) * edges.width + x])
      {
        ++in_row;
        EXPECT_NEAR(x, 19.5, 1.0);
      }
    EXPECT_EQ(in_row, 1) << "row " << y;
  }

  // Grey levels instead: the uniform image has no edges
  settings.edges_on_temperature = false;
  canvas_.SetEdgeAssistSettings(settings);
  EXPECT_FALSE(canvas_.Edges().from_temperature);
  EXPECT_EQ(std::count(canvas_.Edges().edge_map.begin(), canvas_.Edges().edge_map.end(), 1), 0);
}

TEST_F(PolygonCanvasInteractionTest, EdgeComputationWithoutImageIsSkipped)
{
  PolygonCanvas empty;
  empty.SetEdgeMapOnly(true);
  empty.SetSnapToEdges(true);
  empty.ComputeEdges();
  EXPECT_FALSE(empty.grab().isNull());
}

// --- Vertex rings for modifier gestures ---

TEST_F(PolygonCanvasInteractionTest, CtrlShowsDeleteRingOnVertexAndInsertRingsOnEdge)
{
  set_.SelectSegment(set_.AddSegment(0, {{20, 20}, {120, 20}, {120, 120}, {20, 120}}));
  const QRgb kRed = qRgb(255, 0, 0);
  const QRgb kGreen = qRgb(0, 200, 0);

  SendMove(&canvas_, QPointF(121, 119), Qt::ControlModifier);
  QImage image = Render(&canvas_);
  EXPECT_GT(CountPixels(image, kRed), 0);
  EXPECT_EQ(CountPixels(image, kGreen), 0);

  SendMove(&canvas_, QPointF(70, 22), Qt::ControlModifier);
  image = Render(&canvas_);
  EXPECT_EQ(CountPixels(image, kRed), 0);
  // Rings around both ends of the top edge
  bool left = false;
  bool right = false;
  for (int y = 0; y < 40; ++y)
    for (int x = 0; x < image.width(); ++x)
      if (image.pixel(x, y) == kGreen)
        (x < 70 ? left : right) = true;
  EXPECT_TRUE(left);
  EXPECT_TRUE(right);

  // Releasing Ctrl (a move without it) clears the rings
  SendMove(&canvas_, QPointF(70, 23));
  image = Render(&canvas_);
  EXPECT_EQ(CountPixels(image, kGreen), 0);
}

TEST_F(PolygonCanvasInteractionTest, CtrlShowsNoDeleteRingOnMinimalPolygon)
{
  set_.SelectSegment(AddTriangle());
  SendMove(&canvas_, QPointF(100, 100), Qt::ControlModifier);
  const QImage image = Render(&canvas_);
  EXPECT_EQ(CountPixels(image, qRgb(255, 0, 0)), 0);
  EXPECT_EQ(CountPixels(image, qRgb(0, 200, 0)), 0);
}

TEST_F(PolygonCanvasInteractionTest, CtrlShiftRingMarksNearestVertex)
{
  const QRgb kYellow = qRgb(255, 255, 0);
  // No polygon to edit: no ring
  SendMove(&canvas_, QPointF(95, 95), Qt::ControlModifier | Qt::ShiftModifier);
  EXPECT_EQ(CountPixels(Render(&canvas_), kYellow), 0);

  set_.SelectSegment(AddTriangle());
  SendMove(&canvas_, QPointF(96, 95), Qt::ControlModifier | Qt::ShiftModifier);
  QImage image = Render(&canvas_);
  ASSERT_GT(CountPixels(image, kYellow), 0);
  for (int y = 0; y < image.height(); ++y)
    for (int x = 0; x < image.width(); ++x)
      if (image.pixel(x, y) == kYellow)
        EXPECT_LE(std::hypot(x - 100, y - 100), 10.0) << x << "," << y;

  // Same for the polygon being drawn, which takes precedence over the selection
  canvas_.SetDrawingMode(0);
  Click(&canvas_, QPointF(150, 150));
  Click(&canvas_, QPointF(190, 150));
  SendMove(&canvas_, QPointF(188, 152), Qt::ControlModifier | Qt::ShiftModifier);
  image = Render(&canvas_);
  ASSERT_GT(CountPixels(image, kYellow), 0);
  for (int y = 0; y < image.height(); ++y)
    for (int x = 0; x < image.width(); ++x)
      if (image.pixel(x, y) == kYellow)
        EXPECT_LE(std::hypot(x - 190, y - 150), 10.0) << x << "," << y;
}

TEST_F(PolygonCanvasInteractionTest, LeavingCanvasClearsRings)
{
  set_.SelectSegment(set_.AddSegment(0, {{20, 20}, {120, 20}, {120, 120}, {20, 120}}));
  SendMove(&canvas_, QPointF(121, 119), Qt::ControlModifier);
  ASSERT_GT(CountPixels(Render(&canvas_), qRgb(255, 0, 0)), 0);
  QEvent leave(QEvent::Leave);
  QApplication::sendEvent(&canvas_, &leave);
  EXPECT_EQ(CountPixels(Render(&canvas_), qRgb(255, 0, 0)), 0);
}

TEST_F(PolygonCanvasInteractionTest, CtrlShiftReleasedWithoutKeysOnlyMovesVertex)
{
  // Polygon being drawn, nothing selected: a release handled as a plain click would add a point
  // (drawing mode) or select the polygon under the cursor
  canvas_.SetDrawingMode(0);
  for (const auto& p : triangle_)
    Click(&canvas_, QPointF(p.x, p.y));
  ASSERT_EQ(Selected(), segcore::kInvalidSegmentId);
  QSignalSpy changed(&canvas_, &PolygonCanvas::PolygonsChanged);

  // Pressed with Ctrl+Shift, released after both keys went up
  SendButton(&canvas_, QEvent::MouseButtonPress, QPointF(97, 97), Qt::LeftButton,
             Qt::ControlModifier | Qt::ShiftModifier);
  SendButton(&canvas_, QEvent::MouseButtonRelease, QPointF(97, 97), Qt::LeftButton);
  ASSERT_NE(set_.GetInProgress(), nullptr);
  const std::vector<segcore::Point2D> moved{{10, 10}, {100, 10}, {97, 97}};
  EXPECT_EQ(set_.GetInProgress()->points, moved);
  EXPECT_EQ(changed.count(), 1);
  EXPECT_EQ(Selected(), segcore::kInvalidSegmentId);
}

TEST_F(PolygonCanvasInteractionTest, CtrlShiftClickTooFarReportsInsteadOfMoving)
{
  set_.SelectSegment(AddTriangle());
  QSignalSpy messages(&canvas_, &PolygonCanvas::EdgeAssistMessage);
  Click(&canvas_, QPointF(60, 180), Qt::ControlModifier | Qt::ShiftModifier);
  EXPECT_EQ(set_.GetSegments()[0].points, triangle_);
  ASSERT_EQ(messages.count(), 1);
  EXPECT_TRUE(messages.last().at(0).toString().contains("no vertex close enough"));
}

// --- Zoom without a scroll area, artifacts ---

TEST(PolygonCanvasZoomTest, FitToWindowUsesParentOrOwnSize)
{
  QWidget parent;
  parent.resize(100, 50);
  auto* child = new PolygonCanvas(&parent);
  child->setPixmap(GrayPixmap(400, 400));
  child->FitToWindow();
  EXPECT_DOUBLE_EQ(child->GetZoom(), ViewTransform::FitScale(QSize(400, 400), QSize(100, 50)));

  PolygonCanvas alone;
  alone.FitToWindow();  // no image: nothing to fit
  EXPECT_DOUBLE_EQ(alone.GetZoom(), 1.0);
  alone.setPixmap(GrayPixmap(50, 50));
  alone.SetZoom(4.0);
  alone.FitToWindow();  // the canvas itself is 200x200 now
  EXPECT_DOUBLE_EQ(alone.GetZoom(), ViewTransform::FitScale(QSize(50, 50), QSize(200, 200)));
}

TEST(PolygonCanvasZoomTest, WheelZoomOutAndWithoutImage)
{
  PolygonCanvas canvas;
  SendWheel(&canvas, QPoint(5, 5), 120, Qt::ControlModifier);
  EXPECT_DOUBLE_EQ(canvas.GetZoom(), 1.0);  // no image: ignored
  canvas.setPixmap(GrayPixmap(100, 100));
  SendWheel(&canvas, QPoint(50, 50), -120, Qt::ControlModifier);
  EXPECT_DOUBLE_EQ(canvas.GetZoom(), 0.8);
  SendWheel(&canvas, QPoint(50, 50), 0, Qt::ControlModifier);
  EXPECT_DOUBLE_EQ(canvas.GetZoom(), 0.8);
}

TEST(PolygonCanvasArtifactTest, LoadArtifactShowsImageAndResetsDrag)
{
  PolygonCanvas canvas;
  segcore::AnnotationSet set;
  canvas.SetAnnotationSet(&set);
  canvas.SetZoom(2.0);
  segcore::Artifact artifact;
  segcore::ImageArtifact image;
  image.pixels = polyseg::Frame<segcore::Rgb24>(30, 20, segcore::Rgb24{10, 200, 30});
  artifact.payload = image;
  canvas.LoadArtifact(artifact);
  EXPECT_EQ(canvas.GetOriginalImageSize(), QSize(30, 20));
  EXPECT_EQ(canvas.size(), QSize(60, 40));
  EXPECT_EQ(canvas.GetPixmap().toImage().pixel(5, 5), qRgb(10, 200, 30));

  segcore::FloatArtifact data;
  data.data = polyseg::Frame<float>(8, 6, 0.5f);
  artifact.payload = data;
  canvas.SetSnapToEdges(true);
  canvas.SetLiveWireEnabled(true);
  canvas.LoadArtifact(artifact);
  EXPECT_EQ(canvas.GetOriginalImageSize(), QSize(8, 6));
  EXPECT_TRUE(canvas.WaitForEdgeField());
  canvas.SetAnnotationSet(nullptr);
}

TEST_F(PolygonCanvasLiveWireThrottleTest, PreviewIsPaintedAsGreenDashes)
{
  Move(QPoint(12, 16));
  ASSERT_FALSE(canvas_->LiveWirePreview().isEmpty());
  EXPECT_GT(CountPixels(Render(canvas_), qRgb(0, 255, 0)), 0);
}

class PolygonCanvasLiveWireInsertTest : public PolygonCanvasGradientSnapTest
{
 protected:
  void SetUp() override
  {
    PolygonCanvasGradientSnapTest::SetUp();
    canvas_->SetAnnotationSet(&set_);
    canvas_->SetLiveWireEnabled(true);
    // The right side lies on the step edge of the image
    id_ = set_.AddSegment(0, {{8, 2}, {20, 2}, {20, 18}, {8, 18}});
    set_.SelectSegment(id_);
  }
  void TearDown() override
  {
    canvas_->SetAnnotationSet(nullptr);
    PolygonCanvasGradientSnapTest::TearDown();
  }
  void Move(const QPoint& pos, Qt::KeyboardModifiers modifiers)
  {
    QMouseEvent ev(QEvent::MouseMove, QPointF(pos), canvas_->mapToGlobal(QPointF(pos)),
                   Qt::NoButton, Qt::NoButton, modifiers);
    QApplication::sendEvent(canvas_, &ev);
  }
  std::vector<segcore::Point2D> Points() const { return set_.GetSegment(id_)->points; }

  segcore::AnnotationSet set_;
  segcore::SegmentId id_ = segcore::kInvalidSegmentId;
};

TEST_F(PolygonCanvasLiveWireInsertTest, CtrlClickLeadsTheOutlineAlongTheEdges)
{
  const std::vector<segcore::Point2D> before = Points();
  QTest::mouseClick(canvas_, Qt::LeftButton, Qt::ControlModifier, QPoint(26, 10));
  const std::vector<segcore::Point2D> after = Points();
  // More than the clicked point: the way there and back follows the step
  ASSERT_GT(after.size(), before.size() + 1);
  EXPECT_EQ(std::count(after.begin(), after.end(), segcore::Point2D{26, 10}), 1);
  for (const segcore::Point2D& p : before)
    EXPECT_EQ(std::count(after.begin(), after.end(), p), 1);
  EXPECT_EQ(after.front(), before.front());
  EXPECT_EQ(after.back(), before.back());

  set_.Undo();
  EXPECT_EQ(Points(), before);
}

TEST_F(PolygonCanvasLiveWireInsertTest, EdgeBackToTheFirstVertex)
{
  set_.ReplacePoints({{id_, {{20, 18}, {8, 18}, {8, 2}, {20, 2}}}});
  const std::vector<segcore::Point2D> before = Points();
  QTest::mouseClick(canvas_, Qt::LeftButton, Qt::ControlModifier, QPoint(26, 10));
  const std::vector<segcore::Point2D> after = Points();
  ASSERT_GT(after.size(), before.size() + 1);
  EXPECT_TRUE(std::equal(before.begin(), before.end(), after.begin()));
}

TEST_F(PolygonCanvasLiveWireInsertTest, SimplifyProposalKeepsPointsOfTheNeighbour)
{
  set_.ReplacePoints({{id_, {{8, 2}, {14, 2.1}, {20, 2}, {20, 10}, {20, 18}, {8, 18}}}});
  set_.AddSegment(0, {{20, 2}, {30, 2}, {30, 10}, {20, 10}});
  set_.SelectSegment(id_);
  const PolygonCanvas::FitProposal proposal = canvas_->ComputeSimplifyProposal(true, 1.0);
  ASSERT_EQ(proposal.after.size(), 1u);
  // (14, 2.1) goes; (20, 10) lies on a straight line too, but the neighbour has it
  EXPECT_EQ(proposal.after[0].size(), 5u);
  EXPECT_EQ(
      std::count(proposal.after[0].begin(), proposal.after[0].end(), segcore::Point2D{20, 10}), 1);
  EXPECT_EQ(canvas_->ApplyFitProposal(proposal), 1);
  EXPECT_EQ(Points().size(), 5u);
  set_.Undo();
  EXPECT_EQ(Points().size(), 6u);
  EXPECT_EQ(canvas_->ComputeSimplifyProposal(false, 1.0).ids.size(), 2u);
}

TEST_F(PolygonCanvasLiveWireInsertTest, WithoutLiveWireOnePointIsInserted)
{
  canvas_->SetLiveWireEnabled(false);
  QTest::mouseClick(canvas_, Qt::LeftButton, Qt::ControlModifier, QPoint(26, 10));
  EXPECT_EQ(Points(),
            (std::vector<segcore::Point2D>{{8, 2}, {20, 2}, {26, 10}, {20, 18}, {8, 18}}));
}

TEST_F(PolygonCanvasLiveWireInsertTest, CtrlShowsBothPathsBeforeTheClick)
{
  Move(QPoint(26, 10), Qt::ControlModifier);
  canvas_->FlushLiveWirePreviewForTest();
  ASSERT_FALSE(canvas_->LiveWirePreview().isEmpty());
  ASSERT_FALSE(canvas_->LiveWireClosingPreview().isEmpty());
  EXPECT_EQ(canvas_->LiveWirePreview().front(), QPointF(20, 2));
  EXPECT_EQ(canvas_->LiveWirePreview().back(), QPointF(26, 10));
  EXPECT_EQ(canvas_->LiveWireClosingPreview().back(), QPointF(20, 18));

  // On a vertex Ctrl+click deletes: nothing to trace
  Move(QPoint(20, 2), Qt::ControlModifier);
  EXPECT_TRUE(canvas_->LiveWirePreview().isEmpty());

  Move(QPoint(26, 10), Qt::NoModifier);
  canvas_->FlushLiveWirePreviewForTest();
  EXPECT_TRUE(canvas_->LiveWirePreview().isEmpty());
}

class PolygonMoveTest : public testing::Test
{
 protected:
  void SetUp() override
  {
    canvas_.setPixmap(GrayPixmap(200, 200));
    canvas_.SetAnnotationSet(&set_);
    canvas_.show();
    a_ = set_.AddSegment(0, {{20, 20}, {80, 20}, {80, 80}, {20, 80}});
    b_ = set_.AddSegment(0, {{60, 60}, {120, 60}, {120, 120}, {60, 120}});
  }
  void TearDown() override { canvas_.SetAnnotationSet(nullptr); }

  void Send(QEvent::Type type, const QPoint& pos, Qt::KeyboardModifiers modifiers)
  {
    const Qt::MouseButton button = type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton;
    const Qt::MouseButtons buttons =
        type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton;
    QMouseEvent event(type, QPointF(pos), QPointF(canvas_.mapToGlobal(pos)), button, buttons,
                      modifiers);
    QApplication::sendEvent(&canvas_, &event);
  }
  void Drag(const QPoint& from, const QPoint& to)
  {
    Send(QEvent::MouseButtonPress, from, Qt::AltModifier);
    Send(QEvent::MouseMove, to, Qt::AltModifier);
    Send(QEvent::MouseButtonRelease, to, Qt::AltModifier);
  }
  segcore::Point2D First(segcore::SegmentId id) const { return set_.GetSegment(id)->points[0]; }

  segcore::AnnotationSet set_;
  PolygonCanvas canvas_;
  segcore::SegmentId a_ = 0;
  segcore::SegmentId b_ = 0;
};

TEST_F(PolygonMoveTest, AltDragMovesThePolygonAsOneStep)
{
  QSignalSpy changed(&canvas_, &PolygonCanvas::PolygonsChanged);
  Drag({40, 40}, {50, 45});
  EXPECT_EQ(First(a_), (segcore::Point2D{30, 25}));
  EXPECT_EQ(First(b_), (segcore::Point2D{60, 60}));
  EXPECT_EQ(set_.GetSelectedSegmentId(), a_);
  EXPECT_EQ(changed.count(), 1);
  canvas_.Undo();
  EXPECT_EQ(First(a_), (segcore::Point2D{20, 20}));
}

TEST_F(PolygonMoveTest, SelectedPolygonIsMovedFromUnderAnother)
{
  canvas_.SelectObject(a_);
  Drag({70, 70}, {80, 70});  // inside both, b is on top
  EXPECT_EQ(First(a_), (segcore::Point2D{30, 20}));
  EXPECT_EQ(First(b_), (segcore::Point2D{60, 60}));
}

TEST_F(PolygonMoveTest, StopsAtTheImageBorder)
{
  Drag({40, 40}, {0, 45});
  EXPECT_EQ(First(a_), (segcore::Point2D{0, 25}));
}

TEST_F(PolygonMoveTest, AltClickOnlySelects)
{
  QSignalSpy changed(&canvas_, &PolygonCanvas::PolygonsChanged);
  Drag({40, 40}, {41, 41});  // below the drag distance
  EXPECT_EQ(set_.GetSelectedSegmentId(), a_);
  EXPECT_EQ(First(a_), (segcore::Point2D{20, 20}));
  EXPECT_EQ(changed.count(), 0);
}

TEST_F(PolygonMoveTest, EscapeCancelsTheMove)
{
  Send(QEvent::MouseButtonPress, {40, 40}, Qt::AltModifier);
  Send(QEvent::MouseMove, {60, 60}, Qt::AltModifier);
  EXPECT_EQ(canvas_.cursor().shape(), Qt::SizeAllCursor);
  QTest::keyClick(&canvas_, Qt::Key_Escape);
  EXPECT_NE(canvas_.cursor().shape(), Qt::SizeAllCursor);
  Send(QEvent::MouseButtonRelease, {60, 60}, Qt::AltModifier);
  EXPECT_EQ(First(a_), (segcore::Point2D{20, 20}));
}

TEST_F(PolygonMoveTest, AltClickWhileDrawingMovesNoPolygon)
{
  canvas_.StartNewPolygon(0, Qt::red);
  QTest::mouseClick(&canvas_, Qt::LeftButton, Qt::NoModifier, {150, 150});
  ASSERT_NE(set_.GetInProgress(), nullptr);
  Drag({40, 40}, {40, 40});
  EXPECT_EQ(set_.GetInProgress()->points.size(), 1u);
  EXPECT_EQ(set_.GetSelectedSegmentId(), segcore::kInvalidSegmentId);
}

TEST_F(PolygonMoveTest, KeysMoveTheSelectedPolygonOnly)
{
  EXPECT_FALSE(canvas_.MoveSelectedPolygon({1, 0}));
  canvas_.SelectObject(b_);
  EXPECT_TRUE(canvas_.MoveSelectedPolygon({-10, 1}));
  EXPECT_EQ(First(b_), (segcore::Point2D{50, 61}));
  EXPECT_TRUE(canvas_.MoveSelectedPolygon({500, 0}));
  EXPECT_FALSE(canvas_.MoveSelectedPolygon({1, 0}));  // at the border: no empty undo step
  canvas_.SetReadOnly(true);
  EXPECT_FALSE(canvas_.MoveSelectedPolygon({-1, 0}));
  Drag({40, 40}, {60, 60});
  EXPECT_EQ(First(a_), (segcore::Point2D{20, 20}));
}

TEST_F(PolygonMoveTest, HiddenObjectIsNeitherSelectedNorHit)
{
  canvas_.SelectObject(b_);
  QSignalSpy selection(&canvas_, &PolygonCanvas::SelectionChanged);
  canvas_.SetObjectHidden(b_, true);
  EXPECT_GE(selection.count(), 1);
  EXPECT_EQ(set_.GetSelectedSegmentId(), segcore::kInvalidSegmentId);
  canvas_.SelectObject(b_);
  EXPECT_EQ(set_.GetSelectedSegmentId(), segcore::kInvalidSegmentId);
  canvas_.SelectPolygon({70, 70});
  EXPECT_EQ(set_.GetSelectedSegmentId(), a_);
  canvas_.SetObjectHidden(b_, false);
  canvas_.SelectPolygon({70, 70});
  EXPECT_EQ(set_.GetSelectedSegmentId(), b_);
  canvas_.SetObjectHidden(b_, true);
  canvas_.SetAnnotationSet(&set_);
  EXPECT_FALSE(canvas_.IsObjectHidden(b_));
}

class SharedEdgeTest : public PolygonMoveTest
{
 protected:
  // Neighbours with the common edge x = 80 between y = 20 and 80
  void SetUp() override
  {
    PolygonMoveTest::SetUp();
    set_.ClearAll();
    left_ = set_.AddSegment(0, {{20, 20}, {80, 20}, {80, 80}, {20, 80}});
    right_ = set_.AddSegment(0, {{80, 20}, {140, 20}, {140, 80}, {80, 80}});
  }
  void Click(const QPoint& pos, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
  {
    QTest::mouseClick(&canvas_, Qt::LeftButton, modifiers, pos);
  }
  void DragVertex(const QPoint& from, const QPoint& to)
  {
    Send(QEvent::MouseButtonPress, from, Qt::NoModifier);
    Send(QEvent::MouseMove, to, Qt::NoModifier);
    Send(QEvent::MouseButtonRelease, to, Qt::NoModifier);
  }
  using Points = std::vector<segcore::Point2D>;

  segcore::SegmentId left_ = 0;
  segcore::SegmentId right_ = 0;
};

TEST_F(SharedEdgeTest, PlacedPointsSnapToOtherPolygons)
{
  canvas_.StartNewPolygon(0, Qt::red);
  Click({23, 84});  // snapping is off
  canvas_.SetSnapToPolygons(true);
  Click({50, 84});    // edge
  Click({138, 83});   // vertex
  Click({100, 150});  // nothing near
  EXPECT_EQ(set_.GetInProgress()->points, (Points{{23, 84}, {50, 80}, {140, 80}, {100, 150}}));
}

TEST_F(SharedEdgeTest, HiddenPolygonsAreNotSnapTargets)
{
  canvas_.SetSnapToPolygons(true);
  canvas_.SetObjectHidden(left_, true);
  canvas_.StartNewPolygon(0, Qt::red);
  Click({50, 84});
  EXPECT_EQ(set_.GetInProgress()->points, (Points{{50, 84}}));
}

TEST_F(SharedEdgeTest, AltClickFollowsTheNeighbour)
{
  canvas_.SetSnapToPolygons(true);
  canvas_.StartNewPolygon(0, Qt::red);
  Click({20, 50});
  Click({50, 82}, Qt::AltModifier);
  EXPECT_EQ(set_.GetInProgress()->points, (Points{{20, 50}, {20, 80}, {50, 80}}));
  canvas_.Undo();  // one step
  EXPECT_EQ(set_.GetInProgress()->points, (Points{{20, 50}}));
  Click({50, 80}, Qt::AltModifier | Qt::ShiftModifier);
  EXPECT_EQ(set_.GetInProgress()->points,
            (Points{{20, 50}, {20, 20}, {80, 20}, {80, 80}, {50, 80}}));
}

TEST_F(SharedEdgeTest, TraceConnectsALastPointBesideTheOutline)
{
  canvas_.StartNewPolygon(0, Qt::red);
  Click({16, 50});
  Click({50, 80}, Qt::AltModifier);
  EXPECT_EQ(set_.GetInProgress()->points, (Points{{16, 50}, {20, 50}, {20, 80}, {50, 80}}));
}

TEST_F(SharedEdgeTest, TraceAwayFromAnOutlineOnlyExplains)
{
  QSignalSpy message(&canvas_, &PolygonCanvas::EdgeAssistMessage);
  canvas_.StartNewPolygon(0, Qt::red);
  Click({20, 50});
  Click({50, 150}, Qt::AltModifier);
  EXPECT_EQ(set_.GetInProgress()->points.size(), 1u);
  EXPECT_EQ(message.count(), 1);
}

TEST_F(SharedEdgeTest, TracePathIsShownWhileAltIsHeld)
{
  canvas_.StartNewPolygon(0, Qt::red);
  Click({20, 50});
  Send(QEvent::MouseMove, {50, 80}, Qt::NoModifier);
  const QImage before = canvas_.grab().toImage();
  QTest::keyPress(&canvas_, Qt::Key_Alt);
  const QImage held = canvas_.grab().toImage();
  EXPECT_NE(before, held);
  QTest::keyRelease(&canvas_, Qt::Key_Alt);
  EXPECT_EQ(canvas_.grab().toImage(), before);
}

TEST_F(SharedEdgeTest, SharedPointMovesInBothPolygonsAsOneStep)
{
  canvas_.SetMoveSharedPoints(true);
  canvas_.SetSnapToPolygons(true);  // the old place of the neighbour must not hold the point
  canvas_.SelectObject(left_);
  DragVertex({80, 80}, {84, 84});
  EXPECT_EQ(set_.GetSegment(left_)->points[2], (segcore::Point2D{84, 84}));
  EXPECT_EQ(set_.GetSegment(right_)->points[3], (segcore::Point2D{84, 84}));
  canvas_.Undo();
  EXPECT_EQ(set_.GetSegment(left_)->points[2], (segcore::Point2D{80, 80}));
  EXPECT_EQ(set_.GetSegment(right_)->points[3], (segcore::Point2D{80, 80}));
}

TEST_F(SharedEdgeTest, OnlyTheDraggedPolygonChangesByDefault)
{
  canvas_.SelectObject(left_);
  DragVertex({80, 80}, {90, 90});
  EXPECT_EQ(set_.GetSegment(left_)->points[2], (segcore::Point2D{90, 90}));
  EXPECT_EQ(set_.GetSegment(right_)->points[3], (segcore::Point2D{80, 80}));
}

// Objects with holes and parts: a_ is a square 20..160 with b_, 60..100, inside it.
class ObjectRingsTest : public PolygonMoveTest
{
 protected:
  void SetUp() override
  {
    PolygonMoveTest::SetUp();
    set_.LoadSegments({});
    a_ = set_.AddSegment(1, {{20, 20}, {160, 20}, {160, 160}, {20, 160}});
    b_ = set_.AddSegment(0, {{60, 60}, {100, 60}, {100, 100}, {60, 100}});
  }
  void Click(const QPoint& pos, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
  {
    QTest::mouseClick(&canvas_, Qt::LeftButton, modifiers, pos);
  }
  std::vector<segcore::Outline> Rings() const
  {
    return segcore::SplitRings(set_.GetSegment(a_)->points);
  }
  void JoinBoth()
  {
    canvas_.SelectObject(a_);
    canvas_.StartJoin();
    Click({80, 80});
  }
};

TEST_F(ObjectRingsTest, InnerPolygonBecomesAHole)
{
  QSignalSpy changed(&canvas_, &PolygonCanvas::PolygonsChanged);
  JoinBoth();
  EXPECT_FALSE(canvas_.IsJoinPending());
  ASSERT_EQ(set_.GetSegments().size(), 1u);
  EXPECT_EQ(changed.count(), 1);
  EXPECT_EQ(set_.GetSegments()[0].class_id, 1);
  EXPECT_EQ(segcore::PolygonDoubleArea(set_.GetSegments()[0].points) / 2.0, 18000.0);
  EXPECT_EQ(set_.GetSelectedSegmentId(), a_);

  Click({80, 80});  // through the hole
  EXPECT_EQ(set_.GetSelectedSegmentId(), segcore::kInvalidSegmentId);
  Click({40, 80});
  EXPECT_EQ(set_.GetSelectedSegmentId(), a_);
  canvas_.Undo();
  EXPECT_EQ(set_.GetSegments().size(), 2u);
}

TEST_F(ObjectRingsTest, TheInnerPolygonCanBeTheSelectedOne)
{
  canvas_.SelectObject(b_);
  canvas_.StartJoin();
  Click({40, 80});
  ASSERT_EQ(set_.GetSegments().size(), 1u);
  EXPECT_EQ(set_.GetSegments()[0].class_id, 0);
  EXPECT_FALSE(segcore::PointInPolygon(set_.GetSegments()[0].points, {80, 80}));
}

TEST_F(ObjectRingsTest, JoinCanFailOrBeCancelled)
{
  QSignalSpy message(&canvas_, &PolygonCanvas::EdgeAssistMessage);
  canvas_.StartJoin();  // nothing selected
  EXPECT_FALSE(canvas_.IsJoinPending());
  canvas_.SelectObject(a_);
  canvas_.StartJoin();
  Click({180, 180});  // no polygon there
  EXPECT_FALSE(canvas_.IsJoinPending());
  canvas_.StartJoin();
  QTest::keyClick(&canvas_, Qt::Key_Escape);
  EXPECT_FALSE(canvas_.IsJoinPending());
  EXPECT_EQ(set_.GetSelectedSegmentId(), a_);
  set_.AddSegment(0, {{150, 150}, {190, 150}, {190, 190}});
  canvas_.StartJoin();
  Click({182, 155});  // crosses a_
  EXPECT_EQ(set_.GetSegments().size(), 3u);
  EXPECT_EQ(message.count(), 7);
  canvas_.SetReadOnly(true);
  canvas_.StartJoin();
  EXPECT_FALSE(canvas_.IsJoinPending());
}

TEST_F(ObjectRingsTest, EveryVertexCanBeEdited)
{
  JoinBoth();
  // The ends of the bridge as well as the others
  for (const QPoint& from : {QPoint(20, 20), QPoint(60, 60), QPoint(100, 100)})
  {
    Send(QEvent::MouseButtonPress, from, Qt::NoModifier);
    Send(QEvent::MouseMove, from + QPoint(5, 5), Qt::NoModifier);
    Send(QEvent::MouseButtonRelease, from + QPoint(5, 5), Qt::NoModifier);
    ASSERT_EQ(Rings().size(), 2u) << from.x();
  }
  Click({130, 20}, Qt::ControlModifier);  // insert
  Click({65, 65}, Qt::ControlModifier);   // delete an end of the bridge
  ASSERT_EQ(Rings().size(), 2u);
  EXPECT_EQ(Rings()[0].size(), 5u);
  EXPECT_EQ(Rings()[1].size(), 3u);
}

TEST_F(ObjectRingsTest, BridgesAreNotDrawn)
{
  const QImage before = canvas_.grab().toImage();
  canvas_.SetFillPolygons(true);
  JoinBoth();
  canvas_.DeselectAll();
  const QImage after = canvas_.grab().toImage();
  EXPECT_EQ(after.pixelColor(80, 80), before.pixelColor(80, 80));  // the hole is not filled
  EXPECT_NE(after.pixelColor(130, 80), before.pixelColor(130, 80));
  EXPECT_EQ(after.pixelColor(40, 40), after.pixelColor(130, 80));  // on the bridge
}

TEST_F(ObjectRingsTest, SplitMakesPolygonsAgain)
{
  canvas_.SelectObject(a_);
  EXPECT_FALSE(canvas_.SplitSelectedPolygon());
  JoinBoth();
  EXPECT_TRUE(canvas_.SplitSelectedPolygon());
  ASSERT_EQ(set_.GetSegments().size(), 2u);
  EXPECT_EQ(set_.GetSegments()[0].points.size(), 4u);
  EXPECT_EQ(set_.GetSegments()[1].points.size(), 4u);
  EXPECT_EQ(set_.GetSelectedSegmentId(), a_);
}

TEST_F(ObjectRingsTest, LabelFileKeepsTheObject)
{
  JoinBoth();
  QTemporaryDir dir;
  const QString path = dir.filePath("a.txt");
  QString error;
  ASSERT_TRUE(canvas_.ExportAnnotations(path, 0, &error)) << error.toStdString();
  QFile file(path);
  ASSERT_TRUE(file.open(QIODevice::ReadOnly));
  EXPECT_EQ(file.readAll().count('\n'), 1);  // one line
  canvas_.LoadAnnotations(path, {Qt::red, Qt::green});
  ASSERT_EQ(set_.GetSegments().size(), 1u);
  EXPECT_EQ(segcore::SplitRings(set_.GetSegments()[0].points).size(), 2u);
}

// Click to Mask on a 200 x 200 image; the test answers the prompts itself.
class ClickToMaskTest : public PolygonMoveTest
{
 protected:
  void SetUp() override
  {
    PolygonMoveTest::SetUp();
    canvas_.SetClassColors({Qt::red, Qt::green});
    canvas_.StartNewPolygon(1, Qt::green);
    canvas_.SetClickToMask(true);
  }
  void Click(const QPoint& pos, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
  {
    QTest::mouseClick(&canvas_, Qt::LeftButton, modifiers, pos);
  }
  QJsonObject Prompt() const { return prompts_.last()[1].toJsonObject(); }
  void Answer(int offset = 0)
  {
    canvas_.SetPromptOutline(prompts_.last()[0].toInt() + offset,
                             {{0.5, 0.5}, {0.75, 0.5}, {0.75, 0.75}});
  }
  size_t Count() const { return set_.GetSegments().size(); }

  QSignalSpy prompts_{&canvas_, &PolygonCanvas::PromptChanged};
  QSignalSpy message_{&canvas_, &PolygonCanvas::EdgeAssistMessage};
  QSignalSpy mode_{&canvas_, &PolygonCanvas::ClickToMaskChanged};
};

TEST_F(ClickToMaskTest, ClicksDescribeTheObjectAndEnterAddsIt)
{
  QSignalSpy changed(&canvas_, &PolygonCanvas::PolygonsChanged);
  Click({180, 20}, Qt::ShiftModifier);  // nothing to remove from yet
  EXPECT_EQ(prompts_.count(), 0);
  Click({100, 50});  // on a polygon: not selected, no point drawn
  EXPECT_EQ(Prompt(), (QJsonObject{{"points", QJsonArray{QJsonArray{0.5, 0.25, 1}}}}));
  Click({150, 50}, Qt::ShiftModifier);
  EXPECT_EQ(Prompt()["points"].toArray()[1].toArray(), (QJsonArray{0.75, 0.25, 0}));
  EXPECT_EQ(set_.GetSelectedSegmentId(), segcore::kInvalidSegmentId);
  EXPECT_EQ(set_.GetInProgress(), nullptr);

  QTest::keyClick(&canvas_, Qt::Key_Return);  // not computed yet
  EXPECT_EQ(Count(), 2u);
  Answer(-1);  // of the first click
  EXPECT_TRUE(canvas_.PromptOutline().empty());
  const QImage before = canvas_.grab().toImage();
  Answer();
  EXPECT_EQ(canvas_.PromptOutline().size(), 3u);
  EXPECT_NE(canvas_.grab().toImage(), before);
  EXPECT_EQ(changed.count(), 0);

  QTest::keyClick(&canvas_, Qt::Key_Return);
  ASSERT_EQ(Count(), 3u);
  EXPECT_EQ(changed.count(), 1);
  EXPECT_EQ(set_.GetSegments()[2].class_id, 1);
  EXPECT_EQ(set_.GetSegments()[2].points[0], (segcore::Point2D{100, 100}));
  EXPECT_TRUE(set_.GetSegments()[2].selected);
  EXPECT_TRUE(canvas_.PromptOutline().empty());
  QTest::keyClick(&canvas_, Qt::Key_Return);  // nothing left to add
  EXPECT_EQ(Count(), 3u);
  EXPECT_TRUE(canvas_.IsClickToMask());
  canvas_.Undo();
  EXPECT_EQ(Count(), 2u);
}

TEST_F(ClickToMaskTest, DraggingGivesABoxAndRightClickAccepts)
{
  Click({10, 10});
  Send(QEvent::MouseButtonPress, {160, 140}, Qt::NoModifier);
  Send(QEvent::MouseMove, {100, 100}, Qt::NoModifier);
  canvas_.grab();
  Send(QEvent::MouseButtonRelease, {100, 100}, Qt::NoModifier);
  EXPECT_EQ(Prompt(), (QJsonObject{{"box", QJsonArray{0.5, 0.5, 0.8, 0.7}}}));
  Click({110, 110}, Qt::ShiftModifier);
  EXPECT_TRUE(Prompt().contains("box") && Prompt().contains("points"));
  Answer();
  canvas_.grab();
  QTest::mouseClick(&canvas_, Qt::RightButton, Qt::NoModifier, {5, 5});
  EXPECT_EQ(Count(), 3u);
}

TEST_F(ClickToMaskTest, UndoTakesBackClicksFirst)
{
  Send(QEvent::MouseButtonPress, {100, 100}, Qt::NoModifier);
  Send(QEvent::MouseMove, {160, 140}, Qt::NoModifier);
  Send(QEvent::MouseButtonRelease, {160, 140}, Qt::NoModifier);
  Click({110, 110});
  canvas_.Undo();
  EXPECT_FALSE(Prompt().contains("points"));
  EXPECT_EQ(prompts_.count(), 3);
  Answer();
  canvas_.Undo();
  EXPECT_TRUE(canvas_.PromptOutline().empty());
  EXPECT_EQ(prompts_.count(), 3);
  EXPECT_EQ(Count(), 2u);
}

TEST_F(ClickToMaskTest, EscapeDropsTheClicksThenLeaves)
{
  Click({100, 100});
  QTest::keyClick(&canvas_, Qt::Key_Escape);
  EXPECT_TRUE(canvas_.IsClickToMask());
  Answer();  // too late
  EXPECT_TRUE(canvas_.PromptOutline().empty());
  QTest::keyClick(&canvas_, Qt::Key_Escape);
  EXPECT_FALSE(canvas_.IsClickToMask());
  EXPECT_EQ(mode_.count(), 2);
  Click({150, 150});  // draws again
  ASSERT_NE(set_.GetInProgress(), nullptr);

  canvas_.SetClickToMask(true);  // refused while drawing
  EXPECT_FALSE(canvas_.IsClickToMask());
  EXPECT_FALSE(mode_.last()[0].toBool());
}

TEST_F(ClickToMaskTest, LeavingDuringAPressAddsNoPoint)
{
  Send(QEvent::MouseButtonPress, {150, 150}, Qt::NoModifier);
  canvas_.SetClickToMask(false);
  Send(QEvent::MouseButtonRelease, {150, 150}, Qt::NoModifier);
  EXPECT_EQ(set_.GetInProgress(), nullptr);
  EXPECT_EQ(prompts_.count(), 0);
}

TEST_F(ClickToMaskTest, AnotherImageAndReadOnlyDropTheClicks)
{
  Click({100, 100});
  segcore::AnnotationSet other;
  canvas_.SetAnnotationSet(&other);
  Answer();
  EXPECT_TRUE(canvas_.PromptOutline().empty());
  canvas_.SetAnnotationSet(&set_);

  Click({100, 100});
  canvas_.SetReadOnly(true);
  Answer();
  EXPECT_TRUE(canvas_.PromptOutline().empty());
  Click({100, 100});
  EXPECT_EQ(prompts_.count(), 2);
  canvas_.SetClickToMask(false);
  canvas_.SetClickToMask(true);
  EXPECT_FALSE(canvas_.IsClickToMask());
}

TEST(ClickToMaskClassTest, NeedsAClass)
{
  segcore::AnnotationSet set;
  PolygonCanvas canvas;
  canvas.setPixmap(GrayPixmap(200, 200));
  canvas.SetAnnotationSet(&set);
  canvas.show();
  canvas.SetClickToMask(true);
  QSignalSpy prompts(&canvas, &PolygonCanvas::PromptChanged);
  QSignalSpy message(&canvas, &PolygonCanvas::EdgeAssistMessage);
  QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, {100, 100});
  ASSERT_EQ(prompts.count(), 1);
  canvas.SetPromptOutline(prompts[0][0].toInt(), {{0.5, 0.5}, {0.75, 0.5}, {0.75, 0.75}});
  QTest::keyClick(&canvas, Qt::Key_Return);
  EXPECT_TRUE(set.GetSegments().empty());
  EXPECT_TRUE(message.last()[0].toString().contains("class"));
  EXPECT_FALSE(canvas.PromptOutline().empty());  // kept until a class is chosen
  canvas.StartNewPolygon(0, Qt::red);
  QTest::keyClick(&canvas, Qt::Key_Return);
  EXPECT_EQ(set.GetSegments().size(), 1u);
  canvas.SetAnnotationSet(nullptr);
}

// Value Wand on a 60 x 40 grey image: 50 with a 20 x 20 square of 200 and a 5 x 5 square of 120.
// The grey levels stand for 0 to 255, so that the values are the grey levels.
class ValueWandTest : public testing::Test
{
 protected:
  static constexpr int kWidth = 60;
  static constexpr int kHeight = 40;

  void SetUp() override
  {
    EdgeAssistSettings settings;
    settings.gray_t_min = 0.0;
    settings.gray_t_max = 255.0;
    settings.isotherm_step = 5.0;  // one wheel step is 1
    canvas_.SetEdgeAssistSettings(settings);
    canvas_.setPixmap(Squares());
    canvas_.SetAnnotationSet(&set_);
    canvas_.SetClassColors({Qt::red, Qt::green});
    canvas_.StartNewPolygon(1, Qt::green);
    canvas_.show();
    canvas_.SetValueWand(true);
  }
  void TearDown() override { canvas_.SetAnnotationSet(nullptr); }

  static QPixmap Squares(const QColor& background = QColor(50, 50, 50))
  {
    QImage image(kWidth, kHeight, QImage::Format_RGB32);
    image.fill(background);
    QPainter painter(&image);
    painter.fillRect(10, 10, 20, 20, QColor(200, 200, 200));
    painter.fillRect(45, 15, 5, 5, QColor(120, 120, 120));
    painter.end();
    return QPixmap::fromImage(image);
  }
  void Click(const QPoint& pos, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
  {
    QTest::mouseClick(&canvas_, Qt::LeftButton, modifiers, pos);
  }
  void DragBox(const QPoint& from, const QPoint& to)
  {
    for (const auto& [type, pos] :
         {std::pair(QEvent::MouseButtonPress, from), std::pair(QEvent::MouseMove, to),
          std::pair(QEvent::MouseButtonRelease, to)})
    {
      QMouseEvent event(type, QPointF(pos), QPointF(canvas_.mapToGlobal(pos)),
                        type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                        type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton,
                        Qt::NoModifier);
      QApplication::sendEvent(&canvas_, &event);
    }
  }
  void Wheel(int steps, Qt::KeyboardModifiers modifiers = Qt::ShiftModifier)
  {
    SendWheel(&canvas_, {20, 20}, steps * 120, modifiers);
  }
  double Area() const { return segcore::PolygonDoubleArea(canvas_.PromptOutline()) / 2.0; }
  QString Message() const { return message_.isEmpty() ? QString() : message_.last()[0].toString(); }

  segcore::AnnotationSet set_;
  PolygonCanvas canvas_;
  QSignalSpy message_{&canvas_, &PolygonCanvas::EdgeAssistMessage};
  QSignalSpy prompts_{&canvas_, &PolygonCanvas::PromptChanged};
  QSignalSpy mode_{&canvas_, &PolygonCanvas::ValueWandChanged};
};

TEST_F(ValueWandTest, ClickOutlinesTheObjectAndEnterAddsIt)
{
  QSignalSpy changed(&canvas_, &PolygonCanvas::PolygonsChanged);
  const QImage before = canvas_.grab().toImage();
  Click({20, 20});
  EXPECT_DOUBLE_EQ(Area(), 400.0);
  EXPECT_NE(canvas_.grab().toImage(), before);
  EXPECT_EQ(prompts_.count(), 0);  // no plugin is asked
  EXPECT_EQ(Message(),
            "Threshold 160 (Otsu 160 + 0, grey levels as 0 to 255). Shift+wheel changes it, Enter "
            "adds the polygon");
  EXPECT_EQ(changed.count(), 0);

  QTest::keyClick(&canvas_, Qt::Key_Return);
  ASSERT_EQ(set_.GetSegments().size(), 1u);
  EXPECT_EQ(set_.GetSegments()[0].class_id, 1);
  EXPECT_EQ(set_.GetSegments()[0].points.size(), 4u);
  EXPECT_EQ(changed.count(), 1);
  EXPECT_TRUE(canvas_.PromptOutline().empty());
  EXPECT_TRUE(canvas_.IsValueWand());

  // Below the threshold: everything around, with the square as a filled hole
  Click({59, 39});
  EXPECT_DOUBLE_EQ(Area(), static_cast<double>(kWidth * kHeight));
  QTest::mouseClick(&canvas_, Qt::RightButton, Qt::NoModifier, {5, 5});
  EXPECT_EQ(set_.GetSegments().size(), 2u);
  canvas_.Undo();
  EXPECT_EQ(set_.GetSegments().size(), 1u);
}

TEST_F(ValueWandTest, ShiftWheelChangesTheConstant)
{
  Click({20, 20});
  Click({47, 17});
  EXPECT_DOUBLE_EQ(Area(), 2400.0);  // 120 is below 160, with the background
  Wheel(-50);
  EXPECT_NEAR(canvas_.WandOffset(), -50.0, 1e-9);
  EXPECT_DOUBLE_EQ(Area(), 425.0);
  EXPECT_TRUE(Message().startsWith("Threshold 110 (Otsu 160 - 50,")) << Message().toStdString();
  // Horizontal, as some platforms report it
  QWheelEvent horizontal(QPointF(5, 5), QPointF(5, 5), QPoint(), QPoint(6000, 0), Qt::NoButton,
                         Qt::ShiftModifier, Qt::NoScrollPhase, false);
  QApplication::sendEvent(&canvas_, &horizontal);
  EXPECT_DOUBLE_EQ(canvas_.WandOffset(), 0.0);
  EXPECT_DOUBLE_EQ(Area(), 2400.0);

  // Small movements of a touchpad add up
  for (int i = 0; i < 3; ++i)
    SendWheel(&canvas_, {5, 5}, 40, Qt::ShiftModifier);
  EXPECT_NEAR(canvas_.WandOffset(), 1.0, 1e-9);

  // Plain and Ctrl+Shift wheel do what they did
  Wheel(1, Qt::NoModifier);
  Wheel(1, Qt::ControlModifier | Qt::ShiftModifier);
  EXPECT_NEAR(canvas_.WandOffset(), 1.0, 1e-9);
  EXPECT_GT(canvas_.GetZoom(), 1.0);
}

TEST_F(ValueWandTest, TheConstantStaysForTheNextImageUntilTheSettingChanges)
{
  Wheel(3);  // without a click only the constant is shown
  EXPECT_EQ(Message(), "Threshold = Otsu + 3");
  Click({20, 20});
  canvas_.setPixmap(Squares());
  EXPECT_TRUE(canvas_.PromptOutline().empty());
  EXPECT_NEAR(canvas_.WandOffset(), 3.0, 1e-9);
  Click({20, 20});
  EXPECT_TRUE(Message().startsWith("Threshold 163 (Otsu 160 + 3,")) << Message().toStdString();

  EdgeAssistSettings settings = canvas_.GetEdgeAssist().Settings();
  settings.snap_radius = 9.0;
  canvas_.SetEdgeAssistSettings(settings);
  EXPECT_NEAR(canvas_.WandOffset(), 3.0, 1e-9);
  settings.wand_offset = 100.0;  // above every value: the whole image is below
  canvas_.SetEdgeAssistSettings(settings);
  EXPECT_DOUBLE_EQ(canvas_.WandOffset(), 100.0);
  EXPECT_DOUBLE_EQ(Area(), 2400.0);
}

TEST_F(ValueWandTest, BoxLimitsThresholdAndRegion)
{
  DragBox({40, 10}, {55, 25});
  EXPECT_DOUBLE_EQ(Area(), 25.0);  // 120 is above the threshold of the box
  EXPECT_TRUE(Message().startsWith("Threshold 85.0 (Otsu 85.0")) << Message().toStdString();
  Click({20, 20});
  EXPECT_TRUE(Message().contains("inside the box"));
  Click({42, 12});
  EXPECT_DOUBLE_EQ(Area(), 225.0);
  canvas_.Undo();
  EXPECT_DOUBLE_EQ(Area(), 25.0);
  Wheel(100);
  EXPECT_TRUE(canvas_.PromptOutline().empty());
  EXPECT_TRUE(Message().contains("nothing in the box is above it")) << Message().toStdString();
  canvas_.Undo();
  QTest::keyClick(&canvas_, Qt::Key_Return);
  EXPECT_TRUE(set_.GetSegments().empty());

  DragBox({1, 1}, {8, 8});
  EXPECT_TRUE(Message().contains("no two different values")) << Message().toStdString();
}

TEST_F(ValueWandTest, UndoAndEscapeTakeBackClicks)
{
  Click({20, 20});
  Click({2, 2});
  EXPECT_DOUBLE_EQ(Area(), 2400.0);
  canvas_.Undo();
  EXPECT_DOUBLE_EQ(Area(), 400.0);
  Click({2, 2}, Qt::ShiftModifier);  // nothing to exclude in this mode
  EXPECT_DOUBLE_EQ(Area(), 400.0);
  EXPECT_TRUE(Message().contains("Shift+click removes nothing"));
  QTest::keyClick(&canvas_, Qt::Key_Escape);
  EXPECT_TRUE(canvas_.PromptOutline().empty());
  EXPECT_TRUE(canvas_.IsValueWand());
  QTest::keyClick(&canvas_, Qt::Key_Escape);
  EXPECT_FALSE(canvas_.IsValueWand());
  Wheel(1);
  EXPECT_DOUBLE_EQ(canvas_.WandOffset(), 0.0);
}

TEST_F(ValueWandTest, OnlyOneOfWandAndClickToMaskIsOn)
{
  QSignalSpy mask(&canvas_, &PolygonCanvas::ClickToMaskChanged);
  Click({20, 20});
  canvas_.SetClickToMask(true);
  EXPECT_TRUE(canvas_.IsClickToMask());
  EXPECT_FALSE(canvas_.IsValueWand());
  EXPECT_TRUE(canvas_.PromptOutline().empty());
  ASSERT_EQ(mode_.count(), 2);
  EXPECT_FALSE(mode_.last()[0].toBool());
  canvas_.SetValueWand(false);  // off already: the other mode stays
  EXPECT_TRUE(canvas_.IsClickToMask());
  canvas_.SetValueWand(true);
  EXPECT_FALSE(canvas_.IsClickToMask());
  ASSERT_EQ(mask.count(), 2);
  EXPECT_FALSE(mask.last()[0].toBool());

  canvas_.SetReadOnly(true);
  Wheel(1);
  EXPECT_DOUBLE_EQ(canvas_.WandOffset(), 0.0);
  canvas_.SetValueWand(false);
  canvas_.SetValueWand(true);
  EXPECT_FALSE(canvas_.IsValueWand());
  EXPECT_FALSE(mode_.last()[0].toBool());
}

TEST_F(ValueWandTest, ColourImageWithoutDataGetsAMessage)
{
  canvas_.setPixmap(Squares(QColor(200, 30, 30)));
  Click({20, 20});
  EXPECT_TRUE(canvas_.PromptOutline().empty());
  EXPECT_TRUE(Message().contains("colour image has no values")) << Message().toStdString();
}

TEST_F(ValueWandTest, UsesTheTemperatureFile)
{
  QTemporaryDir dir;
  QFile file(dir.filePath("a.txt"));
  ASSERT_TRUE(file.open(QIODevice::WriteOnly));
  for (int y = 0; y < kHeight; ++y)
  {
    for (int x = 0; x < kWidth; ++x)
      file.write(x >= 30 && y >= 20 ? "31.5 " : "22.5 ");
    file.write("\n");
  }
  file.close();
  canvas_.setPixmap(Squares(QColor(200, 30, 30)), dir.filePath("a.png"));
  EdgeAssistSettings settings = canvas_.GetEdgeAssist().Settings();
  settings.isotherm_step = 0.5;
  settings.wand_offset = 2.2;
  canvas_.SetEdgeAssistSettings(settings);
  Click({40, 30});
  EXPECT_DOUBLE_EQ(Area(), 600.0);
  EXPECT_TRUE(Message().startsWith(QStringLiteral("Threshold 29.2 \u00B0C (Otsu 27.0 + 2.2). ")))
      << Message().toStdString();
}

TEST_F(ValueWandTest, UsesPixelValuesWithTheirUnitAndSkipsNoData)
{
  auto values = std::make_shared<PixelValues>();
  values->width = kWidth;
  values->height = kHeight;
  values->unit = "K";
  values->isoline_step = 0.05;
  for (int i = 0; i < kWidth * kHeight; ++i)
    values->values.push_back(i % kWidth < 20 ? 0.25f : 0.75f);
  values->values[30] = std::numeric_limits<float>::quiet_NaN();
  segcore::ImageArtifact image;
  image.pixels = polyseg::Frame<segcore::Rgb24>(kWidth, kHeight, segcore::Rgb24{10, 200, 30});
  segcore::Artifact artifact;
  artifact.payload = image;
  canvas_.SetPixelValues(values);
  canvas_.LoadArtifact(artifact);
  Click({40, 20});
  EXPECT_NEAR(Area(), 1599.0, 0.5);  // without the pixel at the border, simplified
  EXPECT_TRUE(Message().startsWith("Threshold 0.500 K (Otsu 0.500 + 0.000). "))
      << Message().toStdString();
  canvas_.Undo();
  ClickAt(&canvas_, {30, 0});
  EXPECT_TRUE(canvas_.PromptOutline().empty());
  EXPECT_TRUE(Message().contains("there is no value at this place")) << Message().toStdString();
}
