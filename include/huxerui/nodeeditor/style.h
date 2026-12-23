#pragma once

/// @file
/// @brief Grid, minimap, interaction, and theme-aware style configuration for HuxerUI::NodeEditor.

#include <cstdint>
#include <functional>
#include <optional>

#include <huxerui/color.h>
#include <huxerui/geometry.h>
#include <huxerui/nodeeditor/types.h>
#include <huxerui/paint.h>
#include <huxerui/theme.h>

namespace huxerui::nodeeditor {

/// @brief Visual pattern painted on the infinite background canvas.
enum class GridPattern {
  /// Paints only the solid or gradient canvas background.
  None,
  /// Paints dot intersections at each grid step.
  Dots,
  /// Paints continuous horizontal and vertical grid lines.
  Lines,
  /// Paints small crosshair ticks at each grid intersection.
  Crosses,
};

/// @brief Infinite background grid appearance and node-drag snapping configuration.
struct GridOptions {
  /// Background pattern rendered behind edges and nodes.
  GridPattern pattern = GridPattern::Dots;
  /// Base grid interval in world DIPs. Must be finite and strictly positive.
  float spacing = 24.0F;
  /// Emphasizes every Nth line or dot as a major grid mark; zero disables major emphasis.
  std::uint32_t major_every = 5;
  /// Whether interactive node moves and resizes snap to multiples of snap_step.
  bool snap_to_grid = false;
  /// Quantization interval in world DIPs used when snap_to_grid is enabled. Must be finite and positive.
  float snap_step = 12.0F;
  /// Automatically merges minor grid subdivisions at low zoom to prevent visual moire.
  bool adaptive_lod = true;

  bool operator==(const GridOptions&) const = default;
};

/// @brief Corner placement of the optional minimap overlay within the editor viewport.
enum class MinimapPlacement {
  TopLeft,
  TopRight,
  BottomLeft,
  BottomRight,
};

/// @brief Configuration for the optional interactive overview minimap.
struct MinimapOptions {
  /// Controls whether the minimap overlay is mounted and painted.
  bool visible = false;
  /// Corner of the editor viewport where the minimap is anchored.
  MinimapPlacement placement = MinimapPlacement::BottomRight;
  /// Outer size of the minimap card in viewport DIPs. Must have positive finite dimensions.
  Size size{180.0F, 120.0F};
  /// Margin between the minimap and the viewport edges in DIPs.
  EdgeInsets margin = EdgeInsets::All(16.0F);
  /// Enables click-to-jump and drag-lens-to-pan camera control from the minimap.
  bool interactive = true;
  /// Draws simplified straight edge segments beneath nodes inside the minimap.
  bool show_edges = false;
  /// Optional per-node color override callback receiving the NodeSpec and whether it is selected.
  std::function<std::optional<Color>(const NodeSpec&, bool)> node_color;
};

/// @brief Primary wheel and trackpad navigation convention.
enum class NavigationMode {
  /// Wheel zooms directly around the cursor; middle-drag or Space+left-drag pans; trackpad pinch zooms.
  CanvasZoomWheel,
  /// Wheel and two-finger scroll pan; Ctrl/Cmd+wheel and trackpad pinch zoom around the cursor.
  TrackpadPanAndPinch,
};

/// @brief Behavior of primary-button dragging on empty canvas background.
enum class CanvasTool {
  /// Primary drag on empty canvas performs marquee box selection (single-finger touch still pans).
  Select,
  /// Primary drag on empty canvas pans the camera directly.
  Pan,
};

/// @brief Interaction, hit-testing, and viewport-culling tuning parameters.
struct InteractionOptions {
  /// Wheel and trackpad navigation preset.
  NavigationMode navigation_mode = NavigationMode::CanvasZoomWheel;
  /// Default tool for primary-button drags on empty canvas.
  CanvasTool primary_tool = CanvasTool::Select;
  /// Enables rubber-band marquee selection on empty canvas.
  bool allow_marquee_select = true;
  /// Enables dragging an existing edge's endpoint to reconnect it to another port.
  bool allow_edge_reconnect = true;
  /// Enables keyboard shortcuts (Delete/Backspace, Ctrl/Cmd+A, Escape, Arrow nudges, +/-/0 zoom, Space pan).
  bool allow_keyboard_shortcuts = true;
  /// Temporarily elevates selected or actively dragged nodes above peers sharing the same z_index.
  bool elevate_selected_nodes = true;
  /// Screen-space magnetic snap radius in DIPs when hovering near candidate target ports during wiring.
  float port_snap_radius_screen = 18.0F;
  /// Screen-space distance tolerance in DIPs for clicking or hovering an edge on desktop pointers.
  float edge_hit_tolerance_screen = 7.0F;
  /// Exponential sensitivity applied to vertical wheel deltas when zooming.
  float wheel_zoom_sensitivity = 0.0015F;
  /// World-space margin outside the viewport within which nodes are mounted.
  float cull_mount_margin = 160.0F;
  /// World-space hysteresis margin outside the viewport beyond which off-screen nodes unmount.
  float cull_unmount_margin = 320.0F;

  bool operator==(const InteractionOptions&) const = default;
};

/// @brief Visual tokens for the canvas, grid, edges, ports, marquee box, node cards, and minimap.
///
/// NodeEditorStyle satisfies huxerui::EnvironmentValue and can be installed globally via
/// ThemeDefinition::Set() or scoped via ProvideEnvironment(), or overridden per editor via
/// NodeEditor::Style().
/// @code{.cpp}
/// huxerui::ThemeDefinition theme = huxerui::HuxerDarkThemeDefinition();
/// auto style = huxerui::nodeeditor::NodeEditorStyle::FromTheme(huxerui::HuxerDarkThemeSpec());
/// style.edge_stroke_width = 2.5F;
/// theme.Set(style);
/// @endcode
struct NodeEditorStyle {
  VisualFill canvas_background = Color::Rgb(246, 248, 250);
  Color grid_minor_color = Color::Rgb(87, 96, 106, 0.16F);
  Color grid_major_color = Color::Rgb(87, 96, 106, 0.30F);
  Color edge_color = Color::Rgb(108, 118, 130);
  Color edge_selected_color = Color::Rgb(31, 111, 235);
  Color edge_hover_color = Color::Rgb(56, 132, 244);
  Color edge_preview_valid_color = Color::Rgb(26, 158, 92);
  Color edge_preview_invalid_color = Color::Rgb(207, 34, 46);
  Color edge_label_background = Color::Rgb(255, 255, 255, 0.94F);
  Color edge_label_border = Color::Rgb(87, 96, 106, 0.28F);
  Color edge_label_foreground = Color::Rgb(31, 35, 40);
  float edge_stroke_width = 2.0F;
  float edge_selected_stroke_width = 2.8F;
  /// Minimum stroke width in viewport DIPs so edges remain visible when zoomed far out.
  float edge_min_screen_stroke_width = 1.0F;
  Color port_fill = Color::White();
  Color port_border = Color::Rgb(87, 96, 106);
  Color port_connected_fill = Color::Rgb(31, 111, 235);
  Color port_hover_fill = Color::Rgb(56, 132, 244);
  float port_radius = 5.5F;
  float port_border_width = 1.75F;
  Color marquee_fill = Color::Rgb(31, 111, 235, 0.14F);
  Color marquee_border = Color::Rgb(31, 111, 235, 0.85F);
  float marquee_border_width = 1.25F;
  Color node_background = Color::White();
  Color node_header_background = Color::Rgb(239, 241, 243);
  Color node_border = Color::Rgb(87, 96, 106, 0.32F);
  Color node_selected_border = Color::Rgb(31, 111, 235);
  Color node_title_foreground = Color::Rgb(31, 35, 40);
  Color node_port_label_foreground = Color::Rgb(87, 96, 106);
  float node_corner_radius = 10.0F;
  float node_border_width = 1.0F;
  float node_selected_border_width = 2.0F;
  Color resize_handle_color = Color::Rgb(87, 96, 106, 0.55F);
  Color minimap_background = Color::Rgb(255, 255, 255, 0.90F);
  Color minimap_border = Color::Rgb(87, 96, 106, 0.28F);
  Color minimap_node_fill = Color::Rgb(140, 149, 159, 0.75F);
  Color minimap_node_selected_fill = Color::Rgb(31, 111, 235, 0.92F);
  Color minimap_edge_color = Color::Rgb(108, 118, 130, 0.45F);
  Color minimap_viewport_fill = Color::Rgb(31, 111, 235, 0.12F);
  Color minimap_viewport_border = Color::Rgb(31, 111, 235, 0.78F);
  CornerRadii minimap_corner_radii{8.0F};

  /// @brief Returns the baseline light style before theme-specific resolution.
  /// @return Default NodeEditorStyle value.
  static NodeEditorStyle Default();

  /// @brief Derives a complete NodeEditorStyle palette from a HuxerUI ThemeSpec.
  /// @param theme Active light or dark ThemeSpec (Huxer or Material).
  /// @return Theme-adapted NodeEditorStyle value.
  static NodeEditorStyle FromTheme(const ThemeSpec& theme);

  bool operator==(const NodeEditorStyle&) const = default;
};

} // namespace huxerui::nodeeditor
