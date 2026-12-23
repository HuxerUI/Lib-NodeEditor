#include <huxerui/huxerui.h>
#include <huxerui/nodeeditor.h>

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

using namespace huxerui;
namespace ne = huxerui::nodeeditor;

namespace {

constexpr Color kAccentCyan = Color::Rgb(34, 211, 238);
constexpr Color kAccentEmerald = Color::Rgb(52, 211, 153);
constexpr Color kAccentAmber = Color::Rgb(251, 191, 36);
constexpr Color kAccentViolet = Color::Rgb(167, 139, 250);
constexpr Color kAccentBlue = Color::Rgb(96, 165, 250);
constexpr Color kAccentRose = Color::Rgb(251, 113, 133);

struct NodeMeta {
  std::string title;
  std::string category;
  Color accent;
};

struct UiPalette {
  Color chrome_surface;
  Color panel_surface;
  Color card_surface;
  Color subtle_surface;
  Color border;
  Color text_primary;
  Color text_secondary;
  Color text_muted;
  Color pill_bg;
};

UiPalette ResolvePalette(bool dark) noexcept {
  if (dark) {
    return {
        .chrome_surface = Color::Rgb(19, 23, 33),
        .panel_surface = Color::Rgb(17, 21, 30),
        .card_surface = Color::Rgb(24, 29, 41),
        .subtle_surface = Color::Rgb(30, 36, 51),
        .border = Color::Rgb(148, 163, 184, 0.16F),
        .text_primary = Color::Rgb(241, 245, 249),
        .text_secondary = Color::Rgb(168, 181, 200),
        .text_muted = Color::Rgb(115, 130, 154),
        .pill_bg = Color::Rgb(37, 45, 63),
    };
  }
  return {
      .chrome_surface = Color::White(),
      .panel_surface = Color::Rgb(248, 250, 252),
      .card_surface = Color::White(),
      .subtle_surface = Color::Rgb(241, 245, 249),
      .border = Color::Rgb(15, 23, 42, 0.10F),
      .text_primary = Color::Rgb(15, 23, 42),
      .text_secondary = Color::Rgb(71, 85, 105),
      .text_muted = Color::Rgb(100, 116, 139),
      .pill_bg = Color::Rgb(226, 232, 240),
  };
}

ne::PortSpec TypedInput(std::string id, std::string tag, Color color, std::string label) {
  ne::PortSpec spec = ne::PortSpec::Input(std::move(id), std::move(tag), std::move(label));
  spec.color = color;
  return spec;
}

ne::PortSpec TypedOutput(std::string id, std::string tag, Color color, std::string label) {
  ne::PortSpec spec = ne::PortSpec::Output(std::move(id), std::move(tag), std::move(label));
  spec.color = color;
  return spec;
}

ne::GraphSnapshot CreateStudioGraph() {
  ne::GraphSnapshot graph;

  graph.nodes = {
      ne::NodeSpec{
          .id = "checkpoint",
          .position = {48.0F, 60.0F},
          .estimated_size = {244.0F, 152.0F},
          .ports = {TypedOutput("model", "model", kAccentCyan, "Model")},
          .min_size = {244.0F, 120.0F},
          .accessible_label = "Checkpoint Loader",
      },
      ne::NodeSpec{
          .id = "prompt",
          .position = {48.0F, 260.0F},
          .estimated_size = {244.0F, 224.0F},
          .ports = {
              TypedOutput("text", "text", kAccentEmerald, "Conditioning"),
              TypedOutput("seed", "number", kAccentAmber, "Seed"),
          },
          .min_size = {244.0F, 160.0F},
          .accessible_label = "Prompt Encoder",
      },
      ne::NodeSpec{
          .id = "sampler",
          .position = {368.0F, 108.0F},
          .estimated_size = {268.0F, 296.0F},
          .ports = {
              TypedInput("model", "model", kAccentCyan, "Model"),
              TypedInput("prompt", "text", kAccentEmerald, "Prompt"),
              TypedInput("seed", "number", kAccentAmber, "Seed"),
              TypedOutput("latent", "latent", kAccentViolet, "Latent"),
          },
          .resizable = true,
          .min_size = {244.0F, 260.0F},
          .accessible_label = "Diffusion Sampler",
      },
      ne::NodeSpec{
          .id = "grade",
          .position = {712.0F, 60.0F},
          .estimated_size = {248.0F, 232.0F},
          .ports = {
              TypedInput("latent", "latent", kAccentViolet, "Latent"),
              TypedOutput("image", "image", kAccentBlue, "Image"),
          },
          .resizable = true,
          .min_size = {224.0F, 200.0F},
          .accessible_label = "Color Grade",
      },
      ne::NodeSpec{
          .id = "preview",
          .position = {712.0F, 344.0F},
          .estimated_size = {264.0F, 250.0F},
          .ports = {TypedInput("image", "image", kAccentBlue, "Image")},
          .min_size = {248.0F, 220.0F},
          .accessible_label = "Live Render Output",
      },
  };

  graph.edges = {
      ne::EdgeSpec{
          .id = "e-model",
          .source = {"checkpoint", "model"},
          .target = {"sampler", "model"},
      },
      ne::EdgeSpec{
          .id = "e-prompt",
          .source = {"prompt", "text"},
          .target = {"sampler", "prompt"},
          .animated = true,
      },
      ne::EdgeSpec{
          .id = "e-seed",
          .source = {"prompt", "seed"},
          .target = {"sampler", "seed"},
      },
      ne::EdgeSpec{
          .id = "e-latent",
          .source = {"sampler", "latent"},
          .target = {"grade", "latent"},
          .animated = true,
      },
      ne::EdgeSpec{
          .id = "e-output",
          .source = {"grade", "image"},
          .target = {"preview", "image"},
          .animated = true,
      },
  };

  return graph;
}

NodeMeta LookupNodeMeta(const std::string& id) {
  if (id == "checkpoint") {
    return {"Checkpoint Loader", "MODEL", kAccentCyan};
  }
  if (id == "prompt") {
    return {"Prompt Encoder", "TEXT", kAccentEmerald};
  }
  if (id == "sampler") {
    return {"Diffusion Sampler", "CORE", kAccentViolet};
  }
  if (id == "grade") {
    return {"Color Grade", "POST", kAccentAmber};
  }
  if (id == "preview") {
    return {"Render Output", "VIEW", kAccentBlue};
  }
  return {id, "FILTER", kAccentRose};
}

std::string FormatFixed1(float value) {
  std::ostringstream out;
  out << std::fixed << std::setprecision(1) << value;
  return out.str();
}

std::string FormatInt(float value) {
  return std::to_string(static_cast<int>(std::round(value)));
}

Color LerpColor(Color a, Color b, float t) noexcept {
  const float u = std::clamp(t, 0.0F, 1.0F);
  return {
      a.red + (b.red - a.red) * u,
      a.green + (b.green - a.green) * u,
      a.blue + (b.blue - a.blue) * u,
      a.alpha + (b.alpha - a.alpha) * u,
  };
}

bool HasIncomingConnection(const ne::GraphSnapshot& graph, const std::string& node_id, const std::string& port_id) {
  for (const ne::EdgeSpec& edge : graph.edges) {
    if (edge.target.node_id == node_id && edge.target.port_id == port_id) {
      return true;
    }
  }
  return false;
}

ThemeDefinition BuildStudioTheme(bool dark) {
  ThemeSpec spec = dark ? HuxerDarkThemeSpec() : HuxerLightThemeSpec();
  const Color accent = dark ? Color::Rgb(124, 92, 250) : Color::Rgb(99, 102, 241);
  spec.colors.primary = accent;
  spec.colors.on_primary = Color::White();

  ThemeDefinition theme = HuxerThemeDefinition(spec);

  ButtonStyle secondary_btn = ButtonStyle::Default();
  secondary_btn.normal.background = dark ? Color::Rgb(34, 41, 58) : Color::Rgb(236, 240, 247);
  secondary_btn.normal.corner_radii = CornerRadii{7.0F};
  secondary_btn.normal.shadow.reset();
  secondary_btn.disabled.background = dark ? Color::Rgb(34, 41, 58, 0.45F) : Color::Rgb(226, 232, 240, 0.55F);
  secondary_btn.disabled.foreground = dark ? Color::Rgb(148, 163, 184, 0.45F) : Color::Rgb(100, 116, 139, 0.55F);
  secondary_btn.label_style = {Font::System(12.0F).WithWeight(FontWeight::Medium),
                               dark ? Color::Rgb(226, 232, 240) : Color::Rgb(30, 41, 59)};
  secondary_btn.padding = EdgeInsets::Symmetric(11.0F, 6.0F);
  secondary_btn.minimum_height = 28.0F;
  secondary_btn.indication.reset();
  theme.Set(secondary_btn);

  SegmentedButtonStyle seg = SegmentedButtonStyle::Default();
  seg.track_background.reset();
  seg.track_border.reset();
  seg.track_padding = {};
  seg.segment_corner_radii.reset();
  seg.selected_shadow.reset();
  seg.background = dark ? Color::Rgb(25, 31, 44) : Color::Rgb(238, 242, 247);
  seg.selected_background = dark ? Color::Rgb(54, 66, 94) : Color::White();
  seg.label_style = {Font::System(11.5F).WithWeight(FontWeight::Medium),
                     dark ? Color::Rgb(158, 172, 194) : Color::Rgb(71, 85, 105)};
  seg.selected_label = dark ? Color::Rgb(248, 250, 252) : Color::Rgb(15, 23, 42);
  seg.border = {dark ? Color::Rgb(148, 163, 184, 0.16F) : Color::Rgb(15, 23, 42, 0.10F), 1.0F};
  seg.selected_border = {dark ? Color::Rgb(148, 163, 184, 0.28F) : Color::Rgb(15, 23, 42, 0.16F), 1.0F};
  seg.padding = EdgeInsets::Symmetric(10.0F, 4.0F);
  seg.minimum_segment_width = 40.0F;
  seg.minimum_height = 28.0F;
  seg.corner_radii = CornerRadii{7.0F};
  seg.indication.reset();
  seg.selected_indication.reset();
  theme.Set(seg);

  ChipStyle chip = ChipStyle::Default();
  chip.normal.background = dark ? Color::Rgb(30, 37, 52) : Color::Rgb(238, 242, 247);
  chip.normal.border = Border{dark ? Color::Rgb(148, 163, 184, 0.18F) : Color::Rgb(15, 23, 42, 0.10F), 1.0F};
  chip.normal.corner_radii = CornerRadii{7.0F};
  chip.selected.background = dark ? Color::Rgb(45, 55, 78) : Color::Rgb(224, 231, 255);
  chip.selected.foreground = dark ? Color::Rgb(241, 245, 249) : Color::Rgb(67, 56, 202);
  chip.selected.border = Border{dark ? Color::Rgb(124, 92, 250, 0.55F) : Color::Rgb(99, 102, 241, 0.45F), 1.0F};
  chip.label_style = {Font::System(12.0F).WithWeight(FontWeight::Medium),
                      dark ? Color::Rgb(203, 213, 225) : Color::Rgb(51, 65, 85)};
  chip.padding = EdgeInsets::Symmetric(11.0F, 5.0F);
  chip.minimum_height = 28.0F;
  chip.indication.reset();
  chip.selected_indication.reset();
  theme.Set(chip);

  SliderStyle slider = SliderStyle::Default();
  slider.height = 22.0F;
  slider.track_height = 3.5F;
  slider.inactive_track = dark ? Color::Rgb(148, 163, 184, 0.20F) : Color::Rgb(100, 116, 139, 0.22F);
  slider.active_track = accent;
  slider.thumb = Color::White();
  slider.thumb_border = Border{accent, 1.5F};
  slider.thumb_width = 12.0F;
  slider.thumb_height = 12.0F;
  slider.hovered_thumb_width = 14.0F;
  slider.hovered_thumb_height = 14.0F;
  slider.pressed_thumb_width = 15.0F;
  slider.pressed_thumb_height = 15.0F;
  slider.focus_ring.reset();
  theme.Set(slider);

  SwitchStyle sw = SwitchStyle::Default();
  sw.width = 34.0F;
  sw.height = 20.0F;
  sw.minimum_interactive_height = 20.0F;
  sw.state_layer_size = 20.0F;
  sw.unchecked_track = dark ? Color::Rgb(51, 60, 82) : Color::Rgb(203, 213, 225);
  sw.checked_track = accent;
  sw.unchecked_thumb_radius = 6.5F;
  sw.checked_thumb_radius = 6.5F;
  sw.corner_radius = 10.0F;
  theme.Set(sw);

  return theme;
}

template <class Fn> View SubtleButton(std::string label, Fn&& on_click, bool dark) {
  const Border hairline{dark ? Color::Rgb(148, 163, 184, 0.16F) : Color::Rgb(15, 23, 42, 0.10F), 1.0F};
  return Button(std::move(label))
      .OnClick(std::forward<Fn>(on_click))
      .With(hairline, CornerRadius(7.0F), PointerCursor(PointerCursorKind::Hand));
}

template <class Fn> View PrimaryButton(std::string label, Fn&& on_click, bool dark) {
  ButtonStyle style = ButtonStyle::Default();
  style.normal.background = dark ? Color::Rgb(124, 92, 250) : Color::Rgb(99, 102, 241);
  style.normal.corner_radii = CornerRadii{7.0F};
  style.normal.shadow.reset();
  style.label_style = {Font::System(12.0F).WithWeight(FontWeight::SemiBold), Color::White()};
  style.padding = EdgeInsets::Symmetric(12.0F, 6.0F);
  style.minimum_height = 28.0F;
  style.indication.reset();
  return Stack{
      ProvideEnvironment(
          style,
          Button(std::move(label))
              .OnClick(std::forward<Fn>(on_click))
              .With(CornerRadius(7.0F),
                    Shadow{.color = Color::Rgb(99, 102, 241, dark ? 0.30F : 0.22F),
                           .offset = {0.0F, 2.0F},
                           .blur_radius = 8.0F},
                    PointerCursor(PointerCursorKind::Hand))),
  };
}

template <class Fn> View DangerButton(std::string label, Fn&& on_click, bool dark) {
  ButtonStyle style = ButtonStyle::Default();
  style.normal.background = dark ? Color::Rgb(244, 63, 94, 0.14F) : Color::Rgb(244, 63, 94, 0.09F);
  style.normal.corner_radii = CornerRadii{7.0F};
  style.normal.shadow.reset();
  style.label_style = {Font::System(12.0F).WithWeight(FontWeight::Medium),
                       dark ? Color::Rgb(253, 164, 175) : Color::Rgb(225, 29, 72)};
  style.padding = EdgeInsets::Symmetric(11.0F, 6.0F);
  style.minimum_height = 28.0F;
  style.indication.reset();
  const Border danger_border{dark ? Color::Rgb(244, 63, 94, 0.32F) : Color::Rgb(225, 29, 72, 0.24F), 1.0F};
  return Stack{
      ProvideEnvironment(
          style,
          Button(std::move(label))
              .OnClick(std::forward<Fn>(on_click))
              .With(danger_border, CornerRadius(7.0F), PointerCursor(PointerCursorKind::Hand))),
  }.With(Align(HorizontalAlignment::Stretch, VerticalAlignment::Center));
}

View ValuePill(std::string text, const UiPalette& palette) {
  return Text(std::move(text))
      .Style({Font::System(11.0F).WithWeight(FontWeight::SemiBold), palette.text_primary})
      .With(Padding(EdgeInsets::Symmetric(7.0F, 2.0F)), Background(palette.pill_bg), CornerRadius(6.0F));
}

View ParameterRow(std::string label, std::string value_text, View control, const UiPalette& palette) {
  return Column{
      Row{
          Text(std::move(label)).Style({Font::System(11.5F), palette.text_secondary}),
          Spacer(),
          ValuePill(std::move(value_text), palette),
      }.With(CrossAlign(CrossAxisAlignment::Center)),
      std::move(control),
  }.With(Spacing(2.0F), CrossAlign(CrossAxisAlignment::Stretch));
}

View StudioNodeShell(const ne::NodeRenderContext& ctx, const NodeMeta& meta, const UiPalette& palette, View body) {
  const ne::NodeEditorStyle& style = ctx.Style();
  const ne::NodeSpec& node = ctx.Node();

  Views input_rows;
  Views output_rows;
  for (const ne::PortSpec& port : node.ports) {
    if (port.direction == ne::PortDirection::Output) {
      output_rows.Add(
          Row{
              Text(port.label).Style({Font::System(11.5F), palette.text_secondary}),
              ctx.Port(port.id),
          }
              .With(Spacing(6.0F), CrossAlign(CrossAxisAlignment::Center), MainAlign(MainAxisAlignment::End)));
    } else {
      input_rows.Add(
          Row{
              ctx.Port(port.id),
              Text(port.label).Style({Font::System(11.5F), palette.text_secondary}),
          }
              .With(Spacing(6.0F), CrossAlign(CrossAxisAlignment::Center)));
    }
  }

  View accent_bar = Stack{}.With(Frame{.height = 3.0F}, Background(meta.accent),
                                 CornerRadius(style.node_corner_radius, style.node_corner_radius, 0.0F, 0.0F));

  View header = ctx.DragHandle(
      Column{
          std::move(accent_bar),
          Row{
              Stack{}.With(Frame{.width = 8.0F, .height = 8.0F}, Background(meta.accent), CornerRadius(4.0F)),
              Text(meta.title)
                  .Style({Font::System(12.5F).WithWeight(FontWeight::SemiBold), style.node_title_foreground})
                  .LineLimit(1)
                  .Overflow(TextOverflow::Ellipsis)
                  .With(Grow()),
              Text(meta.category)
                  .Style({Font::System(9.5F).WithWeight(FontWeight::Bold), meta.accent})
                  .With(Padding(EdgeInsets::Symmetric(6.0F, 2.0F)),
                        Background(Color{meta.accent.red, meta.accent.green, meta.accent.blue, 0.14F}),
                        CornerRadius(4.0F)),
          }
              .With(Spacing(7.0F), Padding(EdgeInsets::Symmetric(10.0F, 8.0F)),
                    CrossAlign(CrossAxisAlignment::Center)),
      }
          .With(Background(style.node_header_background),
                CornerRadius(style.node_corner_radius, style.node_corner_radius, 0.0F, 0.0F),
                CrossAlign(CrossAxisAlignment::Stretch)));

  Views stack_items;
  stack_items.Add(std::move(header));
  stack_items.Add(Divider());

  if (input_rows.Size() > 0 || output_rows.Size() > 0) {
    stack_items.Add(
        Row{
            Column{std::move(input_rows)}.With(Spacing(7.0F), CrossAlign(CrossAxisAlignment::Start)),
            Spacer(),
            Column{std::move(output_rows)}.With(Spacing(7.0F), CrossAlign(CrossAxisAlignment::End)),
        }
            .With(Spacing(12.0F), Padding(EdgeInsets::Symmetric(10.0F, 8.0F)),
                  CrossAlign(CrossAxisAlignment::Start)));
  }

  if (body) {
    stack_items.Add(
        Stack{std::move(body)}.With(Padding(EdgeInsets{.top = 2.0F, .right = 12.0F, .bottom = 12.0F, .left = 12.0F})));
  }

  const Border border = ctx.Selected()
                            ? Border{meta.accent, 2.0F}
                            : Border{ctx.Hovered() ? Color{meta.accent.red, meta.accent.green, meta.accent.blue, 0.45F}
                                                   : style.node_border,
                                     1.0F};
  const Shadow shadow = ctx.Selected()
                            ? Shadow{.color = Color{meta.accent.red, meta.accent.green, meta.accent.blue, 0.30F},
                                     .offset = {0.0F, 6.0F},
                                     .blur_radius = 22.0F,
                                     .spread = 1.0F}
                            : Shadow{.color = Color::Rgb(0, 0, 0, 0.28F),
                                     .offset = {0.0F, 8.0F},
                                     .blur_radius = 20.0F};

  Frame node_frame{.min_width = node.min_size.width, .min_height = node.min_size.height};
  if (!node.size.has_value()) {
    node_frame.width = node.estimated_size.width;
  }

  return Column{std::move(stack_items)}
      .With(node_frame, Background(style.node_background), border, shadow, CornerRadius(style.node_corner_radius),
            CrossAlign(CrossAxisAlignment::Stretch));
}

View ProceduralPreviewCanvas(std::size_t model_index, float steps, float cfg, float warmth, float exposure,
                             bool hi_res, bool connected) {
  return Canvas([model_index, steps, cfg, warmth, exposure, hi_res, connected](PaintContext& paint, Size size) {
           const Rect area{0.0F, 0.0F, size.width, size.height};
           if (!connected) {
             paint.DrawRect(area, Color::Rgb(15, 20, 30), CornerRadii{8.0F});
             paint.DrawBorder(area, Color::Rgb(148, 163, 184, 0.22F), StrokeStyle{.width = 1.0F}, CornerRadii{8.0F});
             paint.DrawText({12.0F, size.height * 0.5F - 8.0F, size.width - 24.0F, 20.0F}, "Connect Image Input",
                            {Font::System(12.0F), Color::Rgb(148, 163, 184)});
             return;
           }

           const Color sky_top_base = model_index == 0 ? Color::Rgb(15, 23, 52)
                                                       : (model_index == 1 ? Color::Rgb(24, 18, 48)
                                                                           : Color::Rgb(14, 34, 58));
           const Color sky_mid_base = model_index == 0 ? Color::Rgb(56, 76, 148)
                                                       : (model_index == 1 ? Color::Rgb(138, 58, 128)
                                                                           : Color::Rgb(34, 139, 168));
           const Color horizon_warm = Color::Rgb(251, 146, 60);
           const Color horizon_cool = Color::Rgb(56, 189, 248);
           const Color horizon = LerpColor(horizon_cool, horizon_warm, warmth);
           const Color sky_top = LerpColor(sky_top_base, Color::Rgb(50, 28, 60), warmth * 0.35F);
           const Color sky_mid = LerpColor(sky_mid_base, horizon, 0.25F + exposure * 0.2F);

           paint.PushClip(area, CornerRadii{8.0F});
           paint.DrawRect(area,
                          LinearGradient{
                              .start = {0.0F, 0.0F},
                              .end = {0.0F, 1.0F},
                              .stops = {{0.0F, sky_top}, {0.58F, sky_mid}, {1.0F, horizon}},
                          });

           const Point sun_center{size.width * (0.28F + (cfg - 1.0F) / 28.0F), size.height * (0.46F - exposure * 0.12F)};
           const float sun_r = 16.0F + exposure * 14.0F;
           paint.DrawCircle(sun_center, sun_r * 2.1F, Color{horizon.red, horizon.green, horizon.blue, 0.18F});
           paint.DrawCircle(sun_center, sun_r * 1.4F, Color{horizon.red, horizon.green, horizon.blue, 0.30F});
           paint.DrawCircle(sun_center, sun_r, LerpColor(horizon, Color::White(), 0.55F));

           const int ring_count = hi_res ? 4 : 2;
           for (int i = 0; i < ring_count; ++i) {
             const float r = sun_r + 12.0F + static_cast<float>(i) * (8.0F + steps * 0.12F);
             paint.DrawArc(sun_center, r, -2.6F, 2.0F, Color::Rgb(255, 255, 255, 0.22F - static_cast<float>(i) * 0.04F),
                           StrokeStyle{.width = 1.25F, .cap = StrokeCap::Round});
           }

           Path far_ridge;
           far_ridge.MoveTo({0.0F, size.height})
               .LineTo({0.0F, size.height * 0.68F})
               .LineTo({size.width * 0.24F, size.height * 0.52F})
               .LineTo({size.width * 0.48F, size.height * 0.66F})
               .LineTo({size.width * 0.74F, size.height * 0.46F})
               .LineTo({size.width, size.height * 0.62F})
               .LineTo({size.width, size.height})
               .Close();
           paint.FillPath(far_ridge, Color::Rgb(22, 27, 48, 0.76F));

           Path near_ridge;
           near_ridge.MoveTo({0.0F, size.height})
               .LineTo({0.0F, size.height * 0.78F})
               .LineTo({size.width * 0.32F, size.height * 0.64F})
               .LineTo({size.width * 0.58F, size.height * 0.80F})
               .LineTo({size.width * 0.84F, size.height * 0.62F})
               .LineTo({size.width, size.height * 0.75F})
               .LineTo({size.width, size.height})
               .Close();
           paint.FillPath(near_ridge, Color::Rgb(11, 15, 25, 0.94F));

           paint.PopClip();
           paint.DrawBorder(area, Color::Rgb(255, 255, 255, 0.14F), StrokeStyle{.width = 1.0F}, CornerRadii{8.0F});
         })
      .With(Frame{.height = 128.0F});
}

View GradeSwatchBar(float warmth, float exposure) {
  return Canvas([warmth, exposure](PaintContext& paint, Size size) {
           const Rect area{0.0F, 0.0F, size.width, size.height};
           const Color left = LerpColor(Color::Rgb(30, 64, 175), Color::Rgb(180, 83, 9), warmth);
           const Color mid = LerpColor(Color::Rgb(56, 189, 248), Color::Rgb(245, 158, 11), warmth);
           const Color right = LerpColor(mid, Color::White(), 0.25F + exposure * 0.5F);
           paint.DrawRect(area,
                          LinearGradient{
                              .start = {0.0F, 0.5F},
                              .end = {1.0F, 0.5F},
                              .stops = {{0.0F, left}, {0.5F, mid}, {1.0F, right}},
                          },
                          CornerRadii{5.0F});
           paint.DrawBorder(area, Color::Rgb(255, 255, 255, 0.16F), StrokeStyle{.width = 1.0F}, CornerRadii{5.0F});
         })
      .With(Frame{.height = 14.0F});
}

View SectionTitle(std::string title, const UiPalette& palette) {
  return Text(std::move(title))
      .Style({Font::System(11.0F).WithWeight(FontWeight::Bold), palette.text_muted});
}

View ShortcutRow(std::string key_text, std::string action_text, const UiPalette& palette) {
  return Row{
      Text(std::move(key_text))
          .Style({Font::System(10.5F).WithWeight(FontWeight::SemiBold), palette.text_primary})
          .With(Padding(EdgeInsets::Symmetric(6.0F, 2.0F)), Background(palette.pill_bg), CornerRadius(5.0F)),
      Spacer(),
      Text(std::move(action_text)).Style({Font::System(11.5F), palette.text_secondary}),
  }.With(CrossAlign(CrossAxisAlignment::Center));
}

[[huxerui::composable]] View PreviewWorkspace() {
  auto graph = UseState(CreateStudioGraph());
  auto viewport = UseState(ne::Viewport{.offset = {28.0F, 24.0F}, .zoom = 0.92F});
  auto selection = UseState(ne::GraphSelection{.nodes = {"sampler"}});
  auto dark_theme = UseState(true);
  auto snap_enabled = UseState(true);
  auto minimap_visible = UseState(true);
  auto routing_index = UseState<std::size_t>(0);
  auto grid_index = UseState<std::size_t>(0);
  auto nav_index = UseState<std::size_t>(0);
  auto model_index = UseState<std::size_t>(0);
  auto prompt_text = UseState(TextEditingValue{.text = "Alpine sunset, volumetric mist"});
  auto seed_value = UseState(42.0F);
  auto steps_value = UseState(28.0F);
  auto cfg_value = UseState(7.5F);
  auto warmth_value = UseState(0.68F);
  auto exposure_value = UseState(0.45F);
  auto hi_res_fix = UseState(true);
  auto next_node_index = UseState(1);
  auto next_edge_index = UseState(10);
  auto status_note = UseState(std::string{"Ready — drag ports to wire or select an edge to reconnect"});
  auto controller = ne::UseNodeEditorController();

  const bool is_dark = dark_theme.Get();
  const UiPalette palette = ResolvePalette(is_dark);

  const ne::EdgeRouting routing = routing_index.Get() == 0
                                      ? ne::EdgeRouting::CubicBezier
                                      : (routing_index.Get() == 1 ? ne::EdgeRouting::SmoothStep
                                                                  : ne::EdgeRouting::Straight);
  const ne::GridPattern grid_pattern = grid_index.Get() == 0
                                           ? ne::GridPattern::Dots
                                           : (grid_index.Get() == 1
                                                  ? ne::GridPattern::Lines
                                                  : (grid_index.Get() == 2 ? ne::GridPattern::Crosses
                                                                           : ne::GridPattern::None));
  const ne::NavigationMode nav_mode =
      nav_index.Get() == 0 ? ne::NavigationMode::CanvasZoomWheel : ne::NavigationMode::TrackpadPanAndPinch;

  auto delete_selected = [graph, selection, status_note]() {
    const ne::GraphSelection sel = selection.Get();
    if (sel.Empty()) {
      return;
    }
    const std::size_t count = sel.nodes.size() + sel.edges.size();
    graph.Update([&sel](ne::GraphSnapshot& next) {
      next.nodes.erase(std::remove_if(next.nodes.begin(), next.nodes.end(),
                                      [&sel](const ne::NodeSpec& n) { return sel.ContainsNode(n.id); }),
                       next.nodes.end());
      next.edges.erase(std::remove_if(next.edges.begin(), next.edges.end(),
                                      [&sel](const ne::EdgeSpec& e) {
                                        return sel.ContainsEdge(e.id) || sel.ContainsNode(e.source.node_id) ||
                                               sel.ContainsNode(e.target.node_id);
                                      }),
                       next.edges.end());
    });
    selection = ne::GraphSelection{};
    status_note = "Removed " + std::to_string(count) + " selected item(s)";
  };

  auto add_filter_node = [graph, selection, next_node_index, status_note]() {
    const int idx = next_node_index.Get();
    next_node_index = idx + 1;
    const std::string new_id = "filter-" + std::to_string(idx);
    graph.Update([&new_id, idx](ne::GraphSnapshot& next) {
      next.nodes.push_back(ne::NodeSpec{
          .id = new_id,
          .position = {380.0F + static_cast<float>((idx % 4) * 36), 440.0F + static_cast<float>((idx % 3) * 32)},
          .size = Size{216.0F, 128.0F},
          .estimated_size = {216.0F, 128.0F},
          .ports = {
              TypedInput("in", "image", kAccentBlue, "Image"),
              TypedOutput("out", "image", kAccentBlue, "Image"),
          },
          .resizable = true,
          .min_size = {196.0F, 116.0F},
          .accessible_label = "Filter " + std::to_string(idx),
      });
    });
    selection = ne::GraphSelection{.nodes = {new_id}};
    status_note = "Added node '" + new_id + "'";
  };

  auto reset_workspace = [graph, selection, controller, status_note]() {
    graph = CreateStudioGraph();
    selection = ne::GraphSelection{.nodes = {"sampler"}};
    controller.FitView(52.0F);
    status_note = "Workspace reset to default studio pipeline";
  };

  const ne::GraphSnapshot& current_graph = graph.Get();
  const ne::GraphSelection& current_selection = selection.Get();

  View top_bar =
      Row{
          Row{
              Stack{}.With(Frame{.width = 12.0F, .height = 12.0F}, Background(kAccentViolet), CornerRadius(6.0F)),
              Text("NodeEditor Studio")
                  .Style({Font::System(14.5F).WithWeight(FontWeight::SemiBold), palette.text_primary}),
              ValuePill(std::to_string(current_graph.nodes.size()) + " nodes · " +
                            std::to_string(current_graph.edges.size()) + " edges",
                        palette),
          }.With(Spacing(10.0F), CrossAlign(CrossAxisAlignment::Center)),
          Spacer(),
          SegmentedButton({"Bezier", "Step", "Straight"}, routing_index)
              .OnChanged([routing_index](std::size_t idx) { routing_index = idx; }),
          Spacer(),
          Row{
              PrimaryButton("+ Add Node", add_filter_node, is_dark),
              SubtleButton("Fit View", [controller] { controller.FitView(52.0F); }, is_dark),
              SubtleButton("Reset", reset_workspace, is_dark),
              Chip(is_dark ? "Dark" : "Light", is_dark)
                  .OnChanged([dark_theme](bool v) { dark_theme = v; }),
          }.With(Spacing(8.0F), CrossAlign(CrossAxisAlignment::Center)),
      }
          .With(Padding(EdgeInsets::Symmetric(16.0F, 10.0F)), Background(palette.chrome_surface),
                CrossAlign(CrossAxisAlignment::Center));

  auto render_node = [prompt_text, seed_value, steps_value, cfg_value, warmth_value, exposure_value, hi_res_fix,
                      model_index, graph, palette](const ne::NodeRenderContext& ctx) -> View {
    const std::string& id = ctx.Node().id;
    const NodeMeta meta = LookupNodeMeta(id);

    if (id == "checkpoint") {
      return StudioNodeShell(
          ctx, meta, palette,
          Column{
              Text("Base Architecture").Style({Font::System(11.0F), palette.text_secondary}),
              SegmentedButton({"Flux", "SDXL", "Anime"}, model_index)
                  .OnChanged([model_index](std::size_t idx) { model_index = idx; }),
          }.With(Spacing(6.0F), CrossAlign(CrossAxisAlignment::Stretch)));
    }

    if (id == "prompt") {
      return StudioNodeShell(
          ctx, meta, palette,
          Column{
              TextField(prompt_text)
                  .Placeholder("Enter prompt...")
                  .Variant(TextFieldVariant::Outlined)
                  .OnChanged([prompt_text](const TextEditingValue& v) { prompt_text = v; }),
              ParameterRow("Seed", FormatInt(seed_value.Get()),
                           Slider(seed_value)
                               .Range(1.0F, 999.0F)
                               .Step(1.0F)
                               .OnChanged([seed_value](float v) { seed_value = v; }),
                           palette),
          }.With(Spacing(8.0F), CrossAlign(CrossAxisAlignment::Stretch)));
    }

    if (id == "sampler") {
      return StudioNodeShell(
          ctx, meta, palette,
          Column{
              ParameterRow("Steps", FormatInt(steps_value.Get()),
                           Slider(steps_value)
                               .Range(8.0F, 50.0F)
                               .Step(1.0F)
                               .OnChanged([steps_value](float v) { steps_value = v; }),
                           palette),
              ParameterRow("CFG Scale", FormatFixed1(cfg_value.Get()),
                           Slider(cfg_value)
                               .Range(1.0F, 15.0F)
                               .Step(0.5F)
                               .OnChanged([cfg_value](float v) { cfg_value = v; }),
                           palette),
              Row{
                  Text("Hi-Res Pass").Style({Font::System(11.5F), palette.text_secondary}),
                  Spacer(),
                  Switch(hi_res_fix.Get()).OnChanged([hi_res_fix](bool v) { hi_res_fix = v; }),
              }.With(CrossAlign(CrossAxisAlignment::Center)),
          }.With(Spacing(8.0F), CrossAlign(CrossAxisAlignment::Stretch)));
    }

    if (id == "grade") {
      return StudioNodeShell(
          ctx, meta, palette,
          Column{
              GradeSwatchBar(warmth_value.Get(), exposure_value.Get()),
              ParameterRow("Warmth", FormatInt(warmth_value.Get() * 100.0F) + "%",
                           Slider(warmth_value)
                               .Range(0.0F, 1.0F)
                               .Step(0.02F)
                               .OnChanged([warmth_value](float v) { warmth_value = v; }),
                           palette),
              ParameterRow("Exposure", FormatInt(exposure_value.Get() * 100.0F) + "%",
                           Slider(exposure_value)
                               .Range(0.0F, 1.0F)
                               .Step(0.02F)
                               .OnChanged([exposure_value](float v) { exposure_value = v; }),
                           palette),
          }.With(Spacing(8.0F), CrossAlign(CrossAxisAlignment::Stretch)));
    }

    if (id == "preview") {
      const bool connected = HasIncomingConnection(graph.Get(), "preview", "image");
      return StudioNodeShell(
          ctx, meta, palette,
          Column{
              ProceduralPreviewCanvas(model_index.Get(), steps_value.Get(), cfg_value.Get(), warmth_value.Get(),
                                      exposure_value.Get(), hi_res_fix.Get(), connected),
              Row{
                  Text(connected ? (hi_res_fix.Get() ? "1024×640 · Hi-Res" : "512×320 · Draft") : "No Signal")
                      .Style({Font::System(10.5F), palette.text_muted}),
                  Spacer(),
                  ValuePill(FormatInt(steps_value.Get()) + " st", palette),
              }.With(CrossAlign(CrossAxisAlignment::Center)),
          }.With(Spacing(6.0F), CrossAlign(CrossAxisAlignment::Stretch)));
    }

    return StudioNodeShell(
        ctx, meta, palette,
        Text("Custom embedded pass").Style({Font::System(11.5F), palette.text_secondary}));
  };

  View editor =
      ne::NodeEditor(graph, viewport, render_node)
          .Selection(selection)
          .Controller(controller)
          .DefaultEdgeRouting(routing)
          .Grid({.pattern = grid_pattern, .spacing = 24.0F, .snap_to_grid = snap_enabled.Get(), .snap_step = 12.0F})
          .Minimap({
              .visible = minimap_visible.Get(),
              .placement = ne::MinimapPlacement::BottomRight,
              .size = {196.0F, 128.0F},
              .margin = EdgeInsets::All(16.0F),
              .show_edges = true,
              .node_color = [](const ne::NodeSpec& node, bool selected) -> std::optional<Color> {
                const Color accent = LookupNodeMeta(node.id).accent;
                return selected ? accent : Color{accent.red, accent.green, accent.blue, 0.55F};
              },
          })
          .Interaction({.navigation_mode = nav_mode})
          .CanConnect([graph](const ne::ConnectionProposal& proposal) {
            const ne::GraphSnapshot& snap = graph.Get();
            const ne::PortSpec* src = snap.FindPort(proposal.source);
            const ne::PortSpec* dst = snap.FindPort(proposal.target);
            if (src == nullptr || dst == nullptr) {
              return false;
            }
            return src->type_tag.empty() || dst->type_tag.empty() || src->type_tag == dst->type_tag;
          })
          .OnViewportChanged([viewport](const ne::ViewportChangeEvent& event) { viewport = event.viewport; })
          .OnSelectionChanged([selection](const ne::SelectionChangeEvent& event) { selection = event.selection; })
          .OnNodesMoveRequested([graph](const ne::NodesMoveEvent& event) {
            graph.Update([&event](ne::GraphSnapshot& next) {
              for (const ne::NodePositionProposal& proposal : event.nodes) {
                for (ne::NodeSpec& node : next.nodes) {
                  if (node.id == proposal.node_id) {
                    node.position = proposal.position;
                    break;
                  }
                }
              }
            });
          })
          .OnNodeResizeRequested([graph](const ne::NodeResizeEvent& event) {
            graph.Update([&event](ne::GraphSnapshot& next) {
              for (ne::NodeSpec& node : next.nodes) {
                if (node.id == event.node_id) {
                  node.size = Size{event.world_bounds.width, event.world_bounds.height};
                  break;
                }
              }
            });
          })
          .OnConnectionRequested([graph, next_edge_index, status_note](const ne::ConnectionProposal& proposal) {
            const int id_num = next_edge_index.Get();
            next_edge_index = id_num + 1;
            graph.Update([&proposal, id_num](ne::GraphSnapshot& next) {
              if (proposal.replaced_edge_id.has_value()) {
                next.edges.erase(std::remove_if(next.edges.begin(), next.edges.end(),
                                                [&](const ne::EdgeSpec& e) {
                                                  return e.id == *proposal.replaced_edge_id;
                                                }),
                                 next.edges.end());
              }
              const bool duplicate = std::any_of(next.edges.begin(), next.edges.end(), [&](const ne::EdgeSpec& e) {
                return e.source == proposal.source && e.target == proposal.target;
              });
              if (!duplicate) {
                next.edges.push_back(ne::EdgeSpec{
                    .id = "edge-" + std::to_string(id_num),
                    .source = proposal.source,
                    .target = proposal.target,
                    .animated = true,
                });
              }
            });
            status_note = (proposal.replaced_edge_id.has_value() ? "Reconnected " : "Connected ") +
                          proposal.source.node_id + ":" + proposal.source.port_id + " -> " +
                          proposal.target.node_id + ":" + proposal.target.port_id;
          })
          .OnConnectionDroppedOnCanvas([status_note](const ne::ConnectionPreviewEvent& event) {
            status_note = "Wire released on canvas at (" + FormatInt(event.cursor_world.x) + ", " +
                          FormatInt(event.cursor_world.y) + ")";
          })
          .OnDeleteRequested([delete_selected](const ne::DeleteRequestEvent&) { delete_selected(); })
          .With(Grow());

  Views inspector_sections;

  if (!current_selection.nodes.empty()) {
    const std::string& first_id = current_selection.nodes.front();
    if (const ne::NodeSpec* sel_node = current_graph.FindNode(first_id)) {
      const NodeMeta meta = LookupNodeMeta(sel_node->id);
      Views port_badges;
      for (const ne::PortSpec& port : sel_node->ports) {
        const Color dot = port.color.value_or(kAccentBlue);
        port_badges.Add(
            Row{
                Stack{}.With(Frame{.width = 7.0F, .height = 7.0F}, Background(dot), CornerRadius(4.0F)),
                Text(port.id).Style({Font::System(11.5F), palette.text_primary}),
                Spacer(),
                Text(port.direction == ne::PortDirection::Output ? "OUT" : "IN")
                    .Style({Font::System(10.0F).WithWeight(FontWeight::Bold), palette.text_muted}),
            }.With(Spacing(6.0F), CrossAlign(CrossAxisAlignment::Center)));
      }

      inspector_sections.Add(
          Column{
              SectionTitle("SELECTED NODE", palette),
              Column{
                  Row{
                      Stack{}.With(Frame{.width = 9.0F, .height = 9.0F}, Background(meta.accent), CornerRadius(5.0F)),
                      Text(meta.title)
                          .Style({Font::System(13.0F).WithWeight(FontWeight::SemiBold), palette.text_primary})
                          .With(Grow()),
                      ValuePill(meta.category, palette),
                  }.With(Spacing(8.0F), CrossAlign(CrossAxisAlignment::Center)),
                  Row{
                      Text("Position").Style({Font::System(11.5F), palette.text_secondary}),
                      Spacer(),
                      ValuePill(FormatInt(sel_node->position.x) + ", " + FormatInt(sel_node->position.y), palette),
                  }.With(CrossAlign(CrossAxisAlignment::Center)),
                  Divider(),
                  Column{std::move(port_badges)}.With(Spacing(5.0F), CrossAlign(CrossAxisAlignment::Stretch)),
                  Row{
                      SubtleButton(
                          "Focus",
                          [controller, first_id] {
                            std::vector<std::string> ids{first_id};
                            controller.FocusNodes(ids, 80.0F);
                          },
                          is_dark)
                          .With(Grow()),
                      DangerButton("Delete", delete_selected, is_dark).With(Grow()),
                  }.With(Spacing(8.0F)),
              }
                  .With(Spacing(10.0F), Padding(12.0F), Background(palette.card_surface),
                        Border{palette.border, 1.0F}, CornerRadius(10.0F),
                        CrossAlign(CrossAxisAlignment::Stretch)),
          }.With(Spacing(8.0F), CrossAlign(CrossAxisAlignment::Stretch)));
    }
  }

  inspector_sections.Add(
      Column{
          SectionTitle("CANVAS", palette),
          Column{
              Column{
                  Text("Grid Pattern").Style({Font::System(11.5F), palette.text_secondary}),
                  SegmentedButton({"Dots", "Lines", "Cross", "Off"}, grid_index)
                      .OnChanged([grid_index](std::size_t idx) { grid_index = idx; }),
              }.With(Spacing(6.0F), CrossAlign(CrossAxisAlignment::Stretch)),
              Column{
                  Text("Navigation").Style({Font::System(11.5F), palette.text_secondary}),
                  SegmentedButton({"Wheel Zoom", "Trackpad"}, nav_index)
                      .OnChanged([nav_index](std::size_t idx) { nav_index = idx; }),
              }.With(Spacing(6.0F), CrossAlign(CrossAxisAlignment::Stretch)),
              Row{
                  Text("Snap to Grid").Style({Font::System(12.0F), palette.text_primary}),
                  Spacer(),
                  Switch(snap_enabled.Get()).OnChanged([snap_enabled](bool v) { snap_enabled = v; }),
              }.With(CrossAlign(CrossAxisAlignment::Center)),
              Row{
                  Text("Minimap Overlay").Style({Font::System(12.0F), palette.text_primary}),
                  Spacer(),
                  Switch(minimap_visible.Get()).OnChanged([minimap_visible](bool v) { minimap_visible = v; }),
              }.With(CrossAlign(CrossAxisAlignment::Center)),
              Divider(),
              Row{
                  SubtleButton(
                      "75%",
                      [controller] {
                        if (const auto vis = controller.VisibleWorldRect()) {
                          controller.CenterOn({vis->x + vis->width * 0.5F, vis->y + vis->height * 0.5F}, 0.75F);
                        }
                      },
                      is_dark)
                      .With(Grow()),
                  SubtleButton(
                      "100%",
                      [controller] {
                        if (const auto vis = controller.VisibleWorldRect()) {
                          controller.CenterOn({vis->x + vis->width * 0.5F, vis->y + vis->height * 0.5F}, 1.0F);
                        }
                      },
                      is_dark)
                      .With(Grow()),
                  SubtleButton(
                      "150%",
                      [controller] {
                        if (const auto vis = controller.VisibleWorldRect()) {
                          controller.CenterOn({vis->x + vis->width * 0.5F, vis->y + vis->height * 0.5F}, 1.5F);
                        }
                      },
                      is_dark)
                      .With(Grow()),
              }.With(Spacing(6.0F)),
          }
              .With(Spacing(10.0F), Padding(12.0F), Background(palette.card_surface),
                    Border{palette.border, 1.0F}, CornerRadius(10.0F),
                    CrossAlign(CrossAxisAlignment::Stretch)),
      }.With(Spacing(8.0F), CrossAlign(CrossAxisAlignment::Stretch)));

  inspector_sections.Add(
      Column{
          SectionTitle("SHORTCUTS", palette),
          Column{
              ShortcutRow("Wheel / Pinch", "Zoom", palette),
              ShortcutRow("Mid / Space+Drag", "Pan canvas", palette),
              ShortcutRow("Drag Empty", "Marquee select", palette),
              ShortcutRow("Ctrl + A / Del", "Select / Delete", palette),
          }
              .With(Spacing(7.0F), Padding(12.0F), Background(palette.card_surface),
                    Border{palette.border, 1.0F}, CornerRadius(10.0F),
                    CrossAlign(CrossAxisAlignment::Stretch)),
      }.With(Spacing(8.0F), CrossAlign(CrossAxisAlignment::Stretch)));

  View inspector =
      ScrollView(
          Column{std::move(inspector_sections)}
              .With(Spacing(14.0F), Padding(14.0F), CrossAlign(CrossAxisAlignment::Stretch)))
          .With(Frame{.width = 272.0F}, Background(palette.panel_surface));

  View status_bar =
      Row{
          ValuePill("Zoom " + FormatInt(viewport.Get().zoom * 100.0F) + "%", palette),
          Text("Selected: " + std::to_string(current_selection.nodes.size()) + "N / " +
               std::to_string(current_selection.edges.size()) + "E")
              .Style({Font::System(11.5F), palette.text_secondary}),
          Spacer(),
          Text(status_note.Get()).Style({Font::System(11.5F), palette.text_muted}),
      }
          .With(Spacing(14.0F), Padding(EdgeInsets::Symmetric(14.0F, 6.0F)), Background(palette.chrome_surface),
                CrossAlign(CrossAxisAlignment::Center));

  View workspace = Column{
      std::move(top_bar),
      Divider(),
      Row{
          std::move(editor),
          Divider(Axis::Vertical),
          std::move(inspector),
      }.With(Grow(), CrossAlign(CrossAxisAlignment::Stretch)),
      Divider(),
      std::move(status_bar),
  }.With(Grow(), CrossAlign(CrossAxisAlignment::Stretch));

  return Theme{BuildStudioTheme(is_dark), std::move(workspace)};
}

} // namespace

View App() {
  return PreviewWorkspace();
}

const Application application{
    App,
    {
        .window = {
            .title = "HuxerUI NodeEditor Studio Preview",
            .initial_size = {1280.0F, 780.0F},
            .minimum_size = Size{920.0F, 580.0F},
        },
    },
};
