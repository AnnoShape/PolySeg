#include "polygoncanvas.h"

#include <segcore/geometry.h>
#include <segcore/normalized_format_serializer.h>
#include <segcore/rings.h>
#include <segcore/shared_edges.h>

#include <QAbstractScrollArea>
#include <QApplication>
#include <QCoreApplication>
#include <QFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QKeyEvent>
#include <QLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QWheelEvent>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

#include "atomicfile.h"
#include "edgedetector.h"
#include "logger.h"
#include "pluginpoints.h"
#include "polygonsimplify.h"
#include "qtadapter.h"

namespace {

// Pixel-edge convention: the image covers [0, w] x [0, h], both edges included.
QPointF ClampToImageBounds(const QPointF& point, const QSize& image_size)
{
  const double x = std::clamp(point.x(), 0.0, static_cast<double>(image_size.width()));
  const double y = std::clamp(point.y(), 0.0, static_cast<double>(image_size.height()));
  return QPointF(x, y);
}

}  // namespace

PolygonCanvas::PolygonCanvas(QWidget* parent) : QLabel(parent)
{
  setFocusPolicy(Qt::StrongFocus);
  setMouseTracking(true);
  livewire_timer_.setSingleShot(true);
  livewire_timer_.setInterval(LIVEWIRE_PREVIEW_INTERVAL_MS);
  connect(&livewire_timer_, &QTimer::timeout, this, &PolygonCanvas::OnLiveWirePreviewTimer);
  connect(&field_builder_, &EdgeFieldBuilder::FieldAdopted, this,
          &PolygonCanvas::OnEdgeFieldAdopted);
  polygon_stats_timer_.setSingleShot(true);
  polygon_stats_timer_.setInterval(POLYGON_STATS_INTERVAL_MS);
  connect(&polygon_stats_timer_, &QTimer::timeout, this, &PolygonCanvas::UpdatePolygonTemperature);
}

void PolygonCanvas::setPixmap(const QPixmap& pm, const QString& source_path)
{
  QLabel::setPixmap(pm);
  display_pixmap_ = QPixmap();
  UpdateCanvasSize();
  ResetDrag();
  temperature_crop_offset_.reset();
  next_pixel_values_.reset();
  ClearPrompt();
  edge_assist_.SetImage(pm.toImage(), source_path, temperature_crop_offset_);
  colour_image_warned_ = false;
  UpdateCursorTemperature(QPoint(-1, -1));
  ClearLiveWirePreview();
  snap_preview_.reset();
  if (AnyEdgeAssistModeOn()) PrepareEdgeAssist();
  edges_ = EdgeDetector::Result{};
  spdlog::debug("[EdgeSnap] setPixmap called, size={}x{}, snap={}", pm.width(), pm.height(),
               snap_to_edges_);
  EnsureEdges();
}

void PolygonCanvas::SetAnnotationSet(segcore::IAnnotationSet* set)
{
  annotation_set_ = set;
  hidden_ids_.clear();  // ids are per annotation set
  CancelJoin();
  ClearPrompt();
  ResetDrag();
  DeselectIfHidden();
  // The previewed paths, target and pending move belong to the previous set's polygon
  ClearLiveWirePreview();
}

void PolygonCanvas::LoadArtifact(const segcore::Artifact& artifact)
{
  CancelJoin();
  ClearPrompt();
  ResetDrag();
  display_frame_ = segcore::NormaliseForDisplay(artifact);
  QLabel::setPixmap(
      QPixmap::fromImage(qt_adapter::FrameToQImage(display_frame_)));
  display_pixmap_ = QPixmap();
  UpdateCanvasSize();
  QString source_path;
  if (const auto* img = std::get_if<segcore::ImageArtifact>(&artifact.payload))
    source_path = QString::fromStdString(img->source_path);
  else if (const auto* fa = std::get_if<segcore::FloatArtifact>(&artifact.payload))
    source_path = QString::fromStdString(fa->source_path);
  edge_assist_.SetImage(qt_adapter::FrameToQImage(display_frame_), source_path,
                        temperature_crop_offset_, std::exchange(next_pixel_values_, nullptr));
  colour_image_warned_ = false;
  UpdateCursorTemperature(QPoint(-1, -1));
  ClearLiveWirePreview();
  snap_preview_.reset();
  if (AnyEdgeAssistModeOn()) PrepareEdgeAssist();
  edges_ = EdgeDetector::Result{};
  EnsureEdges();
}

void PolygonCanvas::SetClassColors(const QVector<QColor>& colors)
{
  class_colors_ = colors;
}

void PolygonCanvas::SetDrawingMode(int class_id)
{
  drawing_class_id_ = class_id;
}

void PolygonCanvas::SetSnapToEdges(bool enabled)
{
  snap_to_edges_ = enabled;
  spdlog::debug("[EdgeSnap] SetSnapToEdges({}), pixmap null={}, edges valid={}", enabled,
               pixmap().isNull(), edges_.isValid());
  EnsureEdges();
  repaint();
}

void PolygonCanvas::SetEdgeMapOnly(bool enabled)
{
  edge_map_only_ = enabled;
  EnsureEdges();
  repaint();
}

void PolygonCanvas::SetEdgesVisible(bool visible)
{
  edges_visible_ = visible;
  EnsureEdges();
  repaint();
}

void PolygonCanvas::EnsureEdges()
{
  if (EdgeMapNeeded() && !edges_.isValid())
    ComputeEdges();
  emit EdgeMapChanged();
}

void PolygonCanvas::ComputeEdges()
{
  if (pixmap().isNull())
  {
    spdlog::debug("[EdgeSnap] ComputeEdges: pixmap is null, skipping");
    return;
  }
  auto params = EdgeDetector::Params::FromSettings(edge_assist_.Settings());
  params.pixel_values = edge_assist_.ImagePixelValues() != nullptr;
  // Only a temperature file counts: the grey-level fallback is the image itself
  const std::vector<float>* temperatures =
      params.pixel_values ||
              (params.algorithm == EdgeAssistSettings::kEdgeCanny && params.use_temperature)
          ? edge_assist_.FileTemperatures()
          : nullptr;
  edges_ = EdgeDetector::Detect(pixmap().toImage(), params, temperatures);
  const long edge_count =
      std::count(edges_.edge_map.begin(), edges_.edge_map.end(), uint8_t{1});
  spdlog::debug("[EdgeSnap] ComputeEdges: found {} edge pixels ({}x{}, {})", edge_count,
                edges_.width, edges_.height,
                edges_.from_temperature ? "temperatures" : "grey levels");
  repaint();
}

QPointF PolygonCanvas::ApplySnap(const QPointF& pos) const
{
  if (!snap_to_edges_) return pos;
  // The edge map has one entry per pixel: search from the pixel containing pos and move to the
  // centre of the edge pixel found. A position already on an edge pixel is kept as it is.
  const QPoint pixel(static_cast<int>(std::floor(pos.x())), static_cast<int>(std::floor(pos.y())));
  const QPoint snapped = EdgeDetector::SnapToEdge(pixel, edges_);
  if (snapped == pixel)
    return pos;
  return QPointF(snapped) + QPointF(0.5, 0.5);
}

void PolygonCanvas::Increase()
{
  SetZoom(view_.Scale() * ViewTransform::ZOOM_STEP);
}

void PolygonCanvas::Decrease()
{
  SetZoom(view_.Scale() / ViewTransform::ZOOM_STEP);
}

void PolygonCanvas::ResetZoom()
{
  SetZoom(1.0);
  spdlog::info("Zoom reset to 100%");
}

void PolygonCanvas::FitToWindow()
{
  const QSize image_size = GetOriginalImageSize();
  if (image_size.isEmpty()) return;
  QAbstractScrollArea* area = FindScrollArea();
  QSize available;
  if (area != nullptr)
  {
    available = area->viewport()->size();
    if (parentWidget() != nullptr && parentWidget()->layout() != nullptr)
    {
      const QMargins m = parentWidget()->layout()->contentsMargins();
      available -= QSize(m.left() + m.right(), m.top() + m.bottom());
    }
  }
  else if (parentWidget() != nullptr)
  {
    available = parentWidget()->size();
  }
  else
  {
    available = size();
  }
  SetZoom(ViewTransform::FitScale(image_size, available));
  if (area != nullptr)
  {
    area->horizontalScrollBar()->setValue(area->horizontalScrollBar()->minimum());
    area->verticalScrollBar()->setValue(area->verticalScrollBar()->minimum());
  }
}

void PolygonCanvas::SetZoom(double scale, std::optional<QPointF> anchor)
{
  const double old_scale = view_.Scale();
  QAbstractScrollArea* area = FindScrollArea();
  QPointF anchor_canvas;
  if (anchor.has_value())
    anchor_canvas = *anchor;
  else if (area != nullptr)
    anchor_canvas = mapFrom(area->viewport(), area->viewport()->rect().center());
  else
    anchor_canvas = QRectF(rect()).center();
  const QPoint anchor_viewport =
      area != nullptr ? mapTo(area->viewport(), anchor_canvas.toPoint()) : QPoint();

  // Drag state is kept in image coordinates, so a zoom during a drag (Ctrl+wheel) keeps it
  if (!view_.SetScale(scale)) return;
  drag_press_pos_ =
      ViewTransform::RescaleViewPoint(QPointF(drag_press_pos_), old_scale, view_.Scale()).toPoint();
  UpdateCanvasSize();

  if (area != nullptr)
  {
    // Let the scroll area lay out the resized canvas so the scroll bar ranges are current,
    // then scroll so that the anchor stays where it was on screen.
    QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
    const QPointF moved = ViewTransform::RescaleViewPoint(anchor_canvas, old_scale, view_.Scale());
    const QPoint delta = mapTo(area->viewport(), moved.toPoint()) - anchor_viewport;
    area->horizontalScrollBar()->setValue(area->horizontalScrollBar()->value() + delta.x());
    area->verticalScrollBar()->setValue(area->verticalScrollBar()->value() + delta.y());
  }
  emit ZoomChanged(view_.Scale());
  update();
}

void PolygonCanvas::UpdateCanvasSize()
{
  const QSize image_size = GetOriginalImageSize();
  if (image_size.isEmpty()) return;
  setFixedSize(view_.ViewSize(image_size));
}

QAbstractScrollArea* PolygonCanvas::FindScrollArea() const
{
  for (QWidget* w = parentWidget(); w != nullptr; w = w->parentWidget())
  {
    if (auto* area = qobject_cast<QAbstractScrollArea*>(w)) return area;
  }
  return nullptr;
}

QPointF PolygonCanvas::WidgetToImage(const QPointF& widget_pos) const
{
  const QSize image_size = GetOriginalImageSize();
  if (image_size.isEmpty())
    return view_.ViewToImageF(widget_pos);
  // A mouse position p stands for the screen pixel [p, p + 1), whose centre is p + 0.5. The first
  // screen pixel maps to the left/top image edge (0); symmetrically, a screen pixel whose centre
  // is within half a screen pixel of the right/bottom border maps to that edge (w or h), so the
  // image edge can be clicked although it lies at the far side of the last screen pixel.
  const QRectF view_rect = view_.ImageRectInView(image_size);
  QPointF view_pos = widget_pos;
  if (view_pos.x() + 0.5 >= view_rect.right() - 0.5)
    view_pos.setX(view_rect.right());
  if (view_pos.y() + 0.5 >= view_rect.bottom() - 0.5)
    view_pos.setY(view_rect.bottom());
  return ClampToImageBounds(view_.ViewToImageF(view_pos), image_size);
}

QPointF PolygonCanvas::DragImagePosition(const QPointF& widget_pos) const
{
  if (annotation_set_ != nullptr && drag_segment_id_ != segcore::kInvalidSegmentId)
  {
    const segcore::Segment* ip = annotation_set_->GetInProgress();
    const segcore::Segment* seg = (ip != nullptr && ip->id == drag_segment_id_)
                                      ? ip
                                      : annotation_set_->GetSegment(drag_segment_id_);
    if (seg != nullptr && drag_point_index_ >= 0 &&
        drag_point_index_ < static_cast<int>(seg->points.size()))
    {
      const QPointF vertex =
          qt_adapter::ToQPointF(seg->points[static_cast<size_t>(drag_point_index_)]);
      const QPointF vertex_view = ToView(vertex);
      if (qRound(vertex_view.x()) == qRound(widget_pos.x()) &&
          qRound(vertex_view.y()) == qRound(widget_pos.y()))
        return vertex;
    }
  }
  return WidgetToImage(widget_pos);
}

float PolygonCanvas::PickTolerance() const
{
  return static_cast<float>(view_.ViewToImageDistance(POINT_SELECT_TOLERANCE));
}

bool PolygonCanvas::StartPan(QMouseEvent* ev)
{
  const bool pan_button = ev->button() == Qt::MiddleButton ||
                          (space_held_ && ev->button() == Qt::LeftButton);
  if (!pan_button || panning_) return false;
  ResetDrag();
  panning_ = true;
  pan_button_ = ev->button();
  pan_last_global_ = ev->globalPosition().toPoint();
  UpdatePanCursor();
  return true;
}

void PolygonCanvas::UpdatePanCursor()
{
  if (panning_)
    setCursor(Qt::ClosedHandCursor);
  else if (space_held_)
    setCursor(Qt::OpenHandCursor);
  else if (move_active_)
    setCursor(Qt::SizeAllCursor);
  else if (IsJoinPending())
    setCursor(Qt::PointingHandCursor);
  else if (prompt_tool_ != PromptTool::kNone)
    setCursor(Qt::CrossCursor);
  else
    unsetCursor();
}

void PolygonCanvas::wheelEvent(QWheelEvent* ev)
{
  // Some platforms report the wheel with Shift as a horizontal one
  const QPoint angle = ev->angleDelta();
  const int delta = angle.y() != 0 ? angle.y() : angle.x();
  if (IsValueWand() && !read_only_ && ev->modifiers().testFlag(Qt::ShiftModifier) &&
      !ev->modifiers().testFlag(Qt::ControlModifier))
  {
    ChangeWandOffset(delta);
    ev->accept();
    return;
  }
  // Plain wheel scrolls (the event propagates to the scroll area); Ctrl+wheel zooms to the cursor
  if (!ev->modifiers().testFlag(Qt::ControlModifier) || GetOriginalImageSize().isEmpty())
  {
    ev->ignore();
    return;
  }
  if (delta != 0) SetZoom(ViewTransform::ScaleForWheel(view_.Scale(), delta), ev->position());
  ev->accept();
}

void PolygonCanvas::SetPolygonsHidden(bool hidden)
{
  polygons_hidden_ = hidden;
  DeselectIfHidden();
  update();
}

void PolygonCanvas::SetFillPolygons(bool fill)
{
  fill_polygons_ = fill;
  update();
}

void PolygonCanvas::SetFillOpacity(double opacity)
{
  fill_opacity_ = std::clamp(opacity, 0.0, 1.0);
  update();
}

void PolygonCanvas::SetOutlinesOnly(bool outlines_only)
{
  outlines_only_ = outlines_only;
  update();
}

void PolygonCanvas::SetCurrentClassOnly(bool current_class_only)
{
  current_class_only_ = current_class_only;
  DeselectIfHidden();
  update();
}

bool PolygonCanvas::IsSegmentVisible(const segcore::Segment& seg) const
{
  if (polygons_hidden_ || hidden_ids_.contains(seg.id))
    return false;
  if (current_class_only_ && visible_class_id_ >= 0) return seg.class_id == visible_class_id_;
  return true;
}

void PolygonCanvas::DeselectIfHidden()
{
  if (annotation_set_ == nullptr) return;
  const auto sel_id = annotation_set_->GetSelectedSegmentId();
  if (sel_id == segcore::kInvalidSegmentId) return;
  const segcore::Segment* seg = annotation_set_->GetSegment(sel_id);
  if (seg != nullptr && !IsSegmentVisible(*seg))
  {
    annotation_set_->DeselectAll();
    emit SelectionChanged();
  }
}

void PolygonCanvas::StartNewPolygon(int class_id, QColor color)
{
  if (class_id >= class_colors_.size())
  {
    class_colors_.resize(class_id + 1, Qt::red);
  }
  class_colors_[class_id] = color;
  SetDrawingMode(class_id);
  visible_class_id_ = class_id;
  if (current_class_only_)
  {
    DeselectIfHidden();
    update();
  }
  spdlog::info("Started new polygon with class_id: {}", class_id);
}

void PolygonCanvas::FinishCurrentPolygon()
{
  if (annotation_set_ == nullptr) return;
  if (CommitInProgress())
  {
    spdlog::info("Polygon finished and saved.");
  }
  else
  {
    spdlog::info("Cannot finish polygon: need at least 3 points");
  }
}

void PolygonCanvas::ClearCurrentPolygon()
{
  if (annotation_set_ == nullptr) return;
  annotation_set_->CancelInProgress();
  drawing_class_id_ = -1;
  emit CurrentClassChanged(-1);
  repaint();
  spdlog::info("Drawing cancelled");
}

void PolygonCanvas::mouseMoveEvent(QMouseEvent* ev)
{
  if (panning_)
  {
    // Global coordinates: the canvas moves under the cursor while it is scrolled
    const QPoint global = ev->globalPosition().toPoint();
    const QPoint delta = global - pan_last_global_;
    pan_last_global_ = global;
    if (QAbstractScrollArea* area = FindScrollArea())
    {
      area->horizontalScrollBar()->setValue(area->horizontalScrollBar()->value() - delta.x());
      area->verticalScrollBar()->setValue(area->verticalScrollBar()->value() - delta.y());
    }
    return;
  }
  cursor_pos_ = WidgetToImage(ev->position());
  cursor_on_canvas_ = true;

  if (prompt_tool_ != PromptTool::kNone && !IsJoinPending())
  {
    if (prompt_press_ &&
        (ev->pos() - drag_press_pos_).manhattanLength() >= QApplication::startDragDistance())
      prompt_dragging_ = true;
    UpdateCursorTemperature(QPoint(qFloor(view_.ViewToImageDistance(ev->position().x())),
                                   qFloor(view_.ViewToImageDistance(ev->position().y()))));
    update();
    return;
  }

  if (move_segment_id_ != segcore::kInvalidSegmentId)
  {
    if (!move_active_ && (ev->pos() - drag_press_pos_).manhattanLength() >= DRAG_START_DISTANCE)
    {
      move_active_ = true;
      UpdatePanCursor();
    }
    if (move_active_)
      move_delta_ = MoveDelta(cursor_pos_);
    update();
    return;
  }

  UpdateVertexHighlights(ev->modifiers());

  if (drag_segment_id_ != segcore::kInvalidSegmentId && !drag_active_ &&
      (ev->pos() - drag_press_pos_).manhattanLength() >= DRAG_START_DISTANCE)
  {
    drag_active_ = true;
  }
  if (drag_active_)
    drag_target_ = DragTarget(DragImagePosition(ev->position()), ev->modifiers());

  UpdateEdgeAssistPreview(ev->modifiers());
  // The readout uses the pixel under the cursor (floor), not the rounded vertex position
  UpdateCursorTemperature(QPoint(qFloor(view_.ViewToImageDistance(ev->position().x())),
                                 qFloor(view_.ViewToImageDistance(ev->position().y()))));

  update();
}

void PolygonCanvas::mousePressEvent(QMouseEvent* ev)
{
  // A new press means the release of this button is no longer pending (it went elsewhere)
  swallowed_buttons_.setFlag(ev->button(), false);
  if (panning_)
  {
    // Other buttons pressed during a pan must not start a drag or edit; drop their release too
    swallowed_buttons_.setFlag(ev->button(), true);
    ev->accept();
    return;
  }
  if (StartPan(ev)) return;
  if (read_only_)
  {
    // Neither this press nor its release may edit, select or draw
    swallowed_buttons_.setFlag(ev->button(), true);
    return;
  }
  const QPointF pos = WidgetToImage(ev->position());

  if (annotation_set_ == nullptr) return;
  // Only the left button starts a drag; other presses must not cancel one in progress
  if (ev->button() != Qt::LeftButton) return;
  ResetDrag();
  if (join_segment_id_ != segcore::kInvalidSegmentId)
  {
    press_consumed_ = true;
    JoinWith(pos);
    return;
  }
  if (prompt_tool_ != PromptTool::kNone)
  {
    prompt_press_ = pos;
    prompt_dragging_ = false;
    drag_press_pos_ = ev->pos();
    return;
  }

  bool ctrl  = ev->modifiers().testFlag(Qt::ControlModifier);
  bool shift = ev->modifiers().testFlag(Qt::ShiftModifier);

  if (ctrl && shift)
  {
    const segcore::Segment* seg = ResolveEditTarget();
    press_consumed_ = true;
    if (seg != nullptr && !seg->points.empty())
    {
      const int idx = FindNearestPointIndex(*seg, pos);
      // A mis-aimed click must not drag a far vertex across the image (and auto-save it)
      const QPointF nearest = qt_adapter::ToQPointF(seg->points[static_cast<size_t>(idx)]);
      const float max_distance = static_cast<float>(view_.ViewToImageDistance(MAX_VERTEX_MOVE_DISTANCE));
      if (!IsPointNearPosition(nearest, pos, max_distance))
      {
        emit EdgeAssistMessage("Ctrl+Shift+click: no vertex close enough to move");
        return;
      }
      MoveVertex(seg->id, idx, pos);
      emit PolygonsChanged();
      repaint();
    }
    return;
  }

  const float tolerance = PickTolerance();
  const float drawing_tolerance =
      static_cast<float>(view_.ViewToImageDistance(DRAWING_POINT_TOLERANCE));

  if (ev->modifiers() == Qt::AltModifier && StartMove(pos, ev->pos()))
    return;

  // Check in-progress segment for drag
  const auto* ip = annotation_set_->GetInProgress();
  if (ip != nullptr)
  {
    for (int i = 0; i < static_cast<int>(ip->points.size()); ++i)
    {
      if (IsPointNearPosition(qt_adapter::ToQPointF(ip->points[i]), pos, drawing_tolerance))
      {
        drag_segment_id_ = ip->id;
        drag_point_index_ = i;
        drag_press_pos_ = ev->pos();
        return;
      }
    }
  }

  // Check selected segment for drag
  auto sel_id = annotation_set_->GetSelectedSegmentId();
  if (sel_id != segcore::kInvalidSegmentId)
  {
    const auto* seg = annotation_set_->GetSegment(sel_id);
    if (seg != nullptr)
    {
      for (int i = 0; i < static_cast<int>(seg->points.size()); ++i)
      {
        if (IsPointNearPosition(qt_adapter::ToQPointF(seg->points[i]), pos, tolerance))
        {
          drag_segment_id_ = sel_id;
          drag_point_index_ = i;
          drag_press_pos_ = ev->pos();
          if (move_shared_points_)
            drag_shared_origin_ = seg->points[static_cast<size_t>(i)];
          return;
        }
      }
    }
  }
}

void PolygonCanvas::mouseReleaseEvent(QMouseEvent* ev)
{
  if (panning_ && ev->button() == pan_button_)
  {
    panning_ = false;
    pan_button_ = Qt::NoButton;
    UpdatePanCursor();
    return;
  }
  // Releases of buttons pressed during a pan (or of a pan cut short by a focus change) are
  // swallowed so they do not edit polygons
  if (swallowed_buttons_.testFlag(ev->button()))
  {
    swallowed_buttons_.setFlag(ev->button(), false);
    return;
  }
  if (panning_) return;
  QPointF pos = WidgetToImage(ev->position());

  if (annotation_set_ == nullptr) return;
  if (ev->button() != Qt::LeftButton && ev->button() != Qt::RightButton) return;
  if (prompt_tool_ != PromptTool::kNone && !press_consumed_)
  {
    if (ev->button() == Qt::RightButton)
      AcceptPrompt();
    else if (prompt_press_)
      FinishPromptPress(pos, ev->modifiers().testFlag(Qt::ShiftModifier));
    return;
  }
  if (move_segment_id_ != segcore::kInvalidSegmentId)
  {
    if (ev->button() != Qt::LeftButton)
      return;
    const segcore::SegmentId id = move_segment_id_;
    const bool moved = move_active_;
    const segcore::Point2D delta = moved ? MoveDelta(pos) : segcore::Point2D{};
    ResetDrag();
    if (moved)
      MovePolygon(id, delta);
    repaint();
    return;
  }
  // Releasing another button while a vertex press is pending leaves the drag untouched
  if (drag_segment_id_ != segcore::kInvalidSegmentId && ev->button() != Qt::LeftButton) return;

  // Release of a press that hit a vertex
  if (drag_segment_id_ != segcore::kInvalidSegmentId && ev->button() == Qt::LeftButton)
  {
    const segcore::SegmentId seg_id = drag_segment_id_;
    const int index = drag_point_index_;
    const bool moved = drag_active_;
    const QPointF target =
        moved ? DragTarget(DragImagePosition(ev->position()), ev->modifiers()) : QPointF();
    ResetDrag();

    // Ctrl+click deletes; Ctrl pressed only after a drag started still moves the vertex
    if (!moved && ev->modifiers().testFlag(Qt::ControlModifier))
    {
      auto point_count = [this, seg_id]() -> size_t
      {
        const segcore::Segment* ip = annotation_set_->GetInProgress();
        const segcore::Segment* seg =
            (ip != nullptr && ip->id == seg_id) ? ip : annotation_set_->GetSegment(seg_id);
        return seg != nullptr ? seg->points.size() : 0;
      };
      const size_t before = point_count();
      annotation_set_->RemovePoint(seg_id, index);
      if (point_count() != before) emit PolygonsChanged();
      repaint();
      return;
    }
    if (moved)
    {
      MoveVertex(seg_id, index, target);
      emit PolygonsChanged();
      repaint();
      return;
    }

    // Plain click on a vertex of the polygon being drawn: the first vertex closes it,
    // any other vertex is ignored (a duplicate point would be added otherwise). A click
    // with a modifier (e.g. Shift for snapping) never closes.
    const segcore::Segment* ip = annotation_set_->GetInProgress();
    if (ip != nullptr && ip->id == seg_id)
    {
      if (index == 0 && ev->modifiers() == Qt::NoModifier)
        FinishCurrentPolygon();
      return;
    }
    // Plain click on a vertex of the selected polygon: regular click handling below
  }

  const QPointF raw_pos = pos;
  pos = ApplySnap(pos);

  // Right click: commit in-progress if >= 3 points
  if (ev->button() == Qt::RightButton)
  {
    CommitInProgress();
    return;
  }

  // Ctrl+Shift+click is fully handled on press, whatever keys are still held now
  if (press_consumed_ && ev->button() == Qt::LeftButton)
  {
    press_consumed_ = false;
    return;
  }
  const bool ctrl = ev->modifiers().testFlag(Qt::ControlModifier);
  const bool shift = ev->modifiers().testFlag(Qt::ShiftModifier);
  if (ctrl && shift) return;

  // Ctrl+Click on selected segment: insert point on nearest edge
  if (ctrl)
  {
    auto sel_id = annotation_set_->GetSelectedSegmentId();
    if (sel_id != segcore::kInvalidSegmentId)
    {
      const segcore::Segment* seg = annotation_set_->GetSegment(sel_id);
      if (seg != nullptr && seg->points.size() >= 2)
      {
        if (!InsertLiveWirePoint(*seg, pos))
        {
          const int idx = segcore::InsertionIndex(*seg, qt_adapter::FromQPointF(pos));
          annotation_set_->InsertPoint(sel_id, idx, qt_adapter::FromQPointF(pos));
        }
        emit PolygonsChanged();
        repaint();
      }
    }
    return;
  }

  // Drawing mode: add point to in-progress
  if (drawing_class_id_ >= 0)
  {
    if (ev->modifiers().testFlag(Qt::AltModifier))
    {
      AddTracedPoints(raw_pos, shift);
      return;
    }
    AddDrawingPoint(raw_pos, ev->modifiers());
    repaint();
    return;
  }

  // Not drawing: try to select a polygon
  SelectPolygon(pos);
}

namespace
{

// The modifier of a key that changes what the next click does.
std::optional<Qt::KeyboardModifier> PreviewModifier(int key)
{
  switch (key)
  {
    case Qt::Key_Shift:
      return Qt::ShiftModifier;
    case Qt::Key_Control:
      return Qt::ControlModifier;
    case Qt::Key_Alt:
      return Qt::AltModifier;
    default:
      return std::nullopt;
  }
}

}  // namespace

void PolygonCanvas::keyPressEvent(QKeyEvent* ev)
{
  if (ev->key() == Qt::Key_Space)
  {
    if (!ev->isAutoRepeat())
    {
      space_held_ = true;
      UpdatePanCursor();
    }
    ev->accept();
    return;
  }
  if (const auto modifier = PreviewModifier(ev->key()))
  {
    // The previews depend on Shift/Ctrl/Alt; refresh them without waiting for a mouse move
    Qt::KeyboardModifiers modifiers = ev->modifiers();
    modifiers.setFlag(*modifier, true);
    // Outside the canvas cursor_pos_ is where the mouse left it: no rings there
    UpdateVertexHighlights(underMouse() ? modifiers : Qt::NoModifier);
    UpdateEdgeAssistPreview(modifiers);
    update();
    return;
  }
  if (read_only_ && !ev->matches(QKeySequence::Copy))
  {
    QLabel::keyPressEvent(ev);
    return;
  }
  if (ev->key() == Qt::Key_Escape && join_segment_id_ != segcore::kInvalidSegmentId)
  {
    CancelJoin();
    emit EdgeAssistMessage("Join cancelled");
    return;
  }
  if (prompt_tool_ != PromptTool::kNone && ev->key() == Qt::Key_Escape)
  {
    if (prompt_points_.isEmpty() && !prompt_box_ && !prompt_press_)
      SetPromptTool(prompt_tool_, false);
    else
      ClearPrompt();
    return;
  }
  if (prompt_tool_ != PromptTool::kNone &&
      (ev->key() == Qt::Key_Return || ev->key() == Qt::Key_Enter))
  {
    AcceptPrompt();
    return;
  }
  if (drag_segment_id_ != segcore::kInvalidSegmentId ||
      move_segment_id_ != segcore::kInvalidSegmentId)
  {
    // Escape cancels only the drag. Edits change point indices, so the pending drag is dropped
    // before them and the later release does not move a stale vertex.
    if (ev->key() == Qt::Key_Escape)
    {
      ResetDrag();
      repaint();
      return;
    }
    const bool edits = ev->key() == Qt::Key_Return || ev->key() == Qt::Key_Enter ||
                       ev->key() == Qt::Key_Delete || ev->matches(QKeySequence::Undo) ||
                       ev->matches(QKeySequence::Redo) || ev->matches(QKeySequence::Paste);
    if (edits) ResetDrag();
  }

  if (ev->key() == Qt::Key_Return || ev->key() == Qt::Key_Enter)
  {
    FinishCurrentPolygon();
  }
  else if (ev->key() == Qt::Key_Escape)
  {
    if (annotation_set_ != nullptr && annotation_set_->GetInProgress() != nullptr)
    {
      ClearCurrentPolygon();
    }
    else
    {
      DeselectAll();
    }
  }
  else if (ev->key() == Qt::Key_Delete)
  {
    DeleteSelectedPolygon();
  }
  else if (ev->matches(QKeySequence::Undo))
  {
    Undo();
  }
  else if (ev->matches(QKeySequence::Redo))
  {
    Redo();
  }
  else if (ev->matches(QKeySequence::Copy))
  {
    CopySelectedPolygon();
  }
  else if (ev->matches(QKeySequence::Paste))
  {
    PastePolygon();
  }
  else
  {
    QLabel::keyPressEvent(ev);
  }
}

void PolygonCanvas::keyReleaseEvent(QKeyEvent* ev)
{
  if (ev->key() == Qt::Key_Space)
  {
    if (!ev->isAutoRepeat())
    {
      space_held_ = false;
      UpdatePanCursor();
    }
    ev->accept();
    return;
  }
  if (const auto modifier = PreviewModifier(ev->key()))
  {
    // Modifier state reported with the event may still include the released key
    Qt::KeyboardModifiers modifiers = ev->modifiers();
    modifiers.setFlag(*modifier, false);
    UpdateVertexHighlights(underMouse() ? modifiers : Qt::NoModifier);
    UpdateEdgeAssistPreview(modifiers);
    update();
  }
  QLabel::keyReleaseEvent(ev);
}

void PolygonCanvas::leaveEvent(QEvent* ev)
{
  cursor_on_canvas_ = false;
  snap_preview_.reset();
  trace_preview_.clear();
  UpdateVertexHighlights(Qt::NoModifier);
  update();
  QLabel::leaveEvent(ev);
}

void PolygonCanvas::focusOutEvent(QFocusEvent* ev)
{
  // Key releases go to the new focus widget, so rings for held modifiers would stay
  trace_preview_.clear();
  UpdateVertexHighlights(Qt::NoModifier);
  // The space release may be delivered elsewhere; never leave the canvas stuck in pan mode.
  // The pan button may still be held: its release must not act as a click.
  space_held_ = false;
  if (panning_) swallowed_buttons_.setFlag(pan_button_, true);
  panning_ = false;
  pan_button_ = Qt::NoButton;
  UpdatePanCursor();
  update();
  QLabel::focusOutEvent(ev);
}

void PolygonCanvas::paintEvent(QPaintEvent*)
{
  QPainter painter(this);
  DrawImage(painter);
  DrawIsotherms(painter);
  DrawEdgeOverlay(painter);
  DrawCompletedSegments(painter);
  DrawInProgressSegment(painter);
  DrawEdgeAssistPreview(painter);
  DrawPrompt(painter);
  if (!polygon_stats_timer_.isActive())
    polygon_stats_timer_.start();
}

QSize PolygonCanvas::GetOriginalImageSize() const
{
  if (!pixmap().isNull()) return pixmap().size();
  return QSize(0, 0);
}

bool PolygonCanvas::ExportAnnotations(const QString& filename, int, QString* error)
{
  if (annotation_set_ == nullptr)
  {
    if (error != nullptr) *error = "No annotations to export";
    return false;
  }

  QSize img_size = GetOriginalImageSize();
  if (img_size.width() == 0 || img_size.height() == 0)
  {
    if (error != nullptr) *error = "No image loaded";
    return false;
  }

  std::string text = segcore::SegmentsToNormalizedFormat(
      annotation_set_->GetSegments(), img_size.width(), img_size.height());

  QString reason;
  if (!atomicfile::WriteFile(filename, QByteArray::fromStdString(text), atomicfile::Mode::kText,
                             &reason))
  {
    spdlog::error("Cannot export annotations: {}", reason.toStdString());
    if (error != nullptr) *error = reason;
    return false;
  }

  spdlog::info("Annotations exported to: {}", filename.toStdString());
  return true;
}

void PolygonCanvas::LoadAnnotations(const QString& filepath, const QVector<QColor>& class_colors)
{
  if (annotation_set_ == nullptr) return;

  QSize img_size = GetOriginalImageSize();
  if (img_size.width() == 0 || img_size.height() == 0) return;

  QFile file(filepath);
  if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
  {
    spdlog::error("Cannot open file for reading: {}", filepath.toStdString());
    return;
  }

  class_colors_ = class_colors;
  ResetDrag();
  drawing_class_id_ = -1;

  std::string text = file.readAll().toStdString();
  auto segments = segcore::NormalizedFormatToSegments(text, img_size.width(), img_size.height());
  annotation_set_->LoadSegments(segments);
  DeselectIfHidden();

  update();
  spdlog::info("Loaded {} polygons from: {}", segments.size(), filepath.toStdString());
}

void PolygonCanvas::ClearAllPolygons()
{
  if (read_only_)
    return;
  if (annotation_set_ != nullptr) annotation_set_->ClearAll();
  drawing_class_id_ = -1;
  emit PolygonsChanged();
  update();
}

void PolygonCanvas::DeleteAllPolygons()
{
  if (annotation_set_ == nullptr || read_only_)
    return;
  ResetDrag();
  annotation_set_->DeleteAllSegments();
  drawing_class_id_ = -1;
  emit PolygonsChanged();
  update();
}

bool PolygonCanvas::AddPolygonFromNormalized(const QVector<QPointF>& normalized, int class_id)
{
  if (annotation_set_ == nullptr || read_only_)
    return false;
  const QSize size = GetOriginalImageSize();
  const std::vector<segcore::Point2D> pts =
      plugin_points::NormalizedToImagePolygon(normalized, size.width(), size.height());
  if (pts.empty())
    return false;
  // One undoable step that leaves a polygon the user is drawing untouched
  if (annotation_set_->AddSegment(class_id, pts) == segcore::kInvalidSegmentId)
    return false;
  emit PolygonsChanged();
  repaint();
  spdlog::info("Added plugin polygon with {} points (class_id={})", pts.size(), class_id);
  return true;
}

segcore::SegmentId PolygonCanvas::VisibleSegmentAt(const QPointF& pos) const
{
  const auto& all = annotation_set_->GetSegments();
  if (!polygons_hidden_ && !current_class_only_ && hidden_ids_.isEmpty())
    return segcore::HitTestSegment(all, qt_adapter::FromQPointF(pos));
  return segcore::HitTestSegment(VisibleSegments(), qt_adapter::FromQPointF(pos));
}

std::vector<segcore::Segment> PolygonCanvas::VisibleSegments() const
{
  const auto& all = annotation_set_->GetSegments();
  std::vector<segcore::Segment> visible;
  std::copy_if(all.begin(), all.end(), std::back_inserter(visible),
               [this](const segcore::Segment& seg) { return IsSegmentVisible(seg); });
  return visible;
}

std::vector<segcore::Segment> PolygonCanvas::VisibleRings() const
{
  std::vector<segcore::Segment> rings;
  for (segcore::Segment& seg : VisibleSegments())
  {
    for (segcore::Outline& ring : segcore::SplitRings(seg.points))
    {
      seg.points = std::move(ring);
      rings.push_back(seg);
    }
  }
  return rings;
}

void PolygonCanvas::SelectPolygon(const QPointF& pos)
{
  if (annotation_set_ == nullptr) return;
  const segcore::SegmentId seg_id = VisibleSegmentAt(pos);
  annotation_set_->DeselectAll();
  if (seg_id != segcore::kInvalidSegmentId)
  {
    annotation_set_->SelectSegment(seg_id);
    spdlog::info("Selected segment {}", seg_id);
  }
  else
  {
    spdlog::info("Deselected all");
  }
  emit SelectionChanged();
  repaint();
}

void PolygonCanvas::DeselectAll()
{
  if (annotation_set_ != nullptr) annotation_set_->DeselectAll();
  emit SelectionChanged();
  repaint();
}

void PolygonCanvas::SelectObject(segcore::SegmentId id)
{
  if (annotation_set_ == nullptr)
    return;
  ResetDrag();
  annotation_set_->DeselectAll();
  const segcore::Segment* seg = annotation_set_->GetSegment(id);
  if (seg != nullptr && IsSegmentVisible(*seg))
    annotation_set_->SelectSegment(id);
  emit SelectionChanged();
  repaint();
}

void PolygonCanvas::SetObjectHidden(segcore::SegmentId id, bool hidden)
{
  if (hidden)
    hidden_ids_.insert(id);
  else
    hidden_ids_.remove(id);
  DeselectIfHidden();
  emit SelectionChanged();
  update();
}

bool PolygonCanvas::MovePolygon(segcore::SegmentId id, segcore::Point2D delta)
{
  const segcore::Segment* seg = annotation_set_->GetSegment(id);
  if (seg == nullptr)
    return false;
  const QSize size = GetOriginalImageSize();
  delta = segcore::ClampTranslation(seg->points, delta, size.width(), size.height());
  if (delta == segcore::Point2D{})
    return false;
  annotation_set_->ReplacePoints({{id, segcore::Translated(seg->points, delta)}});
  emit PolygonsChanged();
  return true;
}

bool PolygonCanvas::MoveSelectedPolygon(const QPointF& delta)
{
  if (annotation_set_ == nullptr || read_only_)
    return false;
  ResetDrag();
  DeselectIfHidden();
  if (!MovePolygon(annotation_set_->GetSelectedSegmentId(), qt_adapter::FromQPointF(delta)))
    return false;
  update();
  return true;
}

void PolygonCanvas::SetReadOnly(bool read_only)
{
  read_only_ = read_only;
  if (read_only_)
  {
    CancelJoin();
    ClearPrompt();
    ResetDrag();
  }
}

void PolygonCanvas::DeleteSelectedPolygon()
{
  if (annotation_set_ == nullptr || read_only_)
    return;
  DeselectIfHidden();
  auto sel_id = annotation_set_->GetSelectedSegmentId();
  if (sel_id != segcore::kInvalidSegmentId)
  {
    annotation_set_->DeleteSegment(sel_id);
    emit PolygonsChanged();
    update();
  }
}

bool PolygonCanvas::SetSelectedPolygonClass(int class_id)
{
  if (annotation_set_ == nullptr || read_only_)
    return false;
  DeselectIfHidden();
  const auto sel_id = annotation_set_->GetSelectedSegmentId();
  if (sel_id == segcore::kInvalidSegmentId)
    return false;
  if (!annotation_set_->SetSegmentClass(sel_id, class_id))
    return false;
  // Not deselected here if "current class only" now hides it: the caller makes class_id the
  // current class next, and every selection edit drops a hidden selection first anyway.
  emit PolygonsChanged();
  update();
  return true;
}

void PolygonCanvas::StartJoin()
{
  if (annotation_set_ == nullptr || read_only_)
    return;
  DeselectIfHidden();
  const auto id = annotation_set_->GetSelectedSegmentId();
  const segcore::Segment* ip = annotation_set_->GetInProgress();
  if (id == segcore::kInvalidSegmentId || (ip != nullptr && !ip->points.empty()))
  {
    emit EdgeAssistMessage("Select a polygon first, then the one to join it with");
    return;
  }
  join_segment_id_ = id;
  UpdatePanCursor();
  emit EdgeAssistMessage("Click the polygon to join with the selected one (Esc cancels)");
}

void PolygonCanvas::CancelJoin()
{
  if (std::exchange(join_segment_id_, segcore::kInvalidSegmentId) != segcore::kInvalidSegmentId)
    UpdatePanCursor();
}

void PolygonCanvas::JoinWith(const QPointF& pos)
{
  const segcore::SegmentId id = join_segment_id_;
  CancelJoin();
  // Undo or a deletion may have removed the polygon in the meantime
  const segcore::Segment* seg = annotation_set_->GetSegment(id);
  if (seg == nullptr)
    return;
  // One of the two may lie inside the other, so the selected one is left out of the search
  std::vector<segcore::Segment> others = VisibleSegments();
  others.erase(std::remove_if(others.begin(), others.end(),
                              [id](const segcore::Segment& other) { return other.id == id; }),
               others.end());
  const segcore::Segment* other =
      annotation_set_->GetSegment(segcore::HitTestSegment(others, qt_adapter::FromQPointF(pos)));
  if (other == nullptr)
  {
    emit EdgeAssistMessage("Nothing joined: there is no other polygon at this place");
    return;
  }
  const auto joined = segcore::JoinOutlines(seg->points, other->points);
  if (!joined.has_value())
  {
    emit EdgeAssistMessage("Nothing joined: the outlines cross each other");
    return;
  }
  annotation_set_->RegroupSegments(id, {*joined}, {other->id});
  emit PolygonsChanged();
  emit SelectionChanged();
  repaint();
}

void PolygonCanvas::SetClickToMask(bool enabled)
{
  SetPromptTool(PromptTool::kPluginMask, enabled);
}

void PolygonCanvas::SetValueWand(bool enabled)
{
  SetPromptTool(PromptTool::kValueWand, enabled);
}

void PolygonCanvas::EmitPromptToolChanged(PromptTool tool, bool enabled)
{
  if (tool == PromptTool::kPluginMask)
    emit ClickToMaskChanged(enabled);
  else if (tool == PromptTool::kValueWand)
    emit ValueWandChanged(enabled);
}

void PolygonCanvas::SetPromptTool(PromptTool tool, bool enabled)
{
  const segcore::Segment* ip =
      annotation_set_ != nullptr ? annotation_set_->GetInProgress() : nullptr;
  if (enabled && (read_only_ || (ip != nullptr && !ip->points.empty())))
  {
    emit EdgeAssistMessage(read_only_ ? "The polygons of this image cannot be changed"
                                      : "Finish or cancel the polygon being drawn first");
    EmitPromptToolChanged(tool, false);
    return;
  }
  if (enabled == (prompt_tool_ == tool))
    return;
  CancelJoin();
  // The button may still be down: its release must not add a point
  if (prompt_press_)
    swallowed_buttons_.setFlag(Qt::LeftButton, true);
  ClearPrompt();
  ResetDrag();
  ClearLiveWirePreview();
  snap_preview_.reset();
  UpdateVertexHighlights(Qt::NoModifier);
  const PromptTool previous = std::exchange(prompt_tool_, enabled ? tool : PromptTool::kNone);
  wand_wheel_rest_ = 0;
  UpdatePanCursor();
  if (enabled)
  {
    emit EdgeAssistMessage(
        tool == PromptTool::kValueWand
            ? "Click an object or drag a box around it; Shift+wheel changes the threshold (Esc "
              "leaves the Value Wand)"
            : "Click an object or drag a box around it (Esc leaves Click to Mask)");
    EmitPromptToolChanged(previous, false);
  }
  EmitPromptToolChanged(tool, enabled);
}

void PolygonCanvas::ClearPrompt()
{
  prompt_points_.clear();
  prompt_box_.reset();
  prompt_press_.reset();
  prompt_dragging_ = false;
  prompt_outline_.clear();
  prompt_pending_ = false;
  ++prompt_sequence_;
  update();
}

void PolygonCanvas::FinishPromptPress(const QPointF& pos, bool exclude)
{
  const QPointF start = *std::exchange(prompt_press_, std::nullopt);
  const QRectF box = QRectF(start, pos).normalized();
  if (std::exchange(prompt_dragging_, false))
  {
    update();
    if (box.isEmpty())
      return;
    // A box starts the next object description over
    prompt_points_.clear();
    prompt_box_ = box;
  }
  else if (IsValueWand())
  {
    if (exclude)
    {
      emit EdgeAssistMessage(
          "Value Wand: Shift+click removes nothing; change the threshold with "
          "Shift+wheel or drag a box");
      return;
    }
    if (prompt_box_ && !prompt_box_->contains(start))
    {
      emit EdgeAssistMessage("Value Wand: click inside the box (Esc starts over)");
      return;
    }
    prompt_points_.append({start, true});
  }
  else if (exclude && prompt_points_.isEmpty() && !prompt_box_)
  {
    emit EdgeAssistMessage("Click the object first; Shift+click then removes a part of the mask");
    return;
  }
  else
  {
    prompt_points_.append({start, !exclude});
  }
  EmitPrompt();
}

void PolygonCanvas::EmitPrompt()
{
  const QSize size = GetOriginalImageSize();
  const bool described =
      prompt_box_ || std::any_of(prompt_points_.cbegin(), prompt_points_.cend(),
                                 [](const PromptPoint& point) { return point.include; });
  if (!described || size.isEmpty())
  {
    ClearPrompt();
    return;
  }
  if (IsValueWand())
  {
    UpdateWandOutline();
    return;
  }
  QJsonObject prompt;
  QJsonArray points;
  for (const PromptPoint& point : std::as_const(prompt_points_))
  {
    points.append(QJsonArray{point.pos.x() / size.width(), point.pos.y() / size.height(),
                             point.include ? 1 : 0});
  }
  if (!points.isEmpty())
    prompt.insert("points", points);
  if (prompt_box_)
  {
    prompt.insert(
        "box",
        QJsonArray{prompt_box_->left() / size.width(), prompt_box_->top() / size.height(),
                   prompt_box_->right() / size.width(), prompt_box_->bottom() / size.height()});
  }
  prompt_pending_ = true;
  update();
  emit PromptChanged(++prompt_sequence_, prompt);
}

void PolygonCanvas::UpdateWandOutline()
{
  prompt_outline_.clear();
  update();
  const QSize size = GetOriginalImageSize();
  const std::vector<float>* values = edge_assist_.RawValues();
  if (values == nullptr)
  {
    ClearPrompt();
    emit EdgeAssistMessage(
        "Value Wand: this colour image has no values; it needs a data file or a grey image");
    return;
  }
  edgefit::PixelRect rect{0, 0, size.width(), size.height()};
  if (prompt_box_)
  {
    rect = {qFloor(prompt_box_->left()), qFloor(prompt_box_->top()), qCeil(prompt_box_->right()),
            qCeil(prompt_box_->bottom())};
  }
  std::vector<edgefit::Pixel> seeds;
  for (const PromptPoint& point : std::as_const(prompt_points_))
  {
    // The right and the bottom edge belong to the last pixel, of the box as of the image
    seeds.push_back({std::min(qFloor(point.pos.x()), rect.x1 - 1),
                     std::min(qFloor(point.pos.y()), rect.y1 - 1)});
  }
  // The histogram does not depend on the constant: turning the wheel does not count it again
  const uint64_t generation = edge_assist_.TemperatureGeneration();
  const edgefit::PixelRect& cached = wand_otsu_.rect;
  if (!wand_otsu_.valid || wand_otsu_.temperature_generation != generation ||
      cached.x0 != rect.x0 || cached.y0 != rect.y0 || cached.x1 != rect.x1 || cached.y1 != rect.y1)
  {
    wand_otsu_ = {generation, rect,
                  edgefit::OtsuThreshold(*values, size.width(), size.height(), rect), true};
  }
  if (!wand_otsu_.threshold.has_value())
  {
    emit EdgeAssistMessage(
        "Value Wand: there are no two different values here, nothing to outline");
    return;
  }
  edgefit::ValueRegion region = edgefit::FindValueRegion(
      *values, size.width(), size.height(), rect, seeds, *wand_otsu_.threshold + wand_offset_);
  prompt_outline_ = std::move(region.outline);
  const QString threshold = WandThresholdText(wand_otsu_.threshold);
  if (prompt_outline_.empty())
  {
    emit EdgeAssistMessage(threshold + (seeds.empty() ? ": nothing in the box is above it"
                                                      : ": there is no value at this place"));
    return;
  }
  emit EdgeAssistMessage(
      threshold + (region.parts_left_out ? ", only the largest part could be outlined" : "") +
      ". Shift+wheel changes it, Enter adds the polygon");
}

QString PolygonCanvas::WandThresholdText(std::optional<double> otsu) const
{
  const PixelValues* pixel_values = edge_assist_.ImagePixelValues();
  // As many decimals as a step of the wheel needs, and three digits of the threshold
  const auto decimals_for = [](double value, int digits)
  {
    return value != 0.0 ? digits - static_cast<int>(std::floor(std::log10(std::abs(value)) + 1e-9))
                        : 0;
  };
  const int decimals =
      std::clamp(std::max(decimals_for(edge_assist_.IsolineStep() / WAND_STEPS_PER_ISOLINE, 0),
                          decimals_for(otsu.value_or(0.0), 2)),
                 0, 6);
  const auto number = [decimals](double value) { return QString::number(value, 'f', decimals); };
  const QString constant = (wand_offset_ < 0.0 ? "- " : "+ ") + number(std::abs(wand_offset_));
  if (!otsu.has_value())
    return "Threshold = Otsu " + constant;
  QString unit;
  QString source;
  if (pixel_values != nullptr)
    unit = pixel_values->UnitSuffix();
  else if (edge_assist_.UsesTemperatureFile())
    unit = QStringLiteral(" \u00B0C");
  else
    source = QString(", grey levels as %1 to %2")
                 .arg(edge_assist_.Settings().gray_t_min)
                 .arg(edge_assist_.Settings().gray_t_max);
  return QString("Threshold %1%2 (Otsu %3 %4%5)")
      .arg(number(*otsu + wand_offset_), unit, number(*otsu), constant, source);
}

void PolygonCanvas::ChangeWandOffset(int wheel_delta)
{
  // A touchpad sends many small movements
  wand_wheel_rest_ += std::clamp(wheel_delta, -MAX_WHEEL_DELTA, MAX_WHEEL_DELTA);
  const int steps = wand_wheel_rest_ / QWheelEvent::DefaultDeltasPerStep;
  if (steps == 0)
    return;
  wand_wheel_rest_ -= steps * QWheelEvent::DefaultDeltasPerStep;
  const double step = edge_assist_.IsolineStep() / WAND_STEPS_PER_ISOLINE;
  const auto [min, max] = EdgeAssistSettings::Range("wand_offset");
  wand_offset_ = std::clamp(wand_offset_ + steps * step, min, max);
  if (std::abs(wand_offset_) < step * 1e-6)
    wand_offset_ = 0.0;  // the rest of 0.1 + 0.2 - 0.3
  if (prompt_points_.isEmpty() && !prompt_box_)
    emit EdgeAssistMessage(WandThresholdText(std::nullopt));
  else
    EmitPrompt();
}

void PolygonCanvas::SetPromptOutline(int sequence, const QVector<QPointF>& outline)
{
  if (sequence != prompt_sequence_ || !prompt_pending_)
    return;
  prompt_pending_ = false;
  const QSize size = GetOriginalImageSize();
  prompt_outline_ = plugin_points::NormalizedToImagePolygon(outline, size.width(), size.height());
  update();
}

void PolygonCanvas::AcceptPrompt()
{
  if (prompt_pending_)
  {
    emit EdgeAssistMessage("The mask is still being computed");
    return;
  }
  if (prompt_outline_.empty() || annotation_set_ == nullptr)
    return;
  const int class_id = drawing_class_id_ >= 0 ? drawing_class_id_ : visible_class_id_;
  if (class_id < 0 || class_id >= class_colors_.size())
  {
    emit EdgeAssistMessage("Choose a class first, then press Enter to accept the mask");
    return;
  }
  const segcore::SegmentId id = annotation_set_->AddSegment(class_id, prompt_outline_);
  ClearPrompt();
  if (id == segcore::kInvalidSegmentId)
    return;
  annotation_set_->SelectSegment(id);
  DeselectIfHidden();
  emit PolygonsChanged();
}

void PolygonCanvas::DrawPrompt(QPainter& painter)
{
  if (prompt_tool_ == PromptTool::kNone)
    return;
  painter.save();
  painter.setRenderHint(QPainter::Antialiasing);
  painter.setBrush(Qt::NoBrush);
  // A dark line below the bright one, so that it shows on any image
  const auto stroke = [&painter](const auto& draw)
  {
    painter.setPen(QPen(QColor(0, 0, 0, 160), 3));
    draw();
    painter.setPen(QPen(QColor(0, 220, 255), 1.5, Qt::DashLine));
    draw();
  };
  if (!prompt_outline_.empty())
  {
    QPolygonF outline;
    for (const segcore::Point2D& point : prompt_outline_)
      outline.append(ToView(qt_adapter::ToQPointF(point)));
    stroke([&]() { painter.drawPolygon(outline); });
  }
  std::optional<QRectF> box = prompt_box_;
  if (prompt_dragging_ && prompt_press_)
    box = QRectF(*prompt_press_, cursor_pos_).normalized();
  if (box)
    stroke([&]() { painter.drawRect(QRectF(ToView(box->topLeft()), ToView(box->bottomRight()))); });
  painter.setPen(QPen(Qt::black, 1));
  for (const PromptPoint& point : std::as_const(prompt_points_))
  {
    painter.setBrush(point.include ? QColor(0, 200, 0) : QColor(230, 0, 0));
    painter.drawEllipse(ToView(point.pos), POINT_DRAW_SIZE, POINT_DRAW_SIZE);
  }
  painter.restore();
}

bool PolygonCanvas::SplitSelectedPolygon()
{
  if (annotation_set_ == nullptr || read_only_)
    return false;
  DeselectIfHidden();
  const segcore::Segment* seg =
      annotation_set_->GetSegment(annotation_set_->GetSelectedSegmentId());
  const std::vector<segcore::Outline> rings =
      seg != nullptr ? segcore::SplitRings(seg->points) : std::vector<segcore::Outline>();
  if (seg == nullptr || rings.size() < 2)
  {
    emit EdgeAssistMessage("Select an object with holes or several parts to split it");
    return false;
  }
  annotation_set_->RegroupSegments(seg->id, rings, {});
  emit PolygonsChanged();
  repaint();
  return true;
}

int PolygonCanvas::GetSelectedPolygonIndex() const
{
  if (annotation_set_ == nullptr) return -1;
  return (annotation_set_->GetSelectedSegmentId() != segcore::kInvalidSegmentId) ? 0 : -1;
}

bool PolygonCanvas::HasAnnotations() const
{
  return annotation_set_ != nullptr && !annotation_set_->GetSegments().empty();
}

int PolygonCanvas::GetAnnotationCount() const
{
  if (annotation_set_ == nullptr) return 0;
  return static_cast<int>(annotation_set_->GetSegments().size());
}

void PolygonCanvas::Undo()
{
  // First the clicks not accepted yet, the last one first
  if (!prompt_points_.isEmpty() || prompt_box_)
  {
    if (prompt_points_.isEmpty())
      prompt_box_.reset();
    else
      prompt_points_.removeLast();
    EmitPrompt();
    return;
  }
  if (annotation_set_ == nullptr || read_only_ || !annotation_set_->CanUndo())
    return;
  annotation_set_->Undo();
  DeselectIfHidden();
  emit PolygonsChanged();
  // The in-progress polygon may have changed under the preview
  UpdateEdgeAssistPreview(QGuiApplication::keyboardModifiers());
  repaint();
}

void PolygonCanvas::Redo()
{
  if (annotation_set_ == nullptr || read_only_ || !annotation_set_->CanRedo())
    return;
  annotation_set_->Redo();
  DeselectIfHidden();
  emit PolygonsChanged();
  UpdateEdgeAssistPreview(QGuiApplication::keyboardModifiers());
  repaint();
}

bool PolygonCanvas::CanUndo() const
{
  return annotation_set_ != nullptr && annotation_set_->CanUndo();
}

bool PolygonCanvas::CanRedo() const
{
  return annotation_set_ != nullptr && annotation_set_->CanRedo();
}

void PolygonCanvas::CopySelectedPolygon()
{
  if (annotation_set_ == nullptr) return;
  auto sel_id = annotation_set_->GetSelectedSegmentId();
  if (sel_id != segcore::kInvalidSegmentId)
  {
    annotation_set_->CopySegment(sel_id);
  }
}

void PolygonCanvas::PastePolygon()
{
  if (annotation_set_ == nullptr || read_only_)
    return;
  segcore::SegmentId pasted_id = annotation_set_->PasteSegment();
  if (pasted_id == segcore::kInvalidSegmentId) return;
  annotation_set_->SelectSegment(pasted_id);
  DeselectIfHidden();
  emit PolygonsChanged();
  repaint();
}

bool PolygonCanvas::HasClipboard() const
{
  return annotation_set_ != nullptr && annotation_set_->HasClipboard();
}

void PolygonCanvas::UpdateVertexHighlights(Qt::KeyboardModifiers modifiers)
{
  const bool ctrl = modifiers.testFlag(Qt::ControlModifier);
  const bool shift = modifiers.testFlag(Qt::ShiftModifier);
  snap_point_mode_ = ctrl && shift;
  snap_highlight_point_index_ = -1;
  snap_highlight_segment_id_ = segcore::kInvalidSegmentId;
  ctrl_delete_segment_id_ = segcore::kInvalidSegmentId;
  ctrl_delete_point_index_ = -1;
  ctrl_insert_segment_id_ = segcore::kInvalidSegmentId;
  ctrl_insert_point_a_ = -1;
  ctrl_insert_point_b_ = -1;
  if (snap_point_mode_)
    UpdateSnapHighlight();
  else if (ctrl)
    UpdateCtrlHighlight();
}

void PolygonCanvas::UpdateSnapHighlight()
{
  if (annotation_set_ == nullptr)
  {
    snap_highlight_point_index_ = -1;
    snap_highlight_segment_id_ = segcore::kInvalidSegmentId;
    return;
  }

  const segcore::Segment* seg = ResolveEditTarget();
  if (seg == nullptr || seg->points.empty())
  {
    snap_highlight_point_index_ = -1;
    snap_highlight_segment_id_ = segcore::kInvalidSegmentId;
    return;
  }

  snap_highlight_segment_id_ = seg->id;
  snap_highlight_point_index_ = FindNearestPointIndex(*seg, cursor_pos_);
}

const segcore::Segment* PolygonCanvas::ResolveEditTarget() const
{
  if (annotation_set_ == nullptr)
    return nullptr;
  if (const segcore::Segment* ip = annotation_set_->GetInProgress())
    return ip;
  const segcore::SegmentId sel_id = annotation_set_->GetSelectedSegmentId();
  if (sel_id == segcore::kInvalidSegmentId)
    return nullptr;
  return annotation_set_->GetSegment(sel_id);
}

void PolygonCanvas::UpdateCtrlHighlight()
{
  ctrl_delete_segment_id_ = segcore::kInvalidSegmentId;
  ctrl_delete_point_index_ = -1;
  ctrl_insert_segment_id_ = segcore::kInvalidSegmentId;
  ctrl_insert_point_a_ = -1;
  ctrl_insert_point_b_ = -1;

  if (annotation_set_ == nullptr) return;

  const float tolerance = PickTolerance();
  const float drawing_tolerance =
      static_cast<float>(view_.ViewToImageDistance(DRAWING_POINT_TOLERANCE));

  // Check in-progress segment first (matching mousePressEvent drag priority and tolerance)
  const auto* ip = annotation_set_->GetInProgress();
  if (ip != nullptr)
  {
    for (int i = 0; i < static_cast<int>(ip->points.size()); ++i)
    {
      if (IsPointNearPosition(qt_adapter::ToQPointF(ip->points[static_cast<size_t>(i)]),
                              cursor_pos_, drawing_tolerance))
      {
        ctrl_delete_segment_id_ = ip->id;
        ctrl_delete_point_index_ = i;
        return;
      }
    }
  }

  auto sel_id = annotation_set_->GetSelectedSegmentId();
  if (sel_id == segcore::kInvalidSegmentId) return;
  const auto* seg = annotation_set_->GetSegment(sel_id);
  if (seg == nullptr) return;

  // Check selected segment for nearby point (delete). A minimal polygon cannot lose a vertex,
  // so no delete highlight is shown for it.
  for (int i = 0; i < static_cast<int>(seg->points.size()); ++i)
  {
    if (IsPointNearPosition(qt_adapter::ToQPointF(seg->points[static_cast<size_t>(i)]), cursor_pos_,
                            tolerance))
    {
      if (static_cast<int>(seg->points.size()) > segcore::kMinPolygonPoints)
      {
        ctrl_delete_segment_id_ = sel_id;
        ctrl_delete_point_index_ = i;
      }
      return;
    }
  }

  // No nearby point: show insert edge highlight
  if (static_cast<int>(seg->points.size()) >= 2)
  {
    int n = static_cast<int>(seg->points.size());
    int idx = segcore::InsertionIndex(*seg, qt_adapter::FromQPointF(cursor_pos_));
    ctrl_insert_segment_id_ = sel_id;
    segcore::DetourEnds ends{(idx - 1 + n) % n, idx % n};
    if (livewire_enabled_ && edge_assist_.Field().IsValid())
      ends = segcore::FindDetourEnds(seg->points, idx, qt_adapter::FromQPointF(cursor_pos_));
    ctrl_insert_point_a_ = ends.from;
    ctrl_insert_point_b_ = ends.to;
  }
}

int PolygonCanvas::FindNearestPointIndex(const segcore::Segment& seg, const QPointF& pos) const
{
  int nearest = 0;
  double min_dist_sq = std::numeric_limits<double>::max();
  for (int i = 0; i < static_cast<int>(seg.points.size()); ++i)
  {
    const segcore::Point2D& p = seg.points[static_cast<size_t>(i)];
    const double dx = p.x - pos.x();
    const double dy = p.y - pos.y();
    const double dist_sq = dx * dx + dy * dy;
    if (dist_sq < min_dist_sq)
    {
      min_dist_sq = dist_sq;
      nearest = i;
    }
  }
  return nearest;
}

bool PolygonCanvas::IsPointNearPosition(const QPointF& point, const QPointF& position,
                                        float tolerance) const
{
  const double dx = point.x() - position.x();
  const double dy = point.y() - position.y();
  const double t = static_cast<double>(tolerance);
  return dx * dx + dy * dy <= t * t;
}

void PolygonCanvas::DrawImage(QPainter& painter)
{
  const QPixmap pix = display_pixmap_.isNull() ? pixmap() : display_pixmap_;
  if (pix.isNull()) return;
  const QRectF target = view_.ImageRectInView(pix.size());
  if (edge_map_only_)
  {
    painter.fillRect(target, Qt::black);
  }
  else
  {
    // Let the painter scale (clipped to the exposed region) instead of allocating a zoomed copy
    // of the whole image on every repaint. Pixels stay sharp when zoomed in.
    painter.save();
    painter.setRenderHint(QPainter::SmoothPixmapTransform, view_.Scale() < 1.0);
    painter.drawPixmap(target, pix, QRectF(pix.rect()));
    painter.restore();
  }
}

void PolygonCanvas::DrawEdgeOverlay(QPainter& painter)
{
  // Both images are built with the edge map; the painter only scales them (a scaled copy
  // would be huge at high zoom)
  if (!edges_.isValid())
    return;
  if (edge_map_only_)
  {
    painter.drawImage(view_.ImageRectInView(edges_.map_image.size()), edges_.map_image);
    return;
  }
  if (!edges_visible_)
    return;
  // Same opacity as the isotherms; pixels stay sharp when zoomed in
  painter.save();
  painter.setOpacity(std::clamp(edge_assist_.Settings().opacity, 0.0, 1.0));
  painter.drawImage(view_.ImageRectInView(edges_.overlay.size()), edges_.overlay);
  painter.restore();
}

QPointF PolygonCanvas::DragTarget(const QPointF& pos, Qt::KeyboardModifiers modifiers)
{
  return ResolveSnap(pos, VertexNormal(drag_segment_id_, drag_point_index_), modifiers);
}

void PolygonCanvas::ResetDrag()
{
  drag_segment_id_ = segcore::kInvalidSegmentId;
  drag_point_index_ = -1;
  drag_active_ = false;
  drag_shared_origin_.reset();
  press_consumed_ = false;
  move_segment_id_ = segcore::kInvalidSegmentId;
  move_delta_ = {};
  if (std::exchange(move_active_, false))
    UpdatePanCursor();
}

bool PolygonCanvas::StartMove(const QPointF& pos, const QPoint& widget_pos)
{
  // While a polygon is being drawn, Alt+click follows a neighbour (AddTracedPoints)
  const segcore::Segment* ip = annotation_set_->GetInProgress();
  if (ip != nullptr && !ip->points.empty())
    return false;
  // The selected polygon first: it may lie under another one
  const segcore::Segment* seg =
      annotation_set_->GetSegment(annotation_set_->GetSelectedSegmentId());
  segcore::SegmentId id = segcore::kInvalidSegmentId;
  if (seg != nullptr && IsSegmentVisible(*seg) &&
      segcore::PointInPolygon(seg->points, qt_adapter::FromQPointF(pos)))
    id = seg->id;
  else
    id = VisibleSegmentAt(pos);
  if (id == segcore::kInvalidSegmentId)
    return false;
  SelectObject(id);
  move_segment_id_ = id;
  move_press_pos_ = pos;
  drag_press_pos_ = widget_pos;
  return true;
}

segcore::Point2D PolygonCanvas::MoveDelta(const QPointF& pos) const
{
  const segcore::Segment* seg = annotation_set_->GetSegment(move_segment_id_);
  if (seg == nullptr)
    return {};
  const QSize size = GetOriginalImageSize();
  return segcore::ClampTranslation(seg->points, qt_adapter::FromQPointF(pos - move_press_pos_),
                                   size.width(), size.height());
}

QPointF PolygonCanvas::VertexView(const segcore::Segment& seg, int index) const
{
  QPointF point = qt_adapter::ToQPointF(seg.points[static_cast<size_t>(index)]);
  if (move_active_ && move_segment_id_ == seg.id)
    point += qt_adapter::ToQPointF(move_delta_);
  return ToView(point);
}

QPointF PolygonCanvas::DisplayPoint(const segcore::Segment& seg, int index) const
{
  // While a vertex is being dragged, render it at the cursor so the contour follows the mouse
  if (drag_active_ && drag_segment_id_ == seg.id && drag_point_index_ == index)
  {
    return ToView(drag_target_);
  }
  if (drag_active_ && drag_shared_origin_.has_value() && IsSegmentVisible(seg))
  {
    const segcore::Point2D& p = seg.points[static_cast<size_t>(index)];
    if (std::hypot(p.x - drag_shared_origin_->x, p.y - drag_shared_origin_->y) <
        segcore::kSharedVertexDistance)
      return ToView(drag_target_);
  }
  return VertexView(seg, index);
}

void PolygonCanvas::DrawCompletedSegments(QPainter& painter)
{
  if (annotation_set_ == nullptr) return;
  for (const auto& seg : annotation_set_->GetSegments())
  {
    if (seg.points.size() < 2 || !IsSegmentVisible(seg)) continue;
    QColor color = class_colors_.value(seg.class_id, Qt::red);
    // Holes and parts are drawn as rings of their own, without the bridges between them
    const std::vector<std::vector<int>> rings = segcore::RingIndices(seg.points);
    if (fill_polygons_ && seg.points.size() >= 3)
    {
      QPainterPath path;
      path.setFillRule(Qt::OddEvenFill);
      for (const std::vector<int>& ring : rings)
      {
        path.moveTo(DisplayPoint(seg, ring.front()));
        for (size_t i = 1; i < ring.size(); ++i)
          path.lineTo(DisplayPoint(seg, ring[i]));
        path.closeSubpath();
      }
      QColor fill = color;
      fill.setAlphaF(static_cast<float>(fill_opacity_));
      painter.fillPath(path, fill);
    }
    int line_width = LINE_WIDTH;
    if (seg.selected)
    {
      line_width = 2;
      color = color.lighter(120);
    }
    else
    {
      color.setAlpha(180);
    }
    for (const std::vector<int>& ring : rings)
    {
      painter.setPen(QPen(color, line_width));
      // Outlines-only mode hides vertex markers, except on the selected polygon (for editing)
      for (size_t i = 0; i < ring.size() && (!outlines_only_ || seg.selected); ++i)
      {
        const QPoint sp = DisplayPoint(seg, ring[i]).toPoint();
        painter.fillRect(sp.x() - POINT_DRAW_SIZE / 2, sp.y() - POINT_DRAW_SIZE / 2,
                         POINT_DRAW_SIZE, POINT_DRAW_SIZE, color);
      }
      for (size_t i = 1; i < ring.size(); ++i)
        painter.drawLine(DisplayPoint(seg, ring[i - 1]), DisplayPoint(seg, ring[i]));
      painter.setPen(QPen(color.darker(120), line_width));
      painter.drawLine(DisplayPoint(seg, ring.front()), DisplayPoint(seg, ring.back()));
    }

    if (snap_highlight_segment_id_ == seg.id && snap_highlight_point_index_ >= 0
        && snap_highlight_point_index_ < static_cast<int>(seg.points.size()))
    {
      const QPointF sp = DisplayPoint(seg, snap_highlight_point_index_);
      painter.setPen(QPen(Qt::yellow, 2));
      painter.setBrush(Qt::NoBrush);
      painter.drawEllipse(sp, POINT_DRAW_SIZE + 3, POINT_DRAW_SIZE + 3);
    }

    if (ctrl_delete_segment_id_ == seg.id && ctrl_delete_point_index_ >= 0
        && ctrl_delete_point_index_ < static_cast<int>(seg.points.size()))
    {
      const QPointF sp = DisplayPoint(seg, ctrl_delete_point_index_);
      painter.setPen(QPen(Qt::red, 2));
      painter.setBrush(Qt::NoBrush);
      painter.drawEllipse(sp, POINT_DRAW_SIZE + 3, POINT_DRAW_SIZE + 3);
    }

    if (ctrl_insert_segment_id_ == seg.id && ctrl_insert_point_a_ >= 0
        && ctrl_insert_point_b_ >= 0
        && ctrl_insert_point_a_ < static_cast<int>(seg.points.size())
        && ctrl_insert_point_b_ < static_cast<int>(seg.points.size()))
    {
      painter.setPen(QPen(QColor(0, 200, 0), 2));
      painter.setBrush(Qt::NoBrush);
      const QPointF pa = DisplayPoint(seg, ctrl_insert_point_a_);
      const QPointF pb = DisplayPoint(seg, ctrl_insert_point_b_);
      painter.drawEllipse(pa, POINT_DRAW_SIZE + 3, POINT_DRAW_SIZE + 3);
      painter.drawEllipse(pb, POINT_DRAW_SIZE + 3, POINT_DRAW_SIZE + 3);
    }
  }
}

void PolygonCanvas::DrawInProgressSegment(QPainter& painter)
{
  if (annotation_set_ == nullptr) return;
  const segcore::Segment* ip = annotation_set_->GetInProgress();
  if (ip == nullptr) return;

  QColor color = class_colors_.value(ip->class_id, Qt::red);
  QPen pen(color, POINT_DRAW_SIZE);
  painter.setPen(pen);

  const int n = static_cast<int>(ip->points.size());
  for (int i = 0; i < n; ++i)
  {
    painter.drawPoint(DisplayPoint(*ip, i));
  }

  if (n < 2) return;

  painter.setPen(QPen(color, LINE_WIDTH));
  for (int i = 1; i < n; ++i)
  {
    painter.drawLine(DisplayPoint(*ip, i - 1), DisplayPoint(*ip, i));
  }

  painter.setPen(QPen(color.darker(), LINE_WIDTH));
  painter.drawLine(DisplayPoint(*ip, 0), DisplayPoint(*ip, n - 1));

  if (snap_highlight_segment_id_ == ip->id && snap_highlight_point_index_ >= 0
      && snap_highlight_point_index_ < static_cast<int>(ip->points.size()))
  {
    const QPointF sp = DisplayPoint(*ip, snap_highlight_point_index_);
    painter.setPen(QPen(Qt::yellow, 2));
    painter.setBrush(Qt::NoBrush);
    painter.drawEllipse(sp, POINT_DRAW_SIZE + 3, POINT_DRAW_SIZE + 3);
  }

  if (ctrl_delete_segment_id_ == ip->id && ctrl_delete_point_index_ >= 0
      && ctrl_delete_point_index_ < static_cast<int>(ip->points.size()))
  {
    const QPointF sp = DisplayPoint(*ip, ctrl_delete_point_index_);
    painter.setPen(QPen(Qt::red, 2));
    painter.setBrush(Qt::NoBrush);
    painter.drawEllipse(sp, POINT_DRAW_SIZE + 3, POINT_DRAW_SIZE + 3);
  }
}

// ---------------------------------------------------------------------------
// Edge assist (isotherms, gradient snap, livewire, polygon fitting)
// ---------------------------------------------------------------------------

bool PolygonCanvas::AnyEdgeAssistModeOn() const
{
  return isotherms_visible_ || gradient_snap_enabled_ || livewire_enabled_;
}

bool PolygonCanvas::PrepareEdgeAssist(bool report)
{
  if (!edge_assist_.HasImage())
    return false;
  if (field_builder_.Request())
  {
    if (report) ReportEdgeFieldSource();
    return edge_assist_.Field().IsValid();
  }
  // A large image takes a while; the source is reported once the field is ready
  if (report) field_report_pending_ = true;
  return false;
}

void PolygonCanvas::ReportEdgeFieldSource()
{
  if (!edge_assist_.Field().IsValid() && !edge_assist_.IsGreyImage())
  {
    // Once per image: the grey levels of a palette image would give false edges
    if (!colour_image_warned_)
    {
      colour_image_warned_ = true;
      emit EdgeAssistMessage(
          "Edge assist off: colour image without a temperature file (its grey levels are not "
          "temperatures; put the matrix next to the image or in thermal/)");
    }
    return;
  }
  if (edge_assist_.Field().IsValid())
    emit EdgeAssistMessage("Edge assist source: " + edge_assist_.FieldSourceDescription());
  // LiveWire() falls back to straight segments; say so instead of looking like it works
  else if (livewire_enabled_)
    emit EdgeAssistMessage("Livewire edges: no edge field for this image, edges stay straight");
}

void PolygonCanvas::OnEdgeFieldAdopted()
{
  if (field_report_pending_ && edge_assist_.FieldCurrent())
  {
    field_report_pending_ = false;
    if (AnyEdgeAssistModeOn()) ReportEdgeFieldSource();
  }
  // Temperatures, snap target and livewire path were computed without this field
  const QPoint pixel = readout_pixel_;
  readout_pixel_ = QPoint(-1, -1);
  UpdateCursorTemperature(pixel);
  UpdateEdgeAssistPreview(QGuiApplication::keyboardModifiers());
  update();
}

bool PolygonCanvas::WaitForEdgeField()
{
  return field_builder_.WaitForCurrent();
}

void PolygonCanvas::SetIsothermsVisible(bool visible)
{
  isotherms_visible_ = visible;
  if (visible) PrepareEdgeAssist();
  UpdateCursorTemperature(readout_pixel_);
  repaint();
}

void PolygonCanvas::UpdateCursorTemperature(const QPoint& pixel)
{
  const PixelValues* pixel_values = edge_assist_.ImagePixelValues();
  const bool shown = isotherms_visible_ || pixel_values != nullptr;
  if (pixel == readout_pixel_ && shown == readout_shown_)
    return;
  readout_pixel_ = pixel;
  readout_shown_ = shown;
  std::optional<float> t;
  if (shown && pixel.x() >= 0)
    t = edge_assist_.TemperatureAt(pixel);
  if (pixel_values != nullptr && pixel_values->Contains(pixel.x(), pixel.y()))
  {
    const QString text = t.has_value() ? "value = " + PixelValues::Number(static_cast<double>(*t)) +
                                             pixel_values->UnitSuffix()
                                       : QString("no data");
    emit CursorTemperatureChanged(QString("(%1, %2)  ").arg(pixel.x()).arg(pixel.y()) + text);
    return;
  }
  if (!t.has_value())
  {
    emit CursorTemperatureChanged(QString());
    return;
  }
  // Without a temperature file the value is a linear mapping of grey levels, not a measurement
  const QString value = QString::number(static_cast<double>(*t), 'f', 2);
  const auto& stats = edge_assist_.IsolineStatistics();
  const bool incomplete = stats.truncated || stats.skipped_cells > 0;
  emit CursorTemperatureChanged(
      QString("(%1, %2)  T %3 %4 C%5%6")
          .arg(pixel.x())
          .arg(pixel.y())
          .arg(edge_assist_.UsesTemperatureFile() ? "=" : "~")
          .arg(value)
          .arg(edge_assist_.UsesTemperatureFile() ? "" : " (grey estimate)")
          .arg(incomplete ? "  (isotherms incomplete)" : ""));
}

void PolygonCanvas::UpdatePolygonTemperature()
{
  // A dragged polygon changes with every mouse move; its values follow after the release
  if (drag_active_)
    return;
  const QString text = PolygonTemperatureText();
  if (text == polygon_temperature_text_)
    return;
  polygon_temperature_text_ = text;
  emit PolygonTemperatureChanged(text);
}

namespace
{

// Status bar text for a polygon on a numeric TIFF.
QString PolygonValueText(const edgefit::PolygonTemperatureStats& stats, const PixelValues& values)
{
  if (!stats.inside.IsValid())
    return "Polygon: no data";
  const auto number = [](float value) { return PixelValues::Number(static_cast<double>(value)); };
  QString text = QString("Polygon mean %1%2 (min %3, max %4, std %5)")
                     .arg(number(stats.inside.mean), values.UnitSuffix(), number(stats.inside.min),
                          number(stats.inside.max), number(stats.inside.stddev));
  if (stats.HasDeltaT())
    text +=
        QString(", delta %1%2%3")
            .arg(stats.DeltaT() >= 0.0f ? "+" : "", number(stats.DeltaT()), values.UnitSuffix());
  return text;
}

}  // namespace

QString PolygonCanvas::PolygonTemperatureText()
{
  if (annotation_set_ == nullptr)
    return {};
  segcore::SegmentId id =
      cursor_on_canvas_ ? VisibleSegmentAt(cursor_pos_) : segcore::kInvalidSegmentId;
  if (id == segcore::kInvalidSegmentId)
    id = annotation_set_->GetSelectedSegmentId();
  if (id == segcore::kInvalidSegmentId || !edge_assist_.HasTemperatureFile())
    return {};

  const std::vector<segcore::Segment>& segments = annotation_set_->GetSegments();
  const edgefit::RingParams ring = edge_assist_.StatsRing();
  const bool current =
      polygon_stats_.valid &&
      polygon_stats_.temperature_generation == edge_assist_.TemperatureGeneration() &&
      polygon_stats_.ring.gap == ring.gap && polygon_stats_.ring.width == ring.width &&
      std::equal(segments.begin(), segments.end(), polygon_stats_.polygons.begin(),
                 polygon_stats_.polygons.end(), [](const segcore::Segment& seg, const auto& cached)
                 { return seg.id == cached.first && seg.points == cached.second; });
  if (!current)
  {
    polygon_stats_ = PolygonStatsCache();
    polygon_stats_.valid = true;
    polygon_stats_.temperature_generation = edge_assist_.TemperatureGeneration();
    polygon_stats_.ring = ring;
    for (const segcore::Segment& seg : segments)
      polygon_stats_.polygons.emplace_back(seg.id, seg.points);
    if (auto rows = edge_assist_.PolygonStats(segments))
      polygon_stats_.rows = std::move(*rows);
  }

  const int row = EdgeAssist::RowOfSegment(polygon_stats_.rows, id);
  if (row < 0)
    return {};
  const edgefit::PolygonTemperatureStats& stats =
      polygon_stats_.rows[static_cast<size_t>(row)].stats;
  if (const PixelValues* pixel_values = edge_assist_.ImagePixelValues())
    return PolygonValueText(stats, *pixel_values);
  if (!stats.inside.IsValid())
    return {};
  const auto number = [](float value) { return QString::number(value, 'f', 2); };
  QString text = QString("Polygon T mean %1 C (min %2, max %3, std %4)")
                     .arg(number(stats.inside.mean), number(stats.inside.min),
                          number(stats.inside.max), number(stats.inside.stddev));
  if (stats.HasDeltaT())
    text +=
        QString(", delta-T %1%2 C").arg(stats.DeltaT() >= 0.0f ? "+" : "", number(stats.DeltaT()));
  return text;
}

float PolygonCanvas::QuantizedOverlayScale(float scale)
{
  if (scale <= 0.0f) return scale;
  const double half_octaves = std::floor(2.0 * std::log2(static_cast<double>(scale)));
  return static_cast<float>(std::pow(2.0, half_octaves / 2.0));
}

void PolygonCanvas::SetGradientSnapEnabled(bool enabled)
{
  gradient_snap_enabled_ = enabled;
  if (enabled) PrepareEdgeAssist();
  const QString mode =
      edge_assist_.ImagePixelValues() != nullptr ? "Snap to value edge" : "Snap to thermal edge";
  emit EdgeAssistMessage(mode + (enabled ? ": on (Shift+click places a free point)"
                                         : ": off (Shift+click snaps one point)"));
  UpdateEdgeAssistPreview(QGuiApplication::keyboardModifiers());
  repaint();
}

void PolygonCanvas::SetLiveWireEnabled(bool enabled)
{
  livewire_enabled_ = enabled;
  // One message: a separate field source message would replace the state in the status bar
  if (!enabled)
    emit EdgeAssistMessage("Livewire edges: off");
  else if (PrepareEdgeAssist(false))
    emit EdgeAssistMessage("Livewire edges: on (source: " + edge_assist_.FieldSourceDescription() +
                           ")");
  else if (field_builder_.IsBuilding())
  {
    // The source follows once the field is ready
    field_report_pending_ = true;
    emit EdgeAssistMessage("Livewire edges: on (preparing edge field)");
  }
  else if (edge_assist_.HasImage())
    emit EdgeAssistMessage("Livewire edges: on - no edge field, edges stay straight");
  else
    emit EdgeAssistMessage("Livewire edges: on");
  UpdateEdgeAssistPreview(QGuiApplication::keyboardModifiers());
  repaint();
}

void PolygonCanvas::SetEdgeAssistSettings(const EdgeAssistSettings& settings)
{
  const EdgeAssistSettings old_settings = edge_assist_.Settings();
  edge_assist_.SetSettings(settings);
  // The edge map depends on its parameters and, through the temperature file, on the folder
  const EdgeAssistSettings& now = edge_assist_.Settings();
  if (EdgeDetector::Params::FromSettings(now) != EdgeDetector::Params::FromSettings(old_settings) ||
      now.temperature_dir != old_settings.temperature_dir)
  {
    edges_ = EdgeDetector::Result{};
    EnsureEdges();
  }
  if (now.wand_offset != old_settings.wand_offset)
    wand_offset_ = now.wand_offset;
  if (IsValueWand() && (!prompt_points_.isEmpty() || prompt_box_))
    EmitPrompt();
  if (AnyEdgeAssistModeOn()) PrepareEdgeAssist();
  // Temperatures may have changed (grey mapping, temperature folder): refresh the readout
  const QPoint pixel = readout_pixel_;
  readout_pixel_ = QPoint(-1, -1);
  UpdateCursorTemperature(pixel);
  repaint();
}

void PolygonCanvas::SetPixelValues(std::shared_ptr<const PixelValues> values)
{
  next_pixel_values_ = std::move(values);
}

void PolygonCanvas::SetDisplayImage(const QImage& image)
{
  const bool fits = !image.isNull() && image.size() == pixmap().size();
  display_pixmap_ = fits ? QPixmap::fromImage(image) : QPixmap();
  update();
}

void PolygonCanvas::SetTemperatureCropOffset(std::optional<QPoint> offset)
{
  temperature_crop_offset_ = offset;
}

bool PolygonCanvas::GradientSnapActive(Qt::KeyboardModifiers modifiers) const
{
  // Shift alone toggles the snap for one click; Ctrl combinations are reserved
  // for insert/delete and nearest-point move.
  const bool shift_only = modifiers.testFlag(Qt::ShiftModifier) &&
                          !modifiers.testFlag(Qt::ControlModifier);
  return gradient_snap_enabled_ != shift_only;
}

QPointF PolygonCanvas::ResolveSnap(const QPointF& raw_pos, std::optional<QPointF> normal,
                                   Qt::KeyboardModifiers modifiers)
{
  // The outline of a neighbour is exact, an edge of the image is not
  if (const auto neighbour = PolygonSnap(raw_pos))
    return *neighbour;
  // Both snaps searching in turn disagree on thermal images, so only one of them runs
  if (GradientSnapActive(modifiers) && edge_assist_.HasImage())
    return edge_assist_.Snap(raw_pos, normal);
  return ApplySnap(raw_pos);
}

std::optional<QPointF> PolygonCanvas::DrawingNormal(const QPointF& raw_pos) const
{
  if (annotation_set_ == nullptr) return std::nullopt;
  const segcore::Segment* ip = annotation_set_->GetInProgress();
  if (ip == nullptr || ip->points.empty()) return std::nullopt;
  const QPointF dir = raw_pos - qt_adapter::ToQPointF(ip->points.back());
  if (dir.isNull()) return std::nullopt;
  return QPointF(-dir.y(), dir.x());
}

std::optional<QPointF> PolygonCanvas::VertexNormal(segcore::SegmentId id, int index) const
{
  if (annotation_set_ == nullptr) return std::nullopt;
  const segcore::Segment* seg = nullptr;
  const auto* ip = annotation_set_->GetInProgress();
  if (ip != nullptr && ip->id == id)
    seg = ip;
  else
    seg = annotation_set_->GetSegment(id);
  if (seg == nullptr) return std::nullopt;
  const int n = static_cast<int>(seg->points.size());
  if (n < 2 || index < 0 || index >= n) return std::nullopt;

  // The canvas draws an in-progress polygon closed once it has 3 points, so its ends use the
  // closing neighbour too; only a 2-point polyline uses the single neighbour at each end.
  const bool closed = (seg != ip) || n >= 3;
  if (seg != ip)
  {
    // The neighbours in the ring of the vertex, not the other end of a bridge
    for (const std::vector<int>& ring : segcore::RingIndices(seg->points))
    {
      const auto at = std::find(ring.begin(), ring.end(), index);
      if (at == ring.end() || ring.size() == seg->points.size())
        continue;
      const size_t k = static_cast<size_t>(at - ring.begin());
      const size_t count = ring.size();
      const auto& before = seg->points[static_cast<size_t>(ring[(k + count - 1) % count])];
      const auto& after = seg->points[static_cast<size_t>(ring[(k + 1) % count])];
      return QPointF(before.y - after.y, after.x - before.x);
    }
  }
  segcore::Point2D prev = seg->points[static_cast<size_t>(index)];
  segcore::Point2D next = prev;
  if (index > 0 || closed) prev = seg->points[static_cast<size_t>((index - 1 + n) % n)];
  if (index < n - 1 || closed) next = seg->points[static_cast<size_t>((index + 1) % n)];
  const QPointF tangent(next.x - prev.x, next.y - prev.y);
  if (tangent.isNull()) return std::nullopt;
  return QPointF(-tangent.y(), tangent.x());
}

void PolygonCanvas::SetSnapToPolygons(bool enabled)
{
  snap_to_polygons_ = enabled;
  UpdateEdgeAssistPreview(QGuiApplication::keyboardModifiers());
  update();
}

void PolygonCanvas::SetMoveSharedPoints(bool enabled)
{
  move_shared_points_ = enabled;
}

std::optional<QPointF> PolygonCanvas::PolygonSnap(const QPointF& pos) const
{
  if (!snap_to_polygons_ || annotation_set_ == nullptr)
    return std::nullopt;
  const std::vector<segcore::Segment> segments = VisibleRings();
  std::vector<segcore::SegmentId> skip = {drag_segment_id_};
  if (drag_shared_origin_.has_value())
  {
    // These move with the vertex; their old place must not hold it back
    const auto linked =
        segcore::SegmentsSharingVertex(segments, drag_segment_id_, *drag_shared_origin_);
    skip.insert(skip.end(), linked.begin(), linked.end());
  }
  const auto hit =
      segcore::NearestBoundaryPoint(segments, qt_adapter::FromQPointF(pos), PickTolerance(), skip);
  if (!hit)
    return std::nullopt;
  return qt_adapter::ToQPointF(hit->pos);
}

std::vector<segcore::Point2D> PolygonCanvas::TracePath(const QPointF& pos, bool longer) const
{
  const segcore::Segment* ip = annotation_set_->GetInProgress();
  if (ip == nullptr || ip->points.empty())
    return {};
  const segcore::Point2D last = ip->points.back();
  const double tolerance = PickTolerance();
  std::vector<segcore::Point2D> path;
  double best = std::numeric_limits<double>::max();
  for (const segcore::Segment& seg : VisibleRings())
  {
    const auto from = segcore::NearestBoundaryPoint(seg, last, tolerance);
    const auto to = segcore::NearestBoundaryPoint(seg, qt_adapter::FromQPointF(pos), tolerance);
    if (!from || !to || from->pos == to->pos || from->distance + to->distance >= best)
      continue;
    best = from->distance + to->distance;
    path = segcore::BoundaryPath(seg.points, *from, *to, longer);
    // A last point placed beside the outline is connected to it first
    if (from->distance > segcore::kSharedVertexDistance)
      path.insert(path.begin(), from->pos);
    path.push_back(to->pos);
  }
  return path;
}

void PolygonCanvas::AddTracedPoints(const QPointF& pos, bool longer)
{
  const std::vector<segcore::Point2D> path = TracePath(pos, longer);
  if (path.empty())
  {
    emit EdgeAssistMessage(
        "Alt+click follows a neighbour: the last point and this one must be on its outline");
    return;
  }
  const segcore::Segment* ip = annotation_set_->GetInProgress();
  std::vector<segcore::Point2D> points = ip->points;
  points.insert(points.end(), path.begin(), path.end());
  annotation_set_->ReplacePoints({{ip->id, points}});
  trace_preview_.clear();
  ClearLiveWirePreview();
  repaint();
}

void PolygonCanvas::MoveVertex(segcore::SegmentId id, int index, const QPointF& target)
{
  const segcore::Point2D to = qt_adapter::FromQPointF(target);
  if (move_shared_points_)
  {
    const auto updates = segcore::SharedVertexMove(VisibleSegments(), id, index, to);
    if (updates.size() > 1)
    {
      annotation_set_->ReplacePoints(updates);
      return;
    }
  }
  annotation_set_->MovePoint(id, index, to);
}

void PolygonCanvas::AddDrawingPoint(const QPointF& raw_pos, Qt::KeyboardModifiers modifiers)
{
  const segcore::Segment* ip = annotation_set_->GetInProgress();
  const QPointF pos = ResolveSnap(raw_pos, DrawingNormal(raw_pos), modifiers);
  ClearLiveWirePreview();
  if (ip == nullptr || ip->points.empty())
  {
    const segcore::SegmentId id =
        (ip == nullptr) ? annotation_set_->BeginSegment(drawing_class_id_) : ip->id;
    annotation_set_->AddPoint(id, qt_adapter::FromQPointF(pos));
    return;
  }

  const QPointF last = qt_adapter::ToQPointF(ip->points.back());
  if (livewire_enabled_ && edge_assist_.HasImage() && pos != last)
  {
    std::vector<segcore::Point2D> pts = ip->points;
    AppendLiveWirePath(pts, pos, true);
    annotation_set_->ReplacePoints({{ip->id, pts}});
  }
  else
  {
    annotation_set_->AddPoint(ip->id, qt_adapter::FromQPointF(pos));
  }
}

std::vector<segcore::Point2D> PolygonCanvas::ClosedLiveWirePoints(const segcore::Segment& ip)
{
  std::vector<segcore::Point2D> pts = ip.points;
  if (!livewire_enabled_ || !edge_assist_.HasImage() || pts.size() < 3) return pts;
  const QPointF last = qt_adapter::ToQPointF(pts.back());
  const QPointF first = qt_adapter::ToQPointF(pts.front());
  if (last == first) return pts;
  AppendLiveWirePath(pts, first, false);
  return pts;
}

void PolygonCanvas::AppendLiveWirePath(std::vector<segcore::Point2D>& pts, const QPointF& to,
                                       bool include_end, double min_margin_share)
{
  const QVector<QPointF> path =
      edge_assist_.LiveWire(qt_adapter::ToQPointF(pts.back()), to, min_margin_share);
  // path[0] is the last vertex already in pts; the end point is added only on request
  qsizetype end = path.size();
  if (!path.isEmpty() && path.back() == to)
    --end;
  for (qsizetype i = 1; i < end; ++i)
    pts.push_back(qt_adapter::FromQPointF(path[i]));
  if (include_end)
    pts.push_back(qt_adapter::FromQPointF(to));
}

bool PolygonCanvas::InsertLiveWirePoint(const segcore::Segment& seg, const QPointF& pos)
{
  if (!livewire_enabled_ || !edge_assist_.HasImage() || seg.points.size() < 3)
    return false;
  const segcore::Point2D point = qt_adapter::FromQPointF(pos);
  const segcore::DetourEnds ends =
      segcore::FindDetourEnds(seg.points, segcore::InsertionIndex(seg, point), point);
  const auto from = seg.points.begin() + ends.from;
  const auto to = seg.points.begin() + ends.to;
  // The stretch may contain the end of the list: then the kept vertices are in one piece
  std::vector<segcore::Point2D> points(ends.from < ends.to ? seg.points.begin() : to, from + 1);
  AppendLiveWirePath(points, pos, true, DETOUR_MARGIN_SHARE);
  AppendLiveWirePath(points, qt_adapter::ToQPointF(*to), false, DETOUR_MARGIN_SHARE);
  if (!edge_assist_.Field().IsValid())
    return false;
  if (ends.from < ends.to)
    points.insert(points.end(), to, seg.points.end());
  const segcore::SegmentId id = seg.id;
  ClearLiveWirePreview();
  annotation_set_->ReplacePoints({{id, std::move(points)}});
  return true;
}

bool PolygonCanvas::CommitInProgress()
{
  if (annotation_set_ == nullptr) return false;
  const segcore::Segment* ip = annotation_set_->GetInProgress();
  if (ip == nullptr || static_cast<int>(ip->points.size()) < 3) return false;
  const segcore::SegmentId committed_id = ip->id;
  // One undo step: Ctrl+Z after closing returns the polygon as it was before the close
  const std::vector<segcore::Point2D> pts = ClosedLiveWirePoints(*ip);
  const bool committed = pts.size() != ip->points.size()
                             ? annotation_set_->CommitSegmentWithPoints(committed_id, pts)
                             : annotation_set_->CommitSegment(committed_id);
  if (!committed) return false;
  annotation_set_->SelectSegment(committed_id);
  DeselectIfHidden();
  drawing_class_id_ = -1;
  ClearLiveWirePreview();
  emit CurrentClassChanged(-1);
  emit PolygonsChanged();
  repaint();
  return true;
}

void PolygonCanvas::UpdateEdgeAssistPreview(Qt::KeyboardModifiers modifiers)
{
  UpdatePreviewTargets(modifiers);
  ScheduleLiveWirePreview();
}

void PolygonCanvas::UpdatePreviewTargets(Qt::KeyboardModifiers modifiers)
{
  livewire_target_.reset();
  livewire_detour_ = false;
  snap_preview_.reset();
  trace_preview_.clear();
  if (annotation_set_ != nullptr && drawing_class_id_ >= 0 && modifiers.testFlag(Qt::AltModifier) &&
      !modifiers.testFlag(Qt::ControlModifier))
  {
    trace_preview_ = TracePath(cursor_pos_, modifiers.testFlag(Qt::ShiftModifier));
    return;
  }
  if (annotation_set_ == nullptr || !edge_assist_.HasImage()) return;
  if (drag_segment_id_ != segcore::kInvalidSegmentId) return;
  if (modifiers.testFlag(Qt::ControlModifier))
  {
    livewire_detour_ = livewire_enabled_ && ctrl_insert_segment_id_ != segcore::kInvalidSegmentId;
    if (livewire_detour_)
      livewire_target_ = ApplySnap(cursor_pos_);
    return;
  }

  const bool snap = GradientSnapActive(modifiers);
  if (drawing_class_id_ < 0 || (!snap && !livewire_enabled_ && !snap_to_polygons_))
    return;

  // Same function as the click, so the cross shows exactly where the point will land
  const QPointF target = ResolveSnap(cursor_pos_, DrawingNormal(cursor_pos_), modifiers);
  if (snap || (snap_to_polygons_ && target != cursor_pos_))
    snap_preview_ = target;
  const auto* ip = annotation_set_->GetInProgress();
  if (livewire_enabled_ && ip != nullptr && !ip->points.empty())
    livewire_target_ = target;
}

void PolygonCanvas::ScheduleLiveWirePreview()
{
  if (!livewire_target_.has_value())
  {
    ClearLiveWirePreview();
    return;
  }
  // The path search is too slow to run on every mouse move: compute at once, then at most once
  // per LIVEWIRE_PREVIEW_INTERVAL_MS for the latest cursor position
  if (livewire_timer_.isActive())
  {
    livewire_preview_pending_ = true;
    if (livewire_detour_ && livewire_preview_detour_)
      return;
    // Until then keep the old path only if it still starts at the last vertex (not after undo)
    const segcore::Segment* ip =
        annotation_set_ == nullptr ? nullptr : annotation_set_->GetInProgress();
    std::optional<QPointF> last;
    if (ip != nullptr && !ip->points.empty())
      last = qt_adapter::ToQPointF(ip->points.back());
    for (QVector<QPointF>* path : {&livewire_preview_, &livewire_closing_preview_})
      if (!path->isEmpty() && path->front() != last)
        path->clear();
    return;
  }
  RecomputeLiveWirePreview();
  livewire_timer_.start();
}

void PolygonCanvas::RecomputeLiveWirePreview()
{
  livewire_preview_.clear();
  livewire_closing_preview_.clear();
  livewire_preview_detour_ = livewire_detour_;
  if (livewire_detour_)
  {
    const segcore::Segment* seg =
        annotation_set_ == nullptr
            ? nullptr
            : annotation_set_->GetSegment(annotation_set_->GetSelectedSegmentId());
    if (!livewire_target_.has_value() || seg == nullptr || seg->points.size() < 3)
      return;
    const segcore::Point2D point = qt_adapter::FromQPointF(*livewire_target_);
    const segcore::DetourEnds ends =
        segcore::FindDetourEnds(seg->points, segcore::InsertionIndex(*seg, point), point);
    const auto at = [seg](int i)
    { return qt_adapter::ToQPointF(seg->points[static_cast<size_t>(i)]); };
    livewire_preview_ =
        edge_assist_.LiveWire(at(ends.from), *livewire_target_, DETOUR_MARGIN_SHARE);
    livewire_closing_preview_ =
        edge_assist_.LiveWire(*livewire_target_, at(ends.to), DETOUR_MARGIN_SHARE);
    return;
  }
  const segcore::Segment* ip =
      annotation_set_ == nullptr ? nullptr : annotation_set_->GetInProgress();
  if (!livewire_target_.has_value() || ip == nullptr || ip->points.empty())
    return;
  const QPointF target = *livewire_target_;
  const QPointF last = qt_adapter::ToQPointF(ip->points.back());
  if (last != target)
    livewire_preview_ = edge_assist_.LiveWire(last, target);
  // Enter or a right click closes the polygon along the path ClosedLiveWirePoints() traces:
  // from the last vertex to the first, without the cursor
  const QPointF first = qt_adapter::ToQPointF(ip->points.front());
  if (ip->points.size() >= 3 && first != last)
    livewire_closing_preview_ = edge_assist_.LiveWire(last, first);
}

void PolygonCanvas::OnLiveWirePreviewTimer()
{
  if (!livewire_preview_pending_)
    return;
  livewire_preview_pending_ = false;
  RecomputeLiveWirePreview();
  livewire_timer_.start();
  update();
}

void PolygonCanvas::FlushLiveWirePreviewForTest()
{
  if (!livewire_timer_.isActive())
    return;
  livewire_timer_.stop();
  OnLiveWirePreviewTimer();
}

void PolygonCanvas::ClearLiveWirePreview()
{
  livewire_timer_.stop();
  livewire_preview_pending_ = false;
  livewire_target_.reset();
  livewire_preview_.clear();
  livewire_closing_preview_.clear();
}

void PolygonCanvas::DrawIsotherms(QPainter& painter)
{
  if (!isotherms_visible_ || edge_map_only_) return;
  const QSize image_size = GetOriginalImageSize();
  if (image_size.isEmpty()) return;
  // The overlay is rendered at most MAX_OVERLAY_SIZE px on its long side and scaled up by the
  // painter: rendering it at full zoom costs hundreds of MB for large images at high zoom.
  const float render_scale = QuantizedOverlayScale(EdgeAssist::OverlayRenderScale(
      image_size, static_cast<float>(view_.Scale()), MAX_OVERLAY_SIZE));
  const QImage& overlay = edge_assist_.IsothermOverlay(render_scale);
  // Reported once per isoline computation (the overlay above computes them lazily).
  const QString warning = edge_assist_.TakeIsothermWarning();
  if (!warning.isEmpty())
    emit EdgeAssistMessage(warning);
  if (overlay.isNull()) return;
  painter.save();
  painter.setOpacity(std::clamp(edge_assist_.Settings().opacity, 0.0, 1.0));
  painter.drawImage(view_.ImageRectInView(image_size), overlay);
  painter.restore();
}

namespace
{

// Green dashes on a dark band, which stand out from dark, light and coloured images.
void DrawPreviewLine(QPainter& painter, const QPolygonF& line)
{
  painter.setPen(QPen(QColor(0, 0, 0, 190), 5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
  painter.drawPolyline(line);
  QPen dashes(QColor(0, 255, 0), 3, Qt::CustomDashLine, Qt::FlatCap, Qt::RoundJoin);
  dashes.setDashPattern({3.0, 1.0});
  painter.setPen(dashes);
  painter.drawPolyline(line);
}

}  // namespace

void PolygonCanvas::DrawEdgeAssistPreview(QPainter& painter)
{
  painter.save();
  for (const QVector<QPointF>* path : {&livewire_preview_, &livewire_closing_preview_})
  {
    QPolygonF line;
    for (const QPointF& p : *path)
      line << ToView(p);
    if (line.size() > 1)
      DrawPreviewLine(painter, line);
  }
  if (!trace_preview_.empty() && annotation_set_ != nullptr)
  {
    const segcore::Segment* ip = annotation_set_->GetInProgress();
    QPolygonF line;
    if (ip != nullptr && !ip->points.empty())
      line << ToView(qt_adapter::ToQPointF(ip->points.back()));
    for (const segcore::Point2D& p : trace_preview_)
      line << ToView(qt_adapter::ToQPointF(p));
    DrawPreviewLine(painter, line);
  }
  painter.restore();
  if (snap_preview_.has_value())
  {
    painter.save();
    painter.setBrush(Qt::NoBrush);
    const QPointF c = ToView(*snap_preview_);
    // Dark underlay keeps the cross visible on bright (hot) regions
    for (const QPen& pen : {QPen(QColor(0, 0, 0, 200), 3), QPen(QColor(0, 255, 0), 1)})
    {
      painter.setPen(pen);
      painter.drawEllipse(c, 4, 4);
      painter.drawLine(c - QPointF(6, 0), c + QPointF(6, 0));
      painter.drawLine(c - QPointF(0, 6), c + QPointF(0, 6));
    }
    painter.restore();
  }
}

PolygonCanvas::FitProposal PolygonCanvas::ComputeFitProposal(bool selected_only,
                                                             bool snap_vertices)
{
  FitProposal proposal;
  if (annotation_set_ == nullptr || !edge_assist_.HasImage()) return proposal;
  if (!WaitForEdgeField()) return proposal;

  const auto sel_id = annotation_set_->GetSelectedSegmentId();
  for (const auto& seg : annotation_set_->GetSegments())
  {
    if (selected_only && seg.id != sel_id) continue;
    if (seg.points.size() < 3) continue;
    proposal.ids.push_back(seg.id);
    proposal.before.push_back(seg.points);
    const std::vector<segcore::Outline> rings = segcore::SplitRings(seg.points);
    std::vector<segcore::Outline> fitted;
    for (const segcore::Outline& ring : rings)
      fitted.push_back(edge_assist_.FitPolygon(ring, snap_vertices));
    proposal.after.push_back(fitted == rings ? seg.points : segcore::JoinRings(std::move(fitted)));
  }
  return proposal;
}

PolygonCanvas::FitProposal PolygonCanvas::ComputeSimplifyProposal(bool selected_only,
                                                                  double tolerance) const
{
  FitProposal proposal;
  if (annotation_set_ == nullptr)
    return proposal;
  const auto& segments = annotation_set_->GetSegments();
  const segcore::SegmentId selected = annotation_set_->GetSelectedSegmentId();
  for (const segcore::Segment& seg : segments)
  {
    if ((selected_only && seg.id != selected) || seg.points.size() < 3)
      continue;
    proposal.ids.push_back(seg.id);
    proposal.before.push_back(seg.points);
    proposal.after.push_back(polygonsimplify::Simplify(
        seg.points, tolerance, polygonsimplify::SharedPoints(seg, segments)));
  }
  return proposal;
}

int PolygonCanvas::ApplyFitProposal(const FitProposal& proposal)
{
  if (annotation_set_ == nullptr || read_only_ || proposal.IsEmpty())
    return 0;
  const size_t n = proposal.ids.size();
  if (proposal.before.size() != n || proposal.after.size() != n)
  {
    spdlog::warn("Fit proposal rejected: {} ids, {} before, {} after", n, proposal.before.size(),
                 proposal.after.size());
    return 0;
  }
  std::vector<segcore::PointsUpdate> updates;
  for (size_t i = 0; i < n; ++i)
    if (proposal.after[i] != proposal.before[i])
      updates.push_back({proposal.ids[i], proposal.after[i]});
  if (updates.empty()) return 0;
  annotation_set_->ReplacePoints(updates);
  emit PolygonsChanged();
  repaint();
  return static_cast<int>(updates.size());
}
