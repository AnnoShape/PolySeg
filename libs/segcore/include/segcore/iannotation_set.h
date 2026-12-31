#ifndef POLYSEG_SEGCORE_IANNOTATION_SET_H
#define POLYSEG_SEGCORE_IANNOTATION_SET_H

#include <segcore/segment.h>
#include <segcore/types.h>

#include <vector>

namespace segcore
{

struct PointsUpdate
{
  SegmentId id = kInvalidSegmentId;
  std::vector<Point2D> points;
};

class IAnnotationSet
{
 public:
  virtual ~IAnnotationSet() = default;

  virtual SegmentId BeginSegment(int class_id) = 0;
  virtual void AddPoint(SegmentId id, Point2D p) = 0;
  virtual void InsertPoint(SegmentId id, int index, Point2D p) = 0;
  virtual void MovePoint(SegmentId id, int index, Point2D new_pos) = 0;
  virtual void RemovePoint(SegmentId id, int index) = 0;
  // Replaces the point lists of one or more segments (committed or in progress)
  // as a single undoable step. Updates that would leave a committed segment with
  // fewer than kMinPolygonPoints vertices, and updates for unknown ids, are skipped.
  virtual void ReplacePoints(const std::vector<PointsUpdate>& updates) = 0;
  // Gives a committed segment the first of `outlines`, adds one segment of the same class right
  // after it for each further one, and deletes `removed`, as a single undoable step: joining
  // polygons into one object (rings.h) and splitting it again. Returns false and changes
  // nothing for an unknown id, no outlines or an outline with fewer than kMinPolygonPoints
  // vertices.
  virtual bool RegroupSegments(SegmentId id, const std::vector<std::vector<Point2D>>& outlines,
                               const std::vector<SegmentId>& removed) = 0;
  virtual bool CommitSegment(SegmentId id) = 0;
  // Commits the segment being drawn with final_points as its outline (e.g. a
  // traced closing edge) in one undoable step: undo returns the in-progress
  // segment with its points before the call. Returns false like CommitSegment,
  // or if final_points has fewer than kMinPolygonPoints vertices.
  virtual bool CommitSegmentWithPoints(SegmentId id, const std::vector<Point2D>& final_points) = 0;
  // Adds a complete polygon as a single undoable step without touching the
  // segment being drawn. Returns kInvalidSegmentId if points has fewer than
  // kMinPolygonPoints vertices.
  virtual SegmentId AddSegment(int class_id, const std::vector<Point2D>& points) = 0;
  // Replaces all segments with loaded data (e.g. a label file). Clears the
  // in-progress segment, the selection and the undo history: loaded data is
  // the baseline, not an undoable edit.
  virtual void LoadSegments(const std::vector<Segment>& segments) = 0;
  virtual void DeleteSegment(SegmentId id) = 0;
  // Changes the class of a committed segment as a single undoable step. Returns false and
  // records nothing for an unknown id (or the segment being drawn) and for an unchanged class.
  virtual bool SetSegmentClass(SegmentId id, int class_id) = 0;
  // Deletes every committed segment as a single undoable step and drops the
  // segment being drawn (like CancelInProgress). Does nothing without committed
  // segments.
  virtual void DeleteAllSegments() = 0;
  // Empties the set and its undo history (not undoable).
  virtual void ClearAll() = 0;

  virtual const Segment* GetSegment(SegmentId id) const = 0;
  virtual const std::vector<Segment>& GetSegments() const = 0;
  virtual const Segment* GetInProgress() const = 0;

  virtual void SelectSegment(SegmentId id) = 0;
  virtual void DeselectAll() = 0;
  virtual SegmentId GetSelectedSegmentId() const = 0;

  virtual void CopySegment(SegmentId id) = 0;
  virtual SegmentId PasteSegment() = 0;
  virtual bool HasClipboard() const = 0;

  virtual void CancelInProgress() = 0;

  virtual void Undo() = 0;
  virtual void Redo() = 0;
  virtual bool CanUndo() const = 0;
  virtual bool CanRedo() const = 0;
};

}  // namespace segcore

#endif  // POLYSEG_SEGCORE_IANNOTATION_SET_H
