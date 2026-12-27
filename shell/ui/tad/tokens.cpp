// SPDX-License-Identifier: GPL-3.0-or-later
#include <tad/tokens.h>

#include <cctype>

namespace pmo::ui {

namespace {

int hex_digit(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return 0;
}

bool is_hex(char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; }

ColorTokens light_colors() {
  ColorTokens c;
  c.bg = parse_color("#F1EFEA");
  c.bg_canvas = parse_color("#F1EFEA");
  c.panel = parse_color("#F7F5F1");
  c.surface_elevated = parse_color("#FAF9F6");
  c.ink = parse_color("#1C1C1B");
  c.ink_muted = parse_color("#6E6D6A");
  c.ink_inverted = parse_color("#F7F5F1");
  c.border = parse_color("#1C1C1B");
  c.border_subtle = parse_color("#C8C6C0");
  c.border_disabled = parse_color("#B8B6B0");
  c.grid_line = parse_color("#DFDDD6");
  c.grid_crosshair = parse_color("#8C8A84");
  c.accent = parse_color("#C93B2B");
  c.accent_hover = parse_color("#B03224");
  c.destructive = parse_color("#C93B2B");
  c.link = parse_color("#C93B2B");
  c.badge_bg = parse_color("#1C1C1B");
  c.badge_text = parse_color("#F7F5F1");
  c.module_header_bg = parse_color("#1C1C1B");
  c.module_header_text = parse_color("#F7F5F1");
  c.button_primary_bg = parse_color("#1C1C1B");
  c.button_primary_text = parse_color("#F7F5F1");
  c.button_secondary_bg = parse_color("#F7F5F1");
  c.button_secondary_text = parse_color("#1C1C1B");
  c.button_disabled_bg = parse_color("#F7F5F1");
  c.button_disabled_border = parse_color("#B8B6B0");
  c.button_disabled_text = parse_color("#6E6D6A");
  c.knob_body = parse_color("#1C1C1B");
  c.knob_notch = parse_color("#F7F5F1");
  c.knob_dot_active = parse_color("#1C1C1B");
  c.knob_dot_inactive = parse_color("#B8B6B0");
  c.slider_track = parse_color("#1C1C1B");
  c.slider_tick = parse_color("#9A9892");
  c.slider_thumb = parse_color("#C93B2B");
  c.slider_thumb_neutral = parse_color("#1C1C1B");
  c.shadow_offset = parse_color("#1C1C1B24");
  c.cable_audio = parse_color("#1C1C1B");
  c.cable_modulation = parse_color("#1C1C1B");
  c.cable_selected = parse_color("#C93B2B");
  c.cable_feedback = parse_color("#1C1C1B");
  c.cable_invalid = parse_color("#C93B2B");
  c.status_error = parse_color("#C93B2B");
  c.status_warning = parse_color("#B56E1E");
  c.status_ok = parse_color("#1C1C1B");
  return c;
}

ColorTokens dark_colors() {
  ColorTokens c;
  c.bg = parse_color("#171716");
  c.bg_canvas = parse_color("#171716");
  c.panel = parse_color("#20201E");
  c.surface_elevated = parse_color("#292926");
  c.ink = parse_color("#D8D6CF");
  c.ink_muted = parse_color("#84827B");
  c.ink_inverted = parse_color("#171716");
  c.border = parse_color("#333330");
  c.border_subtle = parse_color("#2B2B28");
  c.border_disabled = parse_color("#30302D");
  c.grid_line = parse_color("#21211F");
  c.grid_crosshair = parse_color("#3C3C38");
  c.accent = parse_color("#3B6EA5");
  c.accent_hover = parse_color("#4D82BA");
  c.destructive = parse_color("#3B6EA5");
  c.link = parse_color("#5A8EC4");
  c.badge_bg = parse_color("#333330");
  c.badge_text = parse_color("#E6E4DC");
  c.module_header_bg = parse_color("#333330");
  c.module_header_text = parse_color("#E6E4DC");
  c.button_primary_bg = parse_color("#D8D6CF");
  c.button_primary_text = parse_color("#171716");
  c.button_secondary_bg = parse_color("#242421");
  c.button_secondary_text = parse_color("#D8D6CF");
  c.button_disabled_bg = parse_color("#1D1D1B");
  c.button_disabled_border = parse_color("#2E2E2B");
  c.button_disabled_text = parse_color("#5E5D58");
  c.knob_body = parse_color("#333330");
  c.knob_notch = parse_color("#ECEAE3");
  c.knob_dot_active = parse_color("#C9C7BF");
  c.knob_dot_inactive = parse_color("#383834");
  c.slider_track = parse_color("#9E9C94");
  c.slider_tick = parse_color("#44443F");
  c.slider_thumb = parse_color("#3B6EA5");
  c.slider_thumb_neutral = parse_color("#D8D6CF");
  c.shadow_offset = parse_color("#00000059");
  c.cable_audio = parse_color("#CAC8C0");
  c.cable_modulation = parse_color("#7B7972");
  c.cable_selected = parse_color("#3B6EA5");
  c.cable_feedback = parse_color("#9A9890");
  c.cable_invalid = parse_color("#3B6EA5");
  c.status_error = parse_color("#E0523D");
  c.status_warning = parse_color("#D98A32");
  c.status_ok = parse_color("#ECEAE4");
  return c;
}

Tokens make_tokens() {
  Tokens t;
  t.meta.system = "Technical Archival Drafting (TAD)";
  t.meta.default_theme = ThemeMode::Light;
  t.meta.secondary_theme = ThemeMode::Dark;
  t.meta.grid_unit_px = 4;
  t.meta.corner_radius_px = 0;
  t.meta.shadow_blur_px = 0;
  t.meta.notes = "All sizes in logical pixels at 100% scale. Scales cleanly from 75% to 200% and HiDPI. Zero blur anywhere.";
  t.themes[0].color = light_colors();
  t.themes[1].color = dark_colors();
  t.space.xs = 4;
  t.space.s = 8;
  t.space.m = 12;
  t.space.l = 16;
  t.space.xl = 24;
  t.space.module_padding = 8;
  t.space.inspector_width = 280;
  t.space.inspector_collapsed_strip = 12;
  t.space.topbar_height = 44;
  t.space.utilitybar_height = 44;
  t.space.selection_bracket_offset = 3;
  t.space.selection_bracket_arm = 9;
  t.radius.box = 0;
  t.radius.control = 0;
  t.radius.button = 0;
  t.radius.badge = 0;
  t.radius.port_audio = 4;
  t.radius.port_mod = 0;
  t.stroke.hairline = 1.0f;
  t.stroke.border = 1.0f;
  t.stroke.cable = 1.5f;
  t.stroke.cable_selected = 1.8f;
  t.stroke.selection_bracket = 1.5f;
  t.stroke.glyph_default = 1.5f;
  t.shadow.direction = {-1, 1, 0};
  const auto cast = [&t](int distance) {
    return FlatShadow{t.shadow.direction.dx * distance, t.shadow.direction.dy * distance, 0};
  };
  t.shadow.pressed_flat = cast(1);
  t.shadow.element_flat = cast(2);
  t.shadow.popover_flat = cast(3);
  t.shadow.header_bar_flat = {0, cast(3).dy, 3, 0};
  t.shadow.inspector_open_flat = {cast(4).dx, cast(4).dy, 4, 0};
  t.shadow.inspector_collapsed_flat = {cast(3).dx, cast(3).dy, 3, 0};
  t.layout.preset_grid_open = {4, 8};
  t.layout.preset_grid_closed = {5, 8};
  t.layout.inspector_behavior = {InspectorBehavior::Overlay, InspectorBehavior::Overlay, InspectorBehavior::Reflow};
  t.font.family.ui = "IBMPlexSans-Regular.ttf";
  t.font.family.ui_bold = "IBMPlexSans-SemiBold.ttf";
  t.font.family.mono = "IBMPlexMono-Regular.ttf";
  t.font.family.mono_bold = "IBMPlexMono-SemiBold.ttf";
  t.font.user_configurable = false;
  t.font.license = "SIL Open Font License 1.1 (GPL-3.0 compatible)";
  t.font.size.micro = 10;
  t.font.size.label = 11;
  t.font.size.body = 12;
  t.font.size.nav = 13;
  t.font.size.title = 16;
  t.font.size.info_title = 15;
  t.settings_rules.tooltips_always_on = true;
  t.settings_rules.mpe_always_auto = true;
  t.settings_rules.autosave_enabled = false;
  t.settings_rules.instant_apply = true;
  t.settings_rules.mpe_mode_default = "auto";
  t.settings_rules.envelope_max_sec = 30;
  t.motion.hover_ms = 100;
  t.motion.value_ms = 140;
  t.motion.inspector_toggle_ms = 150;
  t.component.module_header_height = 26;
  t.component.module_min_width = 156;
  t.component.module_max_width = 268;
  t.component.graphic_height = 64;
  t.component.graphic_audio_out_height = 42;
  t.component.graphic_inspector_height = 68;
  t.component.knob_size = 62;
  t.component.grid_minor = 24;
  t.component.grid_major = 96;
  return t;
}

}

Color parse_color(std::string_view hex) {
  if (!hex.empty() && hex.front() == '#') hex.remove_prefix(1);
  if (hex.size() != 6 && hex.size() != 8) return {};
  for (char c : hex)
    if (!is_hex(c)) return {};
  Color out;
  out.r = uint8_t(hex_digit(hex[0]) * 16 + hex_digit(hex[1]));
  out.g = uint8_t(hex_digit(hex[2]) * 16 + hex_digit(hex[3]));
  out.b = uint8_t(hex_digit(hex[4]) * 16 + hex_digit(hex[5]));
  out.a = hex.size() == 8 ? uint8_t(hex_digit(hex[6]) * 16 + hex_digit(hex[7])) : 255;
  return out;
}

const Tokens kTokens = make_tokens();

}
