#include <huxerui/huxerui.h>
#include <huxerui/nodeeditor.h>
#include <huxerui/testing/ui_test.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

using namespace huxerui;
using huxerui::testing::UiSelector;
using huxerui::testing::UiTest;
using huxerui::testing::UiTestOptions;
namespace ne = huxerui::nodeeditor;

namespace {

void Check(bool condition, const char* message) {
  if (!condition) {
    throw std::runtime_error(message);
  }
}

bool Approx(float a, float b, float eps = 1.5F) {
  return std::fabs(a - b) <= eps;
}

UiTestOptions DefaultViewport() {
  return {.viewport = {960.0F, 640.0F}};
}

ne::GraphSnapshot MakeTwoNodeGraph() {
  ne::GraphSnapshot graph;
  graph.nodes.push_back(ne::NodeSpec{
      .id = "n1",
      .position = {100.0F, 120.0F},
      .size = Size{180.0F, 110.0F},
      .estimated_size = {180.0F, 110.0F},
      .ports = {ne::PortSpec::Output("out", "float", "Out")},
      .resizable = true,
      .min_size = {100.0F, 80.0F},
      .accessible_label = "Node One",
  });
  graph.nodes.push_back(ne::NodeSpec{
      .id = "n2",
      .position = {420.0F, 140.0F},
      .size = Size{180.0F, 110.0F},
      .estimated_size = {180.0F, 110.0F},
      .ports = {ne::PortSpec::Input("in", "float", "In"), ne::PortSpec::Input("bad", "string", "Text")},
      .accessible_label = "Node Two",
  });
  return graph;
}

struct EmbeddedFixture {
  int button_clicks = 0;
  int move_events = 0;
  bool dark = false;
};

std::shared_ptr<EmbeddedFixture> g_embedded_fixture;

[[huxerui::composable]] View EmbeddedControlsView() {
  auto fixture = g_embedded_fixture;
  auto graph = UseState(MakeTwoNodeGraph());
  auto viewport = UseState(ne::Viewport{});
  View view = ne::NodeEditor(graph, viewport, [fixture](const ne::NodeRenderContext& ctx) -> View {
                if (ctx.Node().id == "n1") {
                  return ne::NodeCard(
                      ctx, "Interactive Node",
                      Button("Run").Key("inner-btn").OnClick([fixture] { ++fixture->button_clicks; }));
                }
                return ne::NodeCard(ctx, "Target Node");
              })
                  .OnNodesMoveRequested([fixture](const ne::NodesMoveEvent&) { ++fixture->move_events; })
                  .With(Grow());
  return fixture->dark ? View(HuxerDarkTheme{std::move(view)}) : View(HuxerTheme{std::move(view)});
}

struct CameraFixture {
  ne::Viewport latest_vp;
  ne::ViewportChangeSource last_source = ne::ViewportChangeSource::PointerPan;
  ne::NavigationMode mode = ne::NavigationMode::CanvasZoomWheel;
  ne::Viewport initial_vp{};
};

std::shared_ptr<CameraFixture> g_camera_fixture;

[[huxerui::composable]] View CameraTestView() {
  auto fixture = g_camera_fixture;
  auto graph = UseState(MakeTwoNodeGraph());
  auto viewport = UseState(fixture->initial_vp);
  fixture->latest_vp = viewport.Get();
  return HuxerTheme{
      ne::NodeEditor(graph, viewport, [](const ne::NodeRenderContext& ctx) {
        return ne::NodeCard(ctx, ctx.Node().id);
      })
          .Interaction({.navigation_mode = fixture->mode})
          .Constraints({.min_zoom = 0.25F, .max_zoom = 3.0F})
          .OnViewportChanged([fixture, viewport](const ne::ViewportChangeEvent& event) {
            fixture->last_source = event.source;
            viewport = event.viewport;
            fixture->latest_vp = event.viewport;
          })
          .With(Grow()),
  };
}

struct EditFixture {
  ne::GraphSnapshot latest_graph;
  ne::GraphSelection latest_selection;
  ne::DeleteRequestEvent last_delete;
  bool got_commit_move = false;
  bool got_resize = false;
};

std::shared_ptr<EditFixture> g_edit_fixture;

[[huxerui::composable]] View EditTestView() {
  auto fixture = g_edit_fixture;
  auto graph = UseState(MakeTwoNodeGraph());
  auto viewport = UseState(ne::Viewport{});
  auto selection = UseState(ne::GraphSelection{});
  fixture->latest_graph = graph.Get();
  fixture->latest_selection = selection.Get();

  return HuxerTheme{
      ne::NodeEditor(graph, viewport, [](const ne::NodeRenderContext& ctx) {
        return ne::NodeCard(ctx, ctx.Node().id);
      })
          .Selection(selection)
          .Grid({.pattern = ne::GridPattern::Dots, .snap_to_grid = true, .snap_step = 20.0F})
          .OnSelectionChanged([fixture, selection](const ne::SelectionChangeEvent& event) {
            selection = event.selection;
            fixture->latest_selection = event.selection;
          })
          .OnNodesMoveRequested([fixture, graph](const ne::NodesMoveEvent& event) {
            if (event.phase == ne::DragPhase::Committed) {
              fixture->got_commit_move = true;
            }
            graph.Update([&event](ne::GraphSnapshot& next) {
              for (const ne::NodePositionProposal& p : event.nodes) {
                for (ne::NodeSpec& n : next.nodes) {
                  if (n.id == p.node_id) {
                    n.position = p.position;
                  }
                }
              }
            });
            fixture->latest_graph = graph.Get();
          })
          .OnNodeResizeRequested([fixture, graph](const ne::NodeResizeEvent& event) {
            if (event.phase == ne::DragPhase::Committed) {
              fixture->got_resize = true;
            }
            graph.Update([&event](ne::GraphSnapshot& next) {
              for (ne::NodeSpec& n : next.nodes) {
                if (n.id == event.node_id) {
                  n.size = Size{event.world_bounds.width, event.world_bounds.height};
                }
              }
            });
            fixture->latest_graph = graph.Get();
          })
          .OnDeleteRequested([fixture](const ne::DeleteRequestEvent& event) { fixture->last_delete = event; })
          .With(Grow()),
  };
}

struct WireFixture {
  ne::GraphSnapshot latest_graph;
  ne::GraphSelection latest_selection;
  ne::NodeEditorController controller;
  int dropped_count = 0;
  std::optional<std::string> last_replaced_edge;
};

std::shared_ptr<WireFixture> g_wire_fixture;

[[huxerui::composable]] View WireTestView() {
  auto fixture = g_wire_fixture;
  auto graph = UseState(MakeTwoNodeGraph());
  auto viewport = UseState(ne::Viewport{});
  auto selection = UseState(ne::GraphSelection{});
  auto controller = ne::UseNodeEditorController();
  fixture->controller = controller;
  fixture->latest_graph = graph.Get();
  fixture->latest_selection = selection.Get();

  return HuxerTheme{
      ne::NodeEditor(graph, viewport, [](const ne::NodeRenderContext& ctx) {
        return ne::NodeCard(ctx, ctx.Node().id);
      })
          .Selection(selection)
          .Controller(controller)
          .DefaultEdgeRouting(ne::EdgeRouting::Straight)
          .CanConnect([graph](const ne::ConnectionProposal& p) {
            const auto* s = graph.Get().FindPort(p.source);
            const auto* t = graph.Get().FindPort(p.target);
            return s != nullptr && t != nullptr && s->type_tag == t->type_tag;
          })
          .OnSelectionChanged([fixture, selection](const ne::SelectionChangeEvent& e) {
            selection = e.selection;
            fixture->latest_selection = e.selection;
          })
          .OnConnectionRequested([fixture, graph](const ne::ConnectionProposal& p) {
            fixture->last_replaced_edge = p.replaced_edge_id;
            graph.Update([&p](ne::GraphSnapshot& next) {
              if (p.replaced_edge_id.has_value()) {
                next.edges.erase(std::remove_if(next.edges.begin(), next.edges.end(),
                                                [&](const ne::EdgeSpec& e) {
                                                  return e.id == *p.replaced_edge_id;
                                                }),
                                 next.edges.end());
              }
              next.edges.push_back(ne::EdgeSpec{
                  .id = "edge-created-" + std::to_string(next.edges.size() + 1),
                  .source = p.source,
                  .target = p.target,
              });
            });
            fixture->latest_graph = graph.Get();
          })
          .OnConnectionDroppedOnCanvas([fixture](const ne::ConnectionPreviewEvent&) { ++fixture->dropped_count; })
          .With(Grow()),
  };
}

struct CullingFixture {
  ne::Viewport latest_vp;
  ne::ViewportChangeSource last_source = ne::ViewportChangeSource::PointerPan;
  ne::NodeEditorController controller;
};

std::shared_ptr<CullingFixture> g_culling_fixture;

[[huxerui::composable]] View CullingTestView() {
  auto fixture = g_culling_fixture;
  ne::GraphSnapshot initial;
  initial.nodes.push_back({.id = "near", .position = {100.0F, 100.0F}, .size = Size{160.0F, 90.0F}});
  initial.nodes.push_back({.id = "far", .position = {2600.0F, 1800.0F}, .size = Size{160.0F, 90.0F}});

  auto graph = UseState(std::move(initial));
  auto viewport = UseState(ne::Viewport{});
  auto controller = ne::UseNodeEditorController();
  fixture->controller = controller;
  fixture->latest_vp = viewport.Get();

  return HuxerTheme{
      ne::NodeEditor(graph, viewport, [](const ne::NodeRenderContext& ctx) {
        return ne::NodeCard(ctx, ctx.Node().id);
      })
          .Controller(controller)
          .Minimap({.visible = true, .placement = ne::MinimapPlacement::BottomRight, .size = {180.0F, 120.0F}})
          .Interaction({.cull_mount_margin = 100.0F, .cull_unmount_margin = 160.0F})
          .OnViewportChanged([fixture, viewport](const ne::ViewportChangeEvent& event) {
            fixture->last_source = event.source;
            viewport = event.viewport;
            fixture->latest_vp = event.viewport;
          })
          .With(Grow()),
  };
}

void TestEmbeddedControlsAndThemeSnapshots() {
  g_embedded_fixture = std::make_shared<EmbeddedFixture>();
  g_embedded_fixture->dark = false;
  const Application app_light(EmbeddedControlsView, {.show_debug_overlay = false});
  UiTest ui_light(app_light, DefaultViewport());
  const auto snap_light = ui_light.CaptureSnapshot();

  ui_light.Find(UiSelector::Key("inner-btn")).Tap();
  ui_light.Pump();
  Check(g_embedded_fixture->button_clicks == 1, "Embedded Button inside node must receive clicks");
  Check(g_embedded_fixture->move_events == 0, "Clicking embedded Button must not trigger node drag");

  g_embedded_fixture = std::make_shared<EmbeddedFixture>();
  g_embedded_fixture->dark = true;
  const Application app_dark(EmbeddedControlsView, {.show_debug_overlay = false});
  UiTest ui_dark(app_dark, DefaultViewport());
  Check(snap_light != ui_dark.CaptureSnapshot(), "Light and dark NodeEditor snapshots must differ");
}

void TestWheelZoomTrackpadAndTouchTransform() {
  auto fixture = std::make_shared<CameraFixture>();
  fixture->initial_vp = {.offset = {40.0F, 20.0F}, .zoom = 1.0F};
  fixture->mode = ne::NavigationMode::CanvasZoomWheel;
  g_camera_fixture = fixture;

  const Application app(CameraTestView, {.show_debug_overlay = false});
  UiTest ui(app, DefaultViewport());

  const Point cursor{300.0F, 240.0F};
  const Point world_before = fixture->latest_vp.ViewportToWorld(cursor);
  ui.SendScroll({.position = cursor, .delta_y = -120.0F});
  ui.Pump();

  Check(fixture->last_source == ne::ViewportChangeSource::WheelZoom,
        "CanvasZoomWheel scroll should emit WheelZoom");
  Check(fixture->latest_vp.zoom > 1.05F, "Wheel up should zoom in");
  const Point world_after = fixture->latest_vp.ViewportToWorld(cursor);
  Check(Approx(world_before.x, world_after.x, 0.5F) && Approx(world_before.y, world_after.y, 0.5F),
        "Wheel zoom must keep cursor world position fixed");

  const float zoom_before_pinch = fixture->latest_vp.zoom;
  ui.SendTransform({.phase = TransformInputPhase::Begin,
                    .position = {400.0F, 300.0F},
                    .device_kind = PointerDeviceKind::Trackpad});
  ui.SendTransform({.phase = TransformInputPhase::Update,
                    .position = {400.0F, 300.0F},
                    .pan = {20.0F, -10.0F},
                    .scale = 1.25F,
                    .device_kind = PointerDeviceKind::Trackpad});
  ui.SendTransform({.phase = TransformInputPhase::End,
                    .position = {400.0F, 300.0F},
                    .device_kind = PointerDeviceKind::Trackpad});
  ui.Pump();
  Check(fixture->last_source == ne::ViewportChangeSource::TrackpadTransform,
        "Trackpad transform must emit TrackpadTransform source");
  Check(fixture->latest_vp.zoom > zoom_before_pinch * 1.15F, "Trackpad pinch should scale viewport");

  ui.SendTransform({.phase = TransformInputPhase::Begin,
                    .position = {420.0F, 320.0F},
                    .device_kind = PointerDeviceKind::Touch});
  ui.SendTransform({.phase = TransformInputPhase::Update,
                    .position = {420.0F, 320.0F},
                    .pan = {-15.0F, 12.0F},
                    .scale = 0.8F,
                    .device_kind = PointerDeviceKind::Touch});
  ui.SendTransform({.phase = TransformInputPhase::End,
                    .position = {420.0F, 320.0F},
                    .device_kind = PointerDeviceKind::Touch});
  ui.Pump();
  Check(fixture->last_source == ne::ViewportChangeSource::TouchTransform,
        "Multi-touch pinch must emit TouchTransform source");

  const Point offset_before_touch = fixture->latest_vp.offset;
  ui.Drag({760.0F, 500.0F}, {820.0F, 540.0F},
          {.pointer = {.device_kind = PointerDeviceKind::Touch, .pointer_id = 11}});
  ui.Pump();
  Check(fixture->last_source == ne::ViewportChangeSource::PointerPan,
        "Single-finger touch drag on canvas should pan");
  Check(Approx(fixture->latest_vp.offset.x, offset_before_touch.x + 60.0F, 4.0F) &&
            Approx(fixture->latest_vp.offset.y, offset_before_touch.y + 40.0F, 4.0F),
        "Touch pan displacement mismatch");
}

void TestTrackpadPanModeAndMiddleMousePan() {
  auto fixture = std::make_shared<CameraFixture>();
  fixture->mode = ne::NavigationMode::TrackpadPanAndPinch;
  g_camera_fixture = fixture;

  const Application app(CameraTestView, {.show_debug_overlay = false});
  UiTest ui(app, DefaultViewport());

  ui.SendScroll({.position = {300.0F, 240.0F}, .delta_x = 30.0F, .delta_y = 45.0F});
  ui.Pump();
  Check(fixture->last_source == ne::ViewportChangeSource::WheelPan,
        "Plain scroll in TrackpadPanAndPinch mode must pan");
  Check(Approx(fixture->latest_vp.offset.x, -30.0F) && Approx(fixture->latest_vp.offset.y, -45.0F),
        "WheelPan offset mismatch");

  const Point before_cancel = fixture->latest_vp.offset;
  ui.SendScroll({.position = {300.0F, 240.0F}, .kind = ScrollInputKind::Gesture, .phase = ScrollPhase::Begin});
  ui.SendScroll({.position = {300.0F, 240.0F},
                 .delta_x = 80.0F,
                 .delta_y = 80.0F,
                 .kind = ScrollInputKind::Gesture,
                 .phase = ScrollPhase::Cancel});
  ui.Pump();
  Check(Approx(fixture->latest_vp.offset.x, before_cancel.x, 0.5F) &&
            Approx(fixture->latest_vp.offset.y, before_cancel.y, 0.5F),
        "ScrollPhase::Cancel must discard any remaining scroll movement");

  ui.SendScroll({.position = {300.0F, 240.0F}, .delta_y = -120.0F, .modifiers = {.control = true}});
  ui.Pump();
  Check(fixture->last_source == ne::ViewportChangeSource::WheelZoom && fixture->latest_vp.zoom > 1.05F,
        "Ctrl+Scroll in TrackpadPanAndPinch mode must zoom");

  const Point before_mid = fixture->latest_vp.offset;
  ui.SendPointer({.type = PointerEventType::Down,
                  .pointer_id = 3,
                  .position = {160.0F, 160.0F},
                  .changed_button = PointerButton::Middle,
                  .pressed_buttons = PointerButton::Middle});
  ui.SendPointer({.type = PointerEventType::Move,
                  .pointer_id = 3,
                  .position = {210.0F, 190.0F},
                  .pressed_buttons = PointerButton::Middle});
  ui.SendPointer({.type = PointerEventType::Up,
                  .pointer_id = 3,
                  .position = {210.0F, 190.0F},
                  .changed_button = PointerButton::Middle,
                  .pressed_buttons = PointerButton::None});
  ui.Pump();
  Check(fixture->last_source == ne::ViewportChangeSource::PointerPan, "Middle-button drag over node must pan");
  Check(Approx(fixture->latest_vp.offset.x, before_mid.x + 50.0F, 3.0F) &&
            Approx(fixture->latest_vp.offset.y, before_mid.y + 30.0F, 3.0F),
        "Middle-button pan displacement mismatch");
}

void TestNodeDragSnapResizeMarqueeAndKeyboard() {
  auto fixture = std::make_shared<EditFixture>();
  g_edit_fixture = fixture;
  const Application app(EditTestView, {.show_debug_overlay = false});
  UiTest ui(app, DefaultViewport());

  ui.Drag({150.0F, 132.0F}, {214.0F, 175.0F});
  ui.Pump();
  Check(fixture->got_commit_move, "Dragging node header should commit NodesMoveRequested");
  const ne::NodeSpec* moved_n1 = fixture->latest_graph.FindNode("n1");
  Check(moved_n1 != nullptr && Approx(moved_n1->position.x, 160.0F, 1.0F) &&
            Approx(moved_n1->position.y, 160.0F, 1.0F),
        "Moved node position should snap to 20px grid");

  const Point grip{moved_n1->position.x + 174.0F, moved_n1->position.y + 104.0F};
  ui.Drag(grip, {grip.x + 42.0F, grip.y + 22.0F});
  ui.Pump();
  Check(fixture->got_resize, "Dragging bottom-right grip on resizable node should commit NodeResizeRequested");
  const ne::NodeSpec* resized_n1 = fixture->latest_graph.FindNode("n1");
  Check(resized_n1 != nullptr && resized_n1->size.has_value() && resized_n1->size->width >= 210.0F,
        "Resized node width should increase");

  ui.Drag({20.0F, 20.0F}, {700.0F, 360.0F},
          {.pointer = {.device_kind = PointerDeviceKind::Mouse, .pointer_id = 4}});
  ui.Pump();
  Check(fixture->latest_selection.ContainsNode("n1") && fixture->latest_selection.ContainsNode("n2"),
        "Marquee selection should select both nodes inside box");

  ui.TapAt({850.0F, 550.0F}, {.device_kind = PointerDeviceKind::Mouse, .pointer_id = 5});
  ui.Pump();
  Check(fixture->latest_selection.Empty(), "Clicking empty canvas should clear selection");

  ui.PressKey(Key::A, {.control = true});
  ui.Pump();
  Check(fixture->latest_selection.nodes.size() == 2, "Ctrl+A should select all selectable nodes");

  ui.PressKey(Key::Delete);
  ui.Pump();
  Check(fixture->last_delete.nodes.size() == 2, "Delete key should emit DeleteRequested for selected nodes");
}

void TestPortWiringValidationAndEdgeReconnect() {
  auto fixture = std::make_shared<WireFixture>();
  g_wire_fixture = fixture;
  const Application app(WireTestView, {.show_debug_overlay = false});
  UiTest ui(app, DefaultViewport());
  ui.Pump();

  const auto out_pos = fixture->controller.PortWorldPosition({"n1", "out"});
  const auto in_pos = fixture->controller.PortWorldPosition({"n2", "in"});
  const auto bad_pos = fixture->controller.PortWorldPosition({"n2", "bad"});
  Check(out_pos.has_value() && in_pos.has_value() && bad_pos.has_value(),
        "Controller must report measured port positions");

  ui.Drag(*out_pos, *bad_pos);
  ui.Pump();
  Check(fixture->latest_graph.edges.empty() && fixture->dropped_count == 1,
        "Incompatible port wire must be rejected by CanConnect and emit ConnectionDroppedOnCanvas");

  ui.Drag(*out_pos, *in_pos);
  ui.Pump();
  Check(fixture->latest_graph.edges.size() == 1, "Compatible port wire must emit ConnectionRequested");
  Check(fixture->latest_graph.edges[0].source == (ne::PortRef{"n1", "out"}) &&
            fixture->latest_graph.edges[0].target == (ne::PortRef{"n2", "in"}),
        "Created edge endpoints mismatch");

  const Point edge_mid{(out_pos->x + in_pos->x) * 0.5F, (out_pos->y + in_pos->y) * 0.5F};
  ui.TapAt(edge_mid);
  ui.Pump();
  Check(fixture->latest_selection.ContainsEdge(fixture->latest_graph.edges[0].id),
        "Clicking edge must select it");

  const std::string original_edge_id = fixture->latest_graph.edges[0].id;
  ui.Drag(*in_pos, *in_pos);
  ui.Pump();
  Check(fixture->last_replaced_edge.has_value() && *fixture->last_replaced_edge == original_edge_id,
        "Dragging selected edge endpoint to a valid port must populate replaced_edge_id");
}

void TestViewportCullingMinimapAndFitView() {
  auto fixture = std::make_shared<CullingFixture>();
  g_culling_fixture = fixture;
  const Application app(CullingTestView, {.show_debug_overlay = false});
  UiTest ui(app, DefaultViewport());
  ui.Pump();

  Check(ui.Find(UiSelector::Key("near")).Exists(), "Visible node must be mounted");
  Check(!ui.Find(UiSelector::Key("far")).Exists(), "Far off-screen node must be culled from mounted tree");

  ui.TapAt({960.0F - 16.0F - 30.0F, 640.0F - 16.0F - 30.0F});
  ui.Pump();
  Check(fixture->last_source == ne::ViewportChangeSource::Minimap,
        "Clicking minimap must emit Minimap ViewportChanged");

  fixture->controller.FitView(48.0F, SnapSpec{});
  ui.Pump(std::chrono::milliseconds(16));
  ui.Pump(std::chrono::milliseconds(16));
  Check(fixture->last_source == ne::ViewportChangeSource::Programmatic,
        "FitView must emit Programmatic ViewportChanged");
  Check(ui.Find(UiSelector::Key("near")).Exists() && ui.Find(UiSelector::Key("far")).Exists(),
        "After FitView frames full graph, both nodes must become mounted");
}

} // namespace

int main() {
  try {
    TestEmbeddedControlsAndThemeSnapshots();
    TestWheelZoomTrackpadAndTouchTransform();
    TestTrackpadPanModeAndMiddleMousePan();
    TestNodeDragSnapResizeMarqueeAndKeyboard();
    TestPortWiringValidationAndEdgeReconnect();
    TestViewportCullingMinimapAndFitView();
  } catch (const std::exception& ex) {
    std::cerr << "UI TEST FAILURE: " << ex.what() << "\n";
    return 1;
  }
  std::cout << "All HuxerUI::NodeEditor UI tests passed.\n";
  return 0;
}
