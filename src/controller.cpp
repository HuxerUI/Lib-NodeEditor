#include <huxerui/nodeeditor/controller.h>

#include "internal_session.h"

#include <cmath>
#include <stdexcept>

namespace huxerui::nodeeditor {

namespace {

std::shared_ptr<detail::EditorSession> LockSession(const NodeEditorController& controller) noexcept {
  const auto& binding = detail::EditorAccess::GetBinding(controller);
  return binding ? binding->session.lock() : nullptr;
}

} // namespace

std::optional<Size> NodeEditorController::ViewportSize() const noexcept {
  const auto session = LockSession(*this);
  if (!session || !session->has_viewport_geometry) {
    return std::nullopt;
  }
  return session->viewport_size;
}

std::optional<Rect> NodeEditorController::VisibleWorldRect() const noexcept {
  const auto session = LockSession(*this);
  if (!session || !session->has_viewport_geometry) {
    return std::nullopt;
  }
  return session->config.viewport.ViewportToWorld(
      Rect{0.0F, 0.0F, session->viewport_size.width, session->viewport_size.height});
}

std::optional<Rect> NodeEditorController::GraphWorldBounds() const noexcept {
  const auto session = LockSession(*this);
  if (!session) {
    return std::nullopt;
  }
  return session->ComputeGraphBounds();
}

std::optional<Rect> NodeEditorController::NodeWorldBounds(std::string_view node_id) const noexcept {
  const auto session = LockSession(*this);
  if (!session) {
    return std::nullopt;
  }
  const NodeSpec* node = session->config.graph.FindNode(node_id);
  if (node == nullptr) {
    return std::nullopt;
  }
  return session->ResolveNodeBounds(*node);
}

std::optional<Point> NodeEditorController::PortWorldPosition(const PortRef& port) const noexcept {
  const auto session = LockSession(*this);
  if (!session) {
    return std::nullopt;
  }
  return session->ResolvePortWorld(port);
}

std::optional<Viewport> NodeEditorController::ComputeFitViewport(float padding) const noexcept {
  const auto session = LockSession(*this);
  if (!session || !session->has_viewport_geometry) {
    return std::nullopt;
  }
  const auto bounds = session->ComputeGraphBounds();
  if (!bounds.has_value()) {
    return std::nullopt;
  }
  return nodeeditor::ComputeFitViewport(*bounds, session->viewport_size, padding, session->config.constraints);
}

std::optional<Viewport> NodeEditorController::ComputeFitViewport(std::span<const std::string> node_ids,
                                                                 float padding) const noexcept {
  const auto session = LockSession(*this);
  if (!session || !session->has_viewport_geometry) {
    return std::nullopt;
  }
  const auto bounds = session->ComputeNodesBounds(node_ids);
  if (!bounds.has_value()) {
    return std::nullopt;
  }
  return nodeeditor::ComputeFitViewport(*bounds, session->viewport_size, padding, session->config.constraints);
}

void NodeEditorController::AnimateTo(Viewport target, AnimationSpec animation) const {
  if (!std::isfinite(target.offset.x) || !std::isfinite(target.offset.y) || !std::isfinite(target.zoom) ||
      target.zoom <= 0.0F) {
    throw std::invalid_argument("HuxerUI NodeEditor target viewport must be finite with zoom > 0");
  }
  const auto session = LockSession(*this);
  if (!session) {
    return;
  }
  const Viewport clamped = session->config.constraints.Clamp(target, session->viewport_size);
  session->BeginCameraAnimation(clamped, animation);
}

void NodeEditorController::FitView(float padding, AnimationSpec animation) const {
  const auto target = ComputeFitViewport(padding);
  if (target.has_value()) {
    AnimateTo(*target, std::move(animation));
  }
}

void NodeEditorController::FocusNodes(std::span<const std::string> node_ids, float padding,
                                      AnimationSpec animation) const {
  const auto target = ComputeFitViewport(node_ids, padding);
  if (target.has_value()) {
    AnimateTo(*target, std::move(animation));
  }
}

void NodeEditorController::CenterOn(Point world_point, std::optional<float> zoom, AnimationSpec animation) const {
  if (!std::isfinite(world_point.x) || !std::isfinite(world_point.y)) {
    throw std::invalid_argument("HuxerUI NodeEditor CenterOn point must be finite");
  }
  if (zoom.has_value() && (!std::isfinite(*zoom) || *zoom <= 0.0F)) {
    throw std::invalid_argument("HuxerUI NodeEditor CenterOn zoom must be finite and positive");
  }
  const auto session = LockSession(*this);
  if (!session || !session->has_viewport_geometry) {
    return;
  }
  const float target_zoom = zoom.value_or(session->config.viewport.zoom);
  const Point vp_center{session->viewport_size.width * 0.5F, session->viewport_size.height * 0.5F};
  const Viewport target{
      .offset = {vp_center.x - world_point.x * target_zoom, vp_center.y - world_point.y * target_zoom},
      .zoom = target_zoom,
  };
  AnimateTo(target, std::move(animation));
}

void NodeEditorController::CancelAnimation() const noexcept {
  const auto session = LockSession(*this);
  if (session) {
    session->CancelCameraAnimation();
  }
}

NodeEditorController UseNodeEditorController(const std::source_location& location) {
  auto binding = UseState(std::make_shared<detail::ControllerBinding>(), location);
  return detail::EditorAccess::MakeController(binding.Get());
}

} // namespace huxerui::nodeeditor
