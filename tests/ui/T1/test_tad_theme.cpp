// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <imgui.h>
#include <imgui_node_editor.h>
#include <pmo/gui/golden.h>
#include <pmo/gui/ui.h>
#include <tad/font.h>
#include <tad/glyph.h>
#include <tad/icons.h>
#include <tad/theme.h>
#include <tad/tokens.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

#include "sha256.h"
#include "specimen.h"

using namespace pmo::ui;
using pmo::gui::Rgba;

namespace {

Color hex(const char* s) { return parse_color(s); }

void check_color(const char* name, Color actual, const char* expected) {
  INFO(name);
  const Color want = hex(expected);
  CHECK(actual.r == want.r);
  CHECK(actual.g == want.g);
  CHECK(actual.b == want.b);
  CHECK(actual.a == want.a);
}

bool near(double a, double b, double eps = 0.02) { return std::abs(a - b) <= eps; }

Rgba rgba_of(Color c) { return {c.r, c.g, c.b, c.a}; }

Color composite(Color src, Color dst) {
  auto ch = [](uint8_t s, uint8_t d, uint8_t a) {
    return uint8_t((int(s) * int(a) + int(d) * (255 - int(a)) + 127) / 255);
  };
  return {ch(src.r, dst.r, src.a), ch(src.g, dst.g, src.a), ch(src.b, dst.b, src.a), 255};
}

Color resolve_named(const std::string& name, ThemeMode mode, const char* accent) {
  ResolvedColors r = resolve_colors(mode, accent ? accent : (mode == ThemeMode::Light ? "#C93B2B" : "#3B6EA5"));
  const ColorTokens& c = r.color;
  struct Entry { const char* n; const Color* p; };
  const Entry entries[] = {
      {"bg", &c.bg}, {"bg_canvas", &c.bg_canvas}, {"panel", &c.panel},
      {"surface_elevated", &c.surface_elevated}, {"ink", &c.ink}, {"ink_muted", &c.ink_muted},
      {"ink_inverted", &c.ink_inverted}, {"border", &c.border}, {"border_subtle", &c.border_subtle},
      {"border_disabled", &c.border_disabled}, {"grid_line", &c.grid_line},
      {"grid_crosshair", &c.grid_crosshair}, {"accent", &c.accent}, {"accent_hover", &c.accent_hover},
      {"destructive", &c.destructive}, {"link", &c.link}, {"badge_bg", &c.badge_bg},
      {"badge_text", &c.badge_text}, {"module_header_bg", &c.module_header_bg},
      {"module_header_text", &c.module_header_text}, {"button_primary_bg", &c.button_primary_bg},
      {"button_primary_text", &c.button_primary_text}, {"button_secondary_bg", &c.button_secondary_bg},
      {"button_secondary_text", &c.button_secondary_text}, {"button_disabled_bg", &c.button_disabled_bg},
      {"button_disabled_border", &c.button_disabled_border}, {"button_disabled_text", &c.button_disabled_text},
      {"knob_body", &c.knob_body}, {"knob_notch", &c.knob_notch}, {"knob_dot_active", &c.knob_dot_active},
      {"knob_dot_inactive", &c.knob_dot_inactive}, {"slider_track", &c.slider_track},
      {"slider_tick", &c.slider_tick}, {"slider_thumb", &c.slider_thumb},
      {"slider_thumb_neutral", &c.slider_thumb_neutral}, {"shadow_offset", &c.shadow_offset},
      {"cable.audio", &c.cable_audio}, {"cable.modulation", &c.cable_modulation},
      {"cable.selected", &c.cable_selected}, {"cable.feedback", &c.cable_feedback},
      {"cable.invalid", &c.cable_invalid}, {"status.error", &c.status_error},
      {"status.warning", &c.status_warning}, {"status.ok", &c.status_ok},
  };
  for (const Entry& e : entries)
    if (name == e.n) return *e.p;
  return {};
}

void ensure_evidence() { std::filesystem::create_directories(PMO_EVIDENCE_DIR); }

struct RenderResult {
  pmo::gui::Image image;
  pmo::gui::WidgetRegistry widgets;
};

RenderResult render_live(int width, int height, float dpi, ThemeMode mode, const char* accent, int scale_pct) {
  pmo::gui::UiConfig cfg;
  cfg.width = width;
  cfg.height = height;
  cfg.dpi_scale = dpi;
  pmo::gui::Ui ui(cfg);
  tadtest::SpecimenState state;
  state.theme.set_mode(mode);
  state.theme.set_accent(accent);
  state.theme.set_scale_percent(scale_pct);
  ui.set_scene([&] { tadtest::draw_specimen(state, width, height); });
  ui.settle();
  RenderResult out;
  out.image = ui.image();
  out.widgets = ui.widgets();
  return out;
}

void golden_shot(const std::string& name, int width, int height, float dpi, ThemeMode mode, const char* accent,
                 int scale_pct, bool golden) {
  pmo::gui::UiConfig cfg;
  cfg.width = width;
  cfg.height = height;
  cfg.dpi_scale = dpi;
  pmo::gui::Ui ui(cfg);
  tadtest::SpecimenState state;
  state.theme.set_mode(mode);
  state.theme.set_accent(accent);
  state.theme.set_scale_percent(scale_pct);
  ui.set_scene([&] { tadtest::draw_specimen(state, width, height); });
  ui.settle();
  ensure_evidence();
  const std::string out = std::string(PMO_EVIDENCE_DIR) + "/" + name + ".png";
  CHECK(ui.write_png(out));
  if (golden) {
    const std::string golden_path = std::string(PMO_GOLDEN_DIR) + "/" + name + ".png";
    const std::string diff = std::string(PMO_EVIDENCE_DIR) + "/" + name + "-diff.png";
    const auto res = pmo::gui::check_golden(ui.image(), golden_path, diff, 2);
    CHECK_MESSAGE(res.ok, res.message);
  }
}

}

TEST_CASE("tokens: every colour token matches the prototype for light and dark") {
  const Tokens& t = kTokens;
  CHECK(t.meta.grid_unit_px == 4);
  CHECK(t.meta.corner_radius_px == 0);
  CHECK(t.meta.shadow_blur_px == 0);
  CHECK(t.meta.system == std::string("Technical Archival Drafting (TAD)"));
  CHECK(t.meta.default_theme == ThemeMode::Light);
  CHECK(t.meta.secondary_theme == ThemeMode::Dark);
  const ColorTokens& l = t.themes[0].color;
  const ColorTokens& d = t.themes[1].color;
#define CHECK_COLOR_TOKEN(field, lh, dh) \
  check_color("light " #field, l.field, lh); \
  check_color("dark " #field, d.field, dh)
  CHECK_COLOR_TOKEN(bg, "#F1EFEA", "#171716");
  CHECK_COLOR_TOKEN(bg_canvas, "#F1EFEA", "#171716");
  CHECK_COLOR_TOKEN(panel, "#F7F5F1", "#20201E");
  CHECK_COLOR_TOKEN(surface_elevated, "#FAF9F6", "#292926");
  CHECK_COLOR_TOKEN(ink, "#1C1C1B", "#D8D6CF");
  CHECK_COLOR_TOKEN(ink_muted, "#6E6D6A", "#84827B");
  CHECK_COLOR_TOKEN(ink_inverted, "#F7F5F1", "#171716");
  CHECK_COLOR_TOKEN(border, "#1C1C1B", "#333330");
  CHECK_COLOR_TOKEN(border_subtle, "#C8C6C0", "#2B2B28");
  CHECK_COLOR_TOKEN(border_disabled, "#B8B6B0", "#30302D");
  CHECK_COLOR_TOKEN(grid_line, "#DFDDD6", "#21211F");
  CHECK_COLOR_TOKEN(grid_crosshair, "#8C8A84", "#3C3C38");
  CHECK_COLOR_TOKEN(accent, "#C93B2B", "#3B6EA5");
  CHECK_COLOR_TOKEN(accent_hover, "#B03224", "#4D82BA");
  CHECK_COLOR_TOKEN(destructive, "#C93B2B", "#3B6EA5");
  CHECK_COLOR_TOKEN(link, "#C93B2B", "#5A8EC4");
  CHECK_COLOR_TOKEN(badge_bg, "#1C1C1B", "#333330");
  CHECK_COLOR_TOKEN(badge_text, "#F7F5F1", "#E6E4DC");
  CHECK_COLOR_TOKEN(module_header_bg, "#1C1C1B", "#333330");
  CHECK_COLOR_TOKEN(module_header_text, "#F7F5F1", "#E6E4DC");
  CHECK_COLOR_TOKEN(button_primary_bg, "#1C1C1B", "#D8D6CF");
  CHECK_COLOR_TOKEN(button_primary_text, "#F7F5F1", "#171716");
  CHECK_COLOR_TOKEN(button_secondary_bg, "#F7F5F1", "#242421");
  CHECK_COLOR_TOKEN(button_secondary_text, "#1C1C1B", "#D8D6CF");
  CHECK_COLOR_TOKEN(button_disabled_bg, "#F7F5F1", "#1D1D1B");
  CHECK_COLOR_TOKEN(button_disabled_border, "#B8B6B0", "#2E2E2B");
  CHECK_COLOR_TOKEN(button_disabled_text, "#6E6D6A", "#5E5D58");
  CHECK_COLOR_TOKEN(knob_body, "#1C1C1B", "#333330");
  CHECK_COLOR_TOKEN(knob_notch, "#F7F5F1", "#ECEAE3");
  CHECK_COLOR_TOKEN(knob_dot_active, "#1C1C1B", "#C9C7BF");
  CHECK_COLOR_TOKEN(knob_dot_inactive, "#B8B6B0", "#383834");
  CHECK_COLOR_TOKEN(slider_track, "#1C1C1B", "#9E9C94");
  CHECK_COLOR_TOKEN(slider_tick, "#9A9892", "#44443F");
  CHECK_COLOR_TOKEN(slider_thumb, "#C93B2B", "#3B6EA5");
  CHECK_COLOR_TOKEN(slider_thumb_neutral, "#1C1C1B", "#D8D6CF");
  CHECK_COLOR_TOKEN(shadow_offset, "#1C1C1B24", "#00000059");
  CHECK_COLOR_TOKEN(cable_audio, "#1C1C1B", "#CAC8C0");
  CHECK_COLOR_TOKEN(cable_modulation, "#1C1C1B", "#7B7972");
  CHECK_COLOR_TOKEN(cable_selected, "#C93B2B", "#3B6EA5");
  CHECK_COLOR_TOKEN(cable_feedback, "#1C1C1B", "#9A9890");
  CHECK_COLOR_TOKEN(cable_invalid, "#C93B2B", "#3B6EA5");
  CHECK_COLOR_TOKEN(status_error, "#C93B2B", "#E0523D");
  CHECK_COLOR_TOKEN(status_warning, "#B56E1E", "#D98A32");
  CHECK_COLOR_TOKEN(status_ok, "#1C1C1B", "#ECEAE4");
#undef CHECK_COLOR_TOKEN
  CHECK(hex("#1C1C1B24").a == 0x24);
  CHECK(hex("#00000059").a == 0x59);
  CHECK(hex("#ABCDEF").r == 0xAB);
  CHECK(hex("#ABCDEF").g == 0xCD);
  CHECK(hex("#ABCDEF").b == 0xEF);
  CHECK(hex("#ABCDEF").a == 0xFF);
}

TEST_CASE("tokens: spacing, radii, strokes, shadows, layout, font, rules, motion and component sizes") {
  const Tokens& t = kTokens;
  CHECK(t.space.xs == 4);
  CHECK(t.space.s == 8);
  CHECK(t.space.m == 12);
  CHECK(t.space.l == 16);
  CHECK(t.space.xl == 24);
  CHECK(t.space.module_padding == 8);
  CHECK(t.space.inspector_width == 280);
  CHECK(t.space.inspector_collapsed_strip == 12);
  CHECK(t.space.topbar_height == 44);
  CHECK(t.space.utilitybar_height == 44);
  CHECK(t.space.selection_bracket_offset == 3);
  CHECK(t.space.selection_bracket_arm == 9);
  CHECK(t.radius.box == 0);
  CHECK(t.radius.control == 0);
  CHECK(t.radius.button == 0);
  CHECK(t.radius.badge == 0);
  CHECK(t.radius.port_audio == 4);
  CHECK(t.radius.port_mod == 0);
  CHECK(t.stroke.hairline == doctest::Approx(1.0f));
  CHECK(t.stroke.border == doctest::Approx(1.0f));
  CHECK(t.stroke.cable == doctest::Approx(1.5f));
  CHECK(t.stroke.cable_selected == doctest::Approx(1.8f));
  CHECK(t.stroke.selection_bracket == doctest::Approx(1.5f));
  CHECK(t.stroke.glyph_default == doctest::Approx(1.5f));
  CHECK(t.shadow.element_flat.dx == -2);
  CHECK(t.shadow.element_flat.dy == 2);
  CHECK(t.shadow.element_flat.blur == 0);
  CHECK(t.shadow.popover_flat.dx == -3);
  CHECK(t.shadow.popover_flat.dy == 3);
  CHECK(t.shadow.popover_flat.blur == 0);
  CHECK(t.shadow.header_bar_flat.dx == 0);
  CHECK(t.shadow.header_bar_flat.dy == 3);
  CHECK(t.shadow.header_bar_flat.height == 3);
  CHECK(t.shadow.header_bar_flat.blur == 0);
  CHECK(t.shadow.inspector_open_flat.dx == -4);
  CHECK(t.shadow.inspector_open_flat.dy == 4);
  CHECK(t.shadow.inspector_open_flat.width == 4);
  CHECK(t.shadow.inspector_open_flat.blur == 0);
  CHECK(t.shadow.inspector_collapsed_flat.dx == -3);
  CHECK(t.shadow.inspector_collapsed_flat.dy == 3);
  CHECK(t.shadow.inspector_collapsed_flat.width == 3);
  CHECK(t.shadow.inspector_collapsed_flat.blur == 0);
  CHECK(t.layout.preset_grid_open.cols == 4);
  CHECK(t.layout.preset_grid_open.rows == 8);
  CHECK(t.layout.preset_grid_closed.cols == 5);
  CHECK(t.layout.preset_grid_closed.rows == 8);
  CHECK(t.layout.inspector_behavior[0] == InspectorBehavior::Overlay);
  CHECK(t.layout.inspector_behavior[1] == InspectorBehavior::Overlay);
  CHECK(t.layout.inspector_behavior[2] == InspectorBehavior::Reflow);
  CHECK(std::string(t.font.family.ui) == "IBMPlexSans-Regular.ttf");
  CHECK(std::string(t.font.family.ui_bold) == "IBMPlexSans-SemiBold.ttf");
  CHECK(std::string(t.font.family.mono) == "IBMPlexMono-Regular.ttf");
  CHECK(std::string(t.font.family.mono_bold) == "IBMPlexMono-SemiBold.ttf");
  CHECK_FALSE(t.font.user_configurable);
  CHECK(std::string(t.font.license).find("SIL Open Font License 1.1") != std::string::npos);
  CHECK(t.font.size.micro == 10);
  CHECK(t.font.size.label == 11);
  CHECK(t.font.size.body == 12);
  CHECK(t.font.size.nav == 13);
  CHECK(t.font.size.title == 16);
  CHECK(t.font.size.info_title == 15);
  CHECK(t.settings_rules.tooltips_always_on);
  CHECK(t.settings_rules.mpe_always_auto);
  CHECK_FALSE(t.settings_rules.autosave_enabled);
  CHECK(t.settings_rules.instant_apply);
  CHECK(std::string(t.settings_rules.mpe_mode_default) == "auto");
  CHECK(t.settings_rules.envelope_max_sec == 30);
  CHECK(t.motion.hover_ms == 100);
  CHECK(t.motion.value_ms == 140);
  CHECK(t.motion.inspector_toggle_ms == 150);
  CHECK(t.component.module_header_height == 26);
  CHECK(t.component.module_min_width == 156);
  CHECK(t.component.module_max_width == 268);
  CHECK(t.component.graphic_height == 64);
  CHECK(t.component.graphic_audio_out_height == 42);
  CHECK(t.component.graphic_inspector_height == 68);
  CHECK(t.component.knob_size == 62);
  CHECK(t.component.grid_minor == 24);
  CHECK(t.component.grid_major == 96);
}

TEST_CASE("theme: accent normalisation, brightness shift and resolved colours") {
  CHECK(normalize_accent("c93b2b") == "#C93B2B");
  CHECK(normalize_accent("  #c93b2b  ") == "#C93B2B");
  CHECK(normalize_accent("#123") == "#C93B2B");
  CHECK(normalize_accent("#1234567") == "#C93B2B");
  CHECK(normalize_accent("") == "#C93B2B");
  CHECK(normalize_accent("not-a-colour") == "#C93B2B");
  CHECK(shift_brightness(hex("#010203"), -22) == hex("#000000"));
  CHECK(shift_brightness(hex("#FDFEFF"), 22) == hex("#FFFFFF"));
  CHECK(shift_brightness(hex("#3366CC"), -22) == hex("#1D50B6"));
  CHECK(shift_brightness(hex("#3366CC"), 22) == hex("#497CE2"));

  const ResolvedColors lr = resolve_colors(ThemeMode::Light, "#1E6B63");
  CHECK(lr.color.accent == hex("#1E6B63"));
  CHECK(lr.color.accent_hover == hex("#08554D"));
  CHECK(lr.color.destructive == hex("#1E6B63"));
  CHECK(lr.color.link == hex("#1E6B63"));
  CHECK(lr.color.slider_thumb == hex("#1E6B63"));
  CHECK(lr.color.cable_selected == hex("#1E6B63"));
  CHECK(lr.color.cable_invalid == lr.color.status_error);
  CHECK(lr.color.cable_audio == hex("#1C1C1B"));
  CHECK(lr.color.cable_modulation == hex("#1C1C1B"));
  CHECK(lr.color.cable_feedback == hex("#1C1C1B"));

  const ResolvedColors dr = resolve_colors(ThemeMode::Dark, "#1E6B63");
  CHECK(dr.color.accent == hex("#1E6B63"));
  CHECK(dr.color.accent_hover == hex("#348179"));
  CHECK(dr.color.destructive == hex("#1E6B63"));
  CHECK(dr.color.link == hex("#1E6B63"));
  CHECK(dr.color.slider_thumb == hex("#1E6B63"));
  CHECK(dr.color.cable_selected == hex("#1E6B63"));
  CHECK(dr.color.cable_invalid == hex("#E0523D"));
  CHECK(dr.color.cable_audio == hex("#CAC8C0"));
  CHECK(dr.color.cable_modulation == hex("#7B7972"));
  CHECK(dr.color.cable_feedback == hex("#9A9890"));

  const ResolvedColors bad = resolve_colors(ThemeMode::Light, "nope");
  CHECK(bad.color.accent == hex("#C93B2B"));

  Theme theme;
  CHECK(theme.mode() == ThemeMode::Light);
  CHECK(theme.accent_hex() == "#C93B2B");
  CHECK(theme.scale_percent() == 100);
  CHECK(theme.scale() == doctest::Approx(1.0f));
  theme.set_mode(ThemeMode::Dark);
  CHECK(theme.mode() == ThemeMode::Dark);
  theme.set_accent("#3b6ea5");
  CHECK(theme.accent_hex() == "#3B6EA5");
  CHECK(theme.colors().color.accent == hex("#3B6EA5"));
  CHECK(theme.set_scale_percent(50) == 75);
  CHECK(theme.scale_percent() == 75);
  CHECK(theme.scale() == doctest::Approx(0.75f));
  CHECK(theme.set_scale_percent(250) == 200);
  CHECK(theme.scale_percent() == 200);
  CHECK(theme.set_scale_percent(150) == 150);
  CHECK(theme.scale_percent() == 150);
  CHECK(theme.motion_ms(Motion::Hover) == 100);
  CHECK(theme.motion_ms(Motion::Value) == 140);
  CHECK(theme.motion_ms(Motion::InspectorToggle) == 150);
  CHECK(theme.font_size(FontSize::Micro) == doctest::Approx(15.0f));
  CHECK(theme.font_size(FontSize::Label) == doctest::Approx(16.5f));
  CHECK(theme.font_size(FontSize::Body) == doctest::Approx(18.0f));
  CHECK(theme.font_size(FontSize::Nav) == doctest::Approx(19.5f));
  CHECK(theme.font_size(FontSize::Title) == doctest::Approx(24.0f));
  CHECK(theme.font_size(FontSize::InfoTitle) == doctest::Approx(22.5f));
}

TEST_CASE("theme: scale clamps at 75 and 200 and ImGui/NodeEditor styles map tokens") {
  Theme theme;
  theme.set_mode(ThemeMode::Light);
  theme.set_scale_percent(150);
  const Tokens& t = kTokens;
  const ColorTokens& c = theme.colors().color;
  ImGuiStyle style;
  theme.apply(style);
  CHECK(style.FontSizeBase == doctest::Approx(11.0f * 1.5f));
  CHECK(style.WindowRounding == doctest::Approx(0.0f));
  CHECK(style.FrameRounding == doctest::Approx(0.0f));
  CHECK(style.WindowBorderSize == doctest::Approx(1.5f));
  CHECK(style.FrameBorderSize == doctest::Approx(1.5f));
  CHECK(style.WindowPadding.x == doctest::Approx(12.0f * 1.5f));
  CHECK(style.WindowPadding.y == doctest::Approx(8.0f * 1.5f));
  CHECK(style.FramePadding.x == doctest::Approx(8.0f * 1.5f));
  CHECK(style.FramePadding.y == doctest::Approx(4.0f * 1.5f));
  CHECK(style.ItemSpacing.x == doctest::Approx(8.0f * 1.5f));
  CHECK(style.ItemSpacing.y == doctest::Approx(8.0f * 1.5f));
  CHECK(style.ItemInnerSpacing.x == doctest::Approx(4.0f * 1.5f));
  CHECK(style.ScrollbarSize == doctest::Approx(8.0f * 1.5f));
  CHECK(style.SeparatorSize == doctest::Approx(1.0f * 1.5f));
  CHECK(style.HoverStationaryDelay == doctest::Approx(t.motion.hover_ms / 1000.0f));
  CHECK(style.HoverDelayShort == doctest::Approx(t.motion.hover_ms / 1000.0f));
  CHECK(style.HoverDelayNormal == doctest::Approx(t.motion.value_ms / 1000.0f));
  CHECK(style.AntiAliasedLines);
  CHECK(style.AntiAliasedFill);
  CHECK_FALSE(style.AntiAliasedLinesUseTex);
  CHECK(style.Colors[ImGuiCol_Text] == to_vec4(c.ink));
  CHECK(style.Colors[ImGuiCol_TextDisabled] == to_vec4(c.ink_muted));
  CHECK(style.Colors[ImGuiCol_WindowBg] == to_vec4(c.panel));
  CHECK(style.Colors[ImGuiCol_ChildBg] == to_vec4(c.bg));
  CHECK(style.Colors[ImGuiCol_PopupBg] == to_vec4(c.surface_elevated));
  CHECK(style.Colors[ImGuiCol_Border] == to_vec4(c.border));
  CHECK(style.Colors[ImGuiCol_BorderShadow] == to_vec4(c.shadow_offset));
  CHECK(style.Colors[ImGuiCol_FrameBg] == to_vec4(c.panel));
  CHECK(style.Colors[ImGuiCol_FrameBgHovered] == to_vec4(c.surface_elevated));
  CHECK(style.Colors[ImGuiCol_FrameBgActive] == to_vec4(c.surface_elevated));
  CHECK(style.Colors[ImGuiCol_TitleBg] == to_vec4(c.module_header_bg));
  CHECK(style.Colors[ImGuiCol_TitleBgActive] == to_vec4(c.module_header_bg));
  CHECK(style.Colors[ImGuiCol_TitleBgCollapsed] == to_vec4(c.module_header_bg));
  CHECK(style.Colors[ImGuiCol_MenuBarBg] == to_vec4(c.panel));
  CHECK(style.Colors[ImGuiCol_ScrollbarBg] == to_vec4(c.bg));
  CHECK(style.Colors[ImGuiCol_ScrollbarGrab] == to_vec4(c.border_subtle));
  CHECK(style.Colors[ImGuiCol_ScrollbarGrabHovered] == to_vec4(c.border));
  CHECK(style.Colors[ImGuiCol_ScrollbarGrabActive] == to_vec4(c.accent));
  CHECK(style.Colors[ImGuiCol_CheckMark] == to_vec4(c.accent));
  CHECK(style.Colors[ImGuiCol_SliderGrab] == to_vec4(c.slider_thumb));
  CHECK(style.Colors[ImGuiCol_SliderGrabActive] == to_vec4(c.accent_hover));
  CHECK(style.Colors[ImGuiCol_Button] == to_vec4(c.button_secondary_bg));
  CHECK(style.Colors[ImGuiCol_ButtonHovered] == to_vec4(c.surface_elevated));
  CHECK(style.Colors[ImGuiCol_ButtonActive] == to_vec4(c.button_primary_bg));
  CHECK(style.Colors[ImGuiCol_Header] == to_vec4(c.module_header_bg));
  CHECK(style.Colors[ImGuiCol_HeaderHovered] == to_vec4(c.accent));
  CHECK(style.Colors[ImGuiCol_HeaderActive] == to_vec4(c.accent_hover));
  CHECK(style.Colors[ImGuiCol_Separator] == to_vec4(c.border_subtle));
  CHECK(style.Colors[ImGuiCol_SeparatorHovered] == to_vec4(c.accent));
  CHECK(style.Colors[ImGuiCol_SeparatorActive] == to_vec4(c.accent_hover));
  CHECK(style.Colors[ImGuiCol_ResizeGrip] == to_vec4(c.border_subtle));
  CHECK(style.Colors[ImGuiCol_ResizeGripHovered] == to_vec4(c.accent));
  CHECK(style.Colors[ImGuiCol_ResizeGripActive] == to_vec4(c.accent_hover));
  CHECK(style.Colors[ImGuiCol_InputTextCursor] == to_vec4(c.ink));
  CHECK(style.Colors[ImGuiCol_Tab] == to_vec4(c.panel));
  CHECK(style.Colors[ImGuiCol_TabHovered] == to_vec4(c.surface_elevated));
  CHECK(style.Colors[ImGuiCol_TabSelected] == to_vec4(c.module_header_bg));
  CHECK(style.Colors[ImGuiCol_TabSelectedOverline] == to_vec4(c.accent));
  CHECK(style.Colors[ImGuiCol_TabDimmed] == to_vec4(c.panel));
  CHECK(style.Colors[ImGuiCol_TabDimmedSelected] == to_vec4(c.surface_elevated));
  CHECK(style.Colors[ImGuiCol_TabDimmedSelectedOverline] == to_vec4(c.border_subtle));
  CHECK(style.Colors[ImGuiCol_PlotLines] == to_vec4(c.ink));
  CHECK(style.Colors[ImGuiCol_PlotLinesHovered] == to_vec4(c.accent));
  CHECK(style.Colors[ImGuiCol_PlotHistogram] == to_vec4(c.accent));
  CHECK(style.Colors[ImGuiCol_PlotHistogramHovered] == to_vec4(c.accent_hover));
  CHECK(style.Colors[ImGuiCol_TableHeaderBg] == to_vec4(c.module_header_bg));
  CHECK(style.Colors[ImGuiCol_TableBorderStrong] == to_vec4(c.border));
  CHECK(style.Colors[ImGuiCol_TableBorderLight] == to_vec4(c.border_subtle));
  CHECK(style.Colors[ImGuiCol_TableRowBg] == to_vec4(c.bg));
  CHECK(style.Colors[ImGuiCol_TableRowBgAlt] == to_vec4(c.panel));
  CHECK(style.Colors[ImGuiCol_TextLink] == to_vec4(c.link));
  CHECK(style.Colors[ImGuiCol_TextSelectedBg] == to_vec4(c.accent));
  CHECK(style.Colors[ImGuiCol_TreeLines] == to_vec4(c.border_subtle));
  CHECK(style.Colors[ImGuiCol_DragDropTarget] == to_vec4(c.accent));
  CHECK(style.Colors[ImGuiCol_DragDropTargetBg] == to_vec4(c.accent));
  CHECK(style.Colors[ImGuiCol_UnsavedMarker] == to_vec4(c.accent));
  CHECK(style.Colors[ImGuiCol_NavCursor] == to_vec4(c.accent));
  CHECK(style.Colors[ImGuiCol_NavWindowingHighlight] == to_vec4(c.accent_hover));
  CHECK(style.Colors[ImGuiCol_NavWindowingDimBg] == to_vec4(c.shadow_offset));
  CHECK(style.Colors[ImGuiCol_ModalWindowDimBg] == to_vec4(c.shadow_offset));

  ax::NodeEditor::Style ns;
  theme.apply(ns);
  CHECK(ns.NodePadding.x == doctest::Approx(t.space.module_padding * 1.5f));
  CHECK(ns.NodePadding.y == doctest::Approx(t.space.module_padding * 1.5f));
  CHECK(ns.NodeRounding == doctest::Approx(0.0f));
  CHECK(ns.NodeBorderWidth == doctest::Approx(1.5f));
  CHECK(ns.HoveredNodeBorderWidth == doctest::Approx(t.stroke.selection_bracket * 1.5f));
  CHECK(ns.SelectedNodeBorderWidth == doctest::Approx(t.stroke.cable_selected * 1.5f));
  CHECK(ns.PinRounding == doctest::Approx(t.radius.port_audio * 1.5f));
  CHECK(ns.PinBorderWidth == doctest::Approx(1.5f));
  CHECK(ns.ScrollDuration == doctest::Approx(t.motion.inspector_toggle_ms / 1000.0f));
  CHECK(ns.GroupRounding == doctest::Approx(0.0f));
  CHECK(ns.GroupBorderWidth == doctest::Approx(1.5f));
  CHECK(ns.Colors[ax::NodeEditor::StyleColor_Bg] == to_vec4(c.bg_canvas));
  CHECK(ns.Colors[ax::NodeEditor::StyleColor_Grid] == to_vec4(c.grid_line));
  CHECK(ns.Colors[ax::NodeEditor::StyleColor_NodeBg] == to_vec4(c.panel));
  CHECK(ns.Colors[ax::NodeEditor::StyleColor_NodeBorder] == to_vec4(c.border));
  CHECK(ns.Colors[ax::NodeEditor::StyleColor_HovNodeBorder] == to_vec4(c.accent));
  CHECK(ns.Colors[ax::NodeEditor::StyleColor_SelNodeBorder] == to_vec4(c.accent_hover));
  CHECK(ns.Colors[ax::NodeEditor::StyleColor_NodeSelRect] == to_vec4(c.accent));
  CHECK(ns.Colors[ax::NodeEditor::StyleColor_NodeSelRectBorder] == to_vec4(c.accent));
  CHECK(ns.Colors[ax::NodeEditor::StyleColor_HovLinkBorder] == to_vec4(c.accent));
  CHECK(ns.Colors[ax::NodeEditor::StyleColor_SelLinkBorder] == to_vec4(c.cable_selected));
  CHECK(ns.Colors[ax::NodeEditor::StyleColor_HighlightLinkBorder] == to_vec4(c.cable_selected));
  CHECK(ns.Colors[ax::NodeEditor::StyleColor_LinkSelRect] == to_vec4(c.accent));
  CHECK(ns.Colors[ax::NodeEditor::StyleColor_LinkSelRectBorder] == to_vec4(c.accent));
  CHECK(ns.Colors[ax::NodeEditor::StyleColor_PinRect] == to_vec4(c.ink));
  CHECK(ns.Colors[ax::NodeEditor::StyleColor_PinRectBorder] == to_vec4(c.border));
  CHECK(ns.Colors[ax::NodeEditor::StyleColor_Flow] == to_vec4(c.accent));
  CHECK(ns.Colors[ax::NodeEditor::StyleColor_FlowMarker] == to_vec4(c.accent));
  CHECK(ns.Colors[ax::NodeEditor::StyleColor_GroupBg] == to_vec4(c.surface_elevated));
  CHECK(ns.Colors[ax::NodeEditor::StyleColor_GroupBorder] == to_vec4(c.border_subtle));
}

TEST_CASE("theme: WCAG contrast and the contrast report") {
  CHECK(contrast_ratio(hex("#000000"), hex("#FFFFFF")) == doctest::Approx(21.0));
  CHECK(contrast_ratio(hex("#C93B2B"), hex("#F7F5F1")) == doctest::Approx(4.65).epsilon(0.05));
  CHECK(contrast_ratio(hex("#171716"), hex("#D8D6CF")) == doctest::Approx(12.34).epsilon(0.05));
  CHECK(near(contrast_ratio(hex("#000000"), hex("#000000")), 1.0));
  const Color light_ink = readable_ink_on(hex("#B56E1E"), ThemeMode::Light);
  CHECK(light_ink == hex("#1C1C1B"));
  const Color dark_ink = readable_ink_on(hex("#3B6EA5"), ThemeMode::Dark);
  CHECK(dark_ink == hex("#D8D6CF"));

  struct Pair { const char* name; ThemeMode mode; Color fg; Color bg; double min; };
  const ResolvedColors lr = resolve_colors(ThemeMode::Light, "#C93B2B");
  const ResolvedColors dr = resolve_colors(ThemeMode::Dark, "#3B6EA5");
  const Pair pairs[] = {
      {"ink on bg", ThemeMode::Light, lr.color.ink, lr.color.bg, 4.5},
      {"ink on panel", ThemeMode::Light, lr.color.ink, lr.color.panel, 4.5},
      {"ink on elevated", ThemeMode::Light, lr.color.ink, lr.color.surface_elevated, 4.5},
      {"primary button", ThemeMode::Light, lr.color.button_primary_text, lr.color.button_primary_bg, 4.5},
      {"secondary button", ThemeMode::Light, lr.color.button_secondary_text, lr.color.button_secondary_bg, 4.5},
      {"badge", ThemeMode::Light, lr.color.badge_text, lr.color.badge_bg, 4.5},
      {"module header", ThemeMode::Light, lr.color.module_header_text, lr.color.module_header_bg, 4.5},
      {"ink on bg dark", ThemeMode::Dark, dr.color.ink, dr.color.bg, 4.5},
      {"ink on panel dark", ThemeMode::Dark, dr.color.ink, dr.color.panel, 4.5},
      {"ink on elevated dark", ThemeMode::Dark, dr.color.ink, dr.color.surface_elevated, 4.5},
      {"primary button dark", ThemeMode::Dark, dr.color.button_primary_text, dr.color.button_primary_bg, 4.5},
      {"secondary button dark", ThemeMode::Dark, dr.color.button_secondary_text, dr.color.button_secondary_bg, 4.5},
      {"badge dark", ThemeMode::Dark, dr.color.badge_text, dr.color.badge_bg, 4.5},
      {"module header dark", ThemeMode::Dark, dr.color.module_header_text, dr.color.module_header_bg, 4.5},
      {"ink_muted on bg", ThemeMode::Light, lr.color.ink_muted, lr.color.bg, 3.0},
      {"ink_muted on panel", ThemeMode::Light, lr.color.ink_muted, lr.color.panel, 3.0},
      {"ink_muted on bg dark", ThemeMode::Dark, dr.color.ink_muted, dr.color.bg, 3.0},
      {"ink_muted on panel dark", ThemeMode::Dark, dr.color.ink_muted, dr.color.panel, 3.0},
      {"error on panel", ThemeMode::Light, lr.color.status_error, lr.color.panel, 3.0},
      {"warning on panel", ThemeMode::Light, lr.color.status_warning, lr.color.panel, 3.0},
      {"error on panel dark", ThemeMode::Dark, dr.color.status_error, dr.color.panel, 3.0},
      {"warning on panel dark", ThemeMode::Dark, dr.color.status_warning, dr.color.panel, 3.0},
      {"link on panel", ThemeMode::Light, lr.color.link, lr.color.panel, 3.0},
      {"link on panel dark", ThemeMode::Dark, dr.color.link, dr.color.panel, 3.0},
      {"accent on panel", ThemeMode::Light, lr.color.accent, lr.color.panel, 3.0},
      {"accent on panel dark", ThemeMode::Dark, dr.color.accent, dr.color.panel, 3.0},
      {"disabled text light", ThemeMode::Light, lr.color.button_disabled_text, lr.color.button_disabled_bg, 3.0},
      {"disabled text dark", ThemeMode::Dark, dr.color.button_disabled_text, dr.color.button_disabled_bg, 2.5},
      {"modulation cable light", ThemeMode::Light, lr.color.cable_modulation, lr.color.bg_canvas, 3.0},
      {"modulation cable dark", ThemeMode::Dark, dr.color.cable_modulation, dr.color.bg_canvas, 3.0},
      {"default accent button light", ThemeMode::Light, readable_ink_on(lr.color.accent, ThemeMode::Light), lr.color.accent, 4.5},
      {"default accent button dark", ThemeMode::Dark, readable_ink_on(dr.color.accent, ThemeMode::Dark), dr.color.accent, 3.0},
  };
  for (const Pair& p : pairs) {
    const double ratio = contrast_ratio(p.fg, p.bg);
    INFO(p.name << " " << ratio);
    CHECK(ratio >= p.min);
  }
  for (const Pair& p : pairs) (void)p;

  const char* accents[] = {"#C93B2B", "#3B6EA5", "#1E6B63", "#B56E1E", "#6C3B8E", "#9E2235",
                           "#2F7D4A", "#C45525", "#2454A4", "#7A5C3E", "#B33951", "#52657A"};
  ensure_evidence();
  std::ostringstream md;
  md << "# T1 contrast report\n\n";
  md << "WCAG 2.x contrast ratios. Body text threshold 4.5:1, small labels 3:1.\n\n";
  md << "## Default token pairs\n\n| Pair | Theme | Ratio | Threshold | Pass |\n|---|---|---|---|---|\n";
  for (const Pair& p : pairs) {
    const double ratio = contrast_ratio(p.fg, p.bg);
    md << "| " << p.name << " | " << (p.mode == ThemeMode::Light ? "light" : "dark") << " | " << std::fixed
       << std::setprecision(2) << ratio << " | " << p.min << " | " << (ratio >= p.min ? "yes" : "no") << " |\n";
  }
  md << "\n## Custom accents (12 prototype accents)\n\n| Accent | Mode | ink ratio | ink_inverted ratio | chosen | chosen ratio | >=3:1 |\n|---|---|---|---|---|---|---|\n";
  for (ThemeMode mode : {ThemeMode::Light, ThemeMode::Dark}) {
    const ColorTokens& base = kTokens.themes[mode == ThemeMode::Light ? 0 : 1].color;
    for (const char* a : accents) {
      const Color ac = hex(a);
      const double r1 = contrast_ratio(base.ink, ac);
      const double r2 = contrast_ratio(base.ink_inverted, ac);
      const Color chosen = readable_ink_on(ac, mode);
      const double rc = contrast_ratio(chosen, ac);
      md << "| " << a << " | " << (mode == ThemeMode::Light ? "light" : "dark") << " | " << std::fixed
         << std::setprecision(2) << r1 << " | " << r2 << " | " << (chosen == base.ink ? "ink" : "ink_inverted")
         << " | " << rc << " | " << (rc >= 3.0 ? "yes" : "no") << " |\n";
      CHECK_MESSAGE(rc >= 3.0, std::string(a) << " " << rc);
    }
  }
  std::ofstream f(std::string(PMO_EVIDENCE_DIR) + "/contrast.md", std::ios::binary | std::ios::trunc);
  f << md.str();
  CHECK(f.good());
}

TEST_CASE("fonts: four pinned IBM Plex fonts load with no default fallback") {
  const struct { FontRole role; const char* file; const char* sha; } files[] = {
      {FontRole::Ui, "IBMPlexSans-Regular.ttf", "975dcda37d80f038dcd143c22e33ca2d97a0cc5a929aace1c749153b0fe1afa5"},
      {FontRole::UiBold, "IBMPlexSans-SemiBold.ttf", "a20caf8286023a6a7a85e40b1d2a4ae9fc3e3b1f9eda8f4c542dd4986af67bb1"},
      {FontRole::Mono, "IBMPlexMono-Regular.ttf", "fe11304a5fe956d5744e9b6a246cc83d90425245e75a62230044966ca96a7f50"},
      {FontRole::MonoBold, "IBMPlexMono-SemiBold.ttf", "c9417148ce13f8fa7d2d5c9180bbc141f72aa0d814ffeb280f6904dc2b1bbd7a"},
  };
  for (const auto& f : files) {
    const std::string path = std::string(PMO_FONT_DIR) + "/" + f.file;
    const auto bytes = tadtest::read_bytes(path);
    INFO(path);
    REQUIRE_FALSE(bytes.empty());
    CHECK(tadtest::sha256_hex(bytes) == f.sha);
    CHECK(std::string(tad_font_filename(f.role)) == f.file);
  }
  const std::string ofl_path = std::string(PMO_FONT_DIR) + "/OFL.txt";
  const std::string ofl = tadtest::read_text(ofl_path);
  CHECK(tadtest::sha256_hex(tadtest::read_bytes(ofl_path)) ==
        "0fc74640fdcd67c036e1fced58d7e4478897a333cd92b981115a3e324337577f");
  CHECK(ofl.find("SIL Open Font License, Version 1.1") != std::string::npos);
  CHECK(ofl.find("Reserved Font Name") != std::string::npos);
  const std::string third_party = tadtest::read_text(std::string(PMO_SOURCE_DIR) + "/THIRD_PARTY.md");
  CHECK(third_party.find("IBM Plex") != std::string::npos);
  CHECK(third_party.find("v6.4.0") != std::string::npos);
  CHECK(third_party.find("383c681f015ed2626e919ec4e3cca16ccc204e9d") != std::string::npos);
  for (const auto& f : files) CHECK(third_party.find(f.sha) != std::string::npos);
  CHECK(third_party.find("SIL Open Font License 1.1") != std::string::npos);

  ImGuiContext* ctx = ImGui::CreateContext();
  ImGui::SetCurrentContext(ctx);
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.LogFilename = nullptr;
  io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
  io.DisplaySize = ImVec2(320.0f, 200.0f);
  io.DeltaTime = 1.0f / 60.0f;
  const FontSet loaded = load_tad_fonts(io, true);
  REQUIRE(loaded.complete());
  CHECK(io.Fonts->Fonts.Size == 4);
  CHECK(io.Fonts->Fonts[0] == loaded.ui);
  CHECK(io.Fonts->Fonts[1] == loaded.ui_bold);
  CHECK(io.Fonts->Fonts[2] == loaded.mono);
  CHECK(io.Fonts->Fonts[3] == loaded.mono_bold);
  ImFont* fonts[4] = {loaded.ui, loaded.ui_bold, loaded.mono, loaded.mono_bold};
  for (int i = 0; i < 4; ++i) {
    REQUIRE(fonts[i] != nullptr);
    INFO(i);
    CHECK(std::string(fonts[i]->GetDebugName()) == files[i].file);
    CHECK(fonts[i]->IsLoaded());
    for (int j = i + 1; j < 4; ++j) CHECK(fonts[i] != fonts[j]);
  }
  ImGui::NewFrame();
  ImGui::EndFrame();
  for (int i = 0; i < 4; ++i) {
    ImFontBaked* baked = fonts[i]->GetFontBaked(12.0f);
    REQUIRE(baked != nullptr);
    CHECK(baked->FindGlyphNoFallback('A') != nullptr);
    CHECK(baked->FindGlyphNoFallback('g') != nullptr);
    CHECK(baked->FindGlyphNoFallback(0x2014) != nullptr);
  }
  CHECK(load_tad_fonts(io, false).complete());
  CHECK(io.Fonts->Fonts.Size == 8);
  ImGui::DestroyContext(ctx);
}

TEST_CASE("icons: atlas holds all 102 icons with 1x and 2x alpha cells") {
  const IconAtlas& atlas = IconAtlas::instance();
  CHECK(atlas.count() == 102);
  CHECK(atlas.count(IconCategory::Modules) == 68);
  CHECK(atlas.count(IconCategory::Filter) == 9);
  CHECK(atlas.count(IconCategory::Lfo) == 6);
  CHECK(atlas.count(IconCategory::Ui) == 19);
  CHECK(atlas.entries().size() == 102);
  CHECK(atlas.cell_size(1) == 16);
  CHECK(atlas.cell_size(2) == 32);
  CHECK(atlas.atlas_width(1) == 64 * 16);
  CHECK(atlas.atlas_height(1) == 2 * 16);
  CHECK(atlas.atlas_width(2) == 64 * 32);
  CHECK(atlas.atlas_height(2) == 2 * 32);
  CHECK(atlas.alpha(1).size() == size_t(atlas.atlas_width(1)) * size_t(atlas.atlas_height(1)));
  CHECK(atlas.alpha(2).size() == size_t(atlas.atlas_width(2)) * size_t(atlas.atlas_height(2)));
  const char* required[][2] = {{"modules", "note_in"}, {"modules", "mixer"}, {"modules", "string"},
                               {"modules", "midi_out"}, {"modules", "accumulate"}, {"modules", "math"},
                               {"modules", "scope"}, {"modules", "values"}, {"filter", "low-pass"},
                               {"filter", "high-shelf"}, {"lfo", "sine"}, {"lfo", "smooth-random"},
                               {"ui", "add"}, {"ui", "editor"}, {"ui", "density-min"}};
  for (const auto& req : required) {
    const IconEntry* e = atlas.find(req[0], req[1]);
    INFO(req[0] << "/" << req[1]);
    REQUIRE(e != nullptr);
    CHECK(e->name == std::string(req[1]));
    const pmo::gui::Rect r1 = atlas.entry_rect(*e, 1);
    const pmo::gui::Rect r2 = atlas.entry_rect(*e, 2);
    CHECK(r1.w() == 16.0f);
    CHECK(r1.h() == 16.0f);
    CHECK(r2.w() == 32.0f);
    CHECK(r2.h() == 32.0f);
  }
  for (size_t i = 0; i < atlas.entries().size(); ++i) {
    const IconEntry& e = atlas.entries()[i];
    const pmo::gui::Rect r1 = atlas.entry_rect(e, 1);
    const pmo::gui::Rect r2 = atlas.entry_rect(e, 2);
    const auto& a1 = atlas.alpha(1);
    const auto& a2 = atlas.alpha(2);
    int sum1 = 0, sum2 = 0, differing = 0;
    for (int y = 0; y < 16; ++y)
      for (int x = 0; x < 16; ++x) sum1 += a1[size_t(int(r1.y0) + y) * size_t(atlas.atlas_width(1)) + size_t(int(r1.x0) + x)];
    for (int y = 0; y < 32; ++y)
      for (int x = 0; x < 32; ++x) sum2 += a2[size_t(int(r2.y0) + y) * size_t(atlas.atlas_width(2)) + size_t(int(r2.x0) + x)];
    for (int y = 0; y < 16; ++y)
      for (int x = 0; x < 16; ++x) {
        const int v = a2[size_t(int(r2.y0) + y * 2) * size_t(atlas.atlas_width(2)) + size_t(int(r2.x0) + x * 2)];
        const int w = a2[size_t(int(r2.y0) + y * 2 + 1) * size_t(atlas.atlas_width(2)) + size_t(int(r2.x0) + x * 2 + 1)];
        if (std::abs(v - w) > 1) ++differing;
      }
    INFO(i << " " << e.category << " " << e.name);
    CHECK(sum1 > 0);
    CHECK(sum2 > 0);
    CHECK(differing > 0);
  }
  CHECK(atlas.find("modules", "missing") == nullptr);
  CHECK(atlas.find("missing", "add") == nullptr);

  pmo::gui::UiConfig cfg1;
  cfg1.width = 64;
  cfg1.height = 64;
  cfg1.clear = {255, 255, 255, 255};
  pmo::gui::Ui ui1(cfg1);
  ui1.set_scene([&] {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    CHECK(atlas.draw(dl, IconCategory::Modules, "audio_out", ImVec2(8, 8), 32.0f, IM_COL32(0, 0, 0, 255), 1.0f));
    CHECK_FALSE(atlas.draw(dl, IconCategory::Modules, "missing", ImVec2(8, 8), 16.0f, IM_COL32(0, 0, 0, 255), 1.0f));
  });
  ui1.settle();
  int dark1 = 0;
  for (int y = 0; y < 64; ++y)
    for (int x = 0; x < 64; ++x)
      if (ui1.image().at(x, y).r < 128) ++dark1;
  CHECK(dark1 > 20);

  pmo::gui::UiConfig cfg2;
  cfg2.width = 32;
  cfg2.height = 32;
  cfg2.dpi_scale = 2.0f;
  cfg2.clear = {255, 255, 255, 255};
  pmo::gui::Ui ui2(cfg2);
  ui2.set_scene([&] {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    CHECK(atlas.draw(dl, IconCategory::Modules, "audio_out", ImVec2(8, 8), 16.0f, IM_COL32(0, 0, 0, 255), 2.0f));
  });
  ui2.settle();
  int dark2 = 0;
  for (int y = 0; y < 64; ++y)
    for (int x = 0; x < 64; ++x)
      if (ui2.image().at(x, y).r < 128) ++dark2;
  CHECK(dark2 > 80);
}

TEST_CASE("icons: no two new module icons have the same or nearly the same pixels at 16 px") {
  const IconAtlas& atlas = IconAtlas::instance();
  const int w = atlas.atlas_width(1);
  const auto& a1 = atlas.alpha(1);
  std::vector<const IconEntry*> added;
  for (const IconEntry& e : atlas.entries())
    if (e.category == IconCategory::Modules && e.index >= 64) added.push_back(&e);
  REQUIRE(added.size() == 39);
  constexpr double kMinMeanAbsCoverageDiff = 5.0;
  for (size_t i = 0; i < added.size(); ++i) {
    for (size_t j = i + 1; j < added.size(); ++j) {
      const pmo::gui::Rect ri = atlas.entry_rect(*added[i], 1);
      const pmo::gui::Rect rj = atlas.entry_rect(*added[j], 1);
      double abs_sum = 0.0;
      for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
          const int pi = a1[size_t(int(ri.y0) + y) * size_t(w) + size_t(int(ri.x0) + x)];
          const int pj = a1[size_t(int(rj.y0) + y) * size_t(w) + size_t(int(rj.x0) + x)];
          abs_sum += std::abs(pi - pj);
        }
      }
      const double mean_abs_coverage_diff = abs_sum / 256.0;
      CAPTURE(std::string(added[i]->name));
      CAPTURE(std::string(added[j]->name));
      CAPTURE(mean_abs_coverage_diff);
      CHECK(mean_abs_coverage_diff >= kMinMeanAbsCoverageDiff);
    }
  }
}

TEST_CASE("glyphs: 13 built-in glyphs render paths and accent points") {
  const auto& names = glyph_names();
  CHECK(names.size() == 13);
  const char* expected[] = {"default_glyph", "marimba", "tree", "glass_bowl", "brass", "koto",
                            "acid", "bell", "organ", "flute", "pad", "fx_chain", "midi_seq"};
  for (size_t i = 0; i < names.size(); ++i) {
    INFO(names[i]);
    CHECK(names[i] == expected[i]);
    const Glyph& g = glyph(names[i]);
    CHECK(g.view_box[0] == doctest::Approx(0.0f));
    CHECK(g.view_box[1] == doctest::Approx(0.0f));
    CHECK(g.view_box[2] == doctest::Approx(240.0f));
    CHECK(g.view_box[3] == doctest::Approx(240.0f));
    CHECK(g.stroke_width == doctest::Approx(1.5f));
    CHECK_FALSE(g.paths.empty());
    CHECK_FALSE(g.accent_points.empty());
  }
  const Glyph& def = default_glyph();
  CHECK(def.paths.size() == 3);
  CHECK(def.accent_points.size() == 1);
  CHECK(glyph("default_glyph").paths == def.paths);

  pmo::gui::UiConfig cfg;
  cfg.width = 120;
  cfg.height = 120;
  cfg.clear = {255, 255, 255, 255};
  pmo::gui::Ui ui(cfg);
  ui.set_scene([&] {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    draw_glyph(dl, def, 10, 10, 110, 110, IM_COL32(0, 0, 0, 255), IM_COL32(220, 20, 20, 255), 2.0f);
  });
  ui.settle();
  int ink = 0, accent = 0;
  for (int y = 0; y < 120; ++y)
    for (int x = 0; x < 120; ++x) {
      const Rgba p = ui.image().at(x, y);
      if (p.r < 80 && p.g < 80 && p.b < 80) ++ink;
      if (p.r > 150 && p.g < 80 && p.b < 80) ++accent;
    }
  CHECK(ink > 50);
  CHECK(accent > 2);
}

TEST_CASE("specimen: layout rects follow tokens at both sizes and 75-200% scale") {
  for (int size : {0, 1}) {
    const int w = size == 0 ? 800 : 1344;
    const int h = size == 0 ? 500 : 756;
    const RenderResult shot = render_live(w, h, 1.0f, ThemeMode::Light, "#C93B2B", 100);
    const auto& reg = shot.widgets;
    auto has = [&](const std::string& n) {
      INFO(n);
      return reg.has(n);
    };
    auto rect = [&](const std::string& n) { return reg.rect(n); };
    auto near_rect = [&](const std::string& n, pmo::gui::Rect want) {
      REQUIRE(has(n));
      const auto r = rect(n);
      INFO(n << " " << r.x0 << "," << r.y0 << " " << r.x1 << "," << r.y1);
      CHECK(std::abs(r.x0 - want.x0) <= 2.0f);
      CHECK(std::abs(r.y0 - want.y0) <= 2.0f);
      CHECK(std::abs(r.x1 - want.x1) <= 2.0f);
      CHECK(std::abs(r.y1 - want.y1) <= 2.0f);
    };
    near_rect("specimen/topbar", {0, 0, float(w), 44});
    near_rect("specimen/brand", {16, 10, 128, 34});
    const auto& names = tadtest::swatch_names();
    REQUIRE(names.size() == 44);
    for (size_t i = 0; i < names.size(); ++i) {
      const int c = int(i % 4), r = int(i / 4);
      const float x = 16.0f + float(c) * 76.0f;
      const float y = 56.0f + 20.0f + float(r) * 18.0f + 2.0f;
      near_rect("specimen/swatch/" + names[i], {x, y, x + 16, y + 12});
    }
    REQUIRE(has("specimen/font/ui"));
    near_rect("specimen/font/ui", {16, 56 + 224 + 20, rect("specimen/font/ui").x1, rect("specimen/font/ui").y1});
    CHECK(rect("specimen/font/ui").x1 > 100.0f);
    CHECK(rect("specimen/font/ui_bold").y0 >= rect("specimen/font/ui").y0 + 12.0f);
    CHECK(rect("specimen/font/mono").y0 >= rect("specimen/font/ui_bold").y0 + 12.0f);
    CHECK(rect("specimen/font/mono_bold").y0 >= rect("specimen/font/mono").y0 + 12.0f);
    const auto& entries = IconAtlas::instance().entries();
    for (size_t i = 0; i < entries.size(); ++i) {
      const int c = int(i % 17), r = int(i / 17);
      const float x = 16.0f + 312.0f + float(c) * 26.0f + 4.0f;
      const float y = 56.0f + 16.0f + float(r) * 26.0f + 4.0f;
      const char* cat = entries[i].category == IconCategory::Modules ? "modules"
                        : entries[i].category == IconCategory::Filter ? "filter"
                        : entries[i].category == IconCategory::Lfo ? "lfo" : "ui";
      near_rect(std::string("specimen/icon/") + cat + "/" + entries[i].name, {x, y, x + 16, y + 16});
    }
    near_rect("specimen/button/primary", {328, 56 + 196, 400, 56 + 216});
    near_rect("specimen/button/secondary", {404, 56 + 196, 476, 56 + 216});
    near_rect("specimen/button/accent", {480, 56 + 196, 552, 56 + 216});
    near_rect("specimen/button/disabled", {556, 56 + 196, 628, 56 + 216});
    near_rect("specimen/status/error", {328, 56 + 222, 386, 56 + 238});
    near_rect("specimen/status/modulation", {576, 56 + 222, 634, 56 + 238});
    near_rect("specimen/glyph/default_glyph", {328, 56 + 246, 348, 56 + 270});
    for (const auto& n : reg.names()) {
      const auto r = reg.rect(n);
      CHECK(r.x0 >= -1.0f);
      CHECK(r.y0 >= -1.0f);
      CHECK(r.x1 <= float(w) + 1.0f);
      CHECK(r.y1 <= float(h) + 1.0f);
    }
  }

  for (int pct : {75, 100, 150, 200}) {
    const float s = float(pct) / 100.0f;
    const RenderResult shot = render_live(1344, 756, 1.0f, ThemeMode::Light, "#C93B2B", pct);
    const auto& reg = shot.widgets;
    INFO("scale " << pct);
    REQUIRE(reg.has("specimen/topbar"));
    const auto top = reg.rect("specimen/topbar");
    CHECK(top.y1 == doctest::Approx(44.0f * s).epsilon(0.02));
    REQUIRE(reg.has("specimen/brand"));
    const auto brand = reg.rect("specimen/brand");
    CHECK(brand.x0 == doctest::Approx(16.0f * s).epsilon(0.02));
    CHECK(brand.w() == doctest::Approx(112.0f * s).epsilon(0.02));
    CHECK(brand.h() == doctest::Approx(24.0f * s).epsilon(0.02));
    REQUIRE(reg.has("specimen/font/ui"));
    const auto font = reg.rect("specimen/font/ui");
    CHECK(font.y0 == doctest::Approx((56.0f + 224.0f + 20.0f) * s).epsilon(0.02));
    CHECK(font.h() >= 10.0f * s);
    REQUIRE(reg.has("specimen/swatch/accent"));
    const auto sw = reg.rect("specimen/swatch/accent");
    CHECK(sw.w() == doctest::Approx(16.0f * s).epsilon(0.05));
    CHECK(sw.h() == doctest::Approx(12.0f * s).epsilon(0.05));
  }
}

TEST_CASE("specimen: colour sample points match tokens in light, dark and custom accent") {
  auto check_mode = [&](ThemeMode mode, const char* accent) {
    const RenderResult shot = render_live(800, 500, 1.0f, mode, accent, 100);
    const auto& reg = shot.widgets;
    const ColorTokens& base = kTokens.themes[mode == ThemeMode::Light ? 0 : 1].color;
    const std::string mode_name = mode == ThemeMode::Light ? "light" : "dark";
    for (const std::string& name : tadtest::swatch_names()) {
      const std::string widget = "specimen/swatch/" + name;
      INFO(mode_name << " " << name);
      REQUIRE(reg.has(widget));
      const auto r = reg.rect(widget);
      const int x = int(std::floor((r.x0 + r.x1) * 0.5f));
      const int y = int(std::floor((r.y0 + r.y1) * 0.5f));
      const Rgba px = shot.image.at(x, y);
      Color want = resolve_named(name, mode, accent);
      if (name == "shadow_offset") want = composite(want, base.bg);
      CHECK(px == rgba_of(want));
    }
    const auto top = reg.rect("specimen/topbar");
    CHECK(shot.image.at(int(top.x0) + 4, int(top.y0) + 4) == rgba_of(base.panel));
    const auto brand = reg.rect("specimen/brand");
    CHECK(shot.image.at(int(brand.x0) + 3, int(brand.y0) + 3) == rgba_of(base.badge_bg));
    const auto primary = reg.rect("specimen/button/primary");
    CHECK(shot.image.at(int(primary.x0) + 2, int(primary.y0) + 2) == rgba_of(base.button_primary_bg));
    const auto secondary = reg.rect("specimen/button/secondary");
    CHECK(shot.image.at(int(secondary.x0) + 2, int(secondary.y0) + 2) == rgba_of(base.button_secondary_bg));
    const auto disabled = reg.rect("specimen/button/disabled");
    CHECK(shot.image.at(int(disabled.x0) + 2, int(disabled.y0) + 2) == rgba_of(base.button_disabled_bg));
    const auto accent_btn = reg.rect("specimen/button/accent");
    const ResolvedColors rc = resolve_colors(mode, accent);
    CHECK(shot.image.at(int(accent_btn.x0) + 2, int(accent_btn.y0) + 2) == rgba_of(rc.color.accent));
    const auto err = reg.rect("specimen/status/error");
    CHECK(shot.image.at(int((err.x0 + err.x1) * 0.5f), int((err.y0 + err.y1) * 0.5f)) == rgba_of(rc.color.status_error));
    CHECK(shot.image.at(790, 490) == rgba_of(base.bg));
  };
  check_mode(ThemeMode::Light, "#C93B2B");
  check_mode(ThemeMode::Dark, "#3B6EA5");
  check_mode(ThemeMode::Light, "#1E6B63");
}

TEST_CASE("specimen: reviewed goldens at 800x500 and 1344x756, 1x/2x, light first and one dark sample") {
  const struct Case { const char* name; int w, h; float dpi; ThemeMode mode; } cases[] = {
      {"specimen_light_800x500_1x", 800, 500, 1.0f, ThemeMode::Light},
      {"specimen_dark_800x500_1x", 800, 500, 1.0f, ThemeMode::Dark},
      {"specimen_light_800x500_2x", 800, 500, 2.0f, ThemeMode::Light},
      {"specimen_light_1344x756_1x", 1344, 756, 1.0f, ThemeMode::Light},
      {"specimen_light_1344x756_2x", 1344, 756, 2.0f, ThemeMode::Light},
  };
  for (const Case& c : cases) {
    INFO(c.name);
    const char* accent = c.mode == ThemeMode::Light ? "#C93B2B" : "#3B6EA5";
    golden_shot(c.name, c.w, c.h, c.dpi, c.mode, accent, 100, true);
  }
}

TEST_CASE("specimen: scale 75/100/150/200, custom accent and 2x crispness evidence") {
  for (int pct : {75, 100, 150, 200}) {
    const std::string name = "specimen_scale_" + std::string(pct < 100 ? "0" : "") + std::to_string(pct);
    golden_shot(name, 1344, 756, 1.0f, ThemeMode::Light, "#C93B2B", pct, false);
  }
  golden_shot("specimen_custom_accent_light", 800, 500, 1.0f, ThemeMode::Light, "#1E6B63", 100, false);
  golden_shot("specimen_2x_light", 800, 500, 2.0f, ThemeMode::Light, "#C93B2B", 100, false);

  const RenderResult one = render_live(800, 500, 1.0f, ThemeMode::Light, "#C93B2B", 100);
  const RenderResult two = render_live(800, 500, 2.0f, ThemeMode::Light, "#C93B2B", 100);
  CHECK(two.image.width == one.image.width * 2);
  CHECK(two.image.height == one.image.height * 2);
  const auto r = one.widgets.rect("specimen/font/ui_bold");
  int dark1 = 0, dark2 = 0;
  for (int y = int(r.y0); y < int(r.y1); ++y)
    for (int x = int(r.x0); x < int(r.x1); ++x) {
      const Rgba p = one.image.at(x, y);
      if (p.r < 128 && p.g < 128 && p.b < 128) ++dark1;
      for (int dy = 0; dy < 2; ++dy)
        for (int dx = 0; dx < 2; ++dx) {
          const Rgba q = two.image.at(x * 2 + dx, y * 2 + dy);
          if (q.r < 128 && q.g < 128 && q.b < 128) ++dark2;
        }
    }
  CHECK(dark1 > 20);
  CHECK(dark2 > dark1 * 2);
}

TEST_CASE("font density follows framebuffer scale at 1x and 2x") {
  for (float dpi : {1.0f, 2.0f}) {
    pmo::gui::UiConfig cfg;
    cfg.width = 200;
    cfg.height = 80;
    cfg.dpi_scale = dpi;
    pmo::gui::Ui ui(cfg);
    tadtest::SpecimenState state;
    ui.set_scene([&] {
      ImGuiIO& io = ImGui::GetIO();
      if (!state.fonts_loaded) {
        state.fonts = load_tad_fonts(io, false);
        state.fonts_loaded = true;
      }
      state.theme.apply_to_context(&state.fonts);
      ImGui::Begin("##density", nullptr,
                   ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings |
                       ImGuiWindowFlags_NoInputs);
      ImGui::End();
      ImDrawList* dl = ImGui::GetBackgroundDrawList();
      dl->AddText(state.fonts.mono_bold, 12.0f * dpi, ImVec2(10, 10), IM_COL32(0, 0, 0, 255), "IBM Plex 0123");
    });
    ui.settle();
    ImFontBaked* baked = state.fonts.mono_bold->GetFontBaked(12.0f * dpi);
    REQUIRE(baked != nullptr);
    CHECK(baked->RasterizerDensity == doctest::Approx(dpi));
  }
}
