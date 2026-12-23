#include <huxerui/huxerui.h>
#include <huxerui/nodeeditor.h>

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <vector>

using namespace huxerui;
namespace ne = huxerui::nodeeditor;

namespace {

void Check(bool condition, const char* message) {
  if (!condition) {
    throw std::runtime_error(message);
  }
}

bool Approx(float a, float b, float eps = 0.01F) {
  return std::fabs(a - b) <= eps;
}

template <class Fn> void ExpectInvalidArgument(Fn&& fn, const char* message) {
  bool threw = false;
  try {
    fn();
  } catch (const std::invalid_argument&) {
    threw = true;
  }
  Check(threw, message);
}

void TestViewportProjectionAndZoomAnchor() {
  const ne::Viewport vp{.offset = {120.0F, -40.0F}, .zoom = 1.5F};
  const Point world{80.0F, 60.0F};
  const Point screen = vp.WorldToViewport(world);
  Check(Approx(screen.x, 240.0F) && Approx(screen.y, 50.0F), "WorldToViewport mismatch");

  const Point roundtrip = vp.ViewportToWorld(screen);
  Check(Approx(roundtrip.x, world.x) && Approx(roundtrip.y, world.y), "ViewportToWorld round-trip mismatch");

  const Transform2D matrix = vp.ToTransform2D();
  const Point transformed = matrix.Apply(world);
  Check(Approx(transformed.x, screen.x) && Approx(transformed.y, screen.y), "ToTransform2D mismatch");

  const Point anchor{300.0F, 220.0F};
  const Point anchor_world_before = vp.ViewportToWorld(anchor);
  ne::Viewport iter = vp;
  for (int i = 0; i < 60; ++i) {
    iter = iter.ZoomedAround(anchor, iter.zoom * 1.02F);
  }
  for (int i = 0; i < 60; ++i) {
    iter = iter.ZoomedAround(anchor, iter.zoom / 1.02F);
  }
  const Point anchor_world_after = iter.ViewportToWorld(anchor);
  Check(Approx(anchor_world_before.x, anchor_world_after.x, 0.05F) &&
            Approx(anchor_world_before.y, anchor_world_after.y, 0.05F),
        "Repeated ZoomedAround drifted away from anchor");

  ExpectInvalidArgument([&] { vp.ZoomedAround(anchor, 0.0F); }, "Expected zero zoom to throw");
  ExpectInvalidArgument([&] { vp.ZoomedAround(anchor, -1.0F); }, "Expected negative zoom to throw");
  ExpectInvalidArgument([&] { vp.ZoomedAround({std::numeric_limits<float>::quiet_NaN(), 0.0F}, 2.0F); },
                        "Expected NaN anchor to throw");
}

void TestViewportConstraintsClamp() {
  const ne::ViewportConstraints constraints{
      .min_zoom = 0.25F,
      .max_zoom = 2.0F,
      .world_bounds = Rect{0.0F, 0.0F, 1000.0F, 800.0F},
  };
  const Size size{400.0F, 300.0F};
  const ne::Viewport clamped_low = constraints.Clamp({.offset = {5000.0F, 5000.0F}, .zoom = 0.05F}, size);
  Check(Approx(clamped_low.zoom, 0.25F), "Min zoom clamp failed");
  const Point center_world = clamped_low.ViewportToWorld(Point{200.0F, 150.0F});
  Check(center_world.x >= -0.01F && center_world.x <= 1000.01F && center_world.y >= -0.01F &&
            center_world.y <= 800.01F,
        "World bounds center clamp failed");

  const ne::Viewport clamped_high = constraints.Clamp({.offset = {0.0F, 0.0F}, .zoom = 10.0F}, size);
  Check(Approx(clamped_high.zoom, 2.0F), "Max zoom clamp failed");
}

void TestGridSnappingAndNodeBounds() {
  const Point snapped = ne::SnapPointToGrid({29.0F, -17.0F}, 12.0F);
  Check(Approx(snapped.x, 24.0F) && Approx(snapped.y, -12.0F), "SnapPointToGrid rounding mismatch");

  const Point passthrough = ne::SnapPointToGrid({13.5F, 7.25F}, 0.0F);
  Check(Approx(passthrough.x, 13.5F) && Approx(passthrough.y, 7.25F), "Non-positive snap step must preserve point");

  ne::NodeSpec node{
      .id = "n1",
      .position = {100.0F, 200.0F},
      .estimated_size = {200.0F, 100.0F},
      .ports = {
          ne::PortSpec::Input("a"),
          ne::PortSpec::Input("b"),
          ne::PortSpec{.id = "top", .direction = ne::PortDirection::Input, .side = ne::PortSide::Top},
          ne::PortSpec{.id = "custom",
                       .direction = ne::PortDirection::Output,
                       .side = ne::PortSide::Right,
                       .local_offset = Point{180.0F, 25.0F}},
      },
  };
  const Rect estimated = ne::ResolveNodeWorldBounds(node);
  Check(Approx(estimated.width, 200.0F) && Approx(estimated.height, 100.0F), "Estimated node bounds mismatch");

  const Rect measured = ne::ResolveNodeWorldBounds(node, Size{260.0F, 140.0F});
  Check(Approx(measured.width, 260.0F) && Approx(measured.height, 140.0F), "Measured node bounds mismatch");

  node.size = Size{180.0F, 90.0F};
  const Rect explicit_bounds = ne::ResolveNodeWorldBounds(node, Size{260.0F, 140.0F});
  Check(Approx(explicit_bounds.width, 180.0F) && Approx(explicit_bounds.height, 90.0F),
        "Explicit node size should override measured size");

  const auto port_a = ne::ResolveFallbackPortWorldPosition(node, explicit_bounds, "a");
  const auto port_b = ne::ResolveFallbackPortWorldPosition(node, explicit_bounds, "b");
  const auto port_top = ne::ResolveFallbackPortWorldPosition(node, explicit_bounds, "top");
  const auto port_custom = ne::ResolveFallbackPortWorldPosition(node, explicit_bounds, "custom");
  Check(port_a.has_value() && Approx(port_a->x, 100.0F) && Approx(port_a->y, 230.0F), "Fallback port a mismatch");
  Check(port_b.has_value() && Approx(port_b->x, 100.0F) && Approx(port_b->y, 260.0F), "Fallback port b mismatch");
  Check(port_top.has_value() && Approx(port_top->x, 190.0F) && Approx(port_top->y, 200.0F),
        "Fallback top port mismatch");
  Check(port_custom.has_value() && Approx(port_custom->x, 280.0F) && Approx(port_custom->y, 225.0F),
        "Explicit local_offset port mismatch");
  Check(!ne::ResolveFallbackPortWorldPosition(node, explicit_bounds, "missing").has_value(),
        "Missing port must return nullopt");
}

void TestEdgeRoutingAndHitDistance() {
  const ne::EdgeGeometry straight =
      ne::EvaluateEdgeGeometry({0.0F, 0.0F}, ne::PortSide::Right, {100.0F, 0.0F}, ne::PortSide::Left,
                               ne::EdgeRouting::Straight);
  Check(!straight.path.IsEmpty(), "Straight path must not be empty");
  Check(Approx(straight.midpoint.x, 50.0F) && Approx(straight.midpoint.y, 0.0F), "Straight midpoint mismatch");
  Check(Approx(ne::DistanceToEdge(straight, {50.0F, 5.0F}), 5.0F), "Straight edge distance mismatch");

  const ne::EdgeGeometry bezier =
      ne::EvaluateEdgeGeometry({0.0F, 0.0F}, ne::PortSide::Right, {200.0F, 100.0F}, ne::PortSide::Left,
                               ne::EdgeRouting::CubicBezier);
  Check(bezier.points.size() >= 20 && !bezier.path.IsEmpty(), "CubicBezier should sample smooth curve");
  Check(ne::DistanceToEdge(bezier, bezier.midpoint) < 0.5F, "Bezier midpoint must lie on curve");
  Check(ne::DistanceToEdge(bezier, {100.0F, 400.0F}) > 250.0F, "Far point distance should be large");

  const ne::EdgeGeometry loopback =
      ne::EvaluateEdgeGeometry({200.0F, 0.0F}, ne::PortSide::Right, {0.0F, 120.0F}, ne::PortSide::Left,
                               ne::EdgeRouting::CubicBezier);
  Check(loopback.bounds.width > 200.0F, "Loop-back Bezier should bow outward past endpoints");

  const ne::EdgeGeometry smooth_step =
      ne::EvaluateEdgeGeometry({0.0F, 0.0F}, ne::PortSide::Right, {200.0F, 100.0F}, ne::PortSide::Left,
                               ne::EdgeRouting::SmoothStep);
  Check(smooth_step.points.size() >= 4 && !smooth_step.path.IsEmpty(), "SmoothStep should build polyline path");
  Check(ne::DistanceToEdge(smooth_step, smooth_step.midpoint) < 1.0F, "SmoothStep midpoint must lie on path");
}

void TestFitViewportAndHysteresisCulling() {
  const std::vector<Rect> rects{{100.0F, 100.0F, 200.0F, 100.0F}, {500.0F, 300.0F, 200.0F, 100.0F}};
  const auto union_bounds = ne::ComputeUnionBounds(rects);
  Check(union_bounds.has_value() && Approx(union_bounds->x, 100.0F) && Approx(union_bounds->y, 100.0F) &&
            Approx(union_bounds->width, 600.0F) && Approx(union_bounds->height, 300.0F),
        "Union bounds mismatch");

  const auto fit = ne::ComputeFitViewport(*union_bounds, {800.0F, 600.0F}, 50.0F);
  Check(fit.has_value(), "ComputeFitViewport should succeed");
  const Rect projected = fit->WorldToViewport(*union_bounds);
  Check(projected.x >= 49.0F && projected.x + projected.width <= 751.0F && projected.y >= 49.0F &&
            projected.y + projected.height <= 551.0F,
        "Fitted bounds must remain inside padded viewport");

  ne::GraphSnapshot graph;
  graph.nodes.push_back({.id = "inside", .position = {50.0F, 50.0F}, .estimated_size = {100.0F, 80.0F}});
  graph.nodes.push_back({.id = "hysteresis", .position = {600.0F, 50.0F}, .estimated_size = {100.0F, 80.0F}});
  graph.nodes.push_back({.id = "far_pinned", .position = {5000.0F, 5000.0F}, .estimated_size = {100.0F, 80.0F}});
  graph.nodes.push_back({.id = "far_culled", .position = {9000.0F, 9000.0F}, .estimated_size = {100.0F, 80.0F}});

  const Rect visible_world{0.0F, 0.0F, 400.0F, 300.0F};
  const std::unordered_set<std::string> prev{"hysteresis"};
  const std::unordered_set<std::string> pinned{"far_pinned"};

  const auto visible = ne::ComputeVisibleNodeIds(
      graph, visible_world, 100.0F, 250.0F, prev, pinned,
      [](const ne::NodeSpec& n) { return ne::ResolveNodeWorldBounds(n); });
  const std::unordered_set<std::string> visible_set(visible.begin(), visible.end());
  Check(visible_set.contains("inside"), "Visible node must be mounted");
  Check(visible_set.contains("hysteresis"), "Previously mounted node inside unmount_margin must remain mounted");
  Check(visible_set.contains("far_pinned"), "Pinned node must remain mounted regardless of distance");
  Check(!visible_set.contains("far_culled"), "Far unpinned node must be culled");
}

void TestGraphQueriesStylesAndValidation() {
  ne::GraphSnapshot graph;
  graph.nodes.push_back({.id = "a", .ports = {ne::PortSpec::Output("out")}});
  graph.nodes.push_back({.id = "b", .ports = {ne::PortSpec::Input("in")}});
  graph.edges.push_back({.id = "e1", .source = {"a", "out"}, .target = {"b", "in"}});

  Check(graph.FindNode("a") != nullptr && graph.FindNode("z") == nullptr, "FindNode failed");
  Check(graph.FindEdge("e1") != nullptr && graph.FindEdge("e9") == nullptr, "FindEdge failed");
  Check(graph.FindPort({"a", "out"}) != nullptr && graph.FindPort({"a", "missing"}) == nullptr, "FindPort failed");

  ne::GraphSelection sel{.nodes = {"a"}, .edges = {"e1"}};
  Check(!sel.Empty() && sel.ContainsNode("a") && !sel.ContainsNode("b") && sel.ContainsEdge("e1"),
        "GraphSelection queries failed");

  const ne::NodeEditorStyle light = ne::NodeEditorStyle::FromTheme(HuxerLightThemeSpec());
  const ne::NodeEditorStyle dark = ne::NodeEditorStyle::FromTheme(HuxerDarkThemeSpec());
  Check(light != dark, "Light and dark theme styles must differ");

  const auto factory = [](const ne::NodeRenderContext& ctx) { return Text(ctx.Node().id); };

  ExpectInvalidArgument([&] { ne::NodeEditor(graph, {.zoom = 0.0F}, factory); }, "Zero zoom must throw");
  ExpectInvalidArgument([&] { ne::NodeEditor(graph, ne::Viewport{}, {}); }, "Empty node_factory must throw");

  ne::GraphSnapshot bad_dup_nodes = graph;
  bad_dup_nodes.nodes.push_back({.id = "a"});
  ExpectInvalidArgument([&] { ne::NodeEditor(bad_dup_nodes, ne::Viewport{}, factory); },
                        "Duplicate node IDs must throw");

  ne::GraphSnapshot bad_dup_ports;
  bad_dup_ports.nodes.push_back({.id = "n", .ports = {ne::PortSpec::Input("p"), ne::PortSpec::Output("p")}});
  ExpectInvalidArgument([&] { ne::NodeEditor(bad_dup_ports, ne::Viewport{}, factory); },
                        "Duplicate port IDs must throw");

  ne::GraphSnapshot bad_dup_edges = graph;
  bad_dup_edges.edges.push_back({.id = "e1", .source = {"a", "out"}, .target = {"b", "in"}});
  ExpectInvalidArgument([&] { ne::NodeEditor(bad_dup_edges, ne::Viewport{}, factory); },
                        "Duplicate edge IDs must throw");

  ExpectInvalidArgument(
      [&] { ne::NodeEditor(graph, ne::Viewport{}, factory).Constraints({.min_zoom = 2.0F, .max_zoom = 1.0F}); },
      "Inverted zoom constraints must throw");
  ExpectInvalidArgument(
      [&] { ne::NodeEditor(graph, ne::Viewport{}, factory).Grid({.spacing = 0.0F}); },
      "Non-positive grid spacing must throw");
  ExpectInvalidArgument(
      [&] { ne::NodeEditor(graph, ne::Viewport{}, factory).Minimap({.visible = true, .size = {0.0F, 100.0F}}); },
      "Non-positive minimap size must throw");
  ExpectInvalidArgument(
      [&] {
        ne::NodeEditor(graph, ne::Viewport{}, factory)
            .Interaction({.cull_mount_margin = 300.0F, .cull_unmount_margin = 100.0F});
      },
      "Unmount margin smaller than mount margin must throw");
}

} // namespace

int main() {
  try {
    TestViewportProjectionAndZoomAnchor();
    TestViewportConstraintsClamp();
    TestGridSnappingAndNodeBounds();
    TestEdgeRoutingAndHitDistance();
    TestFitViewportAndHysteresisCulling();
    TestGraphQueriesStylesAndValidation();
  } catch (const std::exception& ex) {
    std::cerr << "CONTRACT TEST FAILURE: " << ex.what() << "\n";
    return 1;
  }
  std::cout << "All HuxerUI::NodeEditor contract tests passed.\n";
  return 0;
}
