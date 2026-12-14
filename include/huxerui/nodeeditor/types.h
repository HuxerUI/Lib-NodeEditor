#pragma once

/// @file
/// @brief Core graph, viewport, and selection value types for HuxerUI::NodeEditor.
///
/// All graph coordinates use world-space device-independent pixels (DIPs) where a viewport zoom of
/// 1.0 maps one world unit to one logical pixel. Every type in this header is a pure value type
/// owned by the application; NodeEditor reads snapshots and proposes edits through typed events.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <huxerui/color.h>
#include <huxerui/geometry.h>
#include <huxerui/resource.h>

namespace huxerui::nodeeditor {

/// @brief Direction role of a port on a node.
///
/// The editor uses this role for default structural connection checks (for example preventing two
/// Input ports from connecting directly) and default tangent placement. Domain type checking belongs
/// to the application's ConnectionValidator callback.
enum class PortDirection {
  /// Receives incoming connections.
  Input,
  /// Emits outgoing connections.
  Output,
  /// Accepts both incoming and outgoing connections.
  Bidirectional,
};

/// @brief Side of a node that a port faces.
///
/// Determines the outward tangent vector of CubicBezier and SmoothStep edges connected to the port,
/// as well as fallback anchor placement before a node View is measured or while it is off-screen.
enum class PortSide {
  /// Left edge; outward tangent points toward negative X.
  Left,
  /// Right edge; outward tangent points toward positive X.
  Right,
  /// Top edge; outward tangent points toward negative Y.
  Top,
  /// Bottom edge; outward tangent points toward positive Y.
  Bottom,
};

/// @brief Identifies a specific port on a specific node within a GraphSnapshot.
/// @code{.cpp}
/// huxerui::nodeeditor::PortRef output_port{.node_id = "add_1", .port_id = "sum"};
/// @endcode
struct PortRef {
  /// Stable identifier of the owning node.
  std::string node_id;
  /// Stable identifier of the port within the owning node.
  std::string port_id;

  bool operator==(const PortRef&) const = default;
};

/// @brief Declarative description of one connection port belonging to a NodeSpec.
///
/// When a node's View factory places the port with NodeRenderContext::Port(), the editor tracks its
/// exact measured center automatically. Otherwise, local_offset or an evenly distributed position
/// along side is used.
/// @code{.cpp}
/// using huxerui::nodeeditor::PortSpec;
/// std::vector<PortSpec> ports{
///     PortSpec::Input("a", "float", "A"),
///     PortSpec::Input("b", "float", "B"),
///     PortSpec::Output("sum", "float", "Sum"),
/// };
/// @endcode
struct PortSpec {
  /// Unique, nonempty identifier of this port within its owning node.
  std::string id;
  /// Structural direction role used for default wiring rules.
  PortDirection direction = PortDirection::Input;
  /// Edge side controlling outgoing edge tangents and fallback positioning.
  PortSide side = PortSide::Left;
  /// Opaque application-defined tag (for example "float" or "exec"), forwarded untouched to callbacks.
  std::string type_tag;
  /// Optional color override for the default port indicator dot and preview wire.
  std::optional<Color> color;
  /// Optional explicit center offset relative to the node's top-left corner in world DIPs.
  std::optional<Point> local_offset;
  /// Whether users may initiate or terminate interactive wire drags on this port.
  bool connectable = true;
  /// Optional display or accessible label for the port.
  StringVariant label;

  /// @brief Creates an input port facing PortSide::Left.
  /// @param port_id Unique, nonempty port identifier within the owning node.
  /// @param tag Optional opaque type tag forwarded to ConnectionValidator.
  /// @param port_label Optional display and accessible label.
  /// @return Configured input PortSpec.
  static PortSpec Input(std::string port_id, std::string tag = {}, StringVariant port_label = {}) {
    return PortSpec{
        .id = std::move(port_id),
        .direction = PortDirection::Input,
        .side = PortSide::Left,
        .type_tag = std::move(tag),
        .label = std::move(port_label),
    };
  }

  /// @brief Creates an output port facing PortSide::Right.
  /// @param port_id Unique, nonempty port identifier within the owning node.
  /// @param tag Optional opaque type tag forwarded to ConnectionValidator.
  /// @param port_label Optional display and accessible label.
  /// @return Configured output PortSpec.
  static PortSpec Output(std::string port_id, std::string tag = {}, StringVariant port_label = {}) {
    return PortSpec{
        .id = std::move(port_id),
        .direction = PortDirection::Output,
        .side = PortSide::Right,
        .type_tag = std::move(tag),
        .label = std::move(port_label),
    };
  }

  bool operator==(const PortSpec&) const = default;
};

/// @brief Declarative placement, sizing, and port metadata for one node in the graph.
///
/// The visual content of the node is produced independently by the application's NodeViewFactory,
/// allowing arbitrary HuxerUI Views inside every node.
struct NodeSpec {
  /// Unique, nonempty node identifier across the enclosing GraphSnapshot.
  std::string id;
  /// Top-left position of the node in world DIPs.
  Point position{};
  /// Optional explicit outer size in world DIPs; when empty, the node auto-sizes to its View.
  std::optional<Size> size;
  /// Conservative fallback size in world DIPs used for culling, minimap, and off-screen ports before measurement.
  Size estimated_size{220.0F, 120.0F};
  /// Ordered port declarations attached to this node.
  std::vector<PortSpec> ports;
  /// Explicit stacking order; larger values paint and hit-test above smaller values.
  int z_index = 0;
  /// Whether interactive dragging may propose position updates for this node.
  bool draggable = true;
  /// Whether pointer clicks, marquee boxes, or shortcuts may select this node.
  bool selectable = true;
  /// Whether the node exposes a bottom-right interactive resize handle.
  bool resizable = false;
  /// Minimum outer size enforced when resizable is true, in world DIPs.
  Size min_size{80.0F, 48.0F};
  /// Optional maximum outer size enforced when resizable is true, in world DIPs.
  std::optional<Size> max_size;
  /// Accessible name exposed for the node container.
  StringVariant accessible_label;

  bool operator==(const NodeSpec&) const = default;
};

/// @brief Curve routing algorithm used to draw and hit-test an edge between two ports.
enum class EdgeRouting {
  /// Smooth S-shaped cubic Bezier curve aligned with each port's outward normal.
  CubicBezier,
  /// Axis-aligned orthogonal path with rounded corners.
  SmoothStep,
  /// Single straight segment connecting the two port centers.
  Straight,
};

/// @brief Declarative description of one directed visual connection between two ports.
struct EdgeSpec {
  /// Unique, nonempty edge identifier across the enclosing GraphSnapshot.
  std::string id;
  /// Starting port of the edge.
  PortRef source;
  /// Ending port of the edge.
  PortRef target;
  /// Optional routing override; when empty, uses the editor's default routing.
  std::optional<EdgeRouting> routing;
  /// Optional stroke color override; when empty, resolves from the active NodeEditorStyle.
  std::optional<Color> color;
  /// Optional stroke width override in world DIPs.
  std::optional<float> stroke_width;
  /// Whether to render a moving dashed flow indicator along the curve (honors reduced motion).
  bool animated = false;
  /// Whether pointer clicks or marquee boxes may select this edge.
  bool selectable = true;
  /// Optional label badge rendered at the curve midpoint.
  std::optional<StringVariant> label;

  bool operator==(const EdgeSpec&) const = default;
};

/// @brief Controlled selection snapshot containing selected node and edge identifiers.
///
/// Identifiers are kept in deterministic, deduplicated order. Applications own this value and
/// supply it to NodeEditor::Selection().
struct GraphSelection {
  /// Selected node identifiers.
  std::vector<std::string> nodes;
  /// Selected edge identifiers.
  std::vector<std::string> edges;

  /// @brief Reports whether no nodes and no edges are selected.
  /// @return True when both nodes and edges are empty.
  bool Empty() const noexcept;

  /// @brief Checks whether the given node identifier is present in nodes.
  /// @param node_id Borrowed node identifier to look up.
  /// @return True if node_id is currently selected.
  bool ContainsNode(std::string_view node_id) const noexcept;

  /// @brief Checks whether the given edge identifier is present in edges.
  /// @param edge_id Borrowed edge identifier to look up.
  /// @return True if edge_id is currently selected.
  bool ContainsEdge(std::string_view edge_id) const noexcept;

  bool operator==(const GraphSelection&) const = default;
};

/// @brief Immutable graph data snapshot rendered by NodeEditor.
///
/// Applications construct or update GraphSnapshot in response to NodeEditorEvents and pass the new
/// snapshot back to NodeEditor.
struct GraphSnapshot {
  /// Ordered nodes in the graph; node IDs must be nonempty and unique.
  std::vector<NodeSpec> nodes;
  /// Ordered edges in the graph; edge IDs must be nonempty and unique.
  std::vector<EdgeSpec> edges;

  /// @brief Finds a node by identifier within this snapshot.
  /// @param node_id Borrowed node identifier.
  /// @return Borrowed pointer to the matching NodeSpec, or nullptr if absent.
  const NodeSpec* FindNode(std::string_view node_id) const noexcept;

  /// @brief Finds an edge by identifier within this snapshot.
  /// @param edge_id Borrowed edge identifier.
  /// @return Borrowed pointer to the matching EdgeSpec, or nullptr if absent.
  const EdgeSpec* FindEdge(std::string_view edge_id) const noexcept;

  /// @brief Finds a port on a node by PortRef within this snapshot.
  /// @param ref Node and port identifiers to resolve.
  /// @return Borrowed pointer to the matching PortSpec, or nullptr if either ID is absent.
  const PortSpec* FindPort(const PortRef& ref) const noexcept;

  bool operator==(const GraphSnapshot&) const = default;
};

/// @brief Controlled 2D affine camera mapping between world coordinates and editor viewport coordinates.
///
/// The projection is defined as:
/// - `viewport = world * zoom + offset`
/// - `world = (viewport - offset) / zoom`
///
/// @code{.cpp}
/// huxerui::nodeeditor::Viewport camera{.offset = {120.0F, 80.0F}, .zoom = 1.5F};
/// huxerui::Point world_pos = camera.ViewportToWorld({300.0F, 200.0F});
/// huxerui::nodeeditor::Viewport zoomed = camera.ZoomedAround({300.0F, 200.0F}, 2.0F);
/// @endcode
struct Viewport {
  /// Screen-space offset of the world origin `(0, 0)` in viewport-local DIPs.
  Point offset{0.0F, 0.0F};
  /// Uniform scale factor (1.0F equals 100%). Must be finite and strictly positive.
  float zoom = 1.0F;

  /// @brief Projects a point from world coordinates to editor viewport coordinates.
  /// @param world Finite point in world DIPs.
  /// @return Corresponding point in editor viewport-local DIPs.
  Point WorldToViewport(Point world) const noexcept;

  /// @brief Unprojects a point from editor viewport coordinates to world coordinates.
  /// @param viewport Finite point in editor viewport-local DIPs.
  /// @return Corresponding point in world DIPs.
  Point ViewportToWorld(Point viewport) const noexcept;

  /// @brief Projects a rectangle from world coordinates to editor viewport coordinates.
  /// @param world Rectangle in world DIPs.
  /// @return Scaled and translated rectangle in editor viewport-local DIPs.
  Rect WorldToViewport(Rect world) const noexcept;

  /// @brief Unprojects a rectangle from editor viewport coordinates to world coordinates.
  /// @param viewport Rectangle in editor viewport-local DIPs.
  /// @return Unscaled and translated rectangle in world DIPs.
  Rect ViewportToWorld(Rect viewport) const noexcept;

  /// @brief Computes the Transform2D matrix mapping world coordinates into viewport coordinates.
  /// @return Affine matrix equivalent to WorldToViewport().
  Transform2D ToTransform2D() const noexcept;

  /// @brief Returns a new Viewport zoomed to next_zoom while keeping viewport_anchor fixed on screen.
  ///
  /// Intermediate arithmetic uses double precision to prevent cumulative drift across repeated
  /// trackpad pinch or mouse-wheel ticks.
  /// @param viewport_anchor Anchor point in editor viewport-local DIPs that stays stationary.
  /// @param next_zoom Target positive finite zoom factor.
  /// @return Updated Viewport anchored at viewport_anchor.
  /// @throws std::invalid_argument If viewport_anchor or next_zoom is non-finite or next_zoom <= 0.
  Viewport ZoomedAround(Point viewport_anchor, float next_zoom) const;

  bool operator==(const Viewport&) const = default;
};

/// @brief Zoom and optional world-boundary limits enforced on interactive camera proposals.
struct ViewportConstraints {
  /// Minimum allowed zoom factor. Must be finite and strictly positive.
  float min_zoom = 0.1F;
  /// Maximum allowed zoom factor. Must be finite and greater than or equal to min_zoom.
  float max_zoom = 4.0F;
  /// Optional world-space rectangle constraining the viewport center; empty allows infinite panning.
  std::optional<Rect> world_bounds;

  /// @brief Clamps a candidate Viewport to satisfy these constraints.
  /// @param candidate Candidate camera value.
  /// @param viewport_size Current editor viewport dimensions in DIPs.
  /// @return Constrained Viewport value.
  Viewport Clamp(Viewport candidate, Size viewport_size) const noexcept;

  bool operator==(const ViewportConstraints&) const = default;
};

} // namespace huxerui::nodeeditor
