#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <huxerui/animation.h>
#include <huxerui/event.h>
#include <huxerui/geometry.h>
#include <huxerui/gesture.h>
#include <huxerui/modifier.h>
#include <huxerui/nodeeditor.h>
#include <huxerui/state.h>

namespace huxerui::nodeeditor::detail {

struct EditorSession;
class CanvasRootExtension;

struct PortKeyHash {
  std::size_t operator()(const PortRef& ref) const noexcept {
    const std::size_t h1 = std::hash<std::string>{}(ref.node_id);
    const std::size_t h2 = std::hash<std::string>{}(ref.port_id);
    return h1 ^ (h2 + 0x9e3779b9U + (h1 << 6U) + (h1 >> 2U));
  }
};

struct EdgeGeometryCacheKey {
  Point start{};
  Point end{};
  PortSide start_side = PortSide::Right;
  PortSide end_side = PortSide::Left;
  EdgeRouting routing = EdgeRouting::CubicBezier;

  bool operator==(const EdgeGeometryCacheKey&) const = default;
};

struct CachedEdgeEntry {
  EdgeGeometryCacheKey key;
  EdgeGeometry geometry;
};

struct ControllerBinding {
  std::weak_ptr<EditorSession> session;
};

struct SessionBridge {
  std::shared_ptr<EditorSession> session;
  CanvasRootExtension* host = nullptr;

  void BindSession(std::shared_ptr<EditorSession> next);
  void AttachHost(CanvasRootExtension* next_host);
  void DetachHost(CanvasRootExtension* old_host);
};

struct EditorConfig {
  GraphSnapshot graph;
  Viewport viewport;
  NodeViewFactory node_factory;
  GraphSelection selection;
  NodeEditorController controller;
  ViewportConstraints constraints;
  GridOptions grid;
  MinimapOptions minimap;
  InteractionOptions interaction;
  EdgeRouting default_edge_routing = EdgeRouting::CubicBezier;
  ConnectionValidator validator;
  std::optional<NodeEditorStyle> explicit_style;
  StringVariant accessible_label{"Node editor"};
  std::shared_ptr<SessionBridge> bridge = std::make_shared<SessionBridge>();
};

struct NodeRenderBinding {
  const NodeSpec* node = nullptr;
  std::shared_ptr<EditorSession> session;
  bool selected = false;
  bool hovered = false;
  bool dragging = false;
  bool focused = false;
  float zoom = 1.0F;
  NodeEditorStyle style;
};

struct CameraAnimation {
  bool active = false;
  Viewport start;
  Viewport target;
  MotionController progress{0.0F};
};

struct PanGestureState {
  bool active = false;
  bool intercepted = false;
  std::int64_t pointer_id = -1;
  Point start_viewport{};
  Viewport start_viewport_camera;
  bool moved = false;
};

struct MarqueeGestureState {
  bool active = false;
  std::int64_t pointer_id = -1;
  Point start_viewport{};
  Point current_viewport{};
  SelectionMode mode = SelectionMode::Replace;
  GraphSelection base_selection;
  bool moved = false;
};

struct NodeDragGestureState {
  bool active = false;
  std::int64_t pointer_id = -1;
  std::string anchor_node_id;
  Point start_window{};
  std::vector<std::pair<std::string, Point>> initial_positions;
  bool started = false;
};

struct NodeResizeGestureState {
  bool active = false;
  std::int64_t pointer_id = -1;
  std::string node_id;
  Point start_window{};
  Rect initial_bounds{};
  bool started = false;
};

struct WireGestureState {
  bool active = false;
  std::int64_t pointer_id = -1;
  PortRef origin;
  Point cursor_world{};
  std::optional<PortRef> snapped_target;
  bool target_valid = false;
  std::optional<std::string> reconnecting_edge_id;
  bool dragging_from_source_end = false;
  bool started = false;
};

struct MinimapDragState {
  bool active = false;
  std::int64_t pointer_id = -1;
  Rect minimap_bounds{};
};

struct ClickRecord {
  double timestamp = -10.0;
  Point viewport_pos{};
  HitTargetKind kind = HitTargetKind::Canvas;
  std::string primary_id;
  std::string secondary_id;
};

struct EditorSession : std::enable_shared_from_this<EditorSession> {
  EditorConfig config;
  NodeEditorStyle resolved_style = NodeEditorStyle::Default();
  CanvasRootExtension* host = nullptr;

  Size viewport_size{};
  Transform2D root_window_to_local{};
  Point root_window_origin{};
  bool has_viewport_geometry = false;

  std::unordered_map<std::string, Size> measured_node_sizes;
  std::unordered_map<PortRef, Point, PortKeyHash> measured_port_local_offsets;
  std::unordered_map<PortRef, Point, PortKeyHash> pending_port_window_centers;
  std::unordered_map<std::string, std::vector<Rect>> node_drag_handles;
  std::unordered_map<std::string, CachedEdgeEntry> edge_geometry_cache;

  std::unordered_set<std::string> mounted_node_ids;
  std::unordered_set<std::string> pinned_node_ids;

  State<std::uint64_t> recomposition_token;
  bool has_recomposition_token = false;

  bool space_pressed = false;
  bool editor_focused = false;
  double last_frame_time = 0.0;
  float edge_dash_offset = 0.0F;

  std::string hovered_node_id;
  std::optional<PortRef> hovered_port;
  std::string hovered_edge_id;
  HitResult last_hover_result;

  CameraAnimation camera_animation;
  std::optional<Viewport> pending_viewport;
  PanGestureState pan;
  MarqueeGestureState marquee;
  NodeDragGestureState node_drag;
  NodeResizeGestureState node_resize;
  WireGestureState wire;
  MinimapDragState minimap_drag;
  ClickRecord last_click;

  void ApplyConfig(const EditorConfig& next_config, const NodeEditorStyle& next_style);
  void RequestRecompose();
  void InvalidateCanvas(NodeExtension::PaintInvalidation phase = NodeExtension::PaintInvalidation::Both);

  Rect ResolveNodeBounds(const NodeSpec& node) const noexcept;
  std::optional<Point> ResolvePortWorld(const PortRef& ref) const noexcept;
  EdgeGeometry ResolveEdgeGeometry(const EdgeSpec& edge);
  std::optional<Rect> ComputeGraphBounds() const noexcept;
  std::optional<Rect> ComputeNodesBounds(std::span<const std::string> node_ids) const noexcept;

  bool IsPortConnected(const PortRef& ref) const noexcept;
  bool ValidateConnection(const PortRef& a, const PortRef& b, std::optional<std::string> replaced_edge_id,
                          ConnectionProposal& out_proposal) const;

  std::vector<std::string> ComputeCurrentVisibleNodeIds();
  bool RefreshCulling();
  void ResolvePendingPorts();

  HitResult HitTestViewport(Point viewport_pos, Point window_pos, PointerDeviceKind device_kind);
  std::optional<PortRef> FindSnapTargetPort(Point cursor_world, PointerDeviceKind device_kind) const;
  bool CheckDoubleClick(const HitResult& hit);

  void BeginCameraAnimation(Viewport target, const AnimationSpec& animation);
  void CancelCameraAnimation() noexcept;
  bool AdvanceFrame(const FrameInfo& frame, bool& needs_frame);

  void EmitViewport(Viewport next, ViewportChangeSource source, DragPhase phase);
  void EmitSelection(GraphSelection next, SelectionMode mode);
  void EmitNodesMove(DragPhase phase, std::vector<NodePositionProposal> proposals, Point world_delta);
  void EmitNodeResize(DragPhase phase, const std::string& node_id, Rect world_bounds);
  void EmitConnection(const ConnectionProposal& proposal);
  void EmitConnectionPreview(DragPhase phase);
  void EmitConnectionDropped();
  void EmitDeleteRequested();
  void EmitContextMenu(const HitResult& hit);
  void EmitDoubleClick(const HitResult& hit);
  void EmitHoverIfChanged(const HitResult& hit);

  bool HandleScrollInput(const ScrollInputEvent& event);
  void HandleTransformInput(const TransformEvent& event, DragPhase phase);
  void HandleContextMenuInput(Point window_pos);
  bool HandleKeyEvent(const KeyEvent& event);
  void CancelActiveInteractions();
};

struct EditorAccess {
  static NodeEditorController MakeController(std::shared_ptr<ControllerBinding> binding) {
    return NodeEditorController(std::move(binding));
  }

  static const std::shared_ptr<ControllerBinding>& GetBinding(const NodeEditorController& controller) noexcept {
    return controller.binding_;
  }

  static NodeRenderContext MakeRenderContext(const NodeRenderBinding& binding) noexcept {
    return NodeRenderContext(binding);
  }
};

} // namespace huxerui::nodeeditor::detail
