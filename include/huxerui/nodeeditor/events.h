#pragma once

/// @file
/// @brief Controlled interaction event payloads and typed event keys for HuxerUI::NodeEditor.
///
/// NodeEditor never mutates application graph data, selection, or viewport state directly. Every
/// user gesture emits a typed proposal event synchronously on the UI thread; the application
/// decides whether to accept, clamp, reject, or record the change in its own undo stack.

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <huxerui/event.h>
#include <huxerui/geometry.h>
#include <huxerui/nodeeditor/types.h>

namespace huxerui::nodeeditor {

/// @brief Transaction lifecycle phase for continuous pointer, gesture, and camera interactions.
///
/// Applications implementing undo/redo can open a history transaction on Started, apply live
/// previews on Changed, finalize one undo entry on Committed, and restore pre-drag state on Canceled.
enum class DragPhase {
  /// The gesture has crossed recognition thresholds and begun.
  Started,
  /// Incremental update while the gesture remains active.
  Changed,
  /// The user completed the gesture normally.
  Committed,
  /// The gesture was aborted (for example by Escape or pointer cancellation); payloads carry pre-drag values.
  Canceled,
};

/// @brief Input origin that produced a ViewportChangeEvent proposal.
enum class ViewportChangeSource {
  /// Direct pointer panning (middle-drag, Space+drag, Pan tool, or single-finger touch pan).
  PointerPan,
  /// Scroll wheel or trackpad two-finger scrolling in TrackpadPanAndPinch mode.
  WheelPan,
  /// Mouse wheel or Ctrl/Cmd+wheel zooming anchored at the pointer.
  WheelZoom,
  /// Native desktop trackpad pinch or pan gesture via TransformGesture.
  TrackpadTransform,
  /// Multi-touch pinch and two-finger pan via TransformGesture.
  TouchTransform,
  /// Click or viewport-lens drag inside the optional minimap overlay.
  Minimap,
  /// Keyboard zoom or pan shortcut while the editor holds focus.
  Keyboard,
  /// Animated camera request triggered through NodeEditorController.
  Programmatic,
};

/// @brief Proposed camera update emitted by NodeEditorEvents::ViewportChanged.
struct ViewportChangeEvent {
  /// Proposed next viewport offset and zoom.
  Viewport viewport;
  /// Input channel that generated this proposal.
  ViewportChangeSource source = ViewportChangeSource::PointerPan;
  /// Transaction phase for continuous pan, zoom, or animated transitions.
  DragPhase phase = DragPhase::Changed;

  bool operator==(const ViewportChangeEvent&) const = default;
};

/// @brief Proposed world-space position for one node during a drag or keyboard nudge.
struct NodePositionProposal {
  /// Stable identifier of the moved node.
  std::string node_id;
  /// Proposed top-left world position (already grid-snapped when GridOptions::snap_to_grid is enabled).
  Point position{};

  bool operator==(const NodePositionProposal&) const = default;
};

/// @brief Proposed single- or multi-node move emitted by NodeEditorEvents::NodesMoveRequested.
struct NodesMoveEvent {
  /// Drag transaction phase; Canceled carries each node's original pre-drag position.
  DragPhase phase = DragPhase::Changed;
  /// Proposed absolute world positions for all participating nodes.
  std::vector<NodePositionProposal> nodes;
  /// Cumulative displacement in world DIPs since DragPhase::Started.
  Point world_delta{};

  bool operator==(const NodesMoveEvent&) const = default;
};

/// @brief Proposed outer bounds for one resizable node emitted by NodeEditorEvents::NodeResizeRequested.
struct NodeResizeEvent {
  /// Resize transaction phase; Canceled carries the original pre-resize bounds.
  DragPhase phase = DragPhase::Changed;
  /// Stable identifier of the resized node.
  std::string node_id;
  /// Proposed world-space rectangle, clamped to NodeSpec::min_size and NodeSpec::max_size.
  Rect world_bounds;

  bool operator==(const NodeResizeEvent&) const = default;
};

/// @brief How a selection interaction combines with the current controlled GraphSelection.
enum class SelectionMode {
  /// Replaces the previous selection with the newly targeted items.
  Replace,
  /// Adds newly targeted items to the existing selection (for example Shift-click or Shift-marquee).
  Add,
  /// Toggles membership of targeted items (for example Ctrl/Cmd-click).
  Toggle,
  /// Removes targeted items from the existing selection.
  Remove,
};

/// @brief Proposed selection snapshot emitted by NodeEditorEvents::SelectionChanged.
struct SelectionChangeEvent {
  /// Complete proposed selection computed from the current controlled selection and mode.
  GraphSelection selection;
  /// Combination mode that produced selection.
  SelectionMode mode = SelectionMode::Replace;

  bool operator==(const SelectionChangeEvent&) const = default;
};

/// @brief Proposed edge creation or endpoint reconnection emitted by NodeEditorEvents::ConnectionRequested.
struct ConnectionProposal {
  /// Resolved source port (normalized to Output -> Input when connecting an Output and Input pair).
  PortRef source;
  /// Resolved target port.
  PortRef target;
  /// Present when the user dragged an existing edge's endpoint to rewire it to a new port.
  std::optional<std::string> replaced_edge_id;

  bool operator==(const ConnectionProposal&) const = default;
};

/// @brief Live connection preview snapshot emitted during port wiring or when dropped onto empty canvas.
struct ConnectionPreviewEvent {
  /// Drag phase of the interactive wiring gesture.
  DragPhase phase = DragPhase::Changed;
  /// Port from which the wire drag originated (or the retained anchor port when reconnecting an edge).
  PortRef origin;
  /// Current pointer position in world DIPs.
  Point cursor_world{};
  /// Candidate target port currently within the screen-space magnetic snap radius, if any.
  std::optional<PortRef> snapped_target;
  /// Whether snapped_target passed structural checks and the application's ConnectionValidator.
  bool target_valid = false;
  /// Present when reconnecting an existing edge rather than creating a brand-new connection.
  std::optional<std::string> reconnecting_edge_id;

  bool operator==(const ConnectionPreviewEvent&) const = default;
};

/// @brief Proposed deletion of selected nodes and edges emitted by NodeEditorEvents::DeleteRequested.
struct DeleteRequestEvent {
  /// Node identifiers requested for deletion.
  std::vector<std::string> nodes;
  /// Edge identifiers requested for deletion.
  std::vector<std::string> edges;

  bool operator==(const DeleteRequestEvent&) const = default;
};

/// @brief Category of element hit by a pointer query or user action.
enum class HitTargetKind {
  /// Empty canvas background.
  Canvas,
  /// A node container.
  Node,
  /// A port anchor on a node.
  Port,
  /// A routed edge curve.
  Edge,
};

/// @brief Detailed hit-test report across all three coordinate spaces.
struct HitResult {
  /// Category of the deepest element hit.
  HitTargetKind kind = HitTargetKind::Canvas;
  /// Owning node ID when kind is Node or Port; empty otherwise.
  std::string node_id;
  /// Port ID when kind is Port; empty otherwise.
  std::string port_id;
  /// Edge ID when kind is Edge; empty otherwise.
  std::string edge_id;
  /// Hit point in world DIPs.
  Point world_position{};
  /// Hit point in editor viewport-local DIPs.
  Point viewport_position{};
  /// Hit point in host-window logical DIPs (suitable for anchored context menus).
  Point window_position{};

  bool operator==(const HitResult&) const = default;
};

/// @brief Synchronous predicate determining whether a proposed connection is allowed.
///
/// Called on the UI thread while hovering candidate ports during a wire drag (to drive valid/invalid
/// visual feedback and magnetic snapping) and once more before emitting ConnectionRequested.
using ConnectionValidator = std::function<bool(const ConnectionProposal&)>;

/// @brief Typed event keys bound on NodeEditor through View::On() or the typed fluent helpers.
///
/// Handlers execute synchronously on the UI thread. Borrowed payload references remain valid only
/// for the duration of the callback; copy values before retaining them across frames.
/// @code{.cpp}
/// return NodeEditor(graph, viewport, RenderNode)
///     .On<NodeEditorEvents::ViewportChanged>([viewport](const ViewportChangeEvent& event) {
///       viewport = event.viewport;
///     })
///     .On<NodeEditorEvents::SelectionChanged>([selection](const SelectionChangeEvent& event) {
///       selection = event.selection;
///     });
/// @endcode
struct NodeEditorEvents {
  /// Proposes a new camera Viewport after panning, zooming, minimap interaction, or controller animation.
  struct ViewportChanged : Event<void(const ViewportChangeEvent&)> {};
  /// Proposes updated world positions for one or more dragged or keyboard-nudged nodes.
  struct NodesMoveRequested : Event<void(const NodesMoveEvent&)> {};
  /// Proposes updated world bounds for a resizable node.
  struct NodeResizeRequested : Event<void(const NodeResizeEvent&)> {};
  /// Proposes a new controlled GraphSelection after clicking, marquee boxing, Escape, or Select All.
  struct SelectionChanged : Event<void(const SelectionChangeEvent&)> {};
  /// Proposes adding a new edge or reconnecting an existing edge between two valid ports.
  struct ConnectionRequested : Event<void(const ConnectionProposal&)> {};
  /// Reports that a wire drag ended over empty canvas, allowing applications to open a quick-add menu.
  struct ConnectionDroppedOnCanvas : Event<void(const ConnectionPreviewEvent&)> {};
  /// Observes live wire-drag preview updates (origin, cursor, snapped port, and validity).
  struct ConnectionPreviewChanged : Event<void(const ConnectionPreviewEvent&)> {};
  /// Requests deletion of the current selection when Delete or Backspace is pressed on the focused editor.
  struct DeleteRequested : Event<void(const DeleteRequestEvent&)> {};
  /// Requests a context menu at a canvas, node, port, or edge target with coordinates in all three spaces.
  struct ContextMenuRequested : Event<void(const HitResult&)> {};
  /// Reports a double-click or double-tap on the canvas, a node, a port, or an edge.
  struct DoubleClick : Event<void(const HitResult&)> {};
  /// Reports changes to the hovered canvas target under a hover-capable mouse or pen pointer.
  struct HoverChanged : Event<void(const HitResult&)> {};
};

} // namespace huxerui::nodeeditor
