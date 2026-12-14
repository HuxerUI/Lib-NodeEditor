#include <huxerui/nodeeditor/editor.h>

#include "internal_session.h"

#include <huxerui/environment.h>
#include <huxerui/gesture.h>
#include <huxerui/layout.h>
#include <huxerui/modifier.h>
#include <huxerui/paint.h>
#include <huxerui/semantics.h>
#include <huxerui/theme.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <unordered_set>

namespace huxerui::nodeeditor {

namespace detail {

namespace {

constexpr float kDragSlop = 4.0F;
constexpr float kResizeGripSize = 14.0F;

bool IsFinite(float v) noexcept {
  return std::isfinite(v);
}

} // namespace

void ValidateViewportValue(const Viewport& viewport) {
  if (!IsFinite(viewport.offset.x) || !IsFinite(viewport.offset.y) || !IsFinite(viewport.zoom) ||
      viewport.zoom <= 0.0F) {
    throw std::invalid_argument("HuxerUI NodeEditor Viewport must have finite offset and positive finite zoom");
  }
}

void ValidateGraphSnapshot(const GraphSnapshot& graph) {
  std::unordered_set<std::string_view> node_ids;
  node_ids.reserve(graph.nodes.size());
  for (const NodeSpec& node : graph.nodes) {
    if (node.id.empty()) {
      throw std::invalid_argument("HuxerUI NodeEditor NodeSpec::id must not be empty");
    }
    if (!node_ids.insert(node.id).second) {
      throw std::invalid_argument("HuxerUI NodeEditor NodeSpec::id must be unique");
    }
    if (!IsFinite(node.position.x) || !IsFinite(node.position.y)) {
      throw std::invalid_argument("HuxerUI NodeEditor NodeSpec::position must be finite");
    }
    if (!IsFinite(node.estimated_size.width) || !IsFinite(node.estimated_size.height) ||
        node.estimated_size.width <= 0.0F || node.estimated_size.height <= 0.0F) {
      throw std::invalid_argument("HuxerUI NodeEditor NodeSpec::estimated_size must be positive and finite");
    }
    if (node.size.has_value() &&
        (!IsFinite(node.size->width) || !IsFinite(node.size->height) || node.size->width <= 0.0F ||
         node.size->height <= 0.0F)) {
      throw std::invalid_argument("HuxerUI NodeEditor NodeSpec::size must be positive and finite");
    }
    std::unordered_set<std::string_view> port_ids;
    port_ids.reserve(node.ports.size());
    for (const PortSpec& port : node.ports) {
      if (port.id.empty()) {
        throw std::invalid_argument("HuxerUI NodeEditor PortSpec::id must not be empty");
      }
      if (!port_ids.insert(port.id).second) {
        throw std::invalid_argument("HuxerUI NodeEditor PortSpec::id must be unique within a node");
      }
    }
  }

  std::unordered_set<std::string_view> edge_ids;
  edge_ids.reserve(graph.edges.size());
  for (const EdgeSpec& edge : graph.edges) {
    if (edge.id.empty()) {
      throw std::invalid_argument("HuxerUI NodeEditor EdgeSpec::id must not be empty");
    }
    if (!edge_ids.insert(edge.id).second) {
      throw std::invalid_argument("HuxerUI NodeEditor EdgeSpec::id must be unique");
    }
  }
}

void ValidateConstraintsValue(const ViewportConstraints& constraints) {
  if (!IsFinite(constraints.min_zoom) || !IsFinite(constraints.max_zoom) || constraints.min_zoom <= 0.0F ||
      constraints.max_zoom < constraints.min_zoom) {
    throw std::invalid_argument("HuxerUI NodeEditor ViewportConstraints zoom bounds are invalid");
  }
}

void ValidateGridValue(const GridOptions& grid) {
  if (!IsFinite(grid.spacing) || grid.spacing <= 0.0F || !IsFinite(grid.snap_step) || grid.snap_step <= 0.0F) {
    throw std::invalid_argument("HuxerUI NodeEditor GridOptions spacing and snap_step must be positive and finite");
  }
}

void ValidateMinimapValue(const MinimapOptions& minimap) {
  if (!IsFinite(minimap.size.width) || !IsFinite(minimap.size.height) || minimap.size.width <= 0.0F ||
      minimap.size.height <= 0.0F) {
    throw std::invalid_argument("HuxerUI NodeEditor MinimapOptions::size must be positive and finite");
  }
}

void ValidateInteractionValue(const InteractionOptions& interaction) {
  if (!IsFinite(interaction.port_snap_radius_screen) || interaction.port_snap_radius_screen < 0.0F ||
      !IsFinite(interaction.edge_hit_tolerance_screen) || interaction.edge_hit_tolerance_screen < 0.0F ||
      !IsFinite(interaction.wheel_zoom_sensitivity) || interaction.wheel_zoom_sensitivity < 0.0F ||
      !IsFinite(interaction.cull_mount_margin) || interaction.cull_mount_margin < 0.0F ||
      !IsFinite(interaction.cull_unmount_margin) || interaction.cull_unmount_margin < interaction.cull_mount_margin) {
    throw std::invalid_argument("HuxerUI NodeEditor InteractionOptions values are invalid");
  }
}

namespace {

SelectionMode ResolveSelectionMode(const KeyModifiers& modifiers) noexcept {
  if (modifiers.shift) {
    return SelectionMode::Add;
  }
  if (modifiers.control || modifiers.meta) {
    return SelectionMode::Toggle;
  }
  return SelectionMode::Replace;
}

GraphSelection CombineSelection(const GraphSelection& current, const GraphSelection& delta, SelectionMode mode) {
  GraphSelection result;
  auto add_unique = [](std::vector<std::string>& list, const std::string& id) {
    if (std::find(list.begin(), list.end(), id) == list.end()) {
      list.push_back(id);
    }
  };
  auto remove_id = [](std::vector<std::string>& list, const std::string& id) {
    list.erase(std::remove(list.begin(), list.end(), id), list.end());
  };

  if (mode == SelectionMode::Replace) {
    for (const std::string& id : delta.nodes) {
      add_unique(result.nodes, id);
    }
    for (const std::string& id : delta.edges) {
      add_unique(result.edges, id);
    }
    return result;
  }

  result = current;
  if (mode == SelectionMode::Add) {
    for (const std::string& id : delta.nodes) {
      add_unique(result.nodes, id);
    }
    for (const std::string& id : delta.edges) {
      add_unique(result.edges, id);
    }
  } else if (mode == SelectionMode::Remove) {
    for (const std::string& id : delta.nodes) {
      remove_id(result.nodes, id);
    }
    for (const std::string& id : delta.edges) {
      remove_id(result.edges, id);
    }
  } else if (mode == SelectionMode::Toggle) {
    for (const std::string& id : delta.nodes) {
      if (result.ContainsNode(id)) {
        remove_id(result.nodes, id);
      } else {
        add_unique(result.nodes, id);
      }
    }
    for (const std::string& id : delta.edges) {
      if (result.ContainsEdge(id)) {
        remove_id(result.edges, id);
      } else {
        add_unique(result.edges, id);
      }
    }
  }
  return result;
}

Rect NormalizedRect(Point a, Point b) noexcept {
  const float x = std::min(a.x, b.x);
  const float y = std::min(a.y, b.y);
  return {x, y, std::abs(b.x - a.x), std::abs(b.y - a.y)};
}

Rect ComputeMinimapRect(Size viewport_size, const MinimapOptions& minimap) noexcept {
  switch (minimap.placement) {
    case MinimapPlacement::TopLeft:
      return {minimap.margin.left, minimap.margin.top, minimap.size.width, minimap.size.height};
    case MinimapPlacement::TopRight:
      return {viewport_size.width - minimap.size.width - minimap.margin.right, minimap.margin.top,
              minimap.size.width, minimap.size.height};
    case MinimapPlacement::BottomLeft:
      return {minimap.margin.left, viewport_size.height - minimap.size.height - minimap.margin.bottom,
              minimap.size.width, minimap.size.height};
    case MinimapPlacement::BottomRight:
      return {viewport_size.width - minimap.size.width - minimap.margin.right,
              viewport_size.height - minimap.size.height - minimap.margin.bottom, minimap.size.width,
              minimap.size.height};
  }
  return {};
}

struct NodeLayoutMeta {
  using Value = NodeLayoutMeta;
  Point position{};
  std::optional<Size> explicit_size;
};

struct MinimapLayoutMeta {
  using Value = MinimapLayoutMeta;
  MinimapPlacement placement = MinimapPlacement::BottomRight;
  Size size{180.0F, 120.0F};
  EdgeInsets margin = EdgeInsets::All(16.0F);
};

class WorldNodesLayout final : public Layout<WorldNodesLayout> {
public:
  using Layout::Layout;

  static LayoutResult Measure(LayoutContext& context, ViewNode& node, Constraints constraints) {
    LayoutResult result;
    const Size resolved_size{
        constraints.HasBoundedWidth() ? constraints.max_width : constraints.min_width,
        constraints.HasBoundedHeight() ? constraints.max_height : constraints.min_height,
    };
    for (ViewNode& child : node.Children()) {
      const auto* meta = child.LayoutValue<NodeLayoutMeta>();
      Constraints child_constraints;
      if (meta != nullptr && meta->explicit_size.has_value()) {
        child_constraints = {
            meta->explicit_size->width,
            meta->explicit_size->width,
            meta->explicit_size->height,
            meta->explicit_size->height,
        };
      }
      context.Measure(child, child_constraints);
      const Point origin = meta != nullptr ? meta->position : Point{};
      result.Place(child, origin);
    }
    return result.SetSize(constraints.Constrain(resolved_size));
  }
};

class EditorRootLayout final : public Layout<EditorRootLayout> {
public:
  using Layout::Layout;

  static LayoutResult Measure(LayoutContext& context, ViewNode& node, Constraints constraints) {
    LayoutResult result;
    const Size resolved_size{
        constraints.HasBoundedWidth() ? constraints.max_width : std::max(constraints.min_width, 320.0F),
        constraints.HasBoundedHeight() ? constraints.max_height : std::max(constraints.min_height, 240.0F),
    };
    const Size final_size = constraints.Constrain(resolved_size);
    const Constraints full_tight{final_size.width, final_size.width, final_size.height, final_size.height};

    for (ViewNode& child : node.Children()) {
      if (const auto* minimap = child.LayoutValue<MinimapLayoutMeta>()) {
        const Constraints mm_constraints{
            minimap->size.width,
            minimap->size.width,
            minimap->size.height,
            minimap->size.height,
        };
        const Size mm_size = context.Measure(child, mm_constraints);
        Point pos{};
        switch (minimap->placement) {
          case MinimapPlacement::TopLeft:
            pos = {minimap->margin.left, minimap->margin.top};
            break;
          case MinimapPlacement::TopRight:
            pos = {final_size.width - mm_size.width - minimap->margin.right, minimap->margin.top};
            break;
          case MinimapPlacement::BottomLeft:
            pos = {minimap->margin.left, final_size.height - mm_size.height - minimap->margin.bottom};
            break;
          case MinimapPlacement::BottomRight:
            pos = {final_size.width - mm_size.width - minimap->margin.right,
                   final_size.height - mm_size.height - minimap->margin.bottom};
            break;
        }
        result.Place(child, pos);
      } else {
        context.Measure(child, full_tight);
        result.Place(child, {0.0F, 0.0F});
      }
    }
    return result.SetSize(final_size);
  }
};

struct WorldTransformModifier {
  class Extension;
  Viewport viewport;

  bool operator==(const WorldTransformModifier&) const = default;
};

class WorldTransformModifier::Extension final : public NodeExtension {
public:
  Extension(ViewNode&, const WorldTransformModifier& spec) : viewport_(spec.viewport) {}

  void Update(ViewNode&, const WorldTransformModifier& spec) {
    viewport_ = spec.viewport;
  }

  FrameResult OnFrame(ViewNode&, const FrameInfo&) override {
    return FrameResult{.presentation_transform = viewport_.ToTransform2D()};
  }

private:
  Viewport viewport_;
};

struct DragHandleModifier {
  class Extension;
  std::shared_ptr<EditorSession> session;
  std::string node_id;

  bool operator==(const DragHandleModifier& other) const noexcept {
    return session == other.session && node_id == other.node_id;
  }
};

class DragHandleModifier::Extension final : public NodeExtension {
public:
  Extension(ViewNode&, const DragHandleModifier& spec) : session_(spec.session), node_id_(spec.node_id) {}

  void Update(ViewNode&, const DragHandleModifier& spec) {
    session_ = spec.session;
    node_id_ = spec.node_id;
  }

  PaintInvalidation PrepareGeometry(ViewNode& node, TextMeasurer&) override {
    if (!session_ || !session_->has_viewport_geometry) {
      return PaintInvalidation::None;
    }
    const NodeSpec* spec = session_->config.graph.FindNode(node_id_);
    if (spec == nullptr) {
      return PaintInvalidation::None;
    }
    const Rect local = node.Bounds();
    const Point top_left_win = node.LocalToWindow({local.x, local.y});
    const Point bottom_right_win = node.LocalToWindow({local.x + local.width, local.y + local.height});
    const Point tl_world = session_->config.viewport.ViewportToWorld(session_->root_window_to_local.Apply(top_left_win));
    const Point br_world =
        session_->config.viewport.ViewportToWorld(session_->root_window_to_local.Apply(bottom_right_win));
    const Rect node_local_rect{
        tl_world.x - spec->position.x,
        tl_world.y - spec->position.y,
        std::max(0.0F, br_world.x - tl_world.x),
        std::max(0.0F, br_world.y - tl_world.y),
    };
    auto& handles = session_->node_drag_handles[node_id_];
    if (std::find(handles.begin(), handles.end(), node_local_rect) == handles.end()) {
      handles.push_back(node_local_rect);
    }
    return PaintInvalidation::None;
  }

private:
  std::shared_ptr<EditorSession> session_;
  std::string node_id_;
};

struct PortAnchorModifier {
  class Extension;
  std::shared_ptr<EditorSession> session;
  PortRef port_ref;
  bool paint_default_dot = true;
  std::optional<Color> port_color;

  bool operator==(const PortAnchorModifier& other) const noexcept {
    return session == other.session && port_ref == other.port_ref && paint_default_dot == other.paint_default_dot &&
           port_color == other.port_color;
  }
};

class PortAnchorModifier::Extension final : public NodeExtension {
public:
  Extension(ViewNode&, const PortAnchorModifier& spec) {
    UpdateSpec(spec);
  }

  void Update(ViewNode&, const PortAnchorModifier& spec) {
    UpdateSpec(spec);
    InvalidatePaint(PaintInvalidation::Both);
  }

  PaintInvalidation PrepareGeometry(ViewNode& node, TextMeasurer&) override {
    if (!session_) {
      return PaintInvalidation::None;
    }
    const Rect bounds = node.Bounds();
    const Point center_win = node.LocalToWindow({bounds.x + bounds.width * 0.5F, bounds.y + bounds.height * 0.5F});
    session_->pending_port_window_centers[port_ref_] = center_win;
    session_->ResolvePendingPorts();
    return PaintInvalidation::None;
  }

  bool HitTest(ViewNode& node, Point local) const override {
    const Rect bounds = node.Bounds();
    const float expand = 4.0F;
    return Rect{bounds.x - expand, bounds.y - expand, bounds.width + expand * 2.0F, bounds.height + expand * 2.0F}
        .Contains(local);
  }

  bool HoverHitTest(ViewNode& node, Point local) const override {
    return HitTest(node, local);
  }

  void OnHover(ViewNode& node, const HoverEvent& event) override {
    if (!session_) {
      return;
    }
    if (event.type == HoverEventType::Leave) {
      if (session_->hovered_port == port_ref_) {
        session_->hovered_port.reset();
        InvalidatePaint(PaintInvalidation::Both);
      }
      return;
    }
    if (session_->hovered_port != port_ref_) {
      session_->hovered_port = port_ref_;
      InvalidatePaint(PaintInvalidation::Both);
    }
    const Point viewport_pos = session_->root_window_to_local.Apply(event.window_position);
    const HitResult hit{
        .kind = HitTargetKind::Port,
        .node_id = port_ref_.node_id,
        .port_id = port_ref_.port_id,
        .world_position = session_->config.viewport.ViewportToWorld(viewport_pos),
        .viewport_position = viewport_pos,
        .window_position = event.window_position,
    };
    session_->EmitHoverIfChanged(hit);
  }

  PointerResult OnPointer(ViewNode& node, const PointerEvent& event) override {
    if (!session_) {
      return PointerResult::Ignored;
    }
    const PortSpec* port_spec = session_->config.graph.FindPort(port_ref_);
    if (port_spec == nullptr || !port_spec->connectable) {
      return PointerResult::Ignored;
    }

    const Point window_pos = node.LocalToWindow(event.position);
    const Point viewport_pos =
        session_->has_viewport_geometry ? session_->root_window_to_local.Apply(window_pos) : window_pos;
    const Point world_pos = session_->config.viewport.ViewportToWorld(viewport_pos);

    if (event.type == PointerEventType::Down) {
      if (event.changed_button != PointerButton::Primary) {
        return PointerResult::Ignored;
      }
      session_->CancelCameraAnimation();
      const HitResult hit{
          .kind = HitTargetKind::Port,
          .node_id = port_ref_.node_id,
          .port_id = port_ref_.port_id,
          .world_position = world_pos,
          .viewport_position = viewport_pos,
          .window_position = window_pos,
      };
      if (session_->CheckDoubleClick(hit)) {
        session_->EmitDoubleClick(hit);
        return PointerResult::Handled;
      }

      PortRef wire_origin = port_ref_;
      std::optional<std::string> reconnect_edge_id;
      if (session_->config.interaction.allow_edge_reconnect) {
        for (const EdgeSpec& edge : session_->config.graph.edges) {
          if (!session_->config.selection.ContainsEdge(edge.id)) {
            continue;
          }
          if (edge.target == port_ref_) {
            wire_origin = edge.source;
            reconnect_edge_id = edge.id;
            break;
          }
          if (edge.source == port_ref_) {
            wire_origin = edge.target;
            reconnect_edge_id = edge.id;
            break;
          }
        }
      }

      session_->wire = WireGestureState{
          .active = true,
          .pointer_id = event.pointer_id,
          .origin = std::move(wire_origin),
          .cursor_world = world_pos,
          .reconnecting_edge_id = std::move(reconnect_edge_id),
          .started = true,
      };
      session_->EmitConnectionPreview(DragPhase::Started);
      session_->InvalidateCanvas(PaintInvalidation::Both);
      return PointerResult::Capture;
    }

    if (!session_->wire.active || session_->wire.pointer_id != event.pointer_id) {
      return PointerResult::Ignored;
    }

    if (event.type == PointerEventType::Move) {
      session_->last_click = ClickRecord{};
      session_->wire.cursor_world = world_pos;
      session_->wire.snapped_target = session_->FindSnapTargetPort(world_pos, event.device_kind);
      session_->wire.target_valid = false;
      if (session_->wire.snapped_target.has_value()) {
        ConnectionProposal candidate;
        session_->wire.target_valid = session_->ValidateConnection(
            session_->wire.origin, *session_->wire.snapped_target, session_->wire.reconnecting_edge_id, candidate);
      }
      session_->EmitConnectionPreview(DragPhase::Changed);
      session_->InvalidateCanvas(PaintInvalidation::Foreground);
      return PointerResult::Capture;
    }

    if (event.type == PointerEventType::Up) {
      session_->wire.cursor_world = world_pos;
      const auto snapped = session_->FindSnapTargetPort(world_pos, event.device_kind);
      session_->wire.snapped_target = snapped;
      ConnectionProposal proposal;
      const bool valid = snapped.has_value() &&
                         session_->ValidateConnection(session_->wire.origin, *snapped,
                                                      session_->wire.reconnecting_edge_id, proposal);
      session_->wire.target_valid = valid;
      if (valid) {
        session_->EmitConnectionPreview(DragPhase::Committed);
        session_->EmitConnection(proposal);
      } else {
        session_->EmitConnectionPreview(DragPhase::Committed);
        session_->EmitConnectionDropped();
      }
      session_->wire = WireGestureState{};
      session_->InvalidateCanvas(PaintInvalidation::Foreground);
      return PointerResult::Handled;
    }

    if (event.type == PointerEventType::Cancel) {
      session_->EmitConnectionPreview(DragPhase::Canceled);
      session_->wire = WireGestureState{};
      session_->InvalidateCanvas(PaintInvalidation::Foreground);
      return PointerResult::Handled;
    }

    return PointerResult::Ignored;
  }

  void PaintBehindContent(const ViewNode& node, PaintContext& paint) const override {
    if (!paint_default_dot_ || !session_) {
      return;
    }
    const NodeEditorStyle& style = session_->resolved_style;
    const Rect bounds = node.Bounds();
    const Point center{bounds.x + bounds.width * 0.5F, bounds.y + bounds.height * 0.5F};
    const bool hovered = session_->hovered_port == port_ref_;
    const bool connected = session_->IsPortConnected(port_ref_);
    const bool snapped = session_->wire.active && session_->wire.snapped_target == port_ref_;

    float radius = style.port_radius;
    if (hovered || snapped) {
      radius += 1.5F;
    }

    Color fill = style.port_fill;
    if (snapped) {
      fill = session_->wire.target_valid ? style.edge_preview_valid_color : style.edge_preview_invalid_color;
    } else if (hovered) {
      fill = port_color_.value_or(style.port_hover_fill);
    } else if (connected) {
      fill = port_color_.value_or(style.port_connected_fill);
    }

    const Color border = port_color_.value_or(style.port_border);
    paint.DrawCircle(center, radius + style.port_border_width * 0.5F, border);
    paint.DrawCircle(center, std::max(1.0F, radius - style.port_border_width * 0.5F), fill);
  }

private:
  void UpdateSpec(const PortAnchorModifier& spec) {
    session_ = spec.session;
    port_ref_ = spec.port_ref;
    paint_default_dot_ = spec.paint_default_dot;
    port_color_ = spec.port_color;
  }

  std::shared_ptr<EditorSession> session_;
  PortRef port_ref_;
  bool paint_default_dot_ = true;
  std::optional<Color> port_color_;
};

struct NodeItemModifier {
  class Extension;
  std::shared_ptr<EditorSession> session;
  std::string node_id;
  bool draggable = true;
  bool selectable = true;
  bool resizable = false;

  bool operator==(const NodeItemModifier& other) const noexcept {
    return session == other.session && node_id == other.node_id && draggable == other.draggable &&
           selectable == other.selectable && resizable == other.resizable;
  }
};

class NodeItemModifier::Extension final : public NodeExtension {
public:
  Extension(ViewNode&, const NodeItemModifier& spec) {
    UpdateSpec(spec);
  }

  void Update(ViewNode&, const NodeItemModifier& spec) {
    UpdateSpec(spec);
    InvalidatePaint(PaintInvalidation::Foreground);
  }

  PaintInvalidation PrepareGeometry(ViewNode& node, TextMeasurer&) override {
    if (!session_) {
      return PaintInvalidation::None;
    }
    const Rect bounds = node.Bounds();
    const Size measured{bounds.width, bounds.height};
    const auto it = session_->measured_node_sizes.find(node_id_);
    if (it == session_->measured_node_sizes.end() || std::abs(it->second.width - measured.width) > 0.25F ||
        std::abs(it->second.height - measured.height) > 0.25F) {
      session_->measured_node_sizes[node_id_] = measured;
      session_->InvalidateCanvas(PaintInvalidation::Content);
    }
    return PaintInvalidation::None;
  }

  bool HitTest(ViewNode& node, Point local) const override {
    return node.Bounds().Contains(local);
  }

  bool HoverHitTest(ViewNode& node, Point local) const override {
    return node.Bounds().Contains(local);
  }

  void OnHover(ViewNode& node, const HoverEvent& event) override {
    if (!session_) {
      return;
    }
    if (event.type == HoverEventType::Leave) {
      if (session_->hovered_node_id == node_id_) {
        session_->hovered_node_id.clear();
        session_->RequestRecompose();
      }
      return;
    }
    if (session_->hovered_node_id != node_id_) {
      session_->hovered_node_id = node_id_;
      session_->RequestRecompose();
    }
    const Point viewport_pos = session_->root_window_to_local.Apply(event.window_position);
    const HitResult hit{
        .kind = HitTargetKind::Node,
        .node_id = node_id_,
        .world_position = session_->config.viewport.ViewportToWorld(viewport_pos),
        .viewport_position = viewport_pos,
        .window_position = event.window_position,
    };
    session_->EmitHoverIfChanged(hit);
  }

  PointerResult OnPointer(ViewNode& node, const PointerEvent& event) override {
    if (!session_) {
      return PointerResult::Ignored;
    }
    const NodeSpec* spec = session_->config.graph.FindNode(node_id_);
    if (spec == nullptr) {
      return PointerResult::Ignored;
    }

    const Point window_pos = node.LocalToWindow(event.position);
    const Point viewport_pos =
        session_->has_viewport_geometry ? session_->root_window_to_local.Apply(window_pos) : window_pos;
    const Point world_pos = session_->config.viewport.ViewportToWorld(viewport_pos);

    if (event.type == PointerEventType::Down) {
      if (event.changed_button != PointerButton::Primary) {
        return PointerResult::Ignored;
      }
      session_->CancelCameraAnimation();

      const HitResult hit{
          .kind = HitTargetKind::Node,
          .node_id = node_id_,
          .world_position = world_pos,
          .viewport_position = viewport_pos,
          .window_position = window_pos,
      };
      if (session_->CheckDoubleClick(hit)) {
        session_->EmitDoubleClick(hit);
        return PointerResult::Handled;
      }

      const Rect bounds = node.Bounds();
      if (resizable_) {
        const float grip_world =
            std::max(kResizeGripSize, kResizeGripSize / std::max(session_->config.viewport.zoom, 0.25F));
        const Rect grip_rect{
            std::max(0.0F, bounds.width - grip_world),
            std::max(0.0F, bounds.height - grip_world),
            grip_world,
            grip_world,
        };
        if (grip_rect.Contains(event.position)) {
          session_->node_resize = NodeResizeGestureState{
              .active = true,
              .pointer_id = event.pointer_id,
              .node_id = node_id_,
              .start_window = window_pos,
              .initial_bounds = session_->ResolveNodeBounds(*spec),
              .started = false,
          };
          return PointerResult::Capture;
        }
      }

      const SelectionMode mode = ResolveSelectionMode(event.modifiers);
      const bool already_selected = session_->config.selection.ContainsNode(node_id_);
      if (selectable_) {
        if (!already_selected || mode != SelectionMode::Replace) {
          GraphSelection delta;
          delta.nodes.push_back(node_id_);
          session_->EmitSelection(CombineSelection(session_->config.selection, delta, mode), mode);
        }
      }

      if (!draggable_) {
        return PointerResult::Observe;
      }

      if (const auto handle_it = session_->node_drag_handles.find(node_id_);
          handle_it != session_->node_drag_handles.end() && !handle_it->second.empty()) {
        const bool in_handle = std::any_of(handle_it->second.begin(), handle_it->second.end(),
                                           [&event](const Rect& rect) { return rect.Contains(event.position); });
        if (!in_handle) {
          return PointerResult::Observe;
        }
      }

      NodeDragGestureState drag;
      drag.active = true;
      drag.pointer_id = event.pointer_id;
      drag.anchor_node_id = node_id_;
      drag.start_window = window_pos;

      if (already_selected && session_->config.selection.nodes.size() > 1) {
        for (const std::string& selected_id : session_->config.selection.nodes) {
          if (const NodeSpec* peer = session_->config.graph.FindNode(selected_id); peer != nullptr && peer->draggable) {
            drag.initial_positions.emplace_back(peer->id, peer->position);
          }
        }
      }
      if (drag.initial_positions.empty()) {
        drag.initial_positions.emplace_back(spec->id, spec->position);
      }
      session_->node_drag = std::move(drag);
      return PointerResult::Observe;
    }

    if (session_->node_resize.active && session_->node_resize.pointer_id == event.pointer_id) {
      const float zoom = std::max(session_->config.viewport.zoom, 0.001F);
      const float dx_screen = window_pos.x - session_->node_resize.start_window.x;
      const float dy_screen = window_pos.y - session_->node_resize.start_window.y;

      if (event.type == PointerEventType::Move) {
        if (!session_->node_resize.started && std::hypot(dx_screen, dy_screen) >= kDragSlop) {
          session_->node_resize.started = true;
          session_->EmitNodeResize(DragPhase::Started, node_id_, session_->node_resize.initial_bounds);
        }
        if (session_->node_resize.started) {
          const Rect proposed = ComputeResizedBounds(*spec, dx_screen / zoom, dy_screen / zoom);
          session_->EmitNodeResize(DragPhase::Changed, node_id_, proposed);
        }
        return PointerResult::Capture;
      }
      if (event.type == PointerEventType::Up) {
        if (session_->node_resize.started) {
          const Rect proposed = ComputeResizedBounds(*spec, dx_screen / zoom, dy_screen / zoom);
          session_->EmitNodeResize(DragPhase::Committed, node_id_, proposed);
        }
        session_->node_resize = NodeResizeGestureState{};
        return PointerResult::Handled;
      }
      if (event.type == PointerEventType::Cancel) {
        if (session_->node_resize.started) {
          session_->EmitNodeResize(DragPhase::Canceled, node_id_, session_->node_resize.initial_bounds);
        }
        session_->node_resize = NodeResizeGestureState{};
        return PointerResult::Handled;
      }
    }

    if (session_->node_drag.active && session_->node_drag.pointer_id == event.pointer_id) {
      const float zoom = std::max(session_->config.viewport.zoom, 0.001F);
      const float dx_screen = window_pos.x - session_->node_drag.start_window.x;
      const float dy_screen = window_pos.y - session_->node_drag.start_window.y;
      const Point world_delta{dx_screen / zoom, dy_screen / zoom};

      auto build_proposals = [&]() {
        std::vector<NodePositionProposal> proposals;
        proposals.reserve(session_->node_drag.initial_positions.size());
        const bool snap = session_->config.grid.snap_to_grid && !event.modifiers.alt;
        for (const auto& [id, start_pos] : session_->node_drag.initial_positions) {
          Point next{start_pos.x + world_delta.x, start_pos.y + world_delta.y};
          if (snap) {
            next = SnapPointToGrid(next, session_->config.grid.snap_step);
          }
          proposals.push_back({id, next});
        }
        return proposals;
      };

      if (event.type == PointerEventType::Move) {
        if (!session_->node_drag.started) {
          if (std::hypot(dx_screen, dy_screen) < kDragSlop) {
            return PointerResult::Observe;
          }
          session_->last_click = ClickRecord{};
          session_->node_drag.started = true;
          std::vector<NodePositionProposal> start_proposals;
          start_proposals.reserve(session_->node_drag.initial_positions.size());
          for (const auto& [id, start_pos] : session_->node_drag.initial_positions) {
            start_proposals.push_back({id, start_pos});
          }
          session_->EmitNodesMove(DragPhase::Started, std::move(start_proposals), {});
          session_->EmitNodesMove(DragPhase::Changed, build_proposals(), world_delta);
          session_->RequestRecompose();
          return PointerResult::CancelTarget;
        }
        session_->EmitNodesMove(DragPhase::Changed, build_proposals(), world_delta);
        return PointerResult::Capture;
      }

      if (event.type == PointerEventType::Up) {
        const bool was_started = session_->node_drag.started;
        if (was_started) {
          session_->EmitNodesMove(DragPhase::Committed, build_proposals(), world_delta);
        } else if (selectable_ && ResolveSelectionMode(event.modifiers) == SelectionMode::Replace &&
                   session_->config.selection.nodes.size() > 1) {
          GraphSelection single;
          single.nodes.push_back(node_id_);
          session_->EmitSelection(std::move(single), SelectionMode::Replace);
        }
        session_->node_drag = NodeDragGestureState{};
        if (was_started) {
          session_->RequestRecompose();
        }
        return was_started ? PointerResult::Handled : PointerResult::Ignored;
      }

      if (event.type == PointerEventType::Cancel) {
        if (session_->node_drag.started) {
          std::vector<NodePositionProposal> restore;
          restore.reserve(session_->node_drag.initial_positions.size());
          for (const auto& [id, start_pos] : session_->node_drag.initial_positions) {
            restore.push_back({id, start_pos});
          }
          session_->EmitNodesMove(DragPhase::Canceled, std::move(restore), {});
        }
        session_->node_drag = NodeDragGestureState{};
        session_->RequestRecompose();
        return PointerResult::Handled;
      }
    }

    return PointerResult::Ignored;
  }

  void PaintAboveContent(const ViewNode& node, PaintContext& paint) const override {
    if (!resizable_ || !session_) {
      return;
    }
    const bool show = session_->hovered_node_id == node_id_ || session_->config.selection.ContainsNode(node_id_);
    if (!show) {
      return;
    }
    const Rect b = node.Bounds();
    const Color grip = session_->resolved_style.resize_handle_color;
    const StrokeStyle stroke{.width = 1.5F, .cap = StrokeCap::Round};
    paint.DrawLine({b.width - 10.0F, b.height - 4.0F}, {b.width - 4.0F, b.height - 10.0F}, grip, stroke);
    paint.DrawLine({b.width - 6.0F, b.height - 4.0F}, {b.width - 4.0F, b.height - 6.0F}, grip, stroke);
  }

private:
  Rect ComputeResizedBounds(const NodeSpec& spec, float dx_world, float dy_world) const noexcept {
    Rect bounds = session_->node_resize.initial_bounds;
    float next_w = bounds.width + dx_world;
    float next_h = bounds.height + dy_world;
    if (session_->config.grid.snap_to_grid) {
      const Point snapped = SnapPointToGrid({next_w, next_h}, session_->config.grid.snap_step);
      next_w = snapped.x;
      next_h = snapped.y;
    }
    next_w = std::max(next_w, spec.min_size.width);
    next_h = std::max(next_h, spec.min_size.height);
    if (spec.max_size.has_value()) {
      next_w = std::min(next_w, spec.max_size->width);
      next_h = std::min(next_h, spec.max_size->height);
    }
    bounds.width = next_w;
    bounds.height = next_h;
    return bounds;
  }

  void UpdateSpec(const NodeItemModifier& spec) {
    session_ = spec.session;
    node_id_ = spec.node_id;
    draggable_ = spec.draggable;
    selectable_ = spec.selectable;
    resizable_ = spec.resizable;
  }

  std::shared_ptr<EditorSession> session_;
  std::string node_id_;
  bool draggable_ = true;
  bool selectable_ = true;
  bool resizable_ = false;
};

struct MinimapProjection {
  Rect world_bounds;
  float scale = 1.0F;
  Point origin{};

  Point WorldToMinimap(Point world) const noexcept {
    return {
        origin.x + (world.x - world_bounds.x) * scale,
        origin.y + (world.y - world_bounds.y) * scale,
    };
  }

  Point MinimapToWorld(Point mm) const noexcept {
    const float safe_scale = scale > 1e-6F ? scale : 1.0F;
    return {
        world_bounds.x + (mm.x - origin.x) / safe_scale,
        world_bounds.y + (mm.y - origin.y) / safe_scale,
    };
  }
};

MinimapProjection ComputeMinimapProjection(const EditorSession& session, Rect minimap_bounds) noexcept {
  std::vector<Rect> rects;
  rects.reserve(session.config.graph.nodes.size() + 1);
  for (const NodeSpec& node : session.config.graph.nodes) {
    rects.push_back(session.ResolveNodeBounds(node));
  }
  if (session.has_viewport_geometry) {
    rects.push_back(session.config.viewport.ViewportToWorld(
        Rect{0.0F, 0.0F, session.viewport_size.width, session.viewport_size.height}));
  }
  Rect world = ComputeUnionBounds(rects).value_or(Rect{-200.0F, -200.0F, 400.0F, 400.0F});
  const float pad = std::max(40.0F, std::max(world.width, world.height) * 0.08F);
  world = {world.x - pad, world.y - pad, world.width + pad * 2.0F, world.height + pad * 2.0F};

  const float inner_pad = 8.0F;
  const float avail_w = std::max(1.0F, minimap_bounds.width - inner_pad * 2.0F);
  const float avail_h = std::max(1.0F, minimap_bounds.height - inner_pad * 2.0F);
  const float scale = std::min(avail_w / std::max(1.0F, world.width), avail_h / std::max(1.0F, world.height));
  const float drawn_w = world.width * scale;
  const float drawn_h = world.height * scale;
  return MinimapProjection{
      .world_bounds = world,
      .scale = scale,
      .origin = {minimap_bounds.x + (minimap_bounds.width - drawn_w) * 0.5F,
                 minimap_bounds.y + (minimap_bounds.height - drawn_h) * 0.5F},
  };
}

struct MinimapModifier {
  class Extension;
  std::shared_ptr<EditorSession> session;
  std::uint64_t paint_epoch = 0;

  bool operator==(const MinimapModifier& other) const noexcept {
    return session == other.session && paint_epoch == other.paint_epoch;
  }
};

class MinimapModifier::Extension final : public NodeExtension {
public:
  Extension(ViewNode&, const MinimapModifier& spec) : session_(spec.session) {}

  void Update(ViewNode&, const MinimapModifier& spec) {
    session_ = spec.session;
    InvalidatePaint(PaintInvalidation::Both);
  }

  bool HitTest(ViewNode& node, Point local) const override {
    return node.Bounds().Contains(local);
  }

  PointerResult OnPointer(ViewNode& node, const PointerEvent& event) override {
    if (!session_ || !session_->config.minimap.interactive) {
      return PointerResult::Handled;
    }
    const Rect bounds = node.Bounds();
    auto jump_to = [&](Point local_pos, DragPhase phase) {
      const MinimapProjection proj = ComputeMinimapProjection(*session_, bounds);
      const Point target_world = proj.MinimapToWorld(local_pos);
      const Point vp_center{session_->viewport_size.width * 0.5F, session_->viewport_size.height * 0.5F};
      const Viewport candidate{
          .offset = {vp_center.x - target_world.x * session_->config.viewport.zoom,
                     vp_center.y - target_world.y * session_->config.viewport.zoom},
          .zoom = session_->config.viewport.zoom,
      };
      session_->EmitViewport(session_->config.constraints.Clamp(candidate, session_->viewport_size),
                             ViewportChangeSource::Minimap, phase);
    };

    if (event.type == PointerEventType::Down && event.changed_button == PointerButton::Primary) {
      session_->CancelCameraAnimation();
      session_->minimap_drag = MinimapDragState{.active = true, .pointer_id = event.pointer_id, .minimap_bounds = bounds};
      jump_to(event.position, DragPhase::Started);
      return PointerResult::Capture;
    }
    if (!session_->minimap_drag.active || session_->minimap_drag.pointer_id != event.pointer_id) {
      return PointerResult::Handled;
    }
    if (event.type == PointerEventType::Move) {
      jump_to(event.position, DragPhase::Changed);
      return PointerResult::Capture;
    }
    if (event.type == PointerEventType::Up) {
      jump_to(event.position, DragPhase::Committed);
      session_->minimap_drag = MinimapDragState{};
      return PointerResult::Handled;
    }
    if (event.type == PointerEventType::Cancel) {
      session_->minimap_drag = MinimapDragState{};
      return PointerResult::Handled;
    }
    return PointerResult::Handled;
  }

  void PaintBehindContent(const ViewNode& node, PaintContext& paint) const override {
    if (!session_) {
      return;
    }
    const Rect bounds = node.Bounds();
    const NodeEditorStyle& style = session_->resolved_style;
    paint.DrawRect(bounds, style.minimap_background, style.minimap_corner_radii);
    paint.PushClip(bounds, style.minimap_corner_radii);

    const MinimapProjection proj = ComputeMinimapProjection(*session_, bounds);

    if (session_->config.minimap.show_edges) {
      const StrokeStyle edge_stroke{.width = 1.0F};
      for (const EdgeSpec& edge : session_->config.graph.edges) {
        const auto s = session_->ResolvePortWorld(edge.source);
        const auto t = session_->ResolvePortWorld(edge.target);
        if (s.has_value() && t.has_value()) {
          paint.DrawLine(proj.WorldToMinimap(*s), proj.WorldToMinimap(*t), style.minimap_edge_color, edge_stroke);
        }
      }
    }

    for (const NodeSpec& item : session_->config.graph.nodes) {
      const Rect wb = session_->ResolveNodeBounds(item);
      const Point tl = proj.WorldToMinimap({wb.x, wb.y});
      const Rect nr{tl.x, tl.y, std::max(2.0F, wb.width * proj.scale), std::max(2.0F, wb.height * proj.scale)};
      const bool selected = session_->config.selection.ContainsNode(item.id);
      Color fill = selected ? style.minimap_node_selected_fill : style.minimap_node_fill;
      if (session_->config.minimap.node_color) {
        if (const auto custom = session_->config.minimap.node_color(item, selected)) {
          fill = *custom;
        }
      }
      paint.DrawRect(nr, fill, CornerRadii{2.0F});
    }

    if (session_->has_viewport_geometry) {
      const Rect vis = session_->config.viewport.ViewportToWorld(
          Rect{0.0F, 0.0F, session_->viewport_size.width, session_->viewport_size.height});
      const Point tl = proj.WorldToMinimap({vis.x, vis.y});
      const Rect lens{tl.x, tl.y, std::max(4.0F, vis.width * proj.scale), std::max(4.0F, vis.height * proj.scale)};
      paint.DrawRect(lens, style.minimap_viewport_fill, CornerRadii{2.0F});
      paint.DrawBorder(lens, style.minimap_viewport_border, StrokeStyle{.width = 1.25F}, CornerRadii{2.0F});
    }

    paint.PopClip();
    paint.DrawBorder(bounds, style.minimap_border, StrokeStyle{.width = 1.0F}, style.minimap_corner_radii);
  }

private:
  std::shared_ptr<EditorSession> session_;
};

void PaintInfiniteGrid(PaintContext& paint, Rect viewport_bounds, const Viewport& viewport, const GridOptions& grid,
                       const NodeEditorStyle& style) {
  if (grid.pattern == GridPattern::None || grid.spacing <= 0.0F || viewport.zoom <= 0.0F) {
    return;
  }

  float step_world = grid.spacing;
  float screen_step = step_world * viewport.zoom;
  if (grid.adaptive_lod) {
    while (screen_step < 14.0F && step_world < 100000.0F) {
      step_world *= 2.0F;
      screen_step = step_world * viewport.zoom;
    }
  }
  if (screen_step < 4.0F) {
    return;
  }

  const Rect world_rect = viewport.ViewportToWorld(viewport_bounds);
  const std::int64_t start_ix = static_cast<std::int64_t>(std::floor(world_rect.x / step_world));
  const std::int64_t end_ix = static_cast<std::int64_t>(std::ceil((world_rect.x + world_rect.width) / step_world));
  const std::int64_t start_iy = static_cast<std::int64_t>(std::floor(world_rect.y / step_world));
  const std::int64_t end_iy = static_cast<std::int64_t>(std::ceil((world_rect.y + world_rect.height) / step_world));

  const auto is_major = [&](std::int64_t idx) noexcept {
    if (grid.major_every == 0) {
      return false;
    }
    const std::int64_t m = static_cast<std::int64_t>(grid.major_every);
    return ((idx % m) + m) % m == 0;
  };

  if (grid.pattern == GridPattern::Lines) {
    const StrokeStyle minor_stroke{.width = 1.0F};
    const StrokeStyle major_stroke{.width = 1.25F};
    for (std::int64_t ix = start_ix; ix <= end_ix; ++ix) {
      const float x = static_cast<float>(ix) * step_world * viewport.zoom + viewport.offset.x;
      const bool major = is_major(ix);
      paint.DrawLine({x, viewport_bounds.y}, {x, viewport_bounds.y + viewport_bounds.height},
                     major ? style.grid_major_color : style.grid_minor_color, major ? major_stroke : minor_stroke);
    }
    for (std::int64_t iy = start_iy; iy <= end_iy; ++iy) {
      const float y = static_cast<float>(iy) * step_world * viewport.zoom + viewport.offset.y;
      const bool major = is_major(iy);
      paint.DrawLine({viewport_bounds.x, y}, {viewport_bounds.x + viewport_bounds.width, y},
                     major ? style.grid_major_color : style.grid_minor_color, major ? major_stroke : minor_stroke);
    }
    return;
  }

  const float dot_radius = std::clamp(1.25F * std::sqrt(viewport.zoom), 0.9F, 2.5F);
  const StrokeStyle cross_stroke{.width = 1.0F};
  const float arm = std::clamp(3.0F * std::sqrt(viewport.zoom), 2.0F, 5.0F);
  for (std::int64_t iy = start_iy; iy <= end_iy; ++iy) {
    const float y = static_cast<float>(iy) * step_world * viewport.zoom + viewport.offset.y;
    const bool major_y = is_major(iy);
    for (std::int64_t ix = start_ix; ix <= end_ix; ++ix) {
      const float x = static_cast<float>(ix) * step_world * viewport.zoom + viewport.offset.x;
      const bool major = major_y && is_major(ix);
      const Color color = major ? style.grid_major_color : style.grid_minor_color;
      if (grid.pattern == GridPattern::Dots) {
        paint.DrawCircle({x, y}, major ? dot_radius + 0.55F : dot_radius, color);
      } else {
        const float half = major ? arm + 1.5F : arm;
        paint.DrawLine({x - half, y}, {x + half, y}, color, cross_stroke);
        paint.DrawLine({x, y - half}, {x, y + half}, color, cross_stroke);
      }
    }
  }
}

void PaintEdgeBadge(PaintContext& paint, Point world_midpoint, const std::string& text, const NodeEditorStyle& style) {
  if (text.empty()) {
    return;
  }
  const float char_width = 6.6F;
  const float width = std::max(32.0F, static_cast<float>(text.size()) * char_width + 14.0F);
  const float height = 20.0F;
  const Rect badge{world_midpoint.x - width * 0.5F, world_midpoint.y - height * 0.5F, width, height};
  paint.DrawRect(badge, style.edge_label_background, CornerRadii{height * 0.5F});
  paint.DrawBorder(badge, style.edge_label_border, StrokeStyle{.width = 1.0F}, CornerRadii{height * 0.5F});
  const TextStyle label_style{Font::System(11.0F), style.edge_label_foreground};
  paint.DrawText({badge.x + 6.0F, badge.y + 3.0F, badge.width - 12.0F, badge.height - 6.0F}, text, label_style);
}

struct CanvasRootModifier {
  using Extension = CanvasRootExtension;
  std::shared_ptr<EditorConfig> config;

  bool operator==(const CanvasRootModifier& other) const noexcept {
    return config == other.config;
  }
};

} // namespace

class CanvasRootExtension final : public NodeExtension {
public:
  CanvasRootExtension(ViewNode&, const CanvasRootModifier& spec) {
    Attach(spec);
  }

  ~CanvasRootExtension() override {
    if (bridge_) {
      bridge_->DetachHost(this);
    }
  }

  void Update(ViewNode&, const CanvasRootModifier& spec) {
    Attach(spec);
    InvalidatePaint(PaintInvalidation::Both);
  }

  template <class EventKey, class... Args> void Dispatch(Args&&... args) const {
    EmitEvent<EventKey>(std::forward<Args>(args)...);
  }

  void RequestPaint(PaintInvalidation invalidation) {
    InvalidatePaint(invalidation);
  }

  FrameResult OnFrame(ViewNode&, const FrameInfo& frame) override {
    if (!session_) {
      return {};
    }
    bool needs_frame = false;
    if (session_->AdvanceFrame(frame, needs_frame)) {
      InvalidatePaint(PaintInvalidation::Both);
    }
    return FrameResult{.needs_frame = needs_frame};
  }

  PaintInvalidation PrepareGeometry(ViewNode& node, TextMeasurer&) override {
    if (!session_) {
      return PaintInvalidation::None;
    }
    const Rect bounds = node.Bounds();
    const Size next_size{bounds.width, bounds.height};
    const Point win_origin = node.LocalToWindow({0.0F, 0.0F});
    const Point win_dx = node.LocalToWindow({1.0F, 0.0F});
    const Point win_dy = node.LocalToWindow({0.0F, 1.0F});
    const Transform2D local_to_window{
        .m11 = win_dx.x - win_origin.x,
        .m12 = win_dx.y - win_origin.y,
        .m21 = win_dy.x - win_origin.x,
        .m22 = win_dy.y - win_origin.y,
        .translate_x = win_origin.x,
        .translate_y = win_origin.y,
    };
    const float det = local_to_window.m11 * local_to_window.m22 - local_to_window.m12 * local_to_window.m21;
    Transform2D window_to_local;
    if (std::isfinite(det) && std::abs(det) > 1e-6F) {
      window_to_local.m11 = local_to_window.m22 / det;
      window_to_local.m12 = -local_to_window.m12 / det;
      window_to_local.m21 = -local_to_window.m21 / det;
      window_to_local.m22 = local_to_window.m11 / det;
      window_to_local.translate_x =
          -(window_to_local.m11 * win_origin.x + window_to_local.m21 * win_origin.y);
      window_to_local.translate_y =
          -(window_to_local.m12 * win_origin.x + window_to_local.m22 * win_origin.y);
    } else {
      window_to_local.translate_x = -win_origin.x;
      window_to_local.translate_y = -win_origin.y;
    }

    const bool size_changed = !session_->has_viewport_geometry ||
                              std::abs(session_->viewport_size.width - next_size.width) > 0.25F ||
                              std::abs(session_->viewport_size.height - next_size.height) > 0.25F;
    session_->viewport_size = next_size;
    session_->root_window_origin = win_origin;
    session_->root_window_to_local = window_to_local;
    session_->has_viewport_geometry = true;
    session_->ResolvePendingPorts();

    if (size_changed && session_->RefreshCulling()) {
      session_->RequestRecompose();
    }
    return size_changed ? PaintInvalidation::Both : PaintInvalidation::None;
  }

  bool HitTest(ViewNode& node, Point local) const override {
    return node.Bounds().Contains(local);
  }

  bool HoverHitTest(ViewNode& node, Point local) const override {
    return node.Bounds().Contains(local);
  }

  void OnFocusChanged(ViewNode&, bool focused, bool) override {
    if (!session_) {
      return;
    }
    session_->editor_focused = focused;
    if (!focused) {
      session_->space_pressed = false;
    }
  }

  bool OnKey(ViewNode&, const KeyEvent& event) override {
    return session_ ? session_->HandleKeyEvent(event) : false;
  }

  void OnHover(ViewNode& node, const HoverEvent& event) override {
    if (!session_) {
      return;
    }
    if (event.type == HoverEventType::Leave) {
      if (!session_->hovered_edge_id.empty()) {
        session_->hovered_edge_id.clear();
        InvalidatePaint(PaintInvalidation::Content);
      }
      return;
    }
    const HitResult hit = session_->HitTestViewport(event.position, event.window_position, event.device_kind);
    const std::string next_edge = hit.kind == HitTargetKind::Edge ? hit.edge_id : std::string{};
    if (next_edge != session_->hovered_edge_id) {
      session_->hovered_edge_id = next_edge;
      InvalidatePaint(PaintInvalidation::Content);
    }
    session_->EmitHoverIfChanged(hit);
  }

  PointerResult OnPointer(ViewNode& node, const PointerEvent& event) override {
    if (!session_) {
      return PointerResult::Ignored;
    }
    const Point viewport_pos = event.position;
    const Point window_pos = node.LocalToWindow(viewport_pos);
    const Point world_pos = session_->config.viewport.ViewportToWorld(viewport_pos);

    if (event.type == PointerEventType::Down) {
      session_->CancelCameraAnimation();
      const bool middle_pan = event.changed_button == PointerButton::Middle;
      const bool space_pan = session_->space_pressed && event.changed_button == PointerButton::Primary;
      const bool touch_pan =
          event.device_kind == PointerDeviceKind::Touch && event.changed_button == PointerButton::Primary;

      if (middle_pan || space_pan) {
        session_->pan = PanGestureState{
            .active = true,
            .pointer_id = event.pointer_id,
            .start_viewport = viewport_pos,
            .start_viewport_camera = session_->config.viewport,
            .moved = false,
        };
        session_->EmitViewport(session_->config.viewport, ViewportChangeSource::PointerPan, DragPhase::Started);
        return PointerResult::Capture;
      }

      if (event.changed_button != PointerButton::Primary) {
        return PointerResult::Ignored;
      }

      if (session_->config.minimap.visible &&
          ComputeMinimapRect(session_->viewport_size, session_->config.minimap).Contains(viewport_pos)) {
        return PointerResult::Ignored;
      }

      if (session_->config.interaction.allow_edge_reconnect) {
        if (TryStartEdgeReconnect(event, world_pos)) {
          return PointerResult::Capture;
        }
      }

      const HitResult hit = session_->HitTestViewport(viewport_pos, window_pos, event.device_kind);
      if (hit.kind == HitTargetKind::Node || hit.kind == HitTargetKind::Port) {
        return PointerResult::Ignored;
      }
      if (session_->CheckDoubleClick(hit)) {
        session_->EmitDoubleClick(hit);
        return PointerResult::Handled;
      }

      if (hit.kind == HitTargetKind::Edge) {
        const EdgeSpec* edge = session_->config.graph.FindEdge(hit.edge_id);
        if (edge != nullptr && edge->selectable) {
          const SelectionMode mode = ResolveSelectionMode(event.modifiers);
          GraphSelection delta;
          delta.edges.push_back(edge->id);
          session_->EmitSelection(CombineSelection(session_->config.selection, delta, mode), mode);
        }
        return PointerResult::Handled;
      }

      if (session_->config.interaction.primary_tool == CanvasTool::Pan || touch_pan ||
          !session_->config.interaction.allow_marquee_select) {
        session_->pan = PanGestureState{
            .active = true,
            .pointer_id = event.pointer_id,
            .start_viewport = viewport_pos,
            .start_viewport_camera = session_->config.viewport,
            .moved = false,
        };
        session_->EmitViewport(session_->config.viewport, ViewportChangeSource::PointerPan, DragPhase::Started);
        return PointerResult::Capture;
      }

      session_->marquee = MarqueeGestureState{
          .active = true,
          .pointer_id = event.pointer_id,
          .start_viewport = viewport_pos,
          .current_viewport = viewport_pos,
          .mode = ResolveSelectionMode(event.modifiers),
          .base_selection = session_->config.selection,
          .moved = false,
      };
      return PointerResult::Capture;
    }

    if (session_->wire.active && session_->wire.pointer_id == event.pointer_id) {
      return HandleWireReconnectPointer(event, world_pos);
    }

    if (session_->pan.active && !session_->pan.intercepted && session_->pan.pointer_id == event.pointer_id) {
      const float dx = viewport_pos.x - session_->pan.start_viewport.x;
      const float dy = viewport_pos.y - session_->pan.start_viewport.y;
      if (event.type == PointerEventType::Move) {
        if (!session_->pan.moved && std::hypot(dx, dy) >= kDragSlop) {
          session_->last_click = ClickRecord{};
          session_->pan.moved = true;
        }
        Viewport next = session_->pan.start_viewport_camera;
        next.offset.x += dx;
        next.offset.y += dy;
        session_->EmitViewport(session_->config.constraints.Clamp(next, session_->viewport_size),
                               ViewportChangeSource::PointerPan, DragPhase::Changed);
        return PointerResult::Capture;
      }
      if (event.type == PointerEventType::Up) {
        Viewport next = session_->pan.start_viewport_camera;
        next.offset.x += dx;
        next.offset.y += dy;
        const bool was_moved = session_->pan.moved;
        session_->pan = PanGestureState{};
        session_->EmitViewport(session_->config.constraints.Clamp(next, session_->viewport_size),
                               ViewportChangeSource::PointerPan, DragPhase::Committed);
        if (!was_moved && !session_->config.selection.Empty() &&
            ResolveSelectionMode(event.modifiers) == SelectionMode::Replace) {
          session_->EmitSelection(GraphSelection{}, SelectionMode::Replace);
        }
        return PointerResult::Handled;
      }
      if (event.type == PointerEventType::Cancel) {
        const Viewport restore = session_->pan.start_viewport_camera;
        session_->pan = PanGestureState{};
        session_->EmitViewport(restore, ViewportChangeSource::PointerPan, DragPhase::Canceled);
        return PointerResult::Handled;
      }
    }

    if (session_->marquee.active && session_->marquee.pointer_id == event.pointer_id) {
      if (event.type == PointerEventType::Move) {
        session_->marquee.current_viewport = viewport_pos;
        if (!session_->marquee.moved &&
            std::hypot(viewport_pos.x - session_->marquee.start_viewport.x,
                       viewport_pos.y - session_->marquee.start_viewport.y) >= kDragSlop) {
          session_->last_click = ClickRecord{};
          session_->marquee.moved = true;
        }
        if (session_->marquee.moved) {
          ApplyMarqueeSelection();
          InvalidatePaint(PaintInvalidation::Foreground);
        }
        return PointerResult::Capture;
      }
      if (event.type == PointerEventType::Up) {
        if (session_->marquee.moved) {
          ApplyMarqueeSelection();
        } else if (session_->marquee.mode == SelectionMode::Replace && !session_->config.selection.Empty()) {
          session_->EmitSelection(GraphSelection{}, SelectionMode::Replace);
        }
        session_->marquee = MarqueeGestureState{};
        InvalidatePaint(PaintInvalidation::Foreground);
        return PointerResult::Handled;
      }
      if (event.type == PointerEventType::Cancel) {
        session_->marquee = MarqueeGestureState{};
        InvalidatePaint(PaintInvalidation::Foreground);
        return PointerResult::Handled;
      }
    }

    return PointerResult::Ignored;
  }

  void PaintBehindContent(const ViewNode& node, PaintContext& paint) const override {
    if (!session_) {
      return;
    }
    const Rect bounds = node.Bounds();
    const NodeEditorStyle& style = session_->resolved_style;

    if (const auto* brush = std::get_if<Brush>(&style.canvas_background.Get())) {
      paint.DrawRect(bounds, *brush);
    } else {
      paint.DrawRect(bounds, Color::Rgb(246, 248, 250));
    }

    PaintInfiniteGrid(paint, bounds, session_->config.viewport, session_->config.grid, style);

    if (session_->config.graph.edges.empty()) {
      return;
    }

    const Rect visible_world = session_->config.viewport.ViewportToWorld(bounds);
    const float edge_pad = 80.0F;
    const Rect cull_rect{
        visible_world.x - edge_pad,
        visible_world.y - edge_pad,
        visible_world.width + edge_pad * 2.0F,
        visible_world.height + edge_pad * 2.0F,
    };

    paint.PushTransform(session_->config.viewport.ToTransform2D());

    const float min_world_width =
        style.edge_min_screen_stroke_width / std::max(session_->config.viewport.zoom, 0.001F);

    auto paint_edge = [&](const EdgeSpec& edge, bool selected, bool hovered) {
      if (session_->wire.active && session_->wire.reconnecting_edge_id.has_value() &&
          *session_->wire.reconnecting_edge_id == edge.id) {
        return;
      }
      const EdgeGeometry geom = session_->ResolveEdgeGeometry(edge);
      if (geom.path.IsEmpty() || !geom.bounds.Intersects(cull_rect)) {
        return;
      }
      Color default_color = style.edge_color;
      if (const PortSpec* source_port = session_->config.graph.FindPort(edge.source);
          source_port != nullptr && source_port->color.has_value()) {
        default_color = *source_port->color;
      }
      Color color = edge.color.value_or(default_color);
      float width = edge.stroke_width.value_or(style.edge_stroke_width);
      if (selected) {
        color = style.edge_selected_color;
        width = std::max(width, style.edge_selected_stroke_width);
      } else if (hovered) {
        color = style.edge_hover_color;
        width = std::max(width, style.edge_stroke_width + 0.65F);
      }
      const float effective_width = std::max(width, min_world_width);
      if (selected || hovered) {
        const Color glow{color.red, color.green, color.blue, selected ? 0.24F : 0.16F};
        paint.StrokePath(geom.path, Brush(glow),
                         StrokeStyle{.width = effective_width + 5.0F, .cap = StrokeCap::Round, .join = StrokeJoin::Round});
      }
      StrokeStyle stroke{
          .width = effective_width,
          .cap = StrokeCap::Round,
          .join = StrokeJoin::Round,
      };
      if (edge.animated) {
        const Color base_track{color.red, color.green, color.blue, color.alpha * 0.35F};
        paint.StrokePath(geom.path, Brush(base_track), stroke);
        stroke.dash_pattern = {12.0F, 8.0F};
        stroke.dash_offset = session_->edge_dash_offset;
      }
      paint.StrokePath(geom.path, Brush(color), stroke);

      if (selected && session_->config.interaction.allow_edge_reconnect) {
        const float handle_r = std::max(4.5F, 5.0F / std::max(session_->config.viewport.zoom, 0.25F));
        paint.DrawCircle(geom.start, handle_r, style.edge_selected_color);
        paint.DrawCircle(geom.end, handle_r, style.edge_selected_color);
      }

      if (edge.label.has_value()) {
        if (const auto it = edge_labels_.find(edge.id); it != edge_labels_.end()) {
          PaintEdgeBadge(paint, geom.midpoint, it->second, style);
        }
      }
    };

    for (const EdgeSpec& edge : session_->config.graph.edges) {
      const bool selected = session_->config.selection.ContainsEdge(edge.id);
      const bool hovered = session_->hovered_edge_id == edge.id;
      if (!selected && !hovered) {
        paint_edge(edge, false, false);
      }
    }
    for (const EdgeSpec& edge : session_->config.graph.edges) {
      const bool selected = session_->config.selection.ContainsEdge(edge.id);
      const bool hovered = session_->hovered_edge_id == edge.id;
      if (selected || hovered) {
        paint_edge(edge, selected, hovered);
      }
    }

    paint.PopTransform();
  }

  void PaintAboveContent(const ViewNode&, PaintContext& paint) const override {
    if (!session_) {
      return;
    }
    const NodeEditorStyle& style = session_->resolved_style;

    if (session_->wire.active) {
      const auto start_opt = session_->ResolvePortWorld(session_->wire.origin);
      if (start_opt.has_value()) {
        const PortSpec* origin_port = session_->config.graph.FindPort(session_->wire.origin);
        const PortSide start_side = origin_port != nullptr ? origin_port->side : PortSide::Right;
        Point end_world = session_->wire.cursor_world;
        PortSide end_side = start_side == PortSide::Left ? PortSide::Right : PortSide::Left;
        if (session_->wire.snapped_target.has_value()) {
          if (const auto snapped_pos = session_->ResolvePortWorld(*session_->wire.snapped_target)) {
            end_world = *snapped_pos;
          }
          if (const PortSpec* target_port = session_->config.graph.FindPort(*session_->wire.snapped_target)) {
            end_side = target_port->side;
          }
        }
        const EdgeGeometry preview =
            EvaluateEdgeGeometry(*start_opt, start_side, end_world, end_side, session_->config.default_edge_routing);
        Color wire_color =
            (origin_port != nullptr && origin_port->color.has_value()) ? *origin_port->color : style.edge_selected_color;
        if (session_->wire.snapped_target.has_value()) {
          wire_color =
              session_->wire.target_valid ? style.edge_preview_valid_color : style.edge_preview_invalid_color;
        }
        paint.PushTransform(session_->config.viewport.ToTransform2D());
        const float min_world_width =
            style.edge_min_screen_stroke_width / std::max(session_->config.viewport.zoom, 0.001F);
        paint.StrokePath(preview.path, Brush(wire_color),
                         StrokeStyle{.width = std::max(style.edge_selected_stroke_width, min_world_width),
                                     .cap = StrokeCap::Round,
                                     .dash_pattern = {8.0F, 5.0F}});
        if (session_->wire.snapped_target.has_value()) {
          paint.DrawCircle(end_world, style.port_radius + 3.0F, wire_color);
        }
        paint.PopTransform();
      }
    }

    if (session_->marquee.active && session_->marquee.moved) {
      const Rect box = NormalizedRect(session_->marquee.start_viewport, session_->marquee.current_viewport);
      paint.DrawRect(box, style.marquee_fill, CornerRadii{3.0F});
      paint.DrawBorder(box, style.marquee_border, StrokeStyle{.width = style.marquee_border_width}, CornerRadii{3.0F});
    }
  }

  void SetResolvedEdgeLabels(std::unordered_map<std::string, std::string> labels) {
    edge_labels_ = std::move(labels);
  }

  void BindSession(std::shared_ptr<EditorSession> session) {
    session_ = std::move(session);
  }

private:
  void Attach(const CanvasRootModifier& spec) {
    if (bridge_ && bridge_ != spec.config->bridge) {
      bridge_->DetachHost(this);
    }
    bridge_ = spec.config->bridge;
    if (bridge_) {
      bridge_->AttachHost(this);
    }
  }

  bool TryStartEdgeReconnect(const PointerEvent& event, Point world_pos) {
    const float grab_screen = event.device_kind == PointerDeviceKind::Touch ? 20.0F : 12.0F;
    const float grab_world = grab_screen / std::max(session_->config.viewport.zoom, 0.001F);
    for (const EdgeSpec& edge : session_->config.graph.edges) {
      if (!session_->config.selection.ContainsEdge(edge.id)) {
        continue;
      }
      const EdgeGeometry geom = session_->ResolveEdgeGeometry(edge);
      if (geom.points.empty()) {
        continue;
      }
      const float dist_end = std::hypot(world_pos.x - geom.end.x, world_pos.y - geom.end.y);
      const float dist_start = std::hypot(world_pos.x - geom.start.x, world_pos.y - geom.start.y);
      if (dist_end <= grab_world || dist_start <= grab_world) {
        const bool from_source = dist_start < dist_end;
        session_->wire = WireGestureState{
            .active = true,
            .pointer_id = event.pointer_id,
            .origin = from_source ? edge.target : edge.source,
            .cursor_world = world_pos,
            .reconnecting_edge_id = edge.id,
            .dragging_from_source_end = from_source,
            .started = true,
        };
        session_->EmitConnectionPreview(DragPhase::Started);
        InvalidatePaint(PaintInvalidation::Both);
        return true;
      }
    }
    return false;
  }

  PointerResult HandleWireReconnectPointer(const PointerEvent& event, Point world_pos) {
    if (event.type == PointerEventType::Move) {
      session_->wire.cursor_world = world_pos;
      session_->wire.snapped_target = session_->FindSnapTargetPort(world_pos, event.device_kind);
      session_->wire.target_valid = false;
      if (session_->wire.snapped_target.has_value()) {
        ConnectionProposal proposal;
        session_->wire.target_valid = session_->ValidateConnection(
            session_->wire.origin, *session_->wire.snapped_target, session_->wire.reconnecting_edge_id, proposal);
      }
      session_->EmitConnectionPreview(DragPhase::Changed);
      InvalidatePaint(PaintInvalidation::Foreground);
      return PointerResult::Capture;
    }
    if (event.type == PointerEventType::Up) {
      session_->wire.cursor_world = world_pos;
      const auto snapped = session_->FindSnapTargetPort(world_pos, event.device_kind);
      session_->wire.snapped_target = snapped;
      ConnectionProposal proposal;
      const bool valid = snapped.has_value() &&
                         session_->ValidateConnection(session_->wire.origin, *snapped,
                                                      session_->wire.reconnecting_edge_id, proposal);
      session_->wire.target_valid = valid;
      session_->EmitConnectionPreview(DragPhase::Committed);
      if (valid) {
        session_->EmitConnection(proposal);
      } else {
        session_->EmitConnectionDropped();
      }
      session_->wire = WireGestureState{};
      InvalidatePaint(PaintInvalidation::Both);
      return PointerResult::Handled;
    }
    if (event.type == PointerEventType::Cancel) {
      session_->EmitConnectionPreview(DragPhase::Canceled);
      session_->wire = WireGestureState{};
      InvalidatePaint(PaintInvalidation::Both);
      return PointerResult::Handled;
    }
    return PointerResult::Ignored;
  }

  void ApplyMarqueeSelection() {
    const Rect vp_box = NormalizedRect(session_->marquee.start_viewport, session_->marquee.current_viewport);
    const Rect world_box = session_->config.viewport.ViewportToWorld(vp_box);
    GraphSelection hit_items;
    for (const NodeSpec& item : session_->config.graph.nodes) {
      if (item.selectable && session_->ResolveNodeBounds(item).Intersects(world_box)) {
        hit_items.nodes.push_back(item.id);
      }
    }
    for (const EdgeSpec& edge : session_->config.graph.edges) {
      if (!edge.selectable) {
        continue;
      }
      const EdgeGeometry geom = session_->ResolveEdgeGeometry(edge);
      if (geom.bounds.Intersects(world_box)) {
        for (const Point& pt : geom.points) {
          if (world_box.Contains(pt)) {
            hit_items.edges.push_back(edge.id);
            break;
          }
        }
      }
    }
    const GraphSelection combined = CombineSelection(session_->marquee.base_selection, hit_items, session_->marquee.mode);
    if (combined != session_->config.selection) {
      session_->EmitSelection(combined, session_->marquee.mode);
    }
  }

  std::shared_ptr<SessionBridge> bridge_;
  std::shared_ptr<EditorSession> session_;
  std::unordered_map<std::string, std::string> edge_labels_;
};

void SessionBridge::BindSession(std::shared_ptr<EditorSession> next) {
  session = std::move(next);
  if (session && host != nullptr) {
    session->host = host;
    host->BindSession(session);
  }
}

void SessionBridge::AttachHost(CanvasRootExtension* next_host) {
  host = next_host;
  if (session && host != nullptr) {
    session->host = host;
    host->BindSession(session);
  }
}

void SessionBridge::DetachHost(CanvasRootExtension* old_host) {
  if (host == old_host) {
    host = nullptr;
    if (session && session->host == old_host) {
      session->host = nullptr;
    }
  }
}

void EditorSession::InvalidateCanvas(NodeExtension::PaintInvalidation phase) {
  if (host != nullptr) {
    host->RequestPaint(phase);
  }
}

void EditorSession::EmitViewport(Viewport next, ViewportChangeSource source, DragPhase phase) {
  if (host != nullptr) {
    host->Dispatch<NodeEditorEvents::ViewportChanged>(
        ViewportChangeEvent{.viewport = next, .source = source, .phase = phase});
  }
}

void EditorSession::EmitSelection(GraphSelection next, SelectionMode mode) {
  if (host != nullptr) {
    host->Dispatch<NodeEditorEvents::SelectionChanged>(
        SelectionChangeEvent{.selection = std::move(next), .mode = mode});
  }
}

void EditorSession::EmitNodesMove(DragPhase phase, std::vector<NodePositionProposal> proposals, Point world_delta) {
  if (host != nullptr) {
    host->Dispatch<NodeEditorEvents::NodesMoveRequested>(
        NodesMoveEvent{.phase = phase, .nodes = std::move(proposals), .world_delta = world_delta});
  }
}

void EditorSession::EmitNodeResize(DragPhase phase, const std::string& node_id, Rect world_bounds) {
  if (host != nullptr) {
    host->Dispatch<NodeEditorEvents::NodeResizeRequested>(
        NodeResizeEvent{.phase = phase, .node_id = node_id, .world_bounds = world_bounds});
  }
}

void EditorSession::EmitConnection(const ConnectionProposal& proposal) {
  if (host != nullptr) {
    host->Dispatch<NodeEditorEvents::ConnectionRequested>(proposal);
  }
}

void EditorSession::EmitConnectionPreview(DragPhase phase) {
  if (host != nullptr) {
    host->Dispatch<NodeEditorEvents::ConnectionPreviewChanged>(ConnectionPreviewEvent{
        .phase = phase,
        .origin = wire.origin,
        .cursor_world = wire.cursor_world,
        .snapped_target = wire.snapped_target,
        .target_valid = wire.target_valid,
        .reconnecting_edge_id = wire.reconnecting_edge_id,
    });
  }
}

void EditorSession::EmitConnectionDropped() {
  if (host != nullptr) {
    host->Dispatch<NodeEditorEvents::ConnectionDroppedOnCanvas>(ConnectionPreviewEvent{
        .phase = DragPhase::Committed,
        .origin = wire.origin,
        .cursor_world = wire.cursor_world,
        .snapped_target = wire.snapped_target,
        .target_valid = wire.target_valid,
        .reconnecting_edge_id = wire.reconnecting_edge_id,
    });
  }
}

void EditorSession::EmitDeleteRequested() {
  if (host != nullptr) {
    host->Dispatch<NodeEditorEvents::DeleteRequested>(
        DeleteRequestEvent{.nodes = config.selection.nodes, .edges = config.selection.edges});
  }
}

void EditorSession::EmitContextMenu(const HitResult& hit) {
  if (host != nullptr) {
    host->Dispatch<NodeEditorEvents::ContextMenuRequested>(hit);
  }
}

void EditorSession::EmitDoubleClick(const HitResult& hit) {
  if (host != nullptr) {
    host->Dispatch<NodeEditorEvents::DoubleClick>(hit);
  }
}

void EditorSession::EmitHoverIfChanged(const HitResult& hit) {
  const bool same = hit.kind == last_hover_result.kind && hit.node_id == last_hover_result.node_id &&
                    hit.port_id == last_hover_result.port_id && hit.edge_id == last_hover_result.edge_id;
  if (!same) {
    last_hover_result = hit;
    if (host != nullptr) {
      host->Dispatch<NodeEditorEvents::HoverChanged>(hit);
    }
  }
}

} // namespace detail

const NodeSpec& NodeRenderContext::Node() const noexcept {
  return *binding_.node;
}

bool NodeRenderContext::Selected() const noexcept {
  return binding_.selected;
}

bool NodeRenderContext::Hovered() const noexcept {
  return binding_.hovered;
}

bool NodeRenderContext::Dragging() const noexcept {
  return binding_.dragging;
}

bool NodeRenderContext::Focused() const noexcept {
  return binding_.focused;
}

float NodeRenderContext::Zoom() const noexcept {
  return binding_.zoom;
}

const NodeEditorStyle& NodeRenderContext::Style() const noexcept {
  return binding_.style;
}

View NodeRenderContext::Port(std::string_view port_id) const {
  if (port_id.empty()) {
    throw std::invalid_argument("HuxerUI NodeEditor Port() requires a nonempty port_id");
  }
  const PortSpec* found = nullptr;
  for (const PortSpec& port : binding_.node->ports) {
    if (port.id == port_id) {
      found = &port;
      break;
    }
  }
  if (found == nullptr) {
    throw std::invalid_argument("HuxerUI NodeEditor Port() port_id is not declared on this node");
  }
  const float diameter = binding_.style.port_radius * 2.0F + 4.0F;
  return Stack{}
      .With(Frame{.width = diameter, .height = diameter},
            PointerCursor(PointerCursorKind::Crosshair),
            detail::PortAnchorModifier{
                .session = binding_.session,
                .port_ref = PortRef{binding_.node->id, found->id},
                .paint_default_dot = true,
                .port_color = found->color,
            },
            Semantics{.role = SemanticRole::Button, .label = found->label});
}

View NodeRenderContext::Port(std::string_view port_id, View visual) const {
  if (port_id.empty() || !visual) {
    throw std::invalid_argument("HuxerUI NodeEditor Port() requires a nonempty port_id and visual View");
  }
  const PortSpec* found = nullptr;
  for (const PortSpec& port : binding_.node->ports) {
    if (port.id == port_id) {
      found = &port;
      break;
    }
  }
  if (found == nullptr) {
    throw std::invalid_argument("HuxerUI NodeEditor Port() port_id is not declared on this node");
  }
  return Stack{std::move(visual)}.With(PointerCursor(PointerCursorKind::Crosshair),
                                       detail::PortAnchorModifier{
                                           .session = binding_.session,
                                           .port_ref = PortRef{binding_.node->id, found->id},
                                           .paint_default_dot = false,
                                           .port_color = found->color,
                                       },
                                       Semantics{.role = SemanticRole::Button, .label = found->label});
}

View NodeRenderContext::DragHandle(View content) const {
  if (!content) {
    throw std::invalid_argument("HuxerUI NodeEditor DragHandle() requires a nonempty View");
  }
  return Stack{std::move(content)}.With(PointerCursor(PointerCursorKind::Grab),
                                        detail::DragHandleModifier{
                                            .session = binding_.session,
                                            .node_id = binding_.node->id,
                                        });
}

View NodeCard(const NodeRenderContext& ctx, StringVariant title, View body) {
  const NodeEditorStyle& style = ctx.Style();
  const NodeSpec& node = ctx.Node();

  Views input_rows;
  Views output_rows;
  for (const PortSpec& port : node.ports) {
    if (port.direction == PortDirection::Output) {
      output_rows.Add(
          Row{
              Text(port.label).Style({Font::System(12.0F), style.node_port_label_foreground}),
              ctx.Port(port.id),
          }
              .With(Spacing(6.0F), CrossAlign(CrossAxisAlignment::Center), MainAlign(MainAxisAlignment::End)));
    } else {
      input_rows.Add(
          Row{
              ctx.Port(port.id),
              Text(port.label).Style({Font::System(12.0F), style.node_port_label_foreground}),
          }
              .With(Spacing(6.0F), CrossAlign(CrossAxisAlignment::Center)));
    }
  }

  View header = ctx.DragHandle(
      Row{
          Text(std::move(title))
              .Style({Font::System(13.0F).WithWeight(FontWeight::SemiBold), style.node_title_foreground})
              .LineLimit(1)
              .Overflow(TextOverflow::Ellipsis),
      }
          .With(Padding(EdgeInsets::Symmetric(12.0F, 9.0F)), Background(style.node_header_background),
                CornerRadius(style.node_corner_radius, style.node_corner_radius, 0.0F, 0.0F)));

  Views content_items;
  content_items.Add(std::move(header));
  content_items.Add(Divider());

  if (input_rows.Size() > 0 || output_rows.Size() > 0) {
    content_items.Add(
        Row{
            Column{std::move(input_rows)}.With(Spacing(8.0F), CrossAlign(CrossAxisAlignment::Start)),
            Spacer(),
            Column{std::move(output_rows)}.With(Spacing(8.0F), CrossAlign(CrossAxisAlignment::End)),
        }
            .With(Spacing(16.0F), Padding(EdgeInsets::Symmetric(10.0F, 10.0F)),
                  CrossAlign(CrossAxisAlignment::Start)));
  }

  if (body) {
    content_items.Add(
        Stack{std::move(body)}.With(Padding(EdgeInsets{.top = 2.0F, .right = 12.0F, .bottom = 12.0F, .left = 12.0F})));
  }

  const Border border = ctx.Selected() ? Border{style.node_selected_border, style.node_selected_border_width}
                                       : Border{style.node_border, style.node_border_width};
  const Shadow shadow = ctx.Selected()
                            ? Shadow{.color = Color{style.node_selected_border.red, style.node_selected_border.green,
                                                    style.node_selected_border.blue, 0.28F},
                                     .offset = {0.0F, 4.0F},
                                     .blur_radius = 18.0F,
                                     .spread = 1.0F}
                            : Shadow{.color = Color::Rgb(0, 0, 0, 0.22F),
                                     .offset = {0.0F, 6.0F},
                                     .blur_radius = 16.0F};

  return Column{std::move(content_items)}
      .With(Frame{.min_width = node.min_size.width, .min_height = node.min_size.height},
            Background(style.node_background), border, shadow, CornerRadius(style.node_corner_radius),
            CrossAlign(CrossAxisAlignment::Stretch));
}

NodeEditor::NodeEditor(GraphSnapshot graph, Viewport viewport, NodeViewFactory node_factory)
    : NodeEditor([&] {
        detail::ValidateGraphSnapshot(graph);
        detail::ValidateViewportValue(viewport);
        if (!node_factory) {
          throw std::invalid_argument("HuxerUI NodeEditor node_factory must not be empty");
        }
        auto cfg = std::make_shared<detail::EditorConfig>();
        cfg->graph = std::move(graph);
        cfg->viewport = viewport;
        cfg->node_factory = std::move(node_factory);
        return cfg;
      }()) {}

NodeEditor::NodeEditor(std::shared_ptr<detail::EditorConfig> config)
    : huxerui::detail::TypedView<NodeEditor>(
          detail::EditorRootLayout{
              Scope([config]() -> View {
                auto session_cell = UseState(std::make_shared<detail::EditorSession>());
                auto recompose_token = UseState<std::uint64_t>(0);
                const std::uint64_t epoch = recompose_token.Get();
                std::shared_ptr<detail::EditorSession> session = session_cell.Get();
                session->recomposition_token = recompose_token;
                session->has_recomposition_token = true;

                const ThemeSpec& theme = UseTheme();
                NodeEditorStyle resolved_style = NodeEditorStyle::FromTheme(theme);
                if (const auto* env_style = huxerui::detail::FindEnvironmentValue(typeid(NodeEditorStyle))) {
                  if (const auto* typed = std::any_cast<NodeEditorStyle>(env_style)) {
                    resolved_style = *typed;
                  }
                }
                if (config->explicit_style.has_value()) {
                  resolved_style = *config->explicit_style;
                }

                config->bridge->BindSession(session);
                session->ApplyConfig(*config, resolved_style);

                std::unordered_map<std::string, std::string> resolved_labels;
                for (const EdgeSpec& edge : config->graph.edges) {
                  if (edge.label.has_value()) {
                    resolved_labels[edge.id] = UseString(*edge.label);
                  }
                }
                if (session->host != nullptr) {
                  session->host->SetResolvedEdgeLabels(std::move(resolved_labels));
                }

                session->node_drag_handles.clear();

                const std::vector<std::string> visible_ids = session->ComputeCurrentVisibleNodeIds();
                session->mounted_node_ids = std::unordered_set<std::string>(visible_ids.begin(), visible_ids.end());

                std::vector<const NodeSpec*> ordered_visible;
                ordered_visible.reserve(visible_ids.size());
                for (const std::string& id : visible_ids) {
                  if (const NodeSpec* item = config->graph.FindNode(id)) {
                    ordered_visible.push_back(item);
                  }
                }
                std::stable_sort(ordered_visible.begin(), ordered_visible.end(),
                                 [&](const NodeSpec* a, const NodeSpec* b) {
                                   if (a->z_index != b->z_index) {
                                     return a->z_index < b->z_index;
                                   }
                                   if (config->interaction.elevate_selected_nodes) {
                                     const bool a_sel = config->selection.ContainsNode(a->id);
                                     const bool b_sel = config->selection.ContainsNode(b->id);
                                     if (a_sel != b_sel) {
                                       return !a_sel && b_sel;
                                     }
                                   }
                                   return false;
                                 });

                Views node_views;
                node_views.Reserve(ordered_visible.size());
                for (const NodeSpec* item : ordered_visible) {
                  const bool selected = config->selection.ContainsNode(item->id);
                  const bool hovered = session->hovered_node_id == item->id;
                  bool dragging = session->node_resize.active && session->node_resize.node_id == item->id;
                  if (!dragging && session->node_drag.active && session->node_drag.started) {
                    dragging = std::any_of(session->node_drag.initial_positions.begin(),
                                           session->node_drag.initial_positions.end(),
                                           [&](const auto& entry) { return entry.first == item->id; });
                  }
                  const detail::NodeRenderBinding binding{
                      .node = item,
                      .session = session,
                      .selected = selected,
                      .hovered = hovered,
                      .dragging = dragging,
                      .focused = session->editor_focused && selected,
                      .zoom = config->viewport.zoom,
                      .style = resolved_style,
                  };
                  const NodeRenderContext ctx = detail::EditorAccess::MakeRenderContext(binding);
                  View node_content = config->node_factory(ctx);
                  if (!node_content) {
                    throw std::invalid_argument("HuxerUI NodeEditor node_factory returned an empty View");
                  }
                  node_views.Add(
                      Stack{std::move(node_content)}
                          .Key(item->id)
                          .LayoutValue<detail::NodeLayoutMeta>(
                              detail::NodeLayoutMeta{.position = item->position, .explicit_size = item->size})
                          .With(detail::NodeItemModifier{
                                    .session = session,
                                    .node_id = item->id,
                                    .draggable = item->draggable,
                                    .selectable = item->selectable,
                                    .resizable = item->resizable,
                                },
                                Semantics{
                                    .role = SemanticRole::Generic,
                                    .label = item->accessible_label,
                                    .selected = selected,
                                }));
                }

                Views root_children;
                root_children.Add(detail::WorldNodesLayout{std::move(node_views)}
                                      .Key("nodeeditor-world")
                                      .With(detail::WorldTransformModifier{.viewport = config->viewport}));

                if (config->minimap.visible) {
                  root_children.Add(
                      Stack{}
                          .Key("nodeeditor-minimap")
                          .LayoutValue<detail::MinimapLayoutMeta>(detail::MinimapLayoutMeta{
                              .placement = config->minimap.placement,
                              .size = config->minimap.size,
                              .margin = config->minimap.margin,
                          })
                          .With(detail::MinimapModifier{.session = session, .paint_epoch = epoch},
                                PointerCursor(config->minimap.interactive ? PointerCursorKind::Hand
                                                                          : PointerCursorKind::Default),
                                Semantics{.role = SemanticRole::Image, .label = "Graph minimap"}));
                }

                return detail::EditorRootLayout{std::move(root_children)};
              }),
          }),
      config_(std::move(config)) {
  const auto bridge = config_->bridge;
  ApplyModifiers(ClipChildren(), Focusable(true), TransformGesture{}, detail::CanvasRootModifier{.config = config_},
                 Semantics{.role = SemanticRole::Generic, .label = config_->accessible_label});

  ApplyEvent<ViewEvents::ScrollInput>([bridge](const ScrollInputEvent& event) {
    return bridge->session ? bridge->session->HandleScrollInput(event) : false;
  });
  ApplyEvent<ViewEvents::PointerIntercept>([bridge](const PointerEvent& event) {
    if (!bridge->session) {
      return false;
    }
    if (event.type == PointerEventType::Down &&
        (event.changed_button == PointerButton::Middle ||
         (bridge->session->space_pressed && event.changed_button == PointerButton::Primary))) {
      const Point vp = bridge->session->has_viewport_geometry
                           ? bridge->session->root_window_to_local.Apply(event.position)
                           : event.position;
      bridge->session->CancelCameraAnimation();
      bridge->session->pan = detail::PanGestureState{
          .active = true,
          .intercepted = true,
          .pointer_id = event.pointer_id,
          .start_viewport = vp,
          .start_viewport_camera = bridge->session->config.viewport,
          .moved = false,
      };
      bridge->session->EmitViewport(bridge->session->config.viewport, ViewportChangeSource::PointerPan,
                                    DragPhase::Started);
      return true;
    }
    if (bridge->session->pan.active && bridge->session->pan.intercepted &&
        bridge->session->pan.pointer_id == event.pointer_id) {
      const Point vp = bridge->session->has_viewport_geometry
                           ? bridge->session->root_window_to_local.Apply(event.position)
                           : event.position;
      const float dx = vp.x - bridge->session->pan.start_viewport.x;
      const float dy = vp.y - bridge->session->pan.start_viewport.y;
      if (event.type == PointerEventType::Move) {
        bridge->session->pan.moved = true;
        Viewport next = bridge->session->pan.start_viewport_camera;
        next.offset.x += dx;
        next.offset.y += dy;
        bridge->session->EmitViewport(bridge->session->config.constraints.Clamp(next, bridge->session->viewport_size),
                                      ViewportChangeSource::PointerPan, DragPhase::Changed);
        return true;
      }
      if (event.type == PointerEventType::Up) {
        Viewport next = bridge->session->pan.start_viewport_camera;
        next.offset.x += dx;
        next.offset.y += dy;
        bridge->session->pan = detail::PanGestureState{};
        bridge->session->EmitViewport(bridge->session->config.constraints.Clamp(next, bridge->session->viewport_size),
                                      ViewportChangeSource::PointerPan, DragPhase::Committed);
        return true;
      }
      if (event.type == PointerEventType::Cancel) {
        const Viewport restore = bridge->session->pan.start_viewport_camera;
        bridge->session->pan = detail::PanGestureState{};
        bridge->session->EmitViewport(restore, ViewportChangeSource::PointerPan, DragPhase::Canceled);
        return true;
      }
    }
    return false;
  });
  ApplyEvent<TransformEvents::Started>([bridge](const TransformEvent& event) {
    if (bridge->session) {
      bridge->session->HandleTransformInput(event, DragPhase::Started);
    }
  });
  ApplyEvent<TransformEvents::Changed>([bridge](const TransformEvent& event) {
    if (bridge->session) {
      bridge->session->HandleTransformInput(event, DragPhase::Changed);
    }
  });
  ApplyEvent<TransformEvents::Ended>([bridge](const TransformEvent& event) {
    if (bridge->session) {
      bridge->session->HandleTransformInput(event, DragPhase::Committed);
    }
  });
  ApplyEvent<TransformEvents::Canceled>([bridge](const TransformEvent& event) {
    if (bridge->session) {
      bridge->session->HandleTransformInput(event, DragPhase::Canceled);
    }
  });
  ApplyEvent<ViewEvents::ContextMenuRequested>([bridge](Point window_pos) {
    if (bridge->session) {
      bridge->session->HandleContextMenuInput(window_pos);
    }
  });
}

void NodeEditor::SyncConfiguration() {
  SetModifier(huxerui::detail::MakeModifierSpec(detail::CanvasRootModifier{.config = config_}));
  SetModifier(huxerui::detail::MakeModifierSpec(
      Semantics{.role = SemanticRole::Generic, .label = config_->accessible_label}));
}

NodeEditor NodeEditor::Selection(GraphSelection selection) && {
  config_->selection = std::move(selection);
  SyncConfiguration();
  return std::move(*this);
}

NodeEditor NodeEditor::Controller(NodeEditorController controller) && {
  config_->controller = std::move(controller);
  SyncConfiguration();
  return std::move(*this);
}

NodeEditor NodeEditor::Constraints(ViewportConstraints constraints) && {
  detail::ValidateConstraintsValue(constraints);
  config_->constraints = std::move(constraints);
  SyncConfiguration();
  return std::move(*this);
}

NodeEditor NodeEditor::Grid(GridOptions grid) && {
  detail::ValidateGridValue(grid);
  config_->grid = std::move(grid);
  SyncConfiguration();
  return std::move(*this);
}

NodeEditor NodeEditor::Minimap(MinimapOptions minimap) && {
  detail::ValidateMinimapValue(minimap);
  config_->minimap = std::move(minimap);
  SyncConfiguration();
  return std::move(*this);
}

NodeEditor NodeEditor::Interaction(InteractionOptions interaction) && {
  detail::ValidateInteractionValue(interaction);
  config_->interaction = std::move(interaction);
  SyncConfiguration();
  return std::move(*this);
}

NodeEditor NodeEditor::DefaultEdgeRouting(EdgeRouting routing) && {
  config_->default_edge_routing = routing;
  SyncConfiguration();
  return std::move(*this);
}

NodeEditor NodeEditor::CanConnect(ConnectionValidator validator) && {
  config_->validator = std::move(validator);
  SyncConfiguration();
  return std::move(*this);
}

NodeEditor NodeEditor::Style(NodeEditorStyle style) && {
  config_->explicit_style = std::move(style);
  SyncConfiguration();
  return std::move(*this);
}

NodeEditor NodeEditor::Label(StringVariant accessible_label) && {
  config_->accessible_label = std::move(accessible_label);
  SyncConfiguration();
  return std::move(*this);
}

} // namespace huxerui::nodeeditor
