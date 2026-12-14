#pragma once

/// @file
/// @brief Optional layout-query and animated camera helper handle for HuxerUI::NodeEditor.
///
/// NodeEditorController never bypasses the controlled Viewport model. Geometry queries inspect the
/// latest committed layout, and camera helpers propose smooth updates through
/// NodeEditorEvents::ViewportChanged so application-owned Viewport state stays authoritative.

#include <memory>
#include <optional>
#include <source_location>
#include <span>
#include <string>
#include <string_view>

#include <huxerui/animation.h>
#include <huxerui/geometry.h>
#include <huxerui/nodeeditor/types.h>

namespace huxerui::nodeeditor {

namespace detail {
struct ControllerBinding;
struct EditorAccess;
} // namespace detail

/// @brief Copyable handle connected to a mounted NodeEditor for geometry queries and camera helpers.
///
/// Default-constructed handles are unbound and safe to hold outside an active composition. Create a
/// composition-retained handle with UseNodeEditorController() and attach it through
/// NodeEditor::Controller().
/// @code{.cpp}
/// auto controller = huxerui::nodeeditor::UseNodeEditorController();
/// return Column {
///     Button("Fit View").OnClick([controller] { controller.FitView(48.0F); }),
///     NodeEditor(graph, viewport, RenderNode)
///         .Controller(controller)
///         .OnViewportChanged([viewport](const ViewportChangeEvent& e) { viewport = e.viewport; }),
/// };
/// @endcode
class NodeEditorController final {
public:
  NodeEditorController() noexcept = default;

  /// @brief Reports whether this handle owns an active controller binding.
  /// @return True if created by UseNodeEditorController(), false for a default-constructed handle.
  explicit operator bool() const noexcept {
    return static_cast<bool>(binding_);
  }

  /// @brief Returns the latest committed editor viewport dimensions in logical DIPs.
  /// @return Viewport size when mounted and measured, or std::nullopt if unbound or unmeasured.
  std::optional<Size> ViewportSize() const noexcept;

  /// @brief Returns the currently visible world-space rectangle derived from the latest Viewport and size.
  /// @return Visible world rectangle in DIPs, or std::nullopt if unbound or unmeasured.
  std::optional<Rect> VisibleWorldRect() const noexcept;

  /// @brief Returns the union world-space bounding box of all nodes in the current GraphSnapshot.
  /// @return Tight graph bounds in world DIPs, or std::nullopt if unbound or the graph has no nodes.
  std::optional<Rect> GraphWorldBounds() const noexcept;

  /// @brief Returns the latest resolved world-space bounds of a specific node.
  /// @param node_id Borrowed node identifier to query.
  /// @return World bounds using measured layout when available, or std::nullopt if not found.
  std::optional<Rect> NodeWorldBounds(std::string_view node_id) const noexcept;

  /// @brief Returns the latest resolved world-space center of a specific port.
  /// @param port Node and port identifier pair to query.
  /// @return World center using measured PortAnchor geometry when cached, or std::nullopt if absent.
  std::optional<Point> PortWorldPosition(const PortRef& port) const noexcept;

  /// @brief Computes a Viewport that frames the entire graph inside the current editor viewport.
  /// @param padding Uniform inset margin in viewport DIPs on all sides.
  /// @return Target Viewport clamped to active ViewportConstraints, or std::nullopt if unavailable.
  std::optional<Viewport> ComputeFitViewport(float padding = 48.0F) const noexcept;

  /// @brief Computes a Viewport that frames the specified subset of nodes inside the current viewport.
  /// @param node_ids Borrowed span of node identifiers to frame; absent IDs are ignored.
  /// @param padding Uniform inset margin in viewport DIPs on all sides.
  /// @return Target Viewport clamped to active ViewportConstraints, or std::nullopt if no listed nodes exist.
  std::optional<Viewport> ComputeFitViewport(std::span<const std::string> node_ids,
                                             float padding = 48.0F) const noexcept;

  /// @brief Starts a controlled animated camera transition toward target.
  ///
  /// Intermediate and final frames emit NodeEditorEvents::ViewportChanged with
  /// ViewportChangeSource::Programmatic. Any user pan or zoom input cancels the animation immediately.
  /// @param target Desired destination Viewport (clamped to active ViewportConstraints).
  /// @param animation Timing policy; SnapSpec or reduced motion resolves on the next frame.
  /// @throws std::invalid_argument If target contains non-finite values or non-positive zoom.
  void AnimateTo(Viewport target, AnimationSpec animation = TweenSpec{0.22, Easing::EaseOut}) const;

  /// @brief Animates the camera to frame all nodes in the current graph.
  /// @param padding Uniform inset margin in viewport DIPs on all sides.
  /// @param animation Timing policy used for the transition.
  void FitView(float padding = 48.0F, AnimationSpec animation = TweenSpec{0.22, Easing::EaseOut}) const;

  /// @brief Animates the camera to frame a subset of nodes in the current graph.
  /// @param node_ids Borrowed span of node identifiers to frame.
  /// @param padding Uniform inset margin in viewport DIPs on all sides.
  /// @param animation Timing policy used for the transition.
  void FocusNodes(std::span<const std::string> node_ids, float padding = 48.0F,
                  AnimationSpec animation = TweenSpec{0.22, Easing::EaseOut}) const;

  /// @brief Animates the camera so world_point sits at the center of the editor viewport.
  /// @param world_point World-space point to center on screen.
  /// @param zoom Optional destination zoom; preserves the current zoom when empty.
  /// @param animation Timing policy used for the transition.
  /// @throws std::invalid_argument If world_point or zoom is non-finite, or zoom <= 0.
  void CenterOn(Point world_point, std::optional<float> zoom = std::nullopt,
                AnimationSpec animation = TweenSpec{0.22, Easing::EaseOut}) const;

  /// @brief Cancels any currently running programmatic camera animation without modifying Viewport.
  void CancelAnimation() const noexcept;

  bool operator==(const NodeEditorController&) const = default;

private:
  explicit NodeEditorController(std::shared_ptr<detail::ControllerBinding> binding)
      : binding_(std::move(binding)) {}

  std::shared_ptr<detail::ControllerBinding> binding_;

  friend NodeEditorController UseNodeEditorController(const std::source_location&);
  friend struct detail::EditorAccess;
};

/// @brief Creates or retrieves a composition-retained NodeEditorController at this call site.
/// @param location Composition hook identity; normally supplied automatically by the compiler.
/// @return Copyable NodeEditorController bound to the enclosing composition scope.
/// @throws std::logic_error If called outside an active HuxerUI composition.
NodeEditorController UseNodeEditorController(
    const std::source_location& location = std::source_location::current());

} // namespace huxerui::nodeeditor
