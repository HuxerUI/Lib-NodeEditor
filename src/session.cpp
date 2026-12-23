#include "internal_session.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_set>

namespace huxerui::nodeeditor::detail {

namespace {

bool StructuralPortsCompatible(const PortSpec& a, const PortSpec& b, PortRef ref_a, PortRef ref_b,
                               PortRef& out_source, PortRef& out_target) noexcept {
  if (!a.connectable || !b.connectable) {
    return false;
  }
  if (ref_a.node_id == ref_b.node_id) {
    return false;
  }
  if (a.direction == PortDirection::Output && b.direction == PortDirection::Input) {
    out_source = std::move(ref_a);
    out_target = std::move(ref_b);
    return true;
  }
  if (a.direction == PortDirection::Input && b.direction == PortDirection::Output) {
    out_source = std::move(ref_b);
    out_target = std::move(ref_a);
    return true;
  }
  if (a.direction == PortDirection::Bidirectional || b.direction == PortDirection::Bidirectional) {
    if (a.direction == PortDirection::Input || b.direction == PortDirection::Output) {
      out_source = std::move(ref_b);
      out_target = std::move(ref_a);
    } else {
      out_source = std::move(ref_a);
      out_target = std::move(ref_b);
    }
    return true;
  }
  return false;
}

float TouchScaledRadius(float desktop_radius, PointerDeviceKind kind) noexcept {
  return kind == PointerDeviceKind::Touch ? std::max(desktop_radius * 1.8F, 18.0F) : desktop_radius;
}

} // namespace

void EditorSession::ApplyConfig(const EditorConfig& next_config, const NodeEditorStyle& next_style) {
  config = next_config;
  resolved_style = next_style;
  pending_viewport.reset();
  if (const auto& binding = EditorAccess::GetBinding(config.controller)) {
    binding->session = weak_from_this();
  }

  std::unordered_set<std::string> valid_node_ids;
  valid_node_ids.reserve(config.graph.nodes.size());
  for (const NodeSpec& node : config.graph.nodes) {
    valid_node_ids.insert(node.id);
  }
  for (auto it = measured_node_sizes.begin(); it != measured_node_sizes.end();) {
    if (!valid_node_ids.contains(it->first)) {
      it = measured_node_sizes.erase(it);
    } else {
      ++it;
    }
  }
  for (auto it = measured_port_local_offsets.begin(); it != measured_port_local_offsets.end();) {
    if (!valid_node_ids.contains(it->first.node_id)) {
      it = measured_port_local_offsets.erase(it);
    } else {
      ++it;
    }
  }
  for (auto it = node_drag_handles.begin(); it != node_drag_handles.end();) {
    if (!valid_node_ids.contains(it->first)) {
      it = node_drag_handles.erase(it);
    } else {
      ++it;
    }
  }

  std::unordered_set<std::string> valid_edge_ids;
  valid_edge_ids.reserve(config.graph.edges.size());
  for (const EdgeSpec& edge : config.graph.edges) {
    valid_edge_ids.insert(edge.id);
  }
  for (auto it = edge_geometry_cache.begin(); it != edge_geometry_cache.end();) {
    if (!valid_edge_ids.contains(it->first)) {
      it = edge_geometry_cache.erase(it);
    } else {
      ++it;
    }
  }
}

void EditorSession::RequestRecompose() {
  if (has_recomposition_token && recomposition_token.IsValid()) {
    ++recomposition_token;
  }
}

Rect EditorSession::ResolveNodeBounds(const NodeSpec& node) const noexcept {
  std::optional<Size> measured;
  if (const auto it = measured_node_sizes.find(node.id); it != measured_node_sizes.end()) {
    measured = it->second;
  }
  return ResolveNodeWorldBounds(node, measured);
}

std::optional<Point> EditorSession::ResolvePortWorld(const PortRef& ref) const noexcept {
  const NodeSpec* node = config.graph.FindNode(ref.node_id);
  if (node == nullptr) {
    return std::nullopt;
  }
  const Rect bounds = ResolveNodeBounds(*node);
  if (const auto it = measured_port_local_offsets.find(ref); it != measured_port_local_offsets.end()) {
    return Point{bounds.x + it->second.x, bounds.y + it->second.y};
  }
  return ResolveFallbackPortWorldPosition(*node, bounds, ref.port_id);
}

EdgeGeometry EditorSession::ResolveEdgeGeometry(const EdgeSpec& edge) {
  const auto start = ResolvePortWorld(edge.source);
  const auto end = ResolvePortWorld(edge.target);
  if (!start.has_value() || !end.has_value()) {
    return {};
  }
  const PortSpec* source_port = config.graph.FindPort(edge.source);
  const PortSpec* target_port = config.graph.FindPort(edge.target);
  const PortSide source_side = source_port != nullptr ? source_port->side : PortSide::Right;
  const PortSide target_side = target_port != nullptr ? target_port->side : PortSide::Left;
  const EdgeRouting routing = edge.routing.value_or(config.default_edge_routing);

  const EdgeGeometryCacheKey key{
      .start = *start,
      .end = *end,
      .start_side = source_side,
      .end_side = target_side,
      .routing = routing,
  };
  if (const auto it = edge_geometry_cache.find(edge.id); it != edge_geometry_cache.end() && it->second.key == key) {
    return it->second.geometry;
  }
  EdgeGeometry computed = EvaluateEdgeGeometry(*start, source_side, *end, target_side, routing);
  edge_geometry_cache[edge.id] = CachedEdgeEntry{key, computed};
  return computed;
}

std::optional<Rect> EditorSession::ComputeGraphBounds() const noexcept {
  std::vector<Rect> rects;
  rects.reserve(config.graph.nodes.size());
  for (const NodeSpec& node : config.graph.nodes) {
    rects.push_back(ResolveNodeBounds(node));
  }
  return ComputeUnionBounds(rects);
}

std::optional<Rect> EditorSession::ComputeNodesBounds(std::span<const std::string> node_ids) const noexcept {
  std::vector<Rect> rects;
  rects.reserve(node_ids.size());
  for (const std::string& id : node_ids) {
    if (const NodeSpec* node = config.graph.FindNode(id)) {
      rects.push_back(ResolveNodeBounds(*node));
    }
  }
  return ComputeUnionBounds(rects);
}

bool EditorSession::IsPortConnected(const PortRef& ref) const noexcept {
  for (const EdgeSpec& edge : config.graph.edges) {
    if (edge.source == ref || edge.target == ref) {
      return true;
    }
  }
  return false;
}

bool EditorSession::ValidateConnection(const PortRef& a, const PortRef& b, std::optional<std::string> replaced_edge_id,
                                       ConnectionProposal& out_proposal) const {
  const PortSpec* port_a = config.graph.FindPort(a);
  const PortSpec* port_b = config.graph.FindPort(b);
  if (port_a == nullptr || port_b == nullptr) {
    return false;
  }
  PortRef source;
  PortRef target;
  if (!StructuralPortsCompatible(*port_a, *port_b, a, b, source, target)) {
    return false;
  }
  out_proposal = ConnectionProposal{
      .source = std::move(source),
      .target = std::move(target),
      .replaced_edge_id = std::move(replaced_edge_id),
  };
  if (config.validator) {
    return config.validator(out_proposal);
  }
  return true;
}

std::vector<std::string> EditorSession::ComputeCurrentVisibleNodeIds() {
  if (!has_viewport_geometry || viewport_size.width <= 0.0F || viewport_size.height <= 0.0F) {
    std::vector<std::string> all_ids;
    all_ids.reserve(config.graph.nodes.size());
    for (const NodeSpec& node : config.graph.nodes) {
      all_ids.push_back(node.id);
    }
    return all_ids;
  }

  std::unordered_set<std::string> active_pins = pinned_node_ids;
  if (node_drag.active) {
    for (const auto& [id, pos] : node_drag.initial_positions) {
      active_pins.insert(id);
    }
  }
  if (node_resize.active) {
    active_pins.insert(node_resize.node_id);
  }
  if (wire.active) {
    active_pins.insert(wire.origin.node_id);
  }

  const Rect visible_world =
      config.viewport.ViewportToWorld(Rect{0.0F, 0.0F, viewport_size.width, viewport_size.height});
  return ComputeVisibleNodeIds(
      config.graph, visible_world, config.interaction.cull_mount_margin, config.interaction.cull_unmount_margin,
      mounted_node_ids, active_pins, [this](const NodeSpec& node) { return ResolveNodeBounds(node); });
}

bool EditorSession::RefreshCulling() {
  const std::vector<std::string> next_visible = ComputeCurrentVisibleNodeIds();
  std::unordered_set<std::string> next_set(next_visible.begin(), next_visible.end());
  if (next_set != mounted_node_ids) {
    mounted_node_ids = std::move(next_set);
    return true;
  }
  return false;
}

void EditorSession::ResolvePendingPorts() {
  if (!has_viewport_geometry || pending_port_window_centers.empty()) {
    return;
  }
  bool changed = false;
  for (const auto& [ref, window_center] : pending_port_window_centers) {
    const NodeSpec* node = config.graph.FindNode(ref.node_id);
    if (node == nullptr) {
      continue;
    }
    const Point viewport_pos = root_window_to_local.Apply(window_center);
    const Point world_pos = config.viewport.ViewportToWorld(viewport_pos);
    const Point local_offset{world_pos.x - node->position.x, world_pos.y - node->position.y};
    const auto it = measured_port_local_offsets.find(ref);
    if (it == measured_port_local_offsets.end() || std::abs(it->second.x - local_offset.x) > 0.25F ||
        std::abs(it->second.y - local_offset.y) > 0.25F) {
      measured_port_local_offsets[ref] = local_offset;
      changed = true;
    }
  }
  pending_port_window_centers.clear();
  if (changed) {
    InvalidateCanvas(NodeExtension::PaintInvalidation::Both);
  }
}

HitResult EditorSession::HitTestViewport(Point viewport_pos, Point window_pos, PointerDeviceKind device_kind) {
  const Point world_pos = config.viewport.ViewportToWorld(viewport_pos);
  HitResult result{
      .kind = HitTargetKind::Canvas,
      .world_position = world_pos,
      .viewport_position = viewport_pos,
      .window_position = window_pos,
  };

  const float port_hit_screen = TouchScaledRadius(std::max(resolved_style.port_radius + 4.5F, 10.0F), device_kind);
  const float port_hit_world = port_hit_screen / std::max(config.viewport.zoom, 0.001F);

  std::vector<const NodeSpec*> ordered_nodes;
  ordered_nodes.reserve(config.graph.nodes.size());
  for (const NodeSpec& node : config.graph.nodes) {
    ordered_nodes.push_back(&node);
  }
  std::stable_sort(ordered_nodes.begin(), ordered_nodes.end(), [this](const NodeSpec* a, const NodeSpec* b) {
    if (a->z_index != b->z_index) {
      return a->z_index < b->z_index;
    }
    if (config.interaction.elevate_selected_nodes) {
      const bool a_sel = config.selection.ContainsNode(a->id);
      const bool b_sel = config.selection.ContainsNode(b->id);
      if (a_sel != b_sel) {
        return !a_sel && b_sel;
      }
    }
    return false;
  });

  for (auto it = ordered_nodes.rbegin(); it != ordered_nodes.rend(); ++it) {
    const NodeSpec& node = **it;
    for (const PortSpec& port : node.ports) {
      const PortRef ref{node.id, port.id};
      const auto center = ResolvePortWorld(ref);
      if (!center.has_value()) {
        continue;
      }
      if (std::hypot(world_pos.x - center->x, world_pos.y - center->y) <= port_hit_world) {
        result.kind = HitTargetKind::Port;
        result.node_id = node.id;
        result.port_id = port.id;
        return result;
      }
    }
    const Rect bounds = ResolveNodeBounds(node);
    if (bounds.Contains(world_pos)) {
      result.kind = HitTargetKind::Node;
      result.node_id = node.id;
      return result;
    }
  }

  const float edge_hit_screen =
      TouchScaledRadius(std::max(config.interaction.edge_hit_tolerance_screen, 4.0F), device_kind);
  const float edge_hit_world = edge_hit_screen / std::max(config.viewport.zoom, 0.001F);

  float best_dist = edge_hit_world;
  std::string best_edge;
  for (const EdgeSpec& edge : config.graph.edges) {
    const EdgeGeometry geom = ResolveEdgeGeometry(edge);
    if (geom.points.empty()) {
      continue;
    }
    const Rect padded{
        geom.bounds.x - edge_hit_world,
        geom.bounds.y - edge_hit_world,
        geom.bounds.width + edge_hit_world * 2.0F,
        geom.bounds.height + edge_hit_world * 2.0F,
    };
    if (!padded.Contains(world_pos)) {
      continue;
    }
    const float dist = DistanceToEdge(geom, world_pos);
    if (dist <= best_dist) {
      best_dist = dist;
      best_edge = edge.id;
    }
  }
  if (!best_edge.empty()) {
    result.kind = HitTargetKind::Edge;
    result.edge_id = std::move(best_edge);
  }
  return result;
}

std::optional<PortRef> EditorSession::FindSnapTargetPort(Point cursor_world, PointerDeviceKind device_kind) const {
  if (!wire.active) {
    return std::nullopt;
  }
  const float snap_screen = TouchScaledRadius(config.interaction.port_snap_radius_screen, device_kind);
  const float snap_world = snap_screen / std::max(config.viewport.zoom, 0.001F);

  float best_dist = snap_world;
  std::optional<PortRef> best;
  for (const NodeSpec& node : config.graph.nodes) {
    if (node.id == wire.origin.node_id) {
      continue;
    }
    for (const PortSpec& port : node.ports) {
      if (!port.connectable) {
        continue;
      }
      const PortRef candidate{node.id, port.id};
      const auto center = ResolvePortWorld(candidate);
      if (!center.has_value()) {
        continue;
      }
      const float dist = std::hypot(cursor_world.x - center->x, cursor_world.y - center->y);
      if (dist <= best_dist) {
        best_dist = dist;
        best = candidate;
      }
    }
  }
  return best;
}

bool EditorSession::CheckDoubleClick(const HitResult& hit) {
  const double dt = last_frame_time - last_click.timestamp;
  const float dist = std::hypot(hit.viewport_position.x - last_click.viewport_pos.x,
                                hit.viewport_position.y - last_click.viewport_pos.y);
  const std::string primary =
      hit.kind == HitTargetKind::Edge ? hit.edge_id : hit.node_id;
  const bool same_target = hit.kind == last_click.kind && primary == last_click.primary_id &&
                           hit.port_id == last_click.secondary_id;
  const bool matched = same_target && dt >= 0.0 && dt <= 0.35 && dist <= 12.0F;
  if (matched) {
    last_click = ClickRecord{};
    return true;
  }
  last_click = ClickRecord{
      .timestamp = last_frame_time,
      .viewport_pos = hit.viewport_position,
      .kind = hit.kind,
      .primary_id = primary,
      .secondary_id = hit.port_id,
  };
  return false;
}

void EditorSession::BeginCameraAnimation(Viewport target, const AnimationSpec& animation) {
  camera_animation.active = true;
  camera_animation.start = config.viewport;
  camera_animation.target = target;
  camera_animation.progress.Set(0.0F);
  camera_animation.progress.AnimateTo(1.0F, animation);
  InvalidateCanvas(NodeExtension::PaintInvalidation::Both);
}

void EditorSession::CancelCameraAnimation() noexcept {
  camera_animation.active = false;
  camera_animation.progress.Set(0.0F);
}

bool EditorSession::AdvanceFrame(const FrameInfo& frame, bool& needs_frame) {
  last_frame_time = frame.timestamp;
  bool dirty_paint = false;

  bool has_animated_edge = false;
  for (const EdgeSpec& edge : config.graph.edges) {
    if (edge.animated) {
      has_animated_edge = true;
      break;
    }
  }
  if (has_animated_edge && !frame.reduced_motion) {
    edge_dash_offset -= static_cast<float>(frame.delta_time) * 28.0F;
    if (edge_dash_offset < -1000.0F) {
      edge_dash_offset = std::fmod(edge_dash_offset, 16.0F);
    }
    needs_frame = true;
    dirty_paint = true;
  }

  if (camera_animation.active) {
    const MotionAdvanceResult step = camera_animation.progress.Advance(frame);
    const float t = camera_animation.progress.Value();
    const Viewport interp{
        .offset = {
            camera_animation.start.offset.x + (camera_animation.target.offset.x - camera_animation.start.offset.x) * t,
            camera_animation.start.offset.y + (camera_animation.target.offset.y - camera_animation.start.offset.y) * t,
        },
        .zoom = std::max(0.001F, camera_animation.start.zoom +
                                     (camera_animation.target.zoom - camera_animation.start.zoom) * t),
    };
    const Viewport clamped = config.constraints.Clamp(interp, viewport_size);
    const bool finished = !step.needs_frame && !camera_animation.progress.IsRunning();
    if (finished) {
      camera_animation.active = false;
      EmitViewport(camera_animation.target, ViewportChangeSource::Programmatic, DragPhase::Committed);
    } else if (step.changed) {
      EmitViewport(clamped, ViewportChangeSource::Programmatic, DragPhase::Changed);
    }
    if (!finished) {
      needs_frame = true;
    }
    dirty_paint = true;
  }

  return dirty_paint;
}

bool EditorSession::HandleScrollInput(const ScrollInputEvent& event) {
  if (event.phase == ScrollPhase::Cancel) {
    return true;
  }
  CancelCameraAnimation();
  const Viewport base = pending_viewport.value_or(config.viewport);
  const Point viewport_pos = has_viewport_geometry ? root_window_to_local.Apply(event.position) : event.position;
  const bool zoom_modifier = event.modifiers.control || event.modifiers.meta;
  const bool should_zoom =
      (config.interaction.navigation_mode == NavigationMode::CanvasZoomWheel && !event.modifiers.shift) ||
      (config.interaction.navigation_mode == NavigationMode::TrackpadPanAndPinch && zoom_modifier);

  if (should_zoom) {
    const float wheel_delta = -event.delta_y;
    if (std::abs(wheel_delta) > 1e-4F) {
      const float factor = std::exp(wheel_delta * config.interaction.wheel_zoom_sensitivity);
      const float next_zoom =
          std::clamp(base.zoom * factor, config.constraints.min_zoom, config.constraints.max_zoom);
      const Viewport zoomed = base.ZoomedAround(viewport_pos, next_zoom);
      const Viewport clamped = config.constraints.Clamp(zoomed, viewport_size);
      pending_viewport = clamped;
      EmitViewport(clamped, ViewportChangeSource::WheelZoom, DragPhase::Committed);
    }
    return true;
  }

  if (std::abs(event.delta_x) <= 1e-4F && std::abs(event.delta_y) <= 1e-4F) {
    return true;
  }

  Viewport panned = base;
  panned.offset.x -= event.delta_x;
  panned.offset.y -= event.delta_y;
  const Viewport clamped = config.constraints.Clamp(panned, viewport_size);
  pending_viewport = clamped;
  EmitViewport(clamped, ViewportChangeSource::WheelPan, DragPhase::Changed);
  return true;
}

void EditorSession::HandleTransformInput(const TransformEvent& event, DragPhase phase) {
  CancelCameraAnimation();
  const ViewportChangeSource source = event.device_kind == PointerDeviceKind::Trackpad
                                          ? ViewportChangeSource::TrackpadTransform
                                          : ViewportChangeSource::TouchTransform;
  if (phase == DragPhase::Started) {
    pending_viewport = config.viewport;
    EmitViewport(config.viewport, source, phase);
    return;
  }
  if (phase == DragPhase::Committed || phase == DragPhase::Canceled) {
    const Viewport final_vp =
        phase == DragPhase::Committed ? pending_viewport.value_or(config.viewport) : config.viewport;
    pending_viewport.reset();
    EmitViewport(final_vp, source, phase);
    return;
  }

  Viewport next = pending_viewport.value_or(config.viewport);
  next.offset.x += event.pan.x;
  next.offset.y += event.pan.y;
  if (std::isfinite(event.scale) && event.scale > 0.0F && std::abs(event.scale - 1.0F) > 1e-5F) {
    const float target_zoom =
        std::clamp(next.zoom * event.scale, config.constraints.min_zoom, config.constraints.max_zoom);
    next = next.ZoomedAround(event.centroid, target_zoom);
  }
  const Viewport clamped = config.constraints.Clamp(next, viewport_size);
  pending_viewport = clamped;
  EmitViewport(clamped, source, DragPhase::Changed);
}

void EditorSession::HandleContextMenuInput(Point window_pos) {
  const Point viewport_pos = has_viewport_geometry ? root_window_to_local.Apply(window_pos) : window_pos;
  const HitResult hit = HitTestViewport(viewport_pos, window_pos, PointerDeviceKind::Mouse);
  EmitContextMenu(hit);
}

bool EditorSession::HandleKeyEvent(const KeyEvent& event) {
  if (!config.interaction.allow_keyboard_shortcuts) {
    return false;
  }
  if (event.key == Key::Space) {
    space_pressed = (event.type == KeyEventType::Down);
    return true;
  }
  if (event.type != KeyEventType::Down) {
    return false;
  }

  if (event.key == Key::Escape) {
    if (pan.active || marquee.active || node_drag.active || node_resize.active || wire.active ||
        camera_animation.active) {
      CancelActiveInteractions();
      return true;
    }
    if (!config.selection.Empty()) {
      EmitSelection(GraphSelection{}, SelectionMode::Replace);
      return true;
    }
    return false;
  }

  if (event.key == Key::Delete || event.key == Key::Backspace) {
    if (!config.selection.Empty()) {
      EmitDeleteRequested();
      return true;
    }
    return false;
  }

  if ((event.modifiers.control || event.modifiers.meta) && event.key == Key::A) {
    GraphSelection all_selected;
    for (const NodeSpec& node : config.graph.nodes) {
      if (node.selectable) {
        all_selected.nodes.push_back(node.id);
      }
    }
    EmitSelection(std::move(all_selected), SelectionMode::Replace);
    return true;
  }

  if (event.modifiers.control || event.modifiers.meta) {
    const Point center{viewport_size.width * 0.5F, viewport_size.height * 0.5F};
    if (event.key == Key::Equal || event.key == Key::NumpadAdd) {
      const float next_zoom =
          std::clamp(config.viewport.zoom * 1.15F, config.constraints.min_zoom, config.constraints.max_zoom);
      EmitViewport(config.constraints.Clamp(config.viewport.ZoomedAround(center, next_zoom), viewport_size),
                   ViewportChangeSource::Keyboard, DragPhase::Committed);
      return true;
    }
    if (event.key == Key::Minus || event.key == Key::NumpadSubtract) {
      const float next_zoom =
          std::clamp(config.viewport.zoom / 1.15F, config.constraints.min_zoom, config.constraints.max_zoom);
      EmitViewport(config.constraints.Clamp(config.viewport.ZoomedAround(center, next_zoom), viewport_size),
                   ViewportChangeSource::Keyboard, DragPhase::Committed);
      return true;
    }
    if (event.key == Key::Digit0 || event.key == Key::Numpad0) {
      EmitViewport(config.constraints.Clamp(config.viewport.ZoomedAround(center, 1.0F), viewport_size),
                   ViewportChangeSource::Keyboard, DragPhase::Committed);
      return true;
    }
  }

  Point dir{};
  if (event.key == Key::ArrowLeft) {
    dir.x = -1.0F;
  } else if (event.key == Key::ArrowRight) {
    dir.x = 1.0F;
  } else if (event.key == Key::ArrowUp) {
    dir.y = -1.0F;
  } else if (event.key == Key::ArrowDown) {
    dir.y = 1.0F;
  }
  if (dir.x != 0.0F || dir.y != 0.0F) {
    const float base_step = config.grid.snap_to_grid ? config.grid.snap_step : 10.0F;
    const float step = event.modifiers.shift ? base_step * 4.0F : base_step;
    if (!config.selection.nodes.empty()) {
      std::vector<NodePositionProposal> proposals;
      const Point delta{dir.x * step, dir.y * step};
      for (const std::string& id : config.selection.nodes) {
        const NodeSpec* node = config.graph.FindNode(id);
        if (node != nullptr && node->draggable) {
          Point proposed{node->position.x + delta.x, node->position.y + delta.y};
          if (config.grid.snap_to_grid) {
            proposed = SnapPointToGrid(proposed, config.grid.snap_step);
          }
          proposals.push_back({id, proposed});
        }
      }
      if (!proposals.empty()) {
        EmitNodesMove(DragPhase::Committed, std::move(proposals), delta);
        return true;
      }
    } else {
      Viewport panned = config.viewport;
      panned.offset.x -= dir.x * step * 2.0F;
      panned.offset.y -= dir.y * step * 2.0F;
      EmitViewport(config.constraints.Clamp(panned, viewport_size), ViewportChangeSource::Keyboard,
                   DragPhase::Committed);
      return true;
    }
  }

  return false;
}

void EditorSession::CancelActiveInteractions() {
  CancelCameraAnimation();
  if (node_drag.active) {
    if (node_drag.started) {
      std::vector<NodePositionProposal> restore;
      restore.reserve(node_drag.initial_positions.size());
      for (const auto& [id, pos] : node_drag.initial_positions) {
        restore.push_back({id, pos});
      }
      EmitNodesMove(DragPhase::Canceled, std::move(restore), {});
    }
    node_drag = NodeDragGestureState{};
    RequestRecompose();
  }
  if (node_resize.active) {
    if (node_resize.started) {
      EmitNodeResize(DragPhase::Canceled, node_resize.node_id, node_resize.initial_bounds);
    }
    node_resize = NodeResizeGestureState{};
    RequestRecompose();
  }
  if (wire.active) {
    if (wire.started) {
      EmitConnectionPreview(DragPhase::Canceled);
    }
    wire = WireGestureState{};
    InvalidateCanvas(NodeExtension::PaintInvalidation::Foreground);
  }
  if (marquee.active) {
    marquee = MarqueeGestureState{};
    InvalidateCanvas(NodeExtension::PaintInvalidation::Foreground);
  }
  if (pan.active) {
    pan = PanGestureState{};
  }
  if (minimap_drag.active) {
    minimap_drag = MinimapDragState{};
  }
}

} // namespace huxerui::nodeeditor::detail
