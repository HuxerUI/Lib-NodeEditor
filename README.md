# Lib-NodeEditor

Lib-NodeEditor is a C++20 infinite canvas and controlled node graph editor library for
[HuxerUI](https://github.com/HuxerUI/HuxerUI). It provides cursor-anchored pan and zoom, node
containers embedding arbitrary HuxerUI `View` hierarchies, measured port anchors, routed Bezier,
smooth-step, and straight edges, multi-node drag, resize handles, edge reconnection, marquee
selection, grid snapping, hysteresis viewport culling, and an optional interactive minimap.
Applications link `HuxerUI::NodeEditor` and use the `huxerui::nodeeditor` namespace.

Lib-NodeEditor strictly follows HuxerUI's controlled-state architecture: it never embeds a graph
evaluation engine, type-coercion runtime, undo stack, or persistence format. The application owns
its graph snapshot, selection, and camera `Viewport`, and receives typed proposal events for every
user interaction.

## Showcase

![The Diffusion Sampler moves across a five-node graph as its connections switch between curves, steps, and straight lines](docs/showcase/node-routing.webp)

In [NodeEditor Studio](examples/preview), drag a node by its title bar to see the connections follow its ports.
Switch between **Bezier**, **Step**, and **Straight** to compare routes without moving the nodes.

## Integration

Use CMake 3.20 or later with an installed HuxerUI SDK (`find_package(HuxerUI CONFIG REQUIRED)`), or
use `mcpp` with C++23 modules. No application installation hook is required.

### CMake (Git tag)

Set `LIB_NODEEDITOR_TAG` to a published [Lib-NodeEditor Git tag](https://github.com/HuxerUI/Lib-NodeEditor/tags).
Add this call after creating your application target with `huxerui_add_app(...)`.

```cmake
huxerui_use_library(my_app
    TARGET HuxerUI::NodeEditor
    URL "https://github.com/HuxerUI/Lib-NodeEditor.git"
    TAG "${LIB_NODEEDITOR_TAG}"
)
```

### CMake (Git commit)

To pin a specific revision between releases, pass the full 40-character commit SHA.

```cmake
huxerui_use_library(my_app
    TARGET HuxerUI::NodeEditor
    URL "https://github.com/HuxerUI/Lib-NodeEditor.git"
    COMMIT "<full-commit-sha>"
)
```

### mcpp (C++23 modules)

Declare the package dependency in `mcpp.toml`:

```toml
[dependencies]
huxerui.nodeeditor = "0.1.0"
```

Import the module alongside `huxerui`:

```cpp
import huxerui;
import huxerui.nodeeditor;
```

## Quick start

Include `<huxerui/nodeeditor.h>`, hold your `GraphSnapshot`, `Viewport`, and `GraphSelection` in
application-owned `State` cells, and supply a declarative `NodeViewFactory` returning any HuxerUI
`View`:

```cpp
#include <huxerui/huxerui.h>
#include <huxerui/nodeeditor.h>

#include <algorithm>

using namespace huxerui;
namespace ne = huxerui::nodeeditor;

[[huxerui::composable]]
View WorkflowEditor() {
    auto graph = UseState(ne::GraphSnapshot{
        .nodes = {
            ne::NodeSpec{
                .id = "input",
                .position = {80.0F, 120.0F},
                .ports = {ne::PortSpec::Output("out", "float", "Value")},
            },
            ne::NodeSpec{
                .id = "output",
                .position = {420.0F, 120.0F},
                .ports = {ne::PortSpec::Input("in", "float", "Result")},
                .resizable = true,
            },
        },
        .edges = {
            ne::EdgeSpec{
                .id = "e1",
                .source = {"input", "out"},
                .target = {"output", "in"},
                .animated = true,
            },
        },
    });
    auto viewport = UseState(ne::Viewport{});
    auto selection = UseState(ne::GraphSelection{});
    auto controller = ne::UseNodeEditorController();

    return Column {
        Row {
            Button("Fit View").OnClick([controller] { controller.FitView(48.0F); }),
        }.With(Padding(8.0F)),
        ne::NodeEditor(graph, viewport, [](const ne::NodeRenderContext& ctx) {
            return ne::NodeCard(ctx, ctx.Node().id, Text("Embedded HuxerUI View"));
        })
            .Selection(selection)
            .Controller(controller)
            .Grid({.pattern = ne::GridPattern::Dots, .snap_to_grid = true})
            .Minimap({.visible = true, .show_edges = true})
            .OnViewportChanged([viewport](const ne::ViewportChangeEvent& e) { viewport = e.viewport; })
            .OnSelectionChanged([selection](const ne::SelectionChangeEvent& e) { selection = e.selection; })
            .OnNodesMoveRequested([graph](const ne::NodesMoveEvent& e) {
                graph.Update([&e](ne::GraphSnapshot& next) {
                    for (const ne::NodePositionProposal& p : e.nodes) {
                        for (ne::NodeSpec& n : next.nodes) {
                            if (n.id == p.node_id) {
                                n.position = p.position;
                                break;
                            }
                        }
                    }
                });
            })
            .OnConnectionRequested([graph](const ne::ConnectionProposal& p) {
                graph.Update([&p](ne::GraphSnapshot& next) {
                    if (p.replaced_edge_id.has_value()) {
                        next.edges.erase(
                            std::remove_if(next.edges.begin(), next.edges.end(),
                                           [&](const ne::EdgeSpec& edge) { return edge.id == *p.replaced_edge_id; }),
                            next.edges.end());
                    }
                    next.edges.push_back(ne::EdgeSpec{
                        .id = p.source.node_id + ":" + p.source.port_id + "->" + p.target.node_id + ":" + p.target.port_id,
                        .source = p.source,
                        .target = p.target,
                    });
                });
            })
            .With(Grow()),
    }.With(Grow(), CrossAlign(CrossAxisAlignment::Stretch));
}
```

### Theme styling

`NodeEditor` resolves `NodeEditorStyle` from the active composition `ThemeSpec` and `Environment`,
adapting automatically to `HuxerTheme`, `HuxerDarkTheme`, `MaterialTheme`, and `MaterialDarkTheme`.
Override tokens globally with `ThemeDefinition::Set()`, per subtree with `ProvideEnvironment()`, or
per instance with `NodeEditor::Style()`:

```cpp
ThemeDefinition theme = HuxerDarkThemeDefinition();
auto style = ne::NodeEditorStyle::FromTheme(HuxerDarkThemeSpec());
style.edge_stroke_width = 2.5F;
theme.Set(style);
```

### Coordinate spaces and embedded views

- **World Space**: All `NodeSpec::position`, `NodeSpec::size`, `PortSpec::local_offset`, and edge
  geometry use unbounded world DIPs where `zoom == 1.0F` maps one world unit to one logical pixel.
- **Viewport Space**: Editor-local DIPs with `(0, 0)` at the top-left of `NodeEditor`, related by
  `viewport = world * zoom + offset`.
- **Window Space**: Host-window DIPs reported in `HitResult::window_position` for anchored popups
  and context menus.
- Standard HuxerUI controls (`TextField`, `Slider`, `Select`, `ComboBox`, `Switch`, `Checkbox`,
  `Button`, `Canvas`, `Charts`) scale and hit-test automatically via `presentation_transform`
  without re-laying out nodes during pan or zoom. Native `PlatformView` controls are positioned
  using axis-aligned window bounds by the host OS and are not arbitrarily scaled at fractional zoom.

## Headers and API overview

| Header | Contents |
| --- | --- |
| [`<huxerui/nodeeditor.h>`](include/huxerui/nodeeditor.h) | Umbrella header exposing the complete `huxerui::nodeeditor` API. |
| [`<huxerui/nodeeditor/types.h>`](include/huxerui/nodeeditor/types.h) | Value types: `PortDirection`, `PortSide`, `PortRef`, `PortSpec`, `NodeSpec`, `EdgeRouting`, `EdgeSpec`, `GraphSelection`, `GraphSnapshot`, `Viewport`, `ViewportConstraints`. |
| [`<huxerui/nodeeditor/geometry.h>`](include/huxerui/nodeeditor/geometry.h) | Pure geometry helpers: `EdgeGeometry`, `EvaluateEdgeGeometry()`, `DistanceToEdge()`, `SnapPointToGrid()`, `ComputeFitViewport()`, `ComputeVisibleNodeIds()`. |
| [`<huxerui/nodeeditor/events.h>`](include/huxerui/nodeeditor/events.h) | Controlled event payloads, `ConnectionValidator`, and `NodeEditorEvents`. |
| [`<huxerui/nodeeditor/style.h>`](include/huxerui/nodeeditor/style.h) | `GridOptions`, `MinimapOptions`, `InteractionOptions`, `NavigationMode`, `CanvasTool`, and `NodeEditorStyle`. |
| [`<huxerui/nodeeditor/controller.h>`](include/huxerui/nodeeditor/controller.h) | `NodeEditorController` and `UseNodeEditorController()` for layout queries and animated camera proposals. |
| [`<huxerui/nodeeditor/editor.h>`](include/huxerui/nodeeditor/editor.h) | Declarative `NodeEditor`, `NodeRenderContext`, `NodeViewFactory`, and optional `NodeCard()`. |

## Platform support

Lib-NodeEditor is implemented purely in standard C++20 on top of HuxerUI's cross-platform rendering,
layout, gesture, and event primitives, with zero platform-specific native dependencies.

| Platform | CMake (`HuxerUI::NodeEditor`) | mcpp (`huxerui.nodeeditor`) | Input & automated tests |
| --- | --- | --- | --- |
| Windows | Supported | Supported | Mouse wheel/middle-pan, trackpad pinch, keyboard, contract & `UiTest` via `ctest` |
| Linux | Supported | Supported | Mouse wheel/middle-pan, trackpad pinch, keyboard, contract & `UiTest` via `ctest` |
| macOS | Supported | Supported | Mouse wheel/middle-pan, trackpad pinch/pan, keyboard, contract & `UiTest` via `ctest` |
| Android | Supported | Supported | Multi-touch pinch/pan, single-finger pan, expanded touch hit targets, cross-compiled native test binaries |
| iOS | Supported | Supported | Multi-touch pinch/pan, single-finger pan, expanded touch hit targets, cross-compiled Simulator test targets |
| Web (Emscripten) | Supported | Supported | Wheel/trackpad zoom with scroll consumption, WASM contract & `UiTest` with Node.js and browser harnesses |

## Preview and tests

The [preview app](examples/preview) demonstrates embedded `TextField`, `Slider`, and `Switch`
controls inside nodes, live port wiring and edge reconnection, node resizing, Bezier/SmoothStep/Straight
routing, grid snapping, minimap navigation, and Huxer light/dark theme switching. From the preview
directory:

```sh
cd examples/preview
huxerui run windows
```

### Running the test suite

Build and execute the native test suite on desktop hosts (Windows, Linux, macOS):

```sh
cmake -S . -B build/tests -G Ninja \
    -DHUXERUI_HOME=/path/to/huxerui-sdk \
    -DHUXERUI_NODEEDITOR_BUILD_TESTS=ON \
    -DCMAKE_BUILD_TYPE=Release
cmake --build build/tests
ctest --test-dir build/tests --output-on-failure
```

For Web (Emscripten), configure with the Emscripten CMake toolchain and run via Node.js (`ctest`) or
open the generated `web_tests.html` in a browser. For Android and iOS, cross-compile with the
respective NDK or iOS CMake toolchain and `-DHUXERUI_NODEEDITOR_BUILD_TESTS=ON`, then run
`tests/run_android_tests.py` or `tests/run_ios_tests.sh`.

## License

Lib-NodeEditor is distributed under the [MIT License](LICENSE).
