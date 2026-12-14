#pragma once

/// @file
/// @brief Pure geometry, edge routing, hit-testing, snapping, and viewport culling utilities.
///
/// Every function in this header is stateless and platform-independent, enabling direct reuse in
/// custom overlays, camera helpers, and deterministic unit tests without mounting a window.

#include <cstddef>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <huxerui/geometry.h>
#include <huxerui/nodeeditor/types.h>
#include <huxerui/vector.h>

namespace huxerui::nodeeditor {

/// @brief Evaluated world-space geometry for one edge, used for rendering and hit testing.
struct EdgeGeometry {
  /// Routed polyline approximation in world DIPs (also used for exact segment distance queries).
  std::vector<Point> points;
  /// HuxerUI vector path ready for PaintContext::StrokePath().
  Path path;
  /// Conservative axis-aligned bounding box in world DIPs covering the entire curve.
  Rect bounds;
  /// Point near the visual center of the curve, suitable for placing an edge label badge.
  Point midpoint{};
  /// Starting endpoint in world DIPs.
  Point start{};
  /// Ending endpoint in world DIPs.
  Point end{};
};

/// @brief Returns the unit outward normal vector corresponding to a PortSide.
/// @param side Side of the node facing outward.
/// @return Unit direction vector in world DIPs (Y-down coordinate system).
Point PortSideNormal(PortSide side) noexcept;

/// @brief Snaps a world-space point to the nearest multiple of step on each axis.
/// @param point World-space point to quantize.
/// @param step Positive finite grid spacing in world DIPs; non-positive values return point unchanged.
/// @return Snapped world-space point.
Point SnapPointToGrid(Point point, float step) noexcept;

/// @brief Resolves a node's world-space bounding rectangle using measured size when available.
/// @param node Node specification providing position, explicit size, and estimated_size.
/// @param measured_size Optional latest measured outer size from layout.
/// @return Axis-aligned bounding box in world DIPs.
Rect ResolveNodeWorldBounds(const NodeSpec& node, std::optional<Size> measured_size = std::nullopt) noexcept;

/// @brief Resolves a port's world-space center when no live layout measurement is cached.
///
/// Uses PortSpec::local_offset if specified; otherwise distributes ports evenly along PortSpec::side.
/// @param node Owning node specification.
/// @param node_bounds Resolved world-space bounds of the owning node.
/// @param port_id Identifier of the port to resolve.
/// @return World-space center of the port, or std::nullopt if port_id does not exist on node.
std::optional<Point> ResolveFallbackPortWorldPosition(const NodeSpec& node, Rect node_bounds,
                                                      std::string_view port_id) noexcept;

/// @brief Computes routed path geometry, bounding box, midpoint, and polyline samples for an edge.
/// @param start Starting port center in world DIPs.
/// @param start_side Outward side of the starting port.
/// @param end Ending port center in world DIPs.
/// @param end_side Outward side of the ending port.
/// @param routing Routing style (CubicBezier, SmoothStep, or Straight).
/// @return Evaluated EdgeGeometry ready for painting and hit testing.
EdgeGeometry EvaluateEdgeGeometry(Point start, PortSide start_side, Point end, PortSide end_side,
                                  EdgeRouting routing = EdgeRouting::CubicBezier);

/// @brief Computes the minimum Euclidean distance from a world-space point to an evaluated edge.
/// @param geometry Previously evaluated EdgeGeometry.
/// @param world_point Query position in world DIPs.
/// @return Shortest distance in world DIPs, or a large finite value if geometry has no points.
float DistanceToEdge(const EdgeGeometry& geometry, Point world_point) noexcept;

/// @brief Computes the union bounding box of a set of world-space rectangles.
/// @param rects Non-empty or empty span of world-space rectangles.
/// @return Tight enclosing rectangle, or std::nullopt if rects is empty or all rectangles are empty.
std::optional<Rect> ComputeUnionBounds(std::span<const Rect> rects) noexcept;

/// @brief Computes a Viewport that frames target_bounds inside viewport_size with uniform padding.
/// @param target_bounds World-space bounding box to fit into view.
/// @param viewport_size Editor viewport dimensions in DIPs.
/// @param padding Uniform inset margin in viewport DIPs on all four sides.
/// @param constraints Zoom and optional world-boundary limits applied to the result.
/// @return Fitted Viewport, or std::nullopt if viewport_size is non-positive or target_bounds is empty.
std::optional<Viewport> ComputeFitViewport(Rect target_bounds, Size viewport_size, float padding = 48.0F,
                                           ViewportConstraints constraints = {}) noexcept;

/// @brief Evaluates which nodes should remain mounted using hysteresis viewport culling.
///
/// Nodes intersecting the visible world rectangle expanded by mount_margin are included. Already
/// mounted nodes remain mounted until they move beyond unmount_margin, preventing mount/unmount
/// thrashing when panning along a viewport boundary. Pinned nodes (for example dragged, focused,
/// or actively wired nodes) are always retained.
/// @param graph Current graph snapshot.
/// @param visible_world_rect Visible viewport rectangle projected into world DIPs.
/// @param mount_margin Expansion distance in world DIPs for newly mounting nodes.
/// @param unmount_margin Expansion distance in world DIPs for keeping previously mounted nodes.
/// @param previously_mounted Set of node IDs mounted on the preceding frame.
/// @param pinned_nodes Set of node IDs that must remain mounted regardless of visibility.
/// @param resolve_bounds Callback returning each node's world bounding rectangle.
/// @return Ordered list of node IDs that should be mounted in the current frame.
std::vector<std::string> ComputeVisibleNodeIds(
    const GraphSnapshot& graph, Rect visible_world_rect, float mount_margin, float unmount_margin,
    const std::unordered_set<std::string>& previously_mounted,
    const std::unordered_set<std::string>& pinned_nodes,
    const std::function<Rect(const NodeSpec&)>& resolve_bounds);

} // namespace huxerui::nodeeditor
