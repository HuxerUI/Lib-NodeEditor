#include <huxerui/nodeeditor/geometry.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace huxerui::nodeeditor {

namespace {

Point EvaluateCubic(Point p0, Point p1, Point p2, Point p3, float t) noexcept {
  const float u = 1.0F - t;
  const float tt = t * t;
  const float uu = u * u;
  const float uuu = uu * u;
  const float ttt = tt * t;
  return {
      uuu * p0.x + 3.0F * uu * t * p1.x + 3.0F * u * tt * p2.x + ttt * p3.x,
      uuu * p0.y + 3.0F * uu * t * p1.y + 3.0F * u * tt * p2.y + ttt * p3.y,
  };
}

float DistanceToSegmentSquared(Point p, Point a, Point b) noexcept {
  const float dx = b.x - a.x;
  const float dy = b.y - a.y;
  const float len_sq = dx * dx + dy * dy;
  if (len_sq <= 1e-8F) {
    const float px = p.x - a.x;
    const float py = p.y - a.y;
    return px * px + py * py;
  }
  const float t = std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / len_sq, 0.0F, 1.0F);
  const float proj_x = a.x + t * dx;
  const float proj_y = a.y + t * dy;
  const float ex = p.x - proj_x;
  const float ey = p.y - proj_y;
  return ex * ex + ey * ey;
}

Rect BoundsFromPoints(std::span<const Point> points) noexcept {
  if (points.empty()) {
    return {};
  }
  float min_x = points.front().x;
  float max_x = points.front().x;
  float min_y = points.front().y;
  float max_y = points.front().y;
  for (const Point& point : points) {
    min_x = std::min(min_x, point.x);
    max_x = std::max(max_x, point.x);
    min_y = std::min(min_y, point.y);
    max_y = std::max(max_y, point.y);
  }
  return {min_x, min_y, max_x - min_x, max_y - min_y};
}

Point PolylineMidpoint(std::span<const Point> points) noexcept {
  if (points.empty()) {
    return {};
  }
  if (points.size() == 1) {
    return points.front();
  }
  float total_length = 0.0F;
  for (std::size_t i = 1; i < points.size(); ++i) {
    const float dx = points[i].x - points[i - 1].x;
    const float dy = points[i].y - points[i - 1].y;
    total_length += std::hypot(dx, dy);
  }
  if (total_length <= 1e-5F) {
    return points.front();
  }
  const float half = total_length * 0.5F;
  float accumulated = 0.0F;
  for (std::size_t i = 1; i < points.size(); ++i) {
    const float dx = points[i].x - points[i - 1].x;
    const float dy = points[i].y - points[i - 1].y;
    const float seg = std::hypot(dx, dy);
    if (accumulated + seg >= half && seg > 1e-6F) {
      const float local_t = (half - accumulated) / seg;
      return {
          points[i - 1].x + dx * local_t,
          points[i - 1].y + dy * local_t,
      };
    }
    accumulated += seg;
  }
  return points.back();
}

void AppendRoundedPolylinePath(Path& path, std::span<const Point> vertices, float max_corner_radius) {
  if (vertices.size() < 2) {
    return;
  }
  path.MoveTo(vertices.front());
  for (std::size_t i = 1; i + 1 < vertices.size(); ++i) {
    const Point prev = vertices[i - 1];
    const Point curr = vertices[i];
    const Point next = vertices[i + 1];
    const float d1_x = curr.x - prev.x;
    const float d1_y = curr.y - prev.y;
    const float d2_x = next.x - curr.x;
    const float d2_y = next.y - curr.y;
    const float len1 = std::hypot(d1_x, d1_y);
    const float len2 = std::hypot(d2_x, d2_y);
    if (len1 < 1e-3F || len2 < 1e-3F) {
      continue;
    }
    const float radius = std::min({max_corner_radius, len1 * 0.5F, len2 * 0.5F});
    const Point corner_start{
        curr.x - (d1_x / len1) * radius,
        curr.y - (d1_y / len1) * radius,
    };
    const Point corner_end{
        curr.x + (d2_x / len2) * radius,
        curr.y + (d2_y / len2) * radius,
    };
    path.LineTo(corner_start);
    path.QuadraticTo(curr, corner_end);
  }
  path.LineTo(vertices.back());
}

Rect ExpandRect(Rect rect, float margin) noexcept {
  const float safe_margin = std::max(0.0F, margin);
  return {
      rect.x - safe_margin,
      rect.y - safe_margin,
      rect.width + safe_margin * 2.0F,
      rect.height + safe_margin * 2.0F,
  };
}

} // namespace

Point PortSideNormal(PortSide side) noexcept {
  switch (side) {
    case PortSide::Left:
      return {-1.0F, 0.0F};
    case PortSide::Right:
      return {1.0F, 0.0F};
    case PortSide::Top:
      return {0.0F, -1.0F};
    case PortSide::Bottom:
      return {0.0F, 1.0F};
  }
  return {1.0F, 0.0F};
}

Point SnapPointToGrid(Point point, float step) noexcept {
  if (!std::isfinite(step) || step <= 0.0F) {
    return point;
  }
  return {
      std::round(point.x / step) * step,
      std::round(point.y / step) * step,
  };
}

Rect ResolveNodeWorldBounds(const NodeSpec& node, std::optional<Size> measured_size) noexcept {
  Size resolved = node.estimated_size;
  if (node.size.has_value()) {
    resolved = *node.size;
  } else if (measured_size.has_value() && measured_size->width > 0.0F && measured_size->height > 0.0F) {
    resolved = *measured_size;
  }
  resolved.width = std::max(0.0F, resolved.width);
  resolved.height = std::max(0.0F, resolved.height);
  return {
      node.position.x,
      node.position.y,
      resolved.width,
      resolved.height,
  };
}

std::optional<Point> ResolveFallbackPortWorldPosition(const NodeSpec& node, Rect node_bounds,
                                                      std::string_view port_id) noexcept {
  const PortSpec* target = nullptr;
  for (const PortSpec& port : node.ports) {
    if (port.id == port_id) {
      target = &port;
      break;
    }
  }
  if (target == nullptr) {
    return std::nullopt;
  }
  if (target->local_offset.has_value()) {
    return Point{
        node_bounds.x + target->local_offset->x,
        node_bounds.y + target->local_offset->y,
    };
  }

  std::size_t same_side_count = 0;
  std::size_t same_side_index = 0;
  for (const PortSpec& port : node.ports) {
    if (port.side == target->side) {
      if (port.id == port_id) {
        same_side_index = same_side_count;
      }
      ++same_side_count;
    }
  }

  const float fraction = static_cast<float>(same_side_index + 1) / static_cast<float>(same_side_count + 1);
  switch (target->side) {
    case PortSide::Left:
      return Point{node_bounds.x, node_bounds.y + node_bounds.height * fraction};
    case PortSide::Right:
      return Point{node_bounds.x + node_bounds.width, node_bounds.y + node_bounds.height * fraction};
    case PortSide::Top:
      return Point{node_bounds.x + node_bounds.width * fraction, node_bounds.y};
    case PortSide::Bottom:
      return Point{node_bounds.x + node_bounds.width * fraction, node_bounds.y + node_bounds.height};
  }
  return Point{node_bounds.x, node_bounds.y};
}

EdgeGeometry EvaluateEdgeGeometry(Point start, PortSide start_side, Point end, PortSide end_side, EdgeRouting routing) {
  EdgeGeometry result;
  result.start = start;
  result.end = end;

  if (routing == EdgeRouting::Straight) {
    result.points = {start, end};
    result.path.MoveTo(start).LineTo(end);
    result.bounds = BoundsFromPoints(result.points);
    result.midpoint = {(start.x + end.x) * 0.5F, (start.y + end.y) * 0.5F};
    return result;
  }

  const Point start_normal = PortSideNormal(start_side);
  const Point end_normal = PortSideNormal(end_side);

  if (routing == EdgeRouting::SmoothStep) {
    const float stub = 24.0F;
    const Point s1{start.x + start_normal.x * stub, start.y + start_normal.y * stub};
    const Point e1{end.x + end_normal.x * stub, end.y + end_normal.y * stub};

    std::vector<Point> vertices;
    vertices.reserve(6);
    vertices.push_back(start);
    vertices.push_back(s1);

    const bool start_horizontal = (start_side == PortSide::Left || start_side == PortSide::Right);
    const bool end_horizontal = (end_side == PortSide::Left || end_side == PortSide::Right);

    if (start_horizontal && end_horizontal) {
      const bool forward = (e1.x - s1.x) * start_normal.x >= 0.0F;
      if (forward) {
        const float mid_x = (s1.x + e1.x) * 0.5F;
        vertices.push_back({mid_x, s1.y});
        vertices.push_back({mid_x, e1.y});
      } else {
        const float mid_y = (s1.y + e1.y) * 0.5F;
        vertices.push_back({s1.x, mid_y});
        vertices.push_back({e1.x, mid_y});
      }
    } else if (!start_horizontal && !end_horizontal) {
      const bool forward = (e1.y - s1.y) * start_normal.y >= 0.0F;
      if (forward) {
        const float mid_y = (s1.y + e1.y) * 0.5F;
        vertices.push_back({s1.x, mid_y});
        vertices.push_back({e1.x, mid_y});
      } else {
        const float mid_x = (s1.x + e1.x) * 0.5F;
        vertices.push_back({mid_x, s1.y});
        vertices.push_back({mid_x, e1.y});
      }
    } else if (start_horizontal) {
      vertices.push_back({e1.x, s1.y});
    } else {
      vertices.push_back({s1.x, e1.y});
    }

    vertices.push_back(e1);
    vertices.push_back(end);

    AppendRoundedPolylinePath(result.path, vertices, 10.0F);
    result.points = std::move(vertices);
    result.bounds = BoundsFromPoints(result.points);
    result.midpoint = PolylineMidpoint(result.points);
    return result;
  }

  const float dx = end.x - start.x;
  const float dy = end.y - start.y;
  const float distance = std::hypot(dx, dy);
  const float projection = dx * start_normal.x + dy * start_normal.y;
  float handle_length = std::clamp(distance * 0.45F, 36.0F, 220.0F);
  if (projection < 0.0F) {
    handle_length = std::clamp(std::max(handle_length, 64.0F + std::abs(projection) * 0.35F), 48.0F, 260.0F);
  }

  const Point c1{start.x + start_normal.x * handle_length, start.y + start_normal.y * handle_length};
  const Point c2{end.x + end_normal.x * handle_length, end.y + end_normal.y * handle_length};

  result.path.MoveTo(start).CubicTo(c1, c2, end);

  constexpr std::size_t kSamples = 24;
  result.points.reserve(kSamples + 1);
  for (std::size_t i = 0; i <= kSamples; ++i) {
    const float t = static_cast<float>(i) / static_cast<float>(kSamples);
    result.points.push_back(EvaluateCubic(start, c1, c2, end, t));
  }
  result.bounds = BoundsFromPoints(result.points);
  result.midpoint = EvaluateCubic(start, c1, c2, end, 0.5F);
  return result;
}

float DistanceToEdge(const EdgeGeometry& geometry, Point world_point) noexcept {
  if (geometry.points.empty()) {
    return std::numeric_limits<float>::max();
  }
  if (geometry.points.size() == 1) {
    return std::hypot(world_point.x - geometry.points.front().x, world_point.y - geometry.points.front().y);
  }
  float best_sq = std::numeric_limits<float>::max();
  for (std::size_t i = 1; i < geometry.points.size(); ++i) {
    best_sq = std::min(best_sq, DistanceToSegmentSquared(world_point, geometry.points[i - 1], geometry.points[i]));
  }
  return std::sqrt(best_sq);
}

std::optional<Rect> ComputeUnionBounds(std::span<const Rect> rects) noexcept {
  bool found = false;
  float min_x = 0.0F;
  float min_y = 0.0F;
  float max_x = 0.0F;
  float max_y = 0.0F;
  for (const Rect& rect : rects) {
    if (rect.IsEmpty()) {
      continue;
    }
    if (!found) {
      min_x = rect.x;
      min_y = rect.y;
      max_x = rect.x + rect.width;
      max_y = rect.y + rect.height;
      found = true;
    } else {
      min_x = std::min(min_x, rect.x);
      min_y = std::min(min_y, rect.y);
      max_x = std::max(max_x, rect.x + rect.width);
      max_y = std::max(max_y, rect.y + rect.height);
    }
  }
  if (!found) {
    return std::nullopt;
  }
  return Rect{min_x, min_y, max_x - min_x, max_y - min_y};
}

std::optional<Viewport> ComputeFitViewport(Rect target_bounds, Size viewport_size, float padding,
                                           ViewportConstraints constraints) noexcept {
  if (viewport_size.width <= 0.0F || viewport_size.height <= 0.0F || target_bounds.IsEmpty()) {
    return std::nullopt;
  }
  const float safe_padding = std::max(0.0F, padding);
  const float usable_w = std::max(1.0F, viewport_size.width - safe_padding * 2.0F);
  const float usable_h = std::max(1.0F, viewport_size.height - safe_padding * 2.0F);

  const float zoom_x = usable_w / target_bounds.width;
  const float zoom_y = usable_h / target_bounds.height;
  const float raw_zoom = std::min(zoom_x, zoom_y);
  const float zoom = std::clamp(raw_zoom, constraints.min_zoom, constraints.max_zoom);

  const Point bounds_center{
      target_bounds.x + target_bounds.width * 0.5F,
      target_bounds.y + target_bounds.height * 0.5F,
  };
  const Point viewport_center{
      viewport_size.width * 0.5F,
      viewport_size.height * 0.5F,
  };
  const Viewport candidate{
      .offset = {viewport_center.x - bounds_center.x * zoom, viewport_center.y - bounds_center.y * zoom},
      .zoom = zoom,
  };
  return constraints.Clamp(candidate, viewport_size);
}

std::vector<std::string> ComputeVisibleNodeIds(
    const GraphSnapshot& graph, Rect visible_world_rect, float mount_margin, float unmount_margin,
    const std::unordered_set<std::string>& previously_mounted,
    const std::unordered_set<std::string>& pinned_nodes,
    const std::function<Rect(const NodeSpec&)>& resolve_bounds) {
  const float effective_mount = std::max(0.0F, mount_margin);
  const float effective_unmount = std::max(effective_mount, unmount_margin);
  const Rect mount_rect = ExpandRect(visible_world_rect, effective_mount);
  const Rect unmount_rect = ExpandRect(visible_world_rect, effective_unmount);

  std::vector<std::string> visible;
  visible.reserve(graph.nodes.size());
  for (const NodeSpec& node : graph.nodes) {
    if (pinned_nodes.contains(node.id)) {
      visible.push_back(node.id);
      continue;
    }
    const Rect bounds = resolve_bounds ? resolve_bounds(node) : ResolveNodeWorldBounds(node);
    const bool was_mounted = previously_mounted.contains(node.id);
    const Rect& test_rect = was_mounted ? unmount_rect : mount_rect;
    if (bounds.Intersects(test_rect)) {
      visible.push_back(node.id);
    }
  }
  return visible;
}

} // namespace huxerui::nodeeditor
