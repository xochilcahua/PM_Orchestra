// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace pmo::ui {

struct Color {
  uint8_t r = 0, g = 0, b = 0, a = 255;
  friend constexpr bool operator==(const Color& l, const Color& r) {
    return l.r == r.r && l.g == r.g && l.b == r.b && l.a == r.a;
  }
  friend constexpr bool operator!=(const Color& l, const Color& r) { return !(l == r); }
};

Color parse_color(std::string_view hex);

enum class ThemeMode { Light = 0, Dark = 1 };

struct ColorTokens {
  Color bg;
  Color bg_canvas;
  Color panel;
  Color surface_elevated;
  Color ink;
  Color ink_muted;
  Color ink_inverted;
  Color border;
  Color border_subtle;
  Color border_disabled;
  Color grid_line;
  Color grid_crosshair;
  Color accent;
  Color accent_hover;
  Color destructive;
  Color link;
  Color badge_bg;
  Color badge_text;
  Color module_header_bg;
  Color module_header_text;
  Color button_primary_bg;
  Color button_primary_text;
  Color button_secondary_bg;
  Color button_secondary_text;
  Color button_disabled_bg;
  Color button_disabled_border;
  Color button_disabled_text;
  Color knob_body;
  Color knob_notch;
  Color knob_dot_active;
  Color knob_dot_inactive;
  Color slider_track;
  Color slider_tick;
  Color slider_thumb;
  Color slider_thumb_neutral;
  Color shadow_offset;
  Color cable_audio;
  Color cable_modulation;
  Color cable_selected;
  Color cable_feedback;
  Color cable_invalid;
  Color status_error;
  Color status_warning;
  Color status_ok;
};

struct ThemeTokens {
  ColorTokens color;
};

struct MetaTokens {
  const char* system = nullptr;
  ThemeMode default_theme = ThemeMode::Light;
  ThemeMode secondary_theme = ThemeMode::Dark;
  int grid_unit_px = 0;
  int corner_radius_px = 0;
  int shadow_blur_px = 0;
  const char* notes = nullptr;
};

struct SpaceTokens {
  int xs = 0;
  int s = 0;
  int m = 0;
  int l = 0;
  int xl = 0;
  int module_padding = 0;
  int inspector_width = 0;
  int inspector_collapsed_strip = 0;
  int topbar_height = 0;
  int utilitybar_height = 0;
  int selection_bracket_offset = 0;
  int selection_bracket_arm = 0;
};

struct RadiusTokens {
  int box = 0;
  int control = 0;
  int button = 0;
  int badge = 0;
  int port_audio = 0;
  int port_mod = 0;
};

struct StrokeTokens {
  float hairline = 0.0f;
  float border = 0.0f;
  float cable = 0.0f;
  float cable_selected = 0.0f;
  float selection_bracket = 0.0f;
  float glyph_default = 0.0f;
};

struct FlatShadow {
  int dx = 0;
  int dy = 0;
  int blur = 0;
};

struct HeaderShadow {
  int dx = 0;
  int dy = 0;
  int height = 0;
  int blur = 0;
};

struct InspectorShadow {
  int dx = 0;
  int dy = 0;
  int width = 0;
  int blur = 0;
};

struct ShadowTokens {
  FlatShadow direction;
  FlatShadow pressed_flat;
  FlatShadow element_flat;
  FlatShadow popover_flat;
  HeaderShadow header_bar_flat;
  InspectorShadow inspector_open_flat;
  InspectorShadow inspector_collapsed_flat;
};

struct GridSpec {
  int cols = 0;
  int rows = 0;
};

enum class InspectorBehavior { Overlay = 0, Reflow = 1 };

struct LayoutTokens {
  GridSpec preset_grid_open;
  GridSpec preset_grid_closed;
  std::array<InspectorBehavior, 3> inspector_behavior{};
};

struct FontFamilyTokens {
  const char* ui = nullptr;
  const char* ui_bold = nullptr;
  const char* mono = nullptr;
  const char* mono_bold = nullptr;
};

struct FontSizeTokens {
  int micro = 0;
  int label = 0;
  int body = 0;
  int nav = 0;
  int title = 0;
  int info_title = 0;
};

struct FontTokens {
  FontFamilyTokens family;
  bool user_configurable = false;
  const char* license = nullptr;
  FontSizeTokens size;
};

struct SettingsRules {
  bool tooltips_always_on = false;
  bool mpe_always_auto = false;
  bool autosave_enabled = false;
  bool instant_apply = false;
  const char* mpe_mode_default = nullptr;
  int envelope_max_sec = 0;
};

struct MotionTokens {
  int hover_ms = 0;
  int value_ms = 0;
  int inspector_toggle_ms = 0;
};

struct ComponentTokens {
  int module_header_height = 0;
  int module_min_width = 0;
  int module_max_width = 0;
  int graphic_height = 0;
  int graphic_audio_out_height = 0;
  int graphic_inspector_height = 0;
  int knob_size = 0;
  int grid_minor = 0;
  int grid_major = 0;
};

struct Tokens {
  MetaTokens meta;
  std::array<ThemeTokens, 2> themes;
  SpaceTokens space;
  RadiusTokens radius;
  StrokeTokens stroke;
  ShadowTokens shadow;
  LayoutTokens layout;
  FontTokens font;
  SettingsRules settings_rules;
  MotionTokens motion;
  ComponentTokens component;
};

extern const Tokens kTokens;

}
