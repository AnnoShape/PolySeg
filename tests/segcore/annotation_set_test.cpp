#include <gtest/gtest.h>
#include <segcore/annotation_set.h>
#include <segcore/rings.h>

#include <algorithm>

using namespace segcore;

class AnnotationSetTest : public ::testing::Test
{
 protected:
  AnnotationSet set_;
};

// --- Lifecycle ---

TEST_F(AnnotationSetTest, BeginSegmentReturnsValidId)
{
  SegmentId id = set_.BeginSegment(0);
  EXPECT_NE(id, kInvalidSegmentId);
}

TEST_F(AnnotationSetTest, AddPointGrowsInProgress)
{
  SegmentId id = set_.BeginSegment(0);
  set_.AddPoint(id, {10, 20});
  set_.AddPoint(id, {30, 40});
  const Segment* ip = set_.GetInProgress();
  ASSERT_NE(ip, nullptr);
  EXPECT_EQ(ip->points.size(), 2u);
}

TEST_F(AnnotationSetTest, CommitSegmentWithEnoughPoints)
{
  SegmentId id = set_.BeginSegment(0);
  set_.AddPoint(id, {0, 0});
  set_.AddPoint(id, {10, 0});
  set_.AddPoint(id, {5, 10});
  EXPECT_TRUE(set_.CommitSegment(id));
  EXPECT_EQ(set_.GetSegments().size(), 1u);
  EXPECT_EQ(set_.GetInProgress(), nullptr);
}

TEST_F(AnnotationSetTest, CommitSegmentWithTooFewPoints)
{
  SegmentId id = set_.BeginSegment(0);
  set_.AddPoint(id, {0, 0});
  set_.AddPoint(id, {10, 0});
  EXPECT_FALSE(set_.CommitSegment(id));
  EXPECT_TRUE(set_.GetSegments().empty());
}

TEST_F(AnnotationSetTest, DeleteSegmentRemovesIt)
{
  SegmentId id = set_.BeginSegment(0);
  set_.AddPoint(id, {0, 0});
  set_.AddPoint(id, {10, 0});
  set_.AddPoint(id, {5, 10});
  set_.CommitSegment(id);
  set_.DeleteSegment(id);
  EXPECT_TRUE(set_.GetSegments().empty());
}

TEST_F(AnnotationSetTest, ClearAllEmptiesEverything)
{
  SegmentId id = set_.BeginSegment(0);
  set_.AddPoint(id, {0, 0});
  set_.AddPoint(id, {10, 0});
  set_.AddPoint(id, {5, 10});
  set_.CommitSegment(id);
  set_.ClearAll();
  EXPECT_TRUE(set_.GetSegments().empty());
  EXPECT_EQ(set_.GetInProgress(), nullptr);
}

TEST_F(AnnotationSetTest, DeleteAllSegmentsIsOneUndoableStep)
{
  SegmentId first = set_.AddSegment(0, {{0, 0}, {10, 0}, {5, 10}});
  SegmentId second = set_.AddSegment(1, {{20, 0}, {30, 0}, {25, 10}});
  set_.SelectSegment(second);
  SegmentId drawing = set_.BeginSegment(0);
  set_.AddPoint(drawing, {1, 1});

  set_.DeleteAllSegments();
  EXPECT_TRUE(set_.GetSegments().empty());
  EXPECT_EQ(set_.GetInProgress(), nullptr);
  EXPECT_EQ(set_.GetSelectedSegmentId(), kInvalidSegmentId);
  ASSERT_TRUE(set_.CanUndo());

  set_.Undo();
  ASSERT_EQ(set_.GetSegments().size(), 2u);
  EXPECT_EQ(set_.GetSegments()[0].id, first);
  EXPECT_EQ(set_.GetSegments()[1].id, second);
  EXPECT_EQ(set_.GetSegments()[1].class_id, 1);
  EXPECT_FALSE(set_.GetSegments()[1].selected);

  set_.Redo();
  EXPECT_TRUE(set_.GetSegments().empty());
}

TEST_F(AnnotationSetTest, DeleteAllSegmentsWithoutSegmentsAddsNoHistory)
{
  set_.DeleteAllSegments();
  EXPECT_FALSE(set_.CanUndo());
}

TEST_F(AnnotationSetTest, RepeatedDeleteAllSegmentsNeedsOneUndo)
{
  Segment loaded;
  loaded.class_id = 0;
  loaded.points = {{0, 0}, {10, 0}, {5, 10}};
  set_.LoadSegments({loaded});

  set_.DeleteAllSegments();
  set_.DeleteAllSegments();
  set_.Undo();

  EXPECT_EQ(set_.GetSegments().size(), 1u);
  EXPECT_FALSE(set_.CanUndo());
}

// --- Point editing ---

TEST_F(AnnotationSetTest, MovePointUpdatesPosition)
{
  SegmentId id = set_.BeginSegment(0);
  set_.AddPoint(id, {0, 0});
  set_.AddPoint(id, {10, 0});
  set_.AddPoint(id, {5, 10});
  set_.CommitSegment(id);
  set_.MovePoint(id, 0, {99, 99});
  const Segment* seg = set_.GetSegment(id);
  ASSERT_NE(seg, nullptr);
  EXPECT_EQ(seg->points[0].x, 99);
  EXPECT_EQ(seg->points[0].y, 99);
}

TEST_F(AnnotationSetTest, RemovePointShrinks)
{
  SegmentId id = set_.BeginSegment(0);
  set_.AddPoint(id, {0, 0});
  set_.AddPoint(id, {10, 0});
  set_.AddPoint(id, {5, 10});
  set_.AddPoint(id, {5, 20});
  set_.CommitSegment(id);
  set_.RemovePoint(id, 0);
  const Segment* seg = set_.GetSegment(id);
  ASSERT_NE(seg, nullptr);
  EXPECT_EQ(seg->points.size(), 3u);
}

TEST_F(AnnotationSetTest, RemovePointKeepsMinimalCommittedPolygon)
{
  SegmentId id = set_.BeginSegment(0);
  set_.AddPoint(id, {0, 0});
  set_.AddPoint(id, {10, 0});
  set_.AddPoint(id, {5, 10});
  set_.CommitSegment(id);
  set_.RemovePoint(id, 0);
  const Segment* seg = set_.GetSegment(id);
  ASSERT_NE(seg, nullptr);
  EXPECT_EQ(seg->points.size(), 3u);
}

TEST_F(AnnotationSetTest, RemovePointWorksOnInProgressAndUndoes)
{
  SegmentId id = set_.BeginSegment(0);
  set_.AddPoint(id, {0, 0});
  set_.AddPoint(id, {10, 0});
  set_.RemovePoint(id, 0);
  ASSERT_NE(set_.GetInProgress(), nullptr);
  ASSERT_EQ(set_.GetInProgress()->points.size(), 1u);
  EXPECT_EQ(set_.GetInProgress()->points[0].x, 10);

  set_.Undo();
  ASSERT_EQ(set_.GetInProgress()->points.size(), 2u);
  EXPECT_EQ(set_.GetInProgress()->points[0].x, 0);
}

TEST_F(AnnotationSetTest, LoadSegmentsIsNotUndoable)
{
  Segment loaded;
  loaded.class_id = 2;
  loaded.points = {{0, 0}, {10, 0}, {5, 10}};
  set_.LoadSegments({loaded, loaded});
  ASSERT_EQ(set_.GetSegments().size(), 2u);
  EXPECT_NE(set_.GetSegments()[0].id, set_.GetSegments()[1].id);
  EXPECT_EQ(set_.GetSegments()[0].class_id, 2);
  EXPECT_FALSE(set_.CanUndo());
}

TEST_F(AnnotationSetTest, LoadSegmentsReplacesStateAndClearsHistory)
{
  SegmentId old_id = set_.AddSegment(0, {{0, 0}, {10, 0}, {5, 10}});
  set_.SelectSegment(old_id);
  SegmentId drawing = set_.BeginSegment(1);
  set_.AddPoint(drawing, {1, 1});
  ASSERT_TRUE(set_.CanUndo());

  Segment loaded;
  loaded.class_id = 4;
  loaded.points = {{20, 20}, {30, 20}, {25, 30}};
  set_.LoadSegments({loaded});

  ASSERT_EQ(set_.GetSegments().size(), 1u);
  EXPECT_EQ(set_.GetSegments()[0].class_id, 4);
  EXPECT_EQ(set_.GetSegment(old_id), nullptr);
  EXPECT_EQ(set_.GetInProgress(), nullptr);
  EXPECT_EQ(set_.GetSelectedSegmentId(), kInvalidSegmentId);
  EXPECT_FALSE(set_.GetSegments()[0].selected);
  EXPECT_FALSE(set_.CanUndo());
  EXPECT_FALSE(set_.CanRedo());
}

TEST_F(AnnotationSetTest, ReplacePointsUndoesAndRedoesAsOneStep)
{
  SegmentId a = set_.AddSegment(0, {{0, 0}, {10, 0}, {5, 10}});
  SegmentId drawing = set_.BeginSegment(0);
  set_.AddPoint(drawing, {1, 1});

  set_.ReplacePoints({{a, {{0, 0}, {20, 0}, {10, 20}, {0, 20}}}, {drawing, {{2, 2}, {3, 3}}}});
  ASSERT_EQ(set_.GetSegment(a)->points.size(), 4u);
  ASSERT_EQ(set_.GetInProgress()->points.size(), 2u);

  set_.Undo();
  EXPECT_EQ(set_.GetSegment(a)->points.size(), 3u);
  ASSERT_EQ(set_.GetInProgress()->points.size(), 1u);
  EXPECT_EQ(set_.GetInProgress()->points[0].x, 1);

  set_.Redo();
  EXPECT_EQ(set_.GetSegment(a)->points.size(), 4u);
  EXPECT_EQ(set_.GetInProgress()->points.size(), 2u);
}

TEST_F(AnnotationSetTest, ReplacePointsSkipsNoOpUnknownAndDegenerateUpdates)
{
  SegmentId a = set_.AddSegment(0, {{0, 0}, {10, 0}, {5, 10}});  // the only undo step

  set_.ReplacePoints({{a, {{0, 0}, {10, 0}, {5, 10}}}});        // identical
  set_.ReplacePoints({{a + 100, {{0, 0}, {1, 0}, {0, 1}}}});    // unknown id
  set_.ReplacePoints({{a, {{0, 0}, {10, 0}}}});                 // would leave 2 points
  EXPECT_EQ(set_.GetSegment(a)->points.size(), 3u);

  set_.Undo();  // undoes the AddSegment, not a ReplacePoints
  EXPECT_EQ(set_.GetSegment(a), nullptr);
}

TEST_F(AnnotationSetTest, RedoKeepsSelectionConsistent)
{
  SegmentId id = set_.AddSegment(0, {{0, 0}, {10, 0}, {5, 10}});
  set_.SelectSegment(id);
  set_.DeleteSegment(id);
  set_.Undo();
  set_.Redo();
  EXPECT_EQ(set_.GetSegment(id), nullptr);
  EXPECT_EQ(set_.GetSelectedSegmentId(), kInvalidSegmentId);
}

TEST_F(AnnotationSetTest, AddSegmentKeepsInProgressAndUndoesInOneStep)
{
  SegmentId drawing = set_.BeginSegment(0);
  set_.AddPoint(drawing, {1, 1});

  SegmentId added = set_.AddSegment(3, {{0, 0}, {10, 0}, {5, 10}});
  ASSERT_NE(added, kInvalidSegmentId);
  ASSERT_NE(set_.GetInProgress(), nullptr);
  EXPECT_EQ(set_.GetInProgress()->id, drawing);
  EXPECT_EQ(set_.GetInProgress()->points.size(), 1u);
  ASSERT_NE(set_.GetSegment(added), nullptr);
  EXPECT_EQ(set_.GetSegment(added)->class_id, 3);

  set_.Undo();
  EXPECT_EQ(set_.GetSegment(added), nullptr);
  ASSERT_NE(set_.GetInProgress(), nullptr);
  EXPECT_EQ(set_.GetInProgress()->points.size(), 1u);
}

TEST_F(AnnotationSetTest, AddSegmentRejectsDegeneratePolygon)
{
  EXPECT_EQ(set_.AddSegment(0, {{0, 0}, {10, 0}}), kInvalidSegmentId);
  EXPECT_TRUE(set_.GetSegments().empty());
}

// --- Class change ---

TEST_F(AnnotationSetTest, SetSegmentClassChangesClassAndKeepsPointsAndSelection)
{
  SegmentId id = set_.AddSegment(1, {{0, 0}, {10, 0}, {5, 10}});
  set_.SelectSegment(id);
  EXPECT_TRUE(set_.SetSegmentClass(id, 4));
  const Segment* seg = set_.GetSegment(id);
  ASSERT_NE(seg, nullptr);
  EXPECT_EQ(seg->class_id, 4);
  EXPECT_EQ(seg->points.size(), 3u);
  EXPECT_EQ(set_.GetSelectedSegmentId(), id);
  EXPECT_TRUE(seg->selected);
}

TEST_F(AnnotationSetTest, SetSegmentClassUndoesAndRedoesAsOneStep)
{
  SegmentId id = set_.AddSegment(1, {{0, 0}, {10, 0}, {5, 10}});
  set_.SelectSegment(id);
  ASSERT_TRUE(set_.SetSegmentClass(id, 4));

  set_.Undo();
  ASSERT_NE(set_.GetSegment(id), nullptr);
  EXPECT_EQ(set_.GetSegment(id)->class_id, 1);
  EXPECT_EQ(set_.GetSelectedSegmentId(), id);
  EXPECT_TRUE(set_.CanUndo());  // AddSegment is still there: the change was a single step

  set_.Redo();
  EXPECT_EQ(set_.GetSegment(id)->class_id, 4);
  EXPECT_FALSE(set_.CanRedo());
}

TEST_F(AnnotationSetTest, SetSegmentClassIgnoresUnknownIdAndInProgressSegment)
{
  SegmentId id = set_.AddSegment(1, {{0, 0}, {10, 0}, {5, 10}});
  SegmentId drawing = set_.BeginSegment(2);
  set_.AddPoint(drawing, {1, 1});
  set_.Undo();  // leaves one undo step (AddSegment) and one redo step (AddPoint)
  ASSERT_TRUE(set_.CanRedo());

  EXPECT_FALSE(set_.SetSegmentClass(id + 100, 4));
  EXPECT_FALSE(set_.SetSegmentClass(kInvalidSegmentId, 4));
  EXPECT_FALSE(set_.SetSegmentClass(drawing, 4));
  EXPECT_EQ(set_.GetSegment(id)->class_id, 1);
  ASSERT_NE(set_.GetInProgress(), nullptr);
  EXPECT_EQ(set_.GetInProgress()->class_id, 2);
  // Nothing was recorded: the redo history survives
  EXPECT_TRUE(set_.CanRedo());
}

TEST_F(AnnotationSetTest, SetSegmentClassToSameClassRecordsNothing)
{
  SegmentId id = set_.AddSegment(1, {{0, 0}, {10, 0}, {5, 10}});
  set_.Undo();
  set_.Redo();
  ASSERT_TRUE(set_.CanUndo());
  EXPECT_FALSE(set_.SetSegmentClass(id, 1));
  set_.Undo();  // removes the segment: no extra step was recorded before it
  EXPECT_EQ(set_.GetSegment(id), nullptr);
  EXPECT_FALSE(set_.CanUndo());
}

TEST_F(AnnotationSetTest, UndoDropsSelectionOfRemovedSegment)
{
  SegmentId id = set_.AddSegment(0, {{0, 0}, {10, 0}, {5, 10}});
  set_.SelectSegment(id);
  set_.Undo();
  EXPECT_EQ(set_.GetSelectedSegmentId(), kInvalidSegmentId);
}

TEST_F(AnnotationSetTest, UndoDeleteRestoresSegmentUnselected)
{
  SegmentId id = set_.AddSegment(0, {{0, 0}, {10, 0}, {5, 10}});
  set_.SelectSegment(id);
  set_.DeleteSegment(id);
  set_.Undo();
  const Segment* seg = set_.GetSegment(id);
  ASSERT_NE(seg, nullptr);
  EXPECT_FALSE(seg->selected);
  EXPECT_EQ(set_.GetSelectedSegmentId(), kInvalidSegmentId);
}

TEST_F(AnnotationSetTest, InsertPointInsertsAtIndex)
{
  SegmentId id = set_.BeginSegment(0);
  set_.AddPoint(id, {0, 0});
  set_.AddPoint(id, {10, 0});
  set_.AddPoint(id, {5, 10});
  set_.CommitSegment(id);
  set_.InsertPoint(id, 1, {99, 99});
  const Segment* seg = set_.GetSegment(id);
  ASSERT_NE(seg, nullptr);
  EXPECT_EQ(seg->points[1].x, 99);
  EXPECT_EQ(seg->points.size(), 4u);
}

// --- Selection ---

TEST_F(AnnotationSetTest, SelectSegment)
{
  SegmentId id = set_.BeginSegment(0);
  set_.AddPoint(id, {0, 0});
  set_.AddPoint(id, {10, 0});
  set_.AddPoint(id, {5, 10});
  set_.CommitSegment(id);
  set_.SelectSegment(id);
  EXPECT_EQ(set_.GetSelectedSegmentId(), id);
  const Segment* seg = set_.GetSegment(id);
  ASSERT_NE(seg, nullptr);
  EXPECT_TRUE(seg->selected);
}

TEST_F(AnnotationSetTest, DeselectAll)
{
  SegmentId id = set_.BeginSegment(0);
  set_.AddPoint(id, {0, 0});
  set_.AddPoint(id, {10, 0});
  set_.AddPoint(id, {5, 10});
  set_.CommitSegment(id);
  set_.SelectSegment(id);
  set_.DeselectAll();
  EXPECT_EQ(set_.GetSelectedSegmentId(), kInvalidSegmentId);
}

// --- Copy/Paste ---

TEST_F(AnnotationSetTest, HasClipboardFalseInitially)
{
  EXPECT_FALSE(set_.HasClipboard());
}

TEST_F(AnnotationSetTest, CopyAndPaste)
{
  SegmentId id = set_.BeginSegment(2);
  set_.AddPoint(id, {0, 0});
  set_.AddPoint(id, {10, 0});
  set_.AddPoint(id, {5, 10});
  set_.CommitSegment(id);
  set_.CopySegment(id);
  EXPECT_TRUE(set_.HasClipboard());
  SegmentId pasted_id = set_.PasteSegment();
  EXPECT_NE(pasted_id, kInvalidSegmentId);
  EXPECT_NE(pasted_id, id);
  EXPECT_EQ(set_.GetSegments().size(), 2u);
  const Segment* pasted = set_.GetSegment(pasted_id);
  ASSERT_NE(pasted, nullptr);
  EXPECT_EQ(pasted->class_id, 2);
  EXPECT_EQ(pasted->points.size(), 3u);
}

// --- Undo/Redo ---

TEST_F(AnnotationSetTest, UndoAddPoint)
{
  SegmentId id = set_.BeginSegment(0);
  set_.AddPoint(id, {0, 0});
  set_.AddPoint(id, {10, 0});
  EXPECT_TRUE(set_.CanUndo());
  set_.Undo();
  const Segment* ip = set_.GetInProgress();
  ASSERT_NE(ip, nullptr);
  EXPECT_EQ(ip->points.size(), 1u);
}

TEST_F(AnnotationSetTest, UndoCommitRestoresInProgress)
{
  SegmentId id = set_.BeginSegment(0);
  set_.AddPoint(id, {0, 0});
  set_.AddPoint(id, {10, 0});
  set_.AddPoint(id, {5, 10});
  set_.CommitSegment(id);
  EXPECT_EQ(set_.GetSegments().size(), 1u);
  set_.Undo();
  EXPECT_TRUE(set_.GetSegments().empty());
  EXPECT_NE(set_.GetInProgress(), nullptr);
}

TEST_F(AnnotationSetTest, UndoDelete)
{
  SegmentId id = set_.BeginSegment(0);
  set_.AddPoint(id, {0, 0});
  set_.AddPoint(id, {10, 0});
  set_.AddPoint(id, {5, 10});
  set_.CommitSegment(id);
  set_.DeleteSegment(id);
  EXPECT_TRUE(set_.GetSegments().empty());
  set_.Undo();
  EXPECT_EQ(set_.GetSegments().size(), 1u);
}

TEST_F(AnnotationSetTest, UndoThenRedo)
{
  SegmentId id = set_.BeginSegment(0);
  set_.AddPoint(id, {0, 0});
  set_.AddPoint(id, {10, 0});
  set_.AddPoint(id, {5, 10});
  set_.CommitSegment(id);
  set_.Undo();
  EXPECT_TRUE(set_.GetSegments().empty());
  set_.Redo();
  EXPECT_EQ(set_.GetSegments().size(), 1u);
}

TEST_F(AnnotationSetTest, PasteSegmentCanBeUndone)
{
  SegmentId id = set_.BeginSegment(0);
  set_.AddPoint(id, {0, 0});
  set_.AddPoint(id, {10, 0});
  set_.AddPoint(id, {5, 10});
  set_.CommitSegment(id);
  set_.CopySegment(id);
  set_.PasteSegment();
  EXPECT_EQ(set_.GetSegments().size(), 2u);
  set_.Undo();
  EXPECT_EQ(set_.GetSegments().size(), 1u);
}

TEST_F(AnnotationSetTest, GetSetClipboard)
{
  SegmentId id = set_.BeginSegment(1);
  set_.AddPoint(id, {5, 5});
  set_.AddPoint(id, {15, 5});
  set_.AddPoint(id, {10, 15});
  set_.CommitSegment(id);
  
  // Copy segment to clipboard
  set_.CopySegment(id);
  EXPECT_TRUE(set_.HasClipboard());
  
  // Get clipboard and verify it matches original
  const Segment* clipboard = set_.GetClipboard();
  ASSERT_NE(clipboard, nullptr);
  EXPECT_EQ(clipboard->class_id, 1);
  EXPECT_EQ(clipboard->points.size(), 3u);
  
  // Create new annotation set and transfer clipboard
  AnnotationSet other_set;
  other_set.SetClipboard(clipboard);
  EXPECT_TRUE(other_set.HasClipboard());
  
  // Paste should work in new set
  SegmentId pasted = other_set.PasteSegment();
  EXPECT_NE(pasted, kInvalidSegmentId);
  const Segment* pasted_seg = other_set.GetSegment(pasted);
  ASSERT_NE(pasted_seg, nullptr);
  EXPECT_EQ(pasted_seg->class_id, 1);
  EXPECT_EQ(pasted_seg->points.size(), 3u);
}

TEST_F(AnnotationSetTest, ClearClipboardWithSetNull)
{
  SegmentId id = set_.BeginSegment(0);
  set_.AddPoint(id, {0, 0});
  set_.AddPoint(id, {10, 0});
  set_.AddPoint(id, {5, 10});
  set_.CommitSegment(id);
  
  // Copy to clipboard
  set_.CopySegment(id);
  EXPECT_TRUE(set_.HasClipboard());
  
  // Clear clipboard by setting to nullptr
  set_.SetClipboard(nullptr);
  EXPECT_FALSE(set_.HasClipboard());
}

TEST_F(AnnotationSetTest, CommitSegmentWithPointsIsOneUndoStep)
{
  auto id = set_.BeginSegment(0);
  set_.AddPoint(id, {0, 0});
  set_.AddPoint(id, {10, 0});
  set_.AddPoint(id, {10, 10});
  const std::vector<Point2D> closed = {{0, 0}, {10, 0}, {10, 10}, {5, 5}};

  ASSERT_TRUE(set_.CommitSegmentWithPoints(id, closed));
  ASSERT_NE(set_.GetSegment(id), nullptr);
  EXPECT_EQ(set_.GetSegment(id)->points, closed);
  EXPECT_EQ(set_.GetInProgress(), nullptr);

  set_.Undo();
  ASSERT_NE(set_.GetInProgress(), nullptr);
  EXPECT_EQ(set_.GetInProgress()->points.size(), 3u);
  EXPECT_EQ(set_.GetSegment(id), nullptr);

  set_.Redo();
  ASSERT_NE(set_.GetSegment(id), nullptr);
  EXPECT_EQ(set_.GetSegment(id)->points, closed);
}

TEST_F(AnnotationSetTest, CommitSegmentWithPointsRejectsTooFewPoints)
{
  auto id = set_.BeginSegment(0);
  set_.AddPoint(id, {0, 0});
  set_.AddPoint(id, {10, 0});
  set_.AddPoint(id, {10, 10});
  EXPECT_FALSE(set_.CommitSegmentWithPoints(id, {{0, 0}, {1, 1}}));
  EXPECT_NE(set_.GetInProgress(), nullptr);
}

TEST(AnnotationSetRegroupTest, RegroupIsOneUndoStep)
{
  AnnotationSet set;
  const std::vector<Point2D> outer = {{0, 0}, {100, 0}, {100, 100}, {0, 100}};
  const std::vector<Point2D> hole = {{40, 40}, {60, 40}, {60, 60}, {40, 60}};
  const SegmentId a = set.AddSegment(1, outer);
  const SegmentId b = set.AddSegment(2, hole);
  const auto joined = JoinOutlines(outer, hole);
  ASSERT_TRUE(joined.has_value());
  EXPECT_FALSE(set.RegroupSegments(99, {*joined}, {b}));
  EXPECT_FALSE(set.RegroupSegments(a, {}, {b}));
  EXPECT_FALSE(set.RegroupSegments(a, {{{0, 0}, {1, 1}}}, {b}));
  set.SelectSegment(b);
  ASSERT_TRUE(set.RegroupSegments(a, {*joined}, {b}));
  ASSERT_EQ(set.GetSegments().size(), 1u);
  EXPECT_EQ(set.GetSelectedSegmentId(), kInvalidSegmentId);
  EXPECT_EQ(set.GetSegments()[0].class_id, 1);
  set.Undo();
  ASSERT_EQ(set.GetSegments().size(), 2u);
  EXPECT_EQ(set.GetSegments()[1].points, hole);
  set.Redo();

  // Edits of a bridge end move both of its copies
  const int end =
      static_cast<int>(std::find(joined->begin(), joined->end(), hole[0]) - joined->begin());
  set.MovePoint(a, end, {30, 30});
  EXPECT_EQ(SplitRings(set.GetSegments()[0].points).size(), 2u);
  set.RemovePoint(a, end);
  EXPECT_EQ(SplitRings(set.GetSegments()[0].points)[1].size(), 3u);
  set.Undo();
  set.Undo();
  EXPECT_EQ(set.GetSegments()[0].points, *joined);

  set.SelectSegment(a);
  ASSERT_TRUE(set.RegroupSegments(a, SplitRings(*joined), {}));
  ASSERT_EQ(set.GetSegments().size(), 2u);
  EXPECT_EQ(set.GetSegments()[1].class_id, 1);
  EXPECT_NE(set.GetSegments()[1].id, a);
  EXPECT_FALSE(set.GetSegments()[1].selected);
  EXPECT_EQ(set.GetSelectedSegmentId(), a);
}
