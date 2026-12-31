#ifndef POLYSEG_SEGCORE_ANNOTATION_SET_H
#define POLYSEG_SEGCORE_ANNOTATION_SET_H

#include <segcore/history.h>
#include <segcore/iannotation_set.h>
#include <segcore/segment.h>
#include <segcore/types.h>

#include <optional>
#include <vector>

namespace segcore
{

class AnnotationSet : public IAnnotationSet
{
 public:
  SegmentId BeginSegment(int class_id) override;
  void AddPoint(SegmentId id, Point2D p) override;
  void InsertPoint(SegmentId id, int index, Point2D p) override;
  void MovePoint(SegmentId id, int index, Point2D new_pos) override;
  void RemovePoint(SegmentId id, int index) override;
  void ReplacePoints(const std::vector<PointsUpdate>& updates) override;
  bool RegroupSegments(SegmentId id, const std::vector<std::vector<Point2D>>& outlines,
                       const std::vector<SegmentId>& removed) override;
  bool CommitSegment(SegmentId id) override;
  bool CommitSegmentWithPoints(SegmentId id, const std::vector<Point2D>& final_points) override;
  SegmentId AddSegment(int class_id, const std::vector<Point2D>& points) override;
  void LoadSegments(const std::vector<Segment>& segments) override;
  void DeleteSegment(SegmentId id) override;
  bool SetSegmentClass(SegmentId id, int class_id) override;
  void DeleteAllSegments() override;
  void ClearAll() override;

  const Segment* GetSegment(SegmentId id) const override;
  const std::vector<Segment>& GetSegments() const override;
  const Segment* GetInProgress() const override;

  void SelectSegment(SegmentId id) override;
  void DeselectAll() override;
  SegmentId GetSelectedSegmentId() const override;

  void CopySegment(SegmentId id) override;
  SegmentId PasteSegment() override;
  bool HasClipboard() const override;
  const Segment* GetClipboard() const;
  void SetClipboard(const Segment* segment);

  void CancelInProgress() override;

  void Undo() override;
  void Redo() override;
  bool CanUndo() const override;
  bool CanRedo() const override;

 private:
  Segment* FindSegment(SegmentId id);
  // Committed segment or the in-progress one.
  Segment* FindAnySegment(SegmentId id);
  // Drops a selection that no longer refers to an existing segment and keeps
  // Segment::selected in sync with selected_id_ (needed after undo/redo).
  void SyncSelection();

  std::vector<Segment> segments_;
  Segment in_progress_;
  bool has_in_progress_ = false;
  SegmentId next_id_ = 1;
  SegmentId selected_id_ = kInvalidSegmentId;
  std::optional<Segment> clipboard_;
  UndoStack undo_stack_;
};

}  // namespace segcore

#endif  // POLYSEG_SEGCORE_ANNOTATION_SET_H
