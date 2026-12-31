#include <segcore/annotation_set.h>
#include <segcore/rings.h>

#include <algorithm>

namespace segcore
{

Segment* AnnotationSet::FindSegment(SegmentId id)
{
  auto it = std::find_if(segments_.begin(), segments_.end(),
                         [id](const Segment& s) { return s.id == id; });
  return it != segments_.end() ? &(*it) : nullptr;
}

SegmentId AnnotationSet::BeginSegment(int class_id)
{
  SegmentId id = next_id_++;
  in_progress_ = Segment{};
  in_progress_.id = id;
  in_progress_.class_id = class_id;
  has_in_progress_ = true;
  return id;
}

void AnnotationSet::AddPoint(SegmentId id, Point2D p)
{
  if (has_in_progress_ && in_progress_.id == id)
  {
    undo_stack_.Push({[this, id]()
                      {
                        if (has_in_progress_ && in_progress_.id == id &&
                            !in_progress_.points.empty())
                        {
                          in_progress_.points.pop_back();
                        }
                      },
                      [this, id, p]()
                      {
                        if (has_in_progress_ && in_progress_.id == id)
                        {
                          in_progress_.points.push_back(p);
                        }
                      }});
    return;
  }
  Segment* seg = FindSegment(id);
  if (!seg)
  {
    return;
  }
  undo_stack_.Push({[this, id]()
                    {
                      Segment* s = FindSegment(id);
                      if (s && !s->points.empty())
                      {
                        s->points.pop_back();
                      }
                    },
                    [this, id, p]()
                    {
                      Segment* s = FindSegment(id);
                      if (s)
                      {
                        s->points.push_back(p);
                      }
                    }});
}

void AnnotationSet::InsertPoint(SegmentId id, int index, Point2D p)
{
  Segment* seg = FindSegment(id);
  if (!seg || index < 0 || index > static_cast<int>(seg->points.size()))
  {
    return;
  }
  undo_stack_.Push({[this, id, index]()
                    {
                      Segment* s = FindSegment(id);
                      if (s && index < static_cast<int>(s->points.size()))
                      {
                        s->points.erase(s->points.begin() + index);
                      }
                    },
                    [this, id, index, p]()
                    {
                      Segment* s = FindSegment(id);
                      if (s && index <= static_cast<int>(s->points.size()))
                      {
                        s->points.insert(s->points.begin() + index, p);
                      }
                    }});
}

void AnnotationSet::MovePoint(SegmentId id, int index, Point2D new_pos)
{
  if (has_in_progress_ && in_progress_.id == id)
  {
    if (index < 0 || index >= static_cast<int>(in_progress_.points.size()))
    {
      return;
    }
    undo_stack_.Push({[this, id, index, old_pos = in_progress_.points[index]]()
                      {
                        if (has_in_progress_ && in_progress_.id == id &&
                            index < static_cast<int>(in_progress_.points.size()))
                        {
                          in_progress_.points[index] = old_pos;
                        }
                      },
                      [this, id, index, new_pos]()
                      {
                        if (has_in_progress_ && in_progress_.id == id &&
                            index < static_cast<int>(in_progress_.points.size()))
                        {
                          in_progress_.points[index] = new_pos;
                        }
                      }});
    return;
  }
  Segment* seg = FindSegment(id);
  if (!seg || index < 0 || index >= static_cast<int>(seg->points.size()))
  {
    return;
  }
  if (RingIndices(seg->points).size() > 1)
  {
    ReplacePoints({{id, WithMovedVertex(seg->points, index, new_pos)}});
    return;
  }
  Point2D old_pos = seg->points[index];
  undo_stack_.Push({[this, id, index, old_pos]()
                    {
                      Segment* s = FindSegment(id);
                      if (s && index < static_cast<int>(s->points.size()))
                      {
                        s->points[index] = old_pos;
                      }
                    },
                    [this, id, index, new_pos]()
                    {
                      Segment* s = FindSegment(id);
                      if (s && index < static_cast<int>(s->points.size()))
                      {
                        s->points[index] = new_pos;
                      }
                    }});
}

void AnnotationSet::CancelInProgress()
{
  if (has_in_progress_)
  {
    in_progress_ = Segment{};
    has_in_progress_ = false;
  }
}

void AnnotationSet::RemovePoint(SegmentId id, int index)
{
  Segment* seg = FindAnySegment(id);
  if (!seg || index < 0 || index >= static_cast<int>(seg->points.size()))
  {
    return;
  }
  // A committed polygon must keep at least kMinPolygonPoints vertices: a smaller one would be
  // dropped silently by the serializer while still being shown on the canvas.
  const bool committed = !(has_in_progress_ && in_progress_.id == id);
  if (committed && static_cast<int>(seg->points.size()) <= kMinPolygonPoints)
  {
    return;
  }
  if (committed && RingIndices(seg->points).size() > 1)
  {
    ReplacePoints({{id, WithoutVertex(seg->points, index)}});
    return;
  }
  Point2D removed = seg->points[index];
  undo_stack_.Push({[this, id, index, removed]()
                    {
                      Segment* s = FindAnySegment(id);
                      if (s && index <= static_cast<int>(s->points.size()))
                      {
                        s->points.insert(s->points.begin() + index, removed);
                      }
                    },
                    [this, id, index]()
                    {
                      Segment* s = FindAnySegment(id);
                      if (s && index < static_cast<int>(s->points.size()))
                      {
                        s->points.erase(s->points.begin() + index);
                      }
                    }});
}

Segment* AnnotationSet::FindAnySegment(SegmentId id)
{
  if (has_in_progress_ && in_progress_.id == id)
  {
    return &in_progress_;
  }
  return FindSegment(id);
}

void AnnotationSet::ReplacePoints(const std::vector<PointsUpdate>& updates)
{
  std::vector<PointsUpdate> before;
  std::vector<PointsUpdate> after;
  for (const auto& u : updates)
  {
    Segment* seg = FindAnySegment(u.id);
    if (!seg || seg->points == u.points)
    {
      continue;
    }
    // Same invariant as RemovePoint: a committed polygon keeps at least kMinPolygonPoints
    // vertices, otherwise the serializer would drop it silently.
    const bool committed = !(has_in_progress_ && in_progress_.id == u.id);
    if (committed && static_cast<int>(u.points.size()) < kMinPolygonPoints)
    {
      continue;
    }
    before.push_back({u.id, seg->points});
    after.push_back(u);
  }
  if (after.empty())
  {
    return;
  }
  auto apply = [this](const std::vector<PointsUpdate>& list)
  {
    for (const auto& u : list)
    {
      Segment* s = FindAnySegment(u.id);
      if (s)
      {
        s->points = u.points;
      }
    }
  };
  undo_stack_.Push({[apply, before]() { apply(before); }, [apply, after]() { apply(after); }});
}

bool AnnotationSet::RegroupSegments(SegmentId id, const std::vector<std::vector<Point2D>>& outlines,
                                    const std::vector<SegmentId>& removed)
{
  const bool valid =
      !outlines.empty() &&
      std::all_of(outlines.begin(), outlines.end(), [](const std::vector<Point2D>& outline)
                  { return outline.size() >= static_cast<size_t>(kMinPolygonPoints); });
  if (!valid || FindSegment(id) == nullptr)
  {
    return false;
  }
  std::vector<Segment> after;
  for (const Segment& seg : segments_)
  {
    if (seg.id != id)
    {
      if (std::find(removed.begin(), removed.end(), seg.id) == removed.end())
      {
        after.push_back(seg);
      }
      continue;
    }
    for (size_t i = 0; i < outlines.size(); ++i)
    {
      Segment part = seg;
      part.points = outlines[i];
      if (i > 0)
      {
        part.id = next_id_++;
      }
      after.push_back(std::move(part));
    }
  }
  undo_stack_.Push({[this, before = segments_]() { segments_ = before; },
                    [this, after = std::move(after)]() { segments_ = after; }});
  SyncSelection();
  return true;
}

bool AnnotationSet::CommitSegment(SegmentId id)
{
  if (!has_in_progress_ || in_progress_.id != id)
  {
    return false;
  }
  return CommitSegmentWithPoints(id, in_progress_.points);
}

bool AnnotationSet::CommitSegmentWithPoints(SegmentId id, const std::vector<Point2D>& final_points)
{
  if (!has_in_progress_ || in_progress_.id != id)
  {
    return false;
  }
  if (static_cast<int>(final_points.size()) < kMinPolygonPoints)
  {
    return false;
  }
  const Segment before = in_progress_;
  Segment to_commit = in_progress_;
  to_commit.points = final_points;
  undo_stack_.Push(
      {[this, before]()
       {
         segments_.erase(std::remove_if(segments_.begin(), segments_.end(),
                                        [&](const Segment& s) { return s.id == before.id; }),
                         segments_.end());
         in_progress_ = before;
         has_in_progress_ = true;
       },
       [this, to_commit]()
       {
         has_in_progress_ = false;
         in_progress_ = Segment{};
         auto it = std::find_if(segments_.begin(), segments_.end(),
                                [&](const Segment& s) { return s.id == to_commit.id; });
         if (it == segments_.end())
         {
           segments_.push_back(to_commit);
         }
       }});
  return true;
}

SegmentId AnnotationSet::AddSegment(int class_id, const std::vector<Point2D>& points)
{
  if (static_cast<int>(points.size()) < kMinPolygonPoints)
  {
    return kInvalidSegmentId;
  }
  Segment seg;
  seg.id = next_id_++;
  seg.class_id = class_id;
  seg.points = points;
  undo_stack_.Push({[this, id = seg.id]()
                    {
                      segments_.erase(std::remove_if(segments_.begin(), segments_.end(),
                                                     [id](const Segment& s) { return s.id == id; }),
                                      segments_.end());
                    },
                    [this, seg]()
                    {
                      auto it = std::find_if(segments_.begin(), segments_.end(),
                                             [&](const Segment& s) { return s.id == seg.id; });
                      if (it == segments_.end())
                      {
                        segments_.push_back(seg);
                      }
                    }});
  return seg.id;
}

void AnnotationSet::LoadSegments(const std::vector<Segment>& segments)
{
  segments_.clear();
  for (const auto& loaded : segments)
  {
    Segment seg = loaded;
    seg.id = next_id_++;
    seg.selected = false;
    segments_.push_back(std::move(seg));
  }
  in_progress_ = Segment{};
  has_in_progress_ = false;
  selected_id_ = kInvalidSegmentId;
  undo_stack_.Clear();
}

void AnnotationSet::DeleteSegment(SegmentId id)
{
  auto it = std::find_if(segments_.begin(), segments_.end(),
                         [id](const Segment& s) { return s.id == id; });
  if (it == segments_.end())
  {
    return;
  }
  Segment saved = *it;
  int saved_index = static_cast<int>(std::distance(segments_.begin(), it));
  if (selected_id_ == id)
  {
    selected_id_ = kInvalidSegmentId;
  }
  undo_stack_.Push({[this, saved, saved_index]()
                    {
                      int insert_at = std::min(saved_index, static_cast<int>(segments_.size()));
                      segments_.insert(segments_.begin() + insert_at, saved);
                    },
                    [this, id]()
                    {
                      segments_.erase(std::remove_if(segments_.begin(), segments_.end(),
                                                     [id](const Segment& s) { return s.id == id; }),
                                      segments_.end());
                    }});
}

bool AnnotationSet::SetSegmentClass(SegmentId id, int class_id)
{
  const Segment* seg = FindSegment(id);
  if (seg == nullptr || seg->class_id == class_id)
  {
    return false;
  }
  auto apply = [this, id](int new_class_id)
  {
    Segment* s = FindSegment(id);
    if (s != nullptr)
    {
      s->class_id = new_class_id;
    }
  };
  undo_stack_.Push({[apply, old_class_id = seg->class_id]() { apply(old_class_id); },
                    [apply, class_id]() { apply(class_id); }});
  return true;
}

void AnnotationSet::DeleteAllSegments()
{
  CancelInProgress();
  if (segments_.empty())
  {
    return;
  }
  selected_id_ = kInvalidSegmentId;
  std::vector<Segment> saved = segments_;
  for (auto& seg : saved)
  {
    seg.selected = false;
  }
  undo_stack_.Push({[this, saved]() { segments_ = saved; }, [this]() { segments_.clear(); }});
}

void AnnotationSet::ClearAll()
{
  segments_.clear();
  in_progress_ = Segment{};
  has_in_progress_ = false;
  selected_id_ = kInvalidSegmentId;
  undo_stack_.Clear();
}

const Segment* AnnotationSet::GetSegment(SegmentId id) const
{
  auto it = std::find_if(segments_.begin(), segments_.end(),
                         [id](const Segment& s) { return s.id == id; });
  return it != segments_.end() ? &(*it) : nullptr;
}

const std::vector<Segment>& AnnotationSet::GetSegments() const
{
  return segments_;
}

const Segment* AnnotationSet::GetInProgress() const
{
  return has_in_progress_ ? &in_progress_ : nullptr;
}

void AnnotationSet::SelectSegment(SegmentId id)
{
  for (auto& seg : segments_)
  {
    seg.selected = (seg.id == id);
  }
  selected_id_ = id;
}

void AnnotationSet::DeselectAll()
{
  for (auto& seg : segments_)
  {
    seg.selected = false;
  }
  selected_id_ = kInvalidSegmentId;
}

SegmentId AnnotationSet::GetSelectedSegmentId() const
{
  return selected_id_;
}

void AnnotationSet::CopySegment(SegmentId id)
{
  const Segment* seg = GetSegment(id);
  if (seg)
  {
    clipboard_ = *seg;
  }
}

SegmentId AnnotationSet::PasteSegment()
{
  if (!clipboard_.has_value())
  {
    return kInvalidSegmentId;
  }
  Segment pasted = clipboard_.value();
  pasted.id = next_id_++;
  pasted.selected = false;
  undo_stack_.Push({[this, id = pasted.id]()
                    {
                      segments_.erase(std::remove_if(segments_.begin(), segments_.end(),
                                                     [id](const Segment& s) { return s.id == id; }),
                                      segments_.end());
                    },
                    [this, pasted]()
                    {
                      auto it = std::find_if(segments_.begin(), segments_.end(),
                                             [&](const Segment& s) { return s.id == pasted.id; });
                      if (it == segments_.end())
                        segments_.push_back(pasted);
                    }});
  return pasted.id;
}

bool AnnotationSet::HasClipboard() const
{
  return clipboard_.has_value();
}

const Segment* AnnotationSet::GetClipboard() const
{
  if (clipboard_.has_value())
  {
    return &clipboard_.value();
  }
  return nullptr;
}

void AnnotationSet::SetClipboard(const Segment* segment)
{
  if (segment != nullptr)
  {
    clipboard_ = *segment;
  }
  else
  {
    clipboard_.reset();
  }
}

void AnnotationSet::Undo()
{
  undo_stack_.Undo();
  SyncSelection();
}

void AnnotationSet::Redo()
{
  undo_stack_.Redo();
  SyncSelection();
}

void AnnotationSet::SyncSelection()
{
  if (selected_id_ != kInvalidSegmentId && FindSegment(selected_id_) == nullptr)
  {
    selected_id_ = kInvalidSegmentId;
  }
  for (auto& seg : segments_)
  {
    seg.selected = (seg.id == selected_id_);
  }
}

bool AnnotationSet::CanUndo() const
{
  return undo_stack_.CanUndo();
}

bool AnnotationSet::CanRedo() const
{
  return undo_stack_.CanRedo();
}

}  // namespace segcore
