#ifndef POLYGONCANVAS_H
#define POLYGONCANVAS_H

#include <QColor>
#include <QImage>
#include <QJsonObject>
#include <QLabel>
#include <QPoint>
#include <QSet>
#include <QTimer>
#include <QVector>

class QAbstractScrollArea;

#include <edgefit/value_region.h>
#include <imgproc/frame.h>
#include <segcore/artifact.h>
#include <segcore/iannotation_set.h>
#include <segcore/types.h>

#include <memory>
#include <optional>
#include <vector>

#include "edgeassist.h"
#include "edgedetector.h"
#include "edgefieldbuilder.h"
#include "viewtransform.h"

class PolygonCanvas : public QLabel
{
  Q_OBJECT

 public:
  explicit PolygonCanvas(QWidget* parent = nullptr);

  // Zoom. The canvas resizes itself to the scaled image; inside a QScrollArea the given anchor
  // (canvas coordinates, default: centre of the visible area) stays at the same screen position.
  void Increase();
  void Decrease();
  void ResetZoom();
  void FitToWindow();
  void SetZoom(double scale, std::optional<QPointF> anchor = std::nullopt);
  double GetZoom() const { return view_.Scale(); }
  const ViewTransform& GetViewTransform() const { return view_; }

  // Display options. Hidden polygons cannot be selected; the polygon being drawn is always shown.
  void SetPolygonsHidden(bool hidden);
  void SetFillPolygons(bool fill);
  void SetFillOpacity(double opacity);
  void SetOutlinesOnly(bool outlines_only);
  void SetCurrentClassOnly(bool current_class_only);
  double GetFillOpacity() const { return fill_opacity_; }
  bool IsSegmentVisible(const segcore::Segment& seg) const;

  QSize GetOriginalImageSize() const;
  // Writes all polygons in the normalized format, atomically. Returns false on
  // failure (the previous file is kept); `error` receives the reason.
  bool ExportAnnotations(const QString& filename, int class_id = 0, QString* error = nullptr);
  void LoadAnnotations(const QString& filepath, const QVector<QColor>& class_colors);
  // Removes every polygon; does nothing on a read-only canvas.
  void ClearAllPolygons();
  // Deletes all polygons as one undoable step (Undo restores them) and emits PolygonsChanged.
  void DeleteAllPolygons();

  void StartNewPolygon(int class_id = 0, QColor color = Qt::red);
  void FinishCurrentPolygon();
  void ClearCurrentPolygon();
  void SetDrawingMode(int class_id);

  // Plugin integration: adds a plugin polygon given in normalized coordinates (0..1) as one
  // undoable step, scaled to the current image and kept sub-pixel (pixel-edge convention),
  // clamped to it, non-finite points dropped (see plugin_points::NormalizedToImagePolygon).
  // Returns false (nothing added) if no image is loaded, fewer than 3 valid points remain or
  // the clamped polygon has no area.
  bool AddPolygonFromNormalized(const QVector<QPointF>& normalized, int class_id);
  QPixmap GetPixmap() const { return pixmap(); }

  // Selection & Editing
  void SelectPolygon(const QPointF& pos);  // image coordinates
  void DeselectAll();
  void DeleteSelectedPolygon();
  int GetSelectedPolygonIndex() const;
  // Re-classifies the selected polygon as one undoable step and emits PolygonsChanged.
  // Returns false (nothing changed) without a visible selected polygon or if it already has
  // class_id.
  bool SetSelectedPolygonClass(int class_id);
  // Waits for a click on the polygon to join with the selected one (segcore/rings.h): a polygon
  // inside the other becomes a hole, one beside it another part. Esc cancels.
  void StartJoin();
  bool IsJoinPending() const { return join_segment_id_ != segcore::kInvalidSegmentId; }
  // Makes a polygon of every part and hole of the selected object. False when it has only one.
  bool SplitSelectedPolygon();
  // Click to Mask: clicks and dragged boxes do not edit polygons but describe an object
  // (PromptChanged), whose outline comes back through SetPromptOutline. Enter or a right click
  // makes it a polygon of the current class; Esc drops the clicks, then leaves the mode.
  // Turning it on is refused while a polygon is being drawn or the canvas is read-only.
  void SetClickToMask(bool enabled);
  bool IsClickToMask() const { return prompt_tool_ == PromptTool::kPluginMask; }
  // Outline in normalized coordinates (empty: nothing found). Ignored unless `sequence` is that
  // of the last PromptChanged.
  void SetPromptOutline(int sequence, const QVector<QPointF>& outline);
  // Value Wand: the same gestures, but the outline is that of the connected pixels on the clicked
  // pixel's side of a threshold (edgefit/value_region.h), without a plugin. The threshold is that
  // of Otsu's method for the image, or for the dragged box, plus a constant, which Shift+wheel
  // changes and the following images keep. Only one of the two modes is on at a time.
  void SetValueWand(bool enabled);
  bool IsValueWand() const { return prompt_tool_ == PromptTool::kValueWand; }
  double WandOffset() const { return wand_offset_; }
  const std::vector<segcore::Point2D>& PromptOutline() const { return prompt_outline_; }
  // Moves the selected polygon by delta image pixels, stopped at the image border, as one
  // undoable step and emits PolygonsChanged. Returns false if nothing moved.
  bool MoveSelectedPolygon(const QPointF& delta);
  // Selects a polygon by id, also in the read-only view. A hidden or unknown one is not selected.
  void SelectObject(segcore::SegmentId id);
  // Hides or shows single polygons (view only, never saved). Another image shows all again.
  void SetObjectHidden(segcore::SegmentId id, bool hidden);
  bool IsObjectHidden(segcore::SegmentId id) const { return hidden_ids_.contains(id); }

  // Read-only view (an image whose labels cannot be saved). Pan, zoom and copy still
  // work; clicks, editing keys, undo/redo, paste, fitting and plugin polygons change nothing.
  void SetReadOnly(bool read_only);
  bool IsReadOnly() const { return read_only_; }

  // Annotation set injection
  void SetAnnotationSet(segcore::IAnnotationSet* set);
  segcore::IAnnotationSet* GetAnnotationSet() const { return annotation_set_; }
  void LoadArtifact(const segcore::Artifact& artifact);
  void SetClassColors(const QVector<QColor>& colors);

  // Annotation queries
  bool HasAnnotations() const;
  int GetAnnotationCount() const;

  // Undo/Redo
  void Undo();
  void Redo();
  bool CanUndo() const;
  bool CanRedo() const;

  // Copy/Paste
  void CopySelectedPolygon();
  void PastePolygon();
  bool HasClipboard() const;

  // Edge map (EdgeDetector, algorithm and parameters from the edge assist settings): drawn as
  // an overlay (Show Edges) or alone (Edge Map Only), and the target of Snap to Shown Edges. It is
  // computed once per image and settings, never while painting.
  void SetSnapToEdges(bool enabled);
  void SetEdgeMapOnly(bool enabled);
  void SetEdgesVisible(bool visible);
  void ComputeEdges();
  const EdgeDetector::Result& Edges() const { return edges_; }
  // source_path lets edge assist find a temperature file for the image; images
  // shown this way are never cropped, so the crop offset is reset.
  void setPixmap(const QPixmap& pixmap, const QString& source_path = QString());

  // Edge assist for thermal images (all modes off by default)
  void SetIsothermsVisible(bool visible);
  void SetGradientSnapEnabled(bool enabled);
  void SetLiveWireEnabled(bool enabled);

  // Boundaries shared with other polygons (off by default). Placed and dragged vertices snap to
  // the vertices, else the edges, of other visible polygons near the cursor.
  void SetSnapToPolygons(bool enabled);
  // Dragging a vertex also moves the vertices of other visible polygons at the same place.
  void SetMoveSharedPoints(bool enabled);
  void SetEdgeAssistSettings(const EdgeAssistSettings& settings);
  void SetTemperatureCropOffset(std::optional<QPoint> offset);
  // Numbers of the next image given to LoadArtifact (numeric TIFF); that call takes them.
  void SetPixelValues(std::shared_ptr<const PixelValues> values);
  // Picture drawn instead of the current image, which stays the source of edges, values,
  // GetPixmap() and everything else. Null (or another size) = draw the image; a new image resets
  // it.
  void SetDisplayImage(const QImage& image);
  EdgeAssist& GetEdgeAssist() { return edge_assist_; }
  // Previewed livewire path from the last vertex to the cursor (the next click)
  const QVector<QPointF>& LiveWirePreview() const { return livewire_preview_; }
  // With >= 3 points, the livewire path from the last vertex to the first one: the closing
  // edge Enter or a right click commits
  const QVector<QPointF>& LiveWireClosingPreview() const { return livewire_closing_preview_; }
  // Blocks until the edge field of the current image is built (normally built in the
  // background); returns whether one is available
  bool WaitForEdgeField();
  bool IsEdgeFieldBuilding() const { return field_builder_.IsBuilding(); }
  // Tests only: fires the running livewire preview throttle timer at once, so tests do not
  // depend on wall time or the event loop
  void FlushLiveWirePreviewForTest();

  struct FitProposal
  {
    std::vector<segcore::SegmentId> ids;
    std::vector<std::vector<segcore::Point2D>> before;
    std::vector<std::vector<segcore::Point2D>> after;
    bool IsEmpty() const { return ids.empty(); }
  };
  // Proposes edge-fitted versions of the selected polygon (or all polygons).
  // Does not modify annotations.
  FitProposal ComputeFitProposal(bool selected_only, bool snap_vertices);
  // Proposes versions of the selected polygon (or all polygons) with fewer points, see
  // polygonsimplify::Simplify(). Points shared with another polygon stay.
  FitProposal ComputeSimplifyProposal(bool selected_only, double tolerance) const;
  // Applies the polygons whose points changed as one undo step. Returns how many
  // changed; 0 leaves the annotations and the undo history untouched. ids, before
  // and after are parallel: a proposal whose sizes differ is rejected (returns 0).
  int ApplyFitProposal(const FitProposal& proposal);

  // Snap to Shown Edges, Edge Map Only or Show Edges is on
  bool EdgeMapNeeded() const { return snap_to_edges_ || edge_map_only_ || edges_visible_; }
  // Strong threshold of the shown edge map, 0 without one (EdgeDetector::Result)
  double EdgeMapThreshold() const { return edges_.high_threshold; }

 signals:
  void PolygonsChanged();
  // The selection or the hidden polygons changed without a change of the polygons. Selection
  // changes made by an edit are reported by PolygonsChanged alone.
  void SelectionChanged();
  void CurrentClassChanged(int class_id);
  // The clicks of Click to Mask changed; `prompt` as in docs/plugins.md, "Prompts".
  void PromptChanged(int sequence, const QJsonObject& prompt);
  void ClickToMaskChanged(bool enabled);
  void ValueWandChanged(bool enabled);
  void EdgeAssistMessage(const QString& message);
  // Temperature under the cursor while isotherms are shown; empty when there is none. The value
  // of a numeric TIFF is always shown.
  void CursorTemperatureChanged(const QString& text);
  // Temperature statistics of the polygon under the cursor, else of the selected one; empty
  // without such a polygon or without a temperature file.
  void PolygonTemperatureChanged(const QString& text);
  void ZoomChanged(double scale);
  // A mode that needs the edge map was switched, or the map was computed anew.
  void EdgeMapChanged();

 protected:
  void mouseMoveEvent(QMouseEvent* ev) override;
  void mousePressEvent(QMouseEvent* ev) override;
  void mouseReleaseEvent(QMouseEvent* ev) override;
  void paintEvent(QPaintEvent* paint_event) override;
  void keyPressEvent(QKeyEvent* ev) override;
  void keyReleaseEvent(QKeyEvent* ev) override;
  void leaveEvent(QEvent* ev) override;
  void wheelEvent(QWheelEvent* ev) override;
  void focusOutEvent(QFocusEvent* ev) override;

 private:
  // Continuous image position of a widget position (sub-pixel when zoomed in), clamped to the
  // image area [0, w] x [0, h]. The last screen pixel column/row maps to the right/bottom edge.
  QPointF WidgetToImage(const QPointF& widget_pos) const;
  QPointF ToView(const QPointF& image_point) const { return view_.ImageToView(image_point); }
  // Image position for a dragged vertex at `widget_pos`. Mouse positions are whole screen pixels;
  // a vertex released on the screen pixel where it is drawn keeps its exact position so that
  // dragging it back to its start does not drift it at non-integer zoom.
  QPointF DragImagePosition(const QPointF& widget_pos) const;
  float PickTolerance() const;
  void UpdateCanvasSize();
  QAbstractScrollArea* FindScrollArea() const;
  bool StartPan(QMouseEvent* ev);
  void UpdatePanCursor();
  void DeselectIfHidden();

  bool IsPointNearPosition(const QPointF& point, const QPointF& position, float tolerance) const;
  void DrawImage(QPainter& painter);
  void DrawEdgeOverlay(QPainter& painter);
  void DrawCompletedSegments(QPainter& painter);
  void DrawInProgressSegment(QPainter& painter);
  QPointF VertexView(const segcore::Segment& seg, int index) const;
  QPointF DisplayPoint(const segcore::Segment& seg, int index) const;
  QPointF DragTarget(const QPointF& pos, Qt::KeyboardModifiers modifiers);
  void ResetDrag();
  // Alt+press at `pos`: selects the polygon there and prepares moving it. Returns false when no
  // visible polygon is there.
  bool StartMove(const QPointF& pos, const QPoint& widget_pos);
  // How far the pressed polygon moves for a cursor at `pos`, stopped at the image border.
  segcore::Point2D MoveDelta(const QPointF& pos) const;
  bool MovePolygon(segcore::SegmentId id, segcore::Point2D delta);
  QPointF ApplySnap(const QPointF& pos) const;
  // Rings for Ctrl+Shift (vertex to move) or Ctrl (vertex to delete, edge to insert on) at
  // the cursor; all cleared for other modifiers.
  void UpdateVertexHighlights(Qt::KeyboardModifiers modifiers);
  void UpdateSnapHighlight();
  void UpdateCtrlHighlight();
  int FindNearestPointIndex(const segcore::Segment& seg, const QPointF& pos) const;
  // Polygon a vertex gesture edits: the one being drawn, else the selected one (or nullptr)
  const segcore::Segment* ResolveEditTarget() const;

  bool AnyEdgeAssistModeOn() const;
  // Computes the edge map if a mode needs it and it is not cached
  void EnsureEdges();
  // Starts building the edge field in the background if needed and returns whether the field
  // for the current image and settings is ready. With report, emits its source, or (livewire
  // on) that edges stay straight without it, once the field is ready.
  bool PrepareEdgeAssist(bool report = true);
  // A background build delivered the field: refresh what depends on it
  void OnEdgeFieldAdopted();
  // Message about the field source (or its absence) for the status bar
  void ReportEdgeFieldSource();
  bool GradientSnapActive(Qt::KeyboardModifiers modifiers) const;
  // Final position of a placed or dragged vertex. The thermal edge snap, when active, takes
  // precedence over the Canny edge snap; the preview cross uses the same function.
  QPointF ResolveSnap(const QPointF& raw_pos, std::optional<QPointF> normal,
                      Qt::KeyboardModifiers modifiers);
  // Normal of the segment from the last in-progress point to raw_pos, if any
  std::optional<QPointF> DrawingNormal(const QPointF& raw_pos) const;
  std::optional<QPointF> VertexNormal(segcore::SegmentId id, int index) const;
  void AddDrawingPoint(const QPointF& pos, Qt::KeyboardModifiers modifiers);
  std::vector<segcore::Segment> VisibleSegments() const;
  // The same with one entry per ring; the rings of a segment have the same id.
  std::vector<segcore::Segment> VisibleRings() const;
  void CancelJoin();
  // Drops the clicks and their outline; a result still to come is ignored.
  void ClearPrompt();
  void FinishPromptPress(const QPointF& pos, bool exclude);
  // The clicks changed: asks the plugin for the outline, or finds it here (Value Wand).
  void EmitPrompt();
  enum class PromptTool
  {
    kNone,
    kPluginMask,  // Click to Mask
    kValueWand,
  };
  void SetPromptTool(PromptTool tool, bool enabled);
  void EmitPromptToolChanged(PromptTool tool, bool enabled);
  void UpdateWandOutline();
  // Changes the constant of the Value Wand by a wheel movement (QWheelEvent::angleDelta).
  void ChangeWandOffset(int wheel_delta);
  QString WandThresholdText(std::optional<double> otsu) const;
  void AcceptPrompt();
  void DrawPrompt(QPainter& painter);
  void JoinWith(const QPointF& pos);
  // Nearest point of another polygon for a vertex at pos (Snap to Polygons), if there is one
  std::optional<QPointF> PolygonSnap(const QPointF& pos) const;
  // Alt+click while drawing: the points that continue the polygon being drawn along the outline
  // of a neighbour up to `pos`. Empty unless the last point and pos are on the same outline.
  std::vector<segcore::Point2D> TracePath(const QPointF& pos, bool longer) const;
  void AddTracedPoints(const QPointF& pos, bool longer);
  void MoveVertex(segcore::SegmentId id, int index, const QPointF& target);
  // Commits the polygon being drawn (traced closing edge included in livewire
  // mode) as one undo step and selects it. Returns false if it has < 3 points.
  bool CommitInProgress();
  // Points of ip with the livewire path from its last to its first vertex
  // appended, or ip.points if livewire does not apply.
  std::vector<segcore::Point2D> ClosedLiveWirePoints(const segcore::Segment& ip);
  // Appends the livewire path from pts.back() to `to` (without its first point, which is
  // pts.back(); `to` itself only if include_end).
  void AppendLiveWirePath(std::vector<segcore::Point2D>& pts, const QPointF& to, bool include_end,
                          double min_margin_share = 0.0);
  // Ctrl+click in livewire mode leads the outline of the selected polygon through the clicked
  // point along the image edges, between the vertices of segcore::FindDetourEnds(). False, and
  // nothing is changed, without an edge field.
  bool InsertLiveWirePoint(const segcore::Segment& seg, const QPointF& pos);
  // Of the distance from an end to the clicked point: the edge may bend that far away
  static constexpr double DETOUR_MARGIN_SHARE = 0.3;
  void UpdateEdgeAssistPreview(Qt::KeyboardModifiers modifiers);
  // Sets snap_preview_ and livewire_target_ for the cursor and modifiers
  void UpdatePreviewTargets(Qt::KeyboardModifiers modifiers);
  // Recomputes livewire_preview_ now or, within the throttle interval, when the timer fires
  void ScheduleLiveWirePreview();
  void RecomputeLiveWirePreview();
  // Throttle timer: computes the preview for the latest mouse move, if one arrived meanwhile
  void OnLiveWirePreviewTimer();
  void ClearLiveWirePreview();
  void DrawIsotherms(QPainter& painter);
  void DrawEdgeAssistPreview(QPainter& painter);
  void UpdateCursorTemperature(const QPoint& pixel);
  // Emits PolygonTemperatureChanged when the text changed. Started by paintEvent through
  // polygon_stats_timer_: every change of the polygons, selection or cursor repaints.
  void UpdatePolygonTemperature();
  QString PolygonTemperatureText();
  // The topmost visible polygon at `pos` (image coordinates), or kInvalidSegmentId.
  segcore::SegmentId VisibleSegmentAt(const QPointF& pos) const;
  // Overlay render scale rounded down to half-octave steps, so zooming does not
  // re-render the overlay on every step.
  static float QuantizedOverlayScale(float scale);

  // Screen pixels around a vertex of the selected polygon that grab it.
  static constexpr int POINT_SELECT_TOLERANCE = 8;
  // Same for the polygon being drawn. A press there grabs the vertex instead of adding a
  // point, so it stays small enough to place points close to existing ones.
  static constexpr int DRAWING_POINT_TOLERANCE = 5;
  // Screen pixels: Ctrl+Shift+click moves the nearest vertex only if it is this close
  static constexpr int MAX_VERTEX_MOVE_DISTANCE = 4 * POINT_SELECT_TOLERANCE;
  // Screen pixels the mouse must travel after pressing on a vertex before it is dragged.
  // Kept below the platform drag distance so small vertex adjustments remain possible.
  static constexpr int DRAG_START_DISTANCE = 3;
  static constexpr int POINT_DRAW_SIZE = 5;
  static constexpr int MAX_OVERLAY_SIZE = 4096;  // long side of the cached isotherm overlay
  static constexpr int LINE_WIDTH = 1;
  // Shift+wheel changes the constant of the Value Wand by this part of the isoline step
  static constexpr int WAND_STEPS_PER_ISOLINE = 5;
  static constexpr int MAX_WHEEL_DELTA = 12000;  // of one event
  static constexpr int LIVEWIRE_PREVIEW_INTERVAL_MS = 30;
  static constexpr int POLYGON_STATS_INTERVAL_MS = 50;

  segcore::IAnnotationSet* annotation_set_ = nullptr;
  polyseg::Frame<segcore::Rgb24> display_frame_;
  // Vertex hit by a left-button press. It only becomes a drag (drag_active_) once the mouse has
  // moved past the platform drag distance; a plain click falls through to click handling.
  segcore::SegmentId drag_segment_id_ = segcore::kInvalidSegmentId;
  int drag_point_index_ = -1;
  bool drag_active_ = false;
  // The left press was fully handled (Ctrl+Shift vertex move); its release does nothing
  bool press_consumed_ = false;
  QPoint drag_press_pos_;  // widget coordinates of the press
  QPointF drag_target_;    // image coordinates where the dragged vertex will land (after snaps)
  // Place of the dragged vertex before the drag, while shared points move together
  std::optional<segcore::Point2D> drag_shared_origin_;
  // Polygon pressed with Alt. Like a vertex it moves only after DRAG_START_DISTANCE.
  segcore::SegmentId move_segment_id_ = segcore::kInvalidSegmentId;
  segcore::SegmentId join_segment_id_ = segcore::kInvalidSegmentId;  // see StartJoin
  bool move_active_ = false;
  struct PromptPoint
  {
    QPointF pos;  // image coordinates
    bool include = true;
  };
  PromptTool prompt_tool_ = PromptTool::kNone;
  QVector<PromptPoint> prompt_points_;
  std::optional<QRectF> prompt_box_;              // image coordinates
  std::optional<QPointF> prompt_press_;           // where the left button went down
  bool prompt_dragging_ = false;                  // the press became a box
  int prompt_sequence_ = 0;                       // of the last PromptChanged
  bool prompt_pending_ = false;                   // its outline has not come yet
  std::vector<segcore::Point2D> prompt_outline_;  // image coordinates
  double wand_offset_ = 0.0;                      // added to the Otsu threshold
  int wand_wheel_rest_ = 0;                       // wheel movement too small for a step
  struct OtsuCache
  {
    uint64_t temperature_generation = 0;
    edgefit::PixelRect rect;
    std::optional<double> threshold;
    bool valid = false;
  };
  OtsuCache wand_otsu_;
  QPointF move_press_pos_;                        // image coordinates of the press
  segcore::Point2D move_delta_;                   // shown while moving, applied on release
  QVector<QColor> class_colors_;
  int drawing_class_id_ = -1;

  QPointF cursor_pos_;  // image coordinates
  ViewTransform view_;

  // Panning with space + left drag or middle drag (scrolls the enclosing scroll area)
  bool space_held_ = false;
  bool panning_ = false;
  bool read_only_ = false;
  Qt::MouseButton pan_button_ = Qt::NoButton;
  // Buttons whose next release is ignored: pressed during a pan, or the pan button after focus loss
  Qt::MouseButtons swallowed_buttons_;
  QPoint pan_last_global_;

  bool polygons_hidden_ = false;
  QSet<segcore::SegmentId> hidden_ids_;
  bool fill_polygons_ = false;
  double fill_opacity_ = 0.3;
  bool outlines_only_ = false;
  bool current_class_only_ = false;
  int visible_class_id_ = -1;  // class last chosen for drawing; used by current_class_only_

  bool snap_point_mode_ = false;
  int snap_highlight_point_index_ = -1;
  segcore::SegmentId snap_highlight_segment_id_ = segcore::kInvalidSegmentId;

  segcore::SegmentId ctrl_delete_segment_id_ = segcore::kInvalidSegmentId;
  int ctrl_delete_point_index_ = -1;
  segcore::SegmentId ctrl_insert_segment_id_ = segcore::kInvalidSegmentId;
  int ctrl_insert_point_a_ = -1;
  int ctrl_insert_point_b_ = -1;

  EdgeDetector::Result edges_;
  bool snap_to_edges_ = false;
  bool edge_map_only_ = false;
  bool edges_visible_ = false;

  EdgeAssist edge_assist_;
  EdgeFieldBuilder field_builder_{&edge_assist_};  // declared after edge_assist_: uses it
  bool field_report_pending_ = false;  // report the source when the field build finishes
  bool colour_image_warned_ = false;   // the "colour image without temperatures" message was shown
  std::optional<QPoint> temperature_crop_offset_;
  std::shared_ptr<const PixelValues> next_pixel_values_;  // see SetPixelValues
  QPixmap display_pixmap_;                                // see SetDisplayImage
  bool isotherms_visible_ = false;
  // Pixel and visibility of the last CursorTemperatureChanged, to emit only on change
  QPoint readout_pixel_{-1, -1};
  bool readout_shown_ = false;
  bool cursor_on_canvas_ = false;
  QTimer polygon_stats_timer_;
  QString polygon_temperature_text_;  // last PolygonTemperatureChanged
  // Statistics of all polygons and what they were computed from. All of them are needed: a
  // background ring leaves out the other polygons.
  struct PolygonStatsCache
  {
    uint64_t temperature_generation = 0;
    edgefit::RingParams ring;
    std::vector<std::pair<segcore::SegmentId, std::vector<segcore::Point2D>>> polygons;
    std::vector<edgefit::TemperatureStatsRow> rows;
    bool valid = false;
  };
  PolygonStatsCache polygon_stats_;
  bool gradient_snap_enabled_ = false;
  bool livewire_enabled_ = false;
  QVector<QPointF> livewire_preview_;
  QVector<QPointF> livewire_closing_preview_;
  std::optional<QPointF> livewire_target_;  // where the previewed path ends (placed point)
  bool livewire_detour_ = false;            // the target is a point for InsertLiveWirePoint()
  bool livewire_preview_detour_ = false;    // the same for the paths shown now
  QTimer livewire_timer_;                  // throttles the livewire preview
  bool livewire_preview_pending_ = false;  // a mouse move arrived while the timer ran
  std::optional<QPointF> snap_preview_;
  bool snap_to_polygons_ = false;
  bool move_shared_points_ = false;
  std::vector<segcore::Point2D> trace_preview_;  // TracePath() for the cursor while Alt is held
};

#endif  // POLYGONCANVAS_H
