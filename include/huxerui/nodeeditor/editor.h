#pragma once

/// @file
/// @brief Declarative NodeEditor view, NodeRenderContext, and optional NodeCard helper.
///
/// NodeEditor renders a controlled infinite canvas with arbitrary embedded HuxerUI Views inside
/// nodes, port anchoring, routed Bezier/SmoothStep/Straight edges, marquee selection, grid
/// snapping, hysteresis viewport culling, and an optional minimap overlay.

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include <huxerui/nodeeditor/controller.h>
#include <huxerui/nodeeditor/events.h>
#include <huxerui/nodeeditor/style.h>
#include <huxerui/nodeeditor/types.h>
#include <huxerui/resource.h>
#include <huxerui/state.h>
#include <huxerui/view.h>

namespace huxerui::nodeeditor {

namespace detail {
struct EditorConfig;
struct EditorSession;
struct NodeRenderBinding;
struct EditorAccess;
} // namespace detail

/// @brief Borrowed rendering context passed to NodeViewFactory for each mounted node.
///
/// Use this context only during the synchronous NodeViewFactory invocation; Views returned by
/// Port() and DragHandle() retain their own bindings independently after the call returns.
/// @code{.cpp}
/// View RenderMathNode(const NodeRenderContext& ctx) {
///   return Column {
///       ctx.DragHandle(Text("Multiply").With(Padding(8.0F))),
///       Row {
///           ctx.Port("a"),
///           Text("A"),
///           Spacer(),
///           Text("Out"),
///           ctx.Port("out"),
///       }.With(Spacing(6.0F), CrossAlign(CrossAxisAlignment::Center)),
///   };
/// }
/// @endcode
class NodeRenderContext final {
public:
  NodeRenderContext(const NodeRenderContext&) = delete;
  NodeRenderContext& operator=(const NodeRenderContext&) = delete;

  /// @brief Returns the NodeSpec currently being composed.
  /// @return Borrowed reference valid for the duration of the NodeViewFactory call.
  const NodeSpec& Node() const noexcept;

  /// @brief Reports whether this node is present in the current controlled GraphSelection.
  /// @return True when selected.
  bool Selected() const noexcept;

  /// @brief Reports whether a hover-capable pointer is currently over this node.
  /// @return True when hovered.
  bool Hovered() const noexcept;

  /// @brief Reports whether this node is currently participating in an active move or resize drag.
  /// @return True when being dragged or resized.
  bool Dragging() const noexcept;

  /// @brief Reports whether the enclosing NodeEditor holds keyboard focus while this node is selected.
  /// @return True when focused.
  bool Focused() const noexcept;

  /// @brief Returns the active viewport zoom factor.
  /// @return Current positive finite zoom level (1.0F equals 100%).
  float Zoom() const noexcept;

  /// @brief Returns the resolved active NodeEditorStyle for styling custom node chrome consistently.
  /// @return Borrowed style reference valid for the duration of the factory call.
  const NodeEditorStyle& Style() const noexcept;

  /// @brief Creates an interactive default port dot View bound to port_id on this node.
  ///
  /// The returned View reports its exact measured center in world coordinates, supports hover
  /// feedback and magnetic snapping, and initiates wire drags when dragged.
  /// @param port_id Identifier of a PortSpec declared on Node().ports.
  /// @return Interactive port anchor View.
  /// @throws std::invalid_argument If port_id is empty or absent from Node().ports.
  View Port(std::string_view port_id) const;

  /// @brief Wraps a custom visual View as the interactive anchor for port_id on this node.
  /// @param port_id Identifier of a PortSpec declared on Node().ports.
  /// @param visual Nonempty custom View painted for the port handle.
  /// @return Wrapped interactive port anchor View.
  /// @throws std::invalid_argument If port_id is absent from Node().ports or visual is empty.
  View Port(std::string_view port_id, View visual) const;

  /// @brief Marks content as an explicit drag handle for moving this node.
  ///
  /// When at least one DragHandle is declared inside a node, dragging outside those handles does
  /// not initiate node movement. When no DragHandle is declared, any non-interactive area of the
  /// node body can drag the node while embedded controls (Button, TextField, Slider, Select) still
  /// receive pointer input normally.
  /// @param content Nonempty View representing the draggable region, such as a header bar.
  /// @return Wrapped drag-handle View.
  /// @throws std::invalid_argument If content is empty.
  View DragHandle(View content) const;

private:
  explicit NodeRenderContext(const detail::NodeRenderBinding& binding) noexcept : binding_(binding) {}

  const detail::NodeRenderBinding& binding_;

  friend struct detail::EditorAccess;
};

/// @brief Declarative factory producing one nonempty HuxerUI View for each mounted node.
///
/// The factory may be invoked repeatedly as nodes enter the viewport or when graph/selection state
/// changes. Keep it pure and declarative; capture application state handles by value.
using NodeViewFactory = std::function<View(const NodeRenderContext&)>;

/// @brief Convenience helper rendering a themed node card with header drag handle, port rows, and custom body.
///
/// Applications are never required to use NodeCard; NodeViewFactory may return any arbitrary View
/// hierarchy using NodeRenderContext::Port() and NodeRenderContext::DragHandle() directly.
/// @param ctx Active NodeRenderContext passed to NodeViewFactory.
/// @param title Title text displayed in the draggable header bar.
/// @param body Optional custom HuxerUI View embedded inside the card body below the ports.
/// @return Composed node card View styled with ctx.Style().
View NodeCard(const NodeRenderContext& ctx, StringVariant title, View body = {});

/// @brief Controlled infinite-canvas node graph editor View for HuxerUI.
///
/// Supply finite layout constraints through a parent layout or `.With(Frame{...})` / `.With(Grow())`.
/// All graph mutations, selection changes, and camera updates are proposed through NodeEditorEvents;
/// write accepted proposals back to application-owned State to apply them.
///
/// Configure NodeEditor-specific fluent methods before View::On(), View::With(), or View::Key().
/// @code{.cpp}
/// [[huxerui::composable]]
/// View WorkflowCanvas() {
///   auto graph = UseState(MakeInitialGraph());
///   auto viewport = UseState(huxerui::nodeeditor::Viewport{});
///   auto selection = UseState(huxerui::nodeeditor::GraphSelection{});
///
///   return huxerui::nodeeditor::NodeEditor(graph, viewport, [](const NodeRenderContext& ctx) {
///       return NodeCard(ctx, ctx.Node().id);
///   })
///       .Selection(selection)
///       .Grid({.pattern = GridPattern::Dots, .snap_to_grid = true})
///       .Minimap({.visible = true})
///       .OnViewportChanged([viewport](const ViewportChangeEvent& e) { viewport = e.viewport; })
///       .OnSelectionChanged([selection](const SelectionChangeEvent& e) { selection = e.selection; })
///       .With(Grow());
/// }
/// @endcode
class NodeEditor final : public huxerui::detail::TypedView<NodeEditor> {
public:
  /// @brief Constructs a NodeEditor from an explicit GraphSnapshot, Viewport, and node View factory.
  /// @param graph Current graph snapshot containing unique nodes and edges.
  /// @param viewport Current controlled camera offset and positive finite zoom.
  /// @param node_factory Nonempty factory creating a View for each mounted visible node.
  /// @throws std::invalid_argument If viewport is invalid, node_factory is empty, or node/edge IDs are invalid.
  NodeEditor(GraphSnapshot graph, Viewport viewport, NodeViewFactory node_factory);

  /// @brief Constructs a NodeEditor reading controlled GraphSnapshot and Viewport from HuxerUI State cells.
  /// @param graph Observable graph snapshot State.
  /// @param viewport Observable camera Viewport State.
  /// @param node_factory Nonempty factory creating a View for each mounted visible node.
  /// @throws std::invalid_argument If viewport is invalid, node_factory is empty, or node/edge IDs are invalid.
  NodeEditor(const State<GraphSnapshot>& graph, const State<Viewport>& viewport, NodeViewFactory node_factory)
      : NodeEditor(graph.Get(), viewport.Get(), std::move(node_factory)) {}

  /// @brief Sets the current controlled node and edge selection snapshot.
  /// @param selection Controlled GraphSelection value.
  /// @return Updated NodeEditor declaration for chaining.
  NodeEditor Selection(GraphSelection selection) &&;

  /// @brief Sets the current controlled selection from a HuxerUI State cell.
  /// @param selection Observable GraphSelection State.
  /// @return Updated NodeEditor declaration for chaining.
  NodeEditor Selection(const State<GraphSelection>& selection) && {
    return std::move(*this).Selection(selection.Get());
  }

  /// @brief Connects a composition-retained NodeEditorController for layout queries and camera helpers.
  /// @param controller Handle created by UseNodeEditorController().
  /// @return Updated NodeEditor declaration for chaining.
  NodeEditor Controller(NodeEditorController controller) &&;

  /// @brief Configures zoom limits and optional world-space pan boundaries.
  /// @param constraints Valid zoom and boundary constraints.
  /// @return Updated NodeEditor declaration for chaining.
  /// @throws std::invalid_argument If min_zoom <= 0, max_zoom < min_zoom, or any value is non-finite.
  NodeEditor Constraints(ViewportConstraints constraints) &&;

  /// @brief Configures the infinite background grid and optional snap-to-grid interval.
  /// @param grid Valid GridOptions configuration.
  /// @return Updated NodeEditor declaration for chaining.
  /// @throws std::invalid_argument If spacing or snap_step is non-finite or non-positive.
  NodeEditor Grid(GridOptions grid) &&;

  /// @brief Configures the optional overview minimap overlay.
  /// @param minimap Valid MinimapOptions configuration.
  /// @return Updated NodeEditor declaration for chaining.
  /// @throws std::invalid_argument If minimap.size has non-positive or non-finite dimensions.
  NodeEditor Minimap(MinimapOptions minimap) &&;

  /// @brief Configures navigation presets, tools, hit tolerances, and culling margins.
  /// @param interaction Valid InteractionOptions configuration.
  /// @return Updated NodeEditor declaration for chaining.
  /// @throws std::invalid_argument If tolerances, sensitivity, or culling margins are invalid.
  NodeEditor Interaction(InteractionOptions interaction) &&;

  /// @brief Sets the default routing style used for edges whose EdgeSpec::routing is unset.
  /// @param routing Default EdgeRouting algorithm.
  /// @return Updated NodeEditor declaration for chaining.
  NodeEditor DefaultEdgeRouting(EdgeRouting routing) &&;

  /// @brief Installs a synchronous predicate controlling live port compatibility feedback and snapping.
  /// @param validator Callback returning true when a ConnectionProposal is allowed; empty clears custom filtering.
  /// @return Updated NodeEditor declaration for chaining.
  NodeEditor CanConnect(ConnectionValidator validator) &&;

  /// @brief Overrides the active theme-derived NodeEditorStyle for this editor instance.
  /// @param style Explicit visual style tokens.
  /// @return Updated NodeEditor declaration for chaining.
  NodeEditor Style(NodeEditorStyle style) &&;

  /// @brief Sets the accessible container label published in the semantic tree.
  /// @param accessible_label Literal or localized label describing the canvas.
  /// @return Updated NodeEditor declaration for chaining.
  NodeEditor Label(StringVariant accessible_label) &&;

  /// @brief Handles NodeEditorEvents::ViewportChanged camera proposals.
  /// @param handler Callback compatible with `void(const ViewportChangeEvent&)`.
  /// @return Updated NodeEditor declaration for chaining.
  template <class Function> NodeEditor OnViewportChanged(Function&& handler) && {
    return std::move(*this).template On<NodeEditorEvents::ViewportChanged>(std::forward<Function>(handler));
  }

  /// @brief Handles NodeEditorEvents::NodesMoveRequested position proposals.
  /// @param handler Callback compatible with `void(const NodesMoveEvent&)`.
  /// @return Updated NodeEditor declaration for chaining.
  template <class Function> NodeEditor OnNodesMoveRequested(Function&& handler) && {
    return std::move(*this).template On<NodeEditorEvents::NodesMoveRequested>(std::forward<Function>(handler));
  }

  /// @brief Handles NodeEditorEvents::NodeResizeRequested bounds proposals.
  /// @param handler Callback compatible with `void(const NodeResizeEvent&)`.
  /// @return Updated NodeEditor declaration for chaining.
  template <class Function> NodeEditor OnNodeResizeRequested(Function&& handler) && {
    return std::move(*this).template On<NodeEditorEvents::NodeResizeRequested>(std::forward<Function>(handler));
  }

  /// @brief Handles NodeEditorEvents::SelectionChanged selection proposals.
  /// @param handler Callback compatible with `void(const SelectionChangeEvent&)`.
  /// @return Updated NodeEditor declaration for chaining.
  template <class Function> NodeEditor OnSelectionChanged(Function&& handler) && {
    return std::move(*this).template On<NodeEditorEvents::SelectionChanged>(std::forward<Function>(handler));
  }

  /// @brief Handles NodeEditorEvents::ConnectionRequested edge creation and reconnection proposals.
  /// @param handler Callback compatible with `void(const ConnectionProposal&)`.
  /// @return Updated NodeEditor declaration for chaining.
  template <class Function> NodeEditor OnConnectionRequested(Function&& handler) && {
    return std::move(*this).template On<NodeEditorEvents::ConnectionRequested>(std::forward<Function>(handler));
  }

  /// @brief Handles NodeEditorEvents::ConnectionDroppedOnCanvas notifications.
  /// @param handler Callback compatible with `void(const ConnectionPreviewEvent&)`.
  /// @return Updated NodeEditor declaration for chaining.
  template <class Function> NodeEditor OnConnectionDroppedOnCanvas(Function&& handler) && {
    return std::move(*this).template On<NodeEditorEvents::ConnectionDroppedOnCanvas>(std::forward<Function>(handler));
  }

  /// @brief Handles NodeEditorEvents::ConnectionPreviewChanged live wiring observations.
  /// @param handler Callback compatible with `void(const ConnectionPreviewEvent&)`.
  /// @return Updated NodeEditor declaration for chaining.
  template <class Function> NodeEditor OnConnectionPreviewChanged(Function&& handler) && {
    return std::move(*this).template On<NodeEditorEvents::ConnectionPreviewChanged>(std::forward<Function>(handler));
  }

  /// @brief Handles NodeEditorEvents::DeleteRequested deletion proposals.
  /// @param handler Callback compatible with `void(const DeleteRequestEvent&)`.
  /// @return Updated NodeEditor declaration for chaining.
  template <class Function> NodeEditor OnDeleteRequested(Function&& handler) && {
    return std::move(*this).template On<NodeEditorEvents::DeleteRequested>(std::forward<Function>(handler));
  }

  /// @brief Handles NodeEditorEvents::ContextMenuRequested requests.
  /// @param handler Callback compatible with `void(const HitResult&)`.
  /// @return Updated NodeEditor declaration for chaining.
  template <class Function> NodeEditor OnContextMenuRequested(Function&& handler) && {
    return std::move(*this).template On<NodeEditorEvents::ContextMenuRequested>(std::forward<Function>(handler));
  }

  /// @brief Handles NodeEditorEvents::DoubleClick notifications.
  /// @param handler Callback compatible with `void(const HitResult&)`.
  /// @return Updated NodeEditor declaration for chaining.
  template <class Function> NodeEditor OnDoubleClick(Function&& handler) && {
    return std::move(*this).template On<NodeEditorEvents::DoubleClick>(std::forward<Function>(handler));
  }

  /// @brief Handles NodeEditorEvents::HoverChanged observations.
  /// @param handler Callback compatible with `void(const HitResult&)`.
  /// @return Updated NodeEditor declaration for chaining.
  template <class Function> NodeEditor OnHoverChanged(Function&& handler) && {
    return std::move(*this).template On<NodeEditorEvents::HoverChanged>(std::forward<Function>(handler));
  }

private:
  explicit NodeEditor(std::shared_ptr<detail::EditorConfig> config);

  void SyncConfiguration();

  std::shared_ptr<detail::EditorConfig> config_;
};

} // namespace huxerui::nodeeditor
