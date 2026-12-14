#include <huxerui/nodeeditor/style.h>
#include <huxerui/nodeeditor/types.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace huxerui::nodeeditor {

namespace {

bool IsFinite(float value) noexcept {
  return std::isfinite(value);
}

bool IsFinitePoint(Point point) noexcept {
  return IsFinite(point.x) && IsFinite(point.y);
}

Color WithAlpha(Color color, float alpha) noexcept {
  return Color{color.red, color.green, color.blue, alpha};
}

} // namespace

bool GraphSelection::Empty() const noexcept {
  return nodes.empty() && edges.empty();
}

bool GraphSelection::ContainsNode(std::string_view node_id) const noexcept {
  return std::any_of(nodes.begin(), nodes.end(), [node_id](const std::string& id) {
    return id == node_id;
  });
}

bool GraphSelection::ContainsEdge(std::string_view edge_id) const noexcept {
  return std::any_of(edges.begin(), edges.end(), [edge_id](const std::string& id) {
    return id == edge_id;
  });
}

const NodeSpec* GraphSnapshot::FindNode(std::string_view node_id) const noexcept {
  for (const NodeSpec& node : nodes) {
    if (node.id == node_id) {
      return &node;
    }
  }
  return nullptr;
}

const EdgeSpec* GraphSnapshot::FindEdge(std::string_view edge_id) const noexcept {
  for (const EdgeSpec& edge : edges) {
    if (edge.id == edge_id) {
      return &edge;
    }
  }
  return nullptr;
}

const PortSpec* GraphSnapshot::FindPort(const PortRef& ref) const noexcept {
  const NodeSpec* node = FindNode(ref.node_id);
  if (node == nullptr) {
    return nullptr;
  }
  for (const PortSpec& port : node->ports) {
    if (port.id == ref.port_id) {
      return &port;
    }
  }
  return nullptr;
}

Point Viewport::WorldToViewport(Point world) const noexcept {
  return {
      world.x * zoom + offset.x,
      world.y * zoom + offset.y,
  };
}

Point Viewport::ViewportToWorld(Point viewport) const noexcept {
  const float safe_zoom = (IsFinite(zoom) && zoom > 0.0F) ? zoom : 1.0F;
  return {
      (viewport.x - offset.x) / safe_zoom,
      (viewport.y - offset.y) / safe_zoom,
  };
}

Rect Viewport::WorldToViewport(Rect world) const noexcept {
  return {
      world.x * zoom + offset.x,
      world.y * zoom + offset.y,
      world.width * zoom,
      world.height * zoom,
  };
}

Rect Viewport::ViewportToWorld(Rect viewport) const noexcept {
  const float safe_zoom = (IsFinite(zoom) && zoom > 0.0F) ? zoom : 1.0F;
  return {
      (viewport.x - offset.x) / safe_zoom,
      (viewport.y - offset.y) / safe_zoom,
      viewport.width / safe_zoom,
      viewport.height / safe_zoom,
  };
}

Transform2D Viewport::ToTransform2D() const noexcept {
  return Transform2D{
      .m11 = zoom,
      .m12 = 0.0F,
      .m21 = 0.0F,
      .m22 = zoom,
      .translate_x = offset.x,
      .translate_y = offset.y,
  };
}

Viewport Viewport::ZoomedAround(Point viewport_anchor, float next_zoom) const {
  if (!IsFinitePoint(viewport_anchor) || !IsFinite(next_zoom) || next_zoom <= 0.0F) {
    throw std::invalid_argument("HuxerUI NodeEditor zoom anchor and scale must be finite with zoom > 0");
  }
  if (!IsFinitePoint(offset) || !IsFinite(zoom) || zoom <= 0.0F) {
    throw std::invalid_argument("HuxerUI NodeEditor current viewport must be finite with zoom > 0");
  }
  const double old_zoom = static_cast<double>(zoom);
  const double target_zoom = static_cast<double>(next_zoom);
  const double world_x = (static_cast<double>(viewport_anchor.x) - static_cast<double>(offset.x)) / old_zoom;
  const double world_y = (static_cast<double>(viewport_anchor.y) - static_cast<double>(offset.y)) / old_zoom;
  const double new_offset_x = static_cast<double>(viewport_anchor.x) - world_x * target_zoom;
  const double new_offset_y = static_cast<double>(viewport_anchor.y) - world_y * target_zoom;
  return Viewport{
      .offset = {static_cast<float>(new_offset_x), static_cast<float>(new_offset_y)},
      .zoom = next_zoom,
  };
}

Viewport ViewportConstraints::Clamp(Viewport candidate, Size viewport_size) const noexcept {
  const float safe_min = (IsFinite(min_zoom) && min_zoom > 0.0F) ? min_zoom : 0.1F;
  const float safe_max = (IsFinite(max_zoom) && max_zoom >= safe_min) ? max_zoom : safe_min;
  Viewport result = candidate;
  if (!IsFinite(result.zoom) || result.zoom <= 0.0F) {
    result.zoom = 1.0F;
  }
  result.zoom = std::clamp(result.zoom, safe_min, safe_max);
  if (!IsFinite(result.offset.x)) {
    result.offset.x = 0.0F;
  }
  if (!IsFinite(result.offset.y)) {
    result.offset.y = 0.0F;
  }

  if (world_bounds.has_value() && !world_bounds->IsEmpty()) {
    const float half_w = std::max(0.0F, viewport_size.width) * 0.5F;
    const float half_h = std::max(0.0F, viewport_size.height) * 0.5F;
    const Point center_world = result.ViewportToWorld(Point{half_w, half_h});
    const float clamped_x = std::clamp(center_world.x, world_bounds->x, world_bounds->x + world_bounds->width);
    const float clamped_y = std::clamp(center_world.y, world_bounds->y, world_bounds->y + world_bounds->height);
    result.offset.x = half_w - clamped_x * result.zoom;
    result.offset.y = half_h - clamped_y * result.zoom;
  }
  return result;
}

NodeEditorStyle NodeEditorStyle::Default() {
  return NodeEditorStyle{};
}

NodeEditorStyle NodeEditorStyle::FromTheme(const ThemeSpec& theme) {
  const bool dark = theme.brightness == ThemeBrightness::Dark;
  const ColorScheme& colors = theme.colors;
  NodeEditorStyle style;
  style.canvas_background = dark ? Color::Rgb(15, 18, 25) : Color::Rgb(243, 246, 250);
  style.grid_minor_color = dark ? Color::Rgb(148, 163, 184, 0.14F) : Color::Rgb(100, 116, 139, 0.18F);
  style.grid_major_color = dark ? Color::Rgb(148, 163, 184, 0.28F) : Color::Rgb(100, 116, 139, 0.34F);
  style.edge_color = dark ? Color::Rgb(148, 163, 184, 0.78F) : Color::Rgb(100, 116, 139, 0.80F);
  style.edge_selected_color = colors.primary;
  style.edge_hover_color = dark ? Color::Rgb(125, 180, 255) : colors.primary;
  style.edge_preview_valid_color = dark ? Color::Rgb(52, 211, 153) : Color::Rgb(16, 185, 129);
  style.edge_preview_invalid_color = colors.error;
  style.edge_label_background = dark ? Color::Rgb(26, 31, 44, 0.96F) : Color::Rgb(255, 255, 255, 0.96F);
  style.edge_label_border = dark ? Color::Rgb(148, 163, 184, 0.28F) : Color::Rgb(100, 116, 139, 0.26F);
  style.edge_label_foreground = dark ? Color::Rgb(226, 232, 240) : colors.on_surface;
  style.edge_stroke_width = 2.25F;
  style.edge_selected_stroke_width = 3.0F;
  style.port_fill = dark ? Color::Rgb(23, 27, 38) : Color::White();
  style.port_border = dark ? Color::Rgb(148, 163, 184, 0.75F) : Color::Rgb(100, 116, 139, 0.85F);
  style.port_connected_fill = colors.primary;
  style.port_hover_fill = colors.primary;
  style.marquee_fill = WithAlpha(colors.primary, dark ? 0.22F : 0.14F);
  style.marquee_border = WithAlpha(colors.primary, 0.90F);
  style.node_background = dark ? Color::Rgb(24, 29, 40) : Color::White();
  style.node_header_background = dark ? Color::Rgb(32, 39, 54) : Color::Rgb(245, 247, 251);
  style.node_border = dark ? Color::Rgb(148, 163, 184, 0.22F) : Color::Rgb(100, 116, 139, 0.22F);
  style.node_selected_border = colors.primary;
  style.node_title_foreground = dark ? Color::Rgb(241, 245, 249) : Color::Rgb(15, 23, 42);
  style.node_port_label_foreground = dark ? Color::Rgb(168, 181, 200) : Color::Rgb(71, 85, 105);
  style.node_corner_radius = std::clamp(theme.shapes.medium, 8.0F, 14.0F);
  style.resize_handle_color = dark ? Color::Rgb(148, 163, 184, 0.65F) : Color::Rgb(100, 116, 139, 0.55F);
  style.minimap_background = dark ? Color::Rgb(20, 24, 34, 0.92F) : Color::Rgb(255, 255, 255, 0.92F);
  style.minimap_border = dark ? Color::Rgb(148, 163, 184, 0.24F) : Color::Rgb(100, 116, 139, 0.24F);
  style.minimap_node_fill = dark ? Color::Rgb(100, 116, 139, 0.65F) : Color::Rgb(148, 163, 184, 0.65F);
  style.minimap_node_selected_fill = WithAlpha(colors.primary, 0.95F);
  style.minimap_edge_color = dark ? Color::Rgb(148, 163, 184, 0.35F) : Color::Rgb(100, 116, 139, 0.35F);
  style.minimap_viewport_fill = WithAlpha(colors.primary, dark ? 0.18F : 0.12F);
  style.minimap_viewport_border = WithAlpha(colors.primary, 0.85F);
  style.minimap_corner_radii = CornerRadii{10.0F};
  return style;
}

} // namespace huxerui::nodeeditor
