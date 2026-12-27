// SPDX-License-Identifier: GPL-3.0-or-later
#include "specimen.h"

#include <tad/glyph.h>
#include <tad/icons.h>
#include <tad/tokens.h>

#include <imgui.h>
#include <imgui_internal.h>
#include <pmo/gui/ui.h>

#include <algorithm>
#include <array>
#include <cfloat>
#include <string>
#include <string_view>

namespace tadtest {

using pmo::gui::name_rect;
using pmo::ui::Color;
using pmo::ui::ColorTokens;
using pmo::ui::FontRole;
using pmo::ui::FontSize;
using pmo::ui::IconCategory;
using pmo::ui::to_u32;

namespace {

struct NamedColor {
  const char* name;
  Color ColorTokens::*member;
};

constexpr NamedColor kSwatches[] = {
    {"bg", &ColorTokens::bg},
    {"bg_canvas", &ColorTokens::bg_canvas},
    {"panel", &ColorTokens::panel},
    {"surface_elevated", &ColorTokens::surface_elevated},
    {"ink", &ColorTokens::ink},
    {"ink_muted", &ColorTokens::ink_muted},
    {"ink_inverted", &ColorTokens::ink_inverted},
    {"border", &ColorTokens::border},
    {"border_subtle", &ColorTokens::border_subtle},
    {"border_disabled", &ColorTokens::border_disabled},
    {"grid_line", &ColorTokens::grid_line},
    {"grid_crosshair", &ColorTokens::grid_crosshair},
    {"accent", &ColorTokens::accent},
    {"accent_hover", &ColorTokens::accent_hover},
    {"destructive", &ColorTokens::destructive},
    {"link", &ColorTokens::link},
    {"badge_bg", &ColorTokens::badge_bg},
    {"badge_text", &ColorTokens::badge_text},
    {"module_header_bg", &ColorTokens::module_header_bg},
    {"module_header_text", &ColorTokens::module_header_text},
    {"button_primary_bg", &ColorTokens::button_primary_bg},
    {"button_primary_text", &ColorTokens::button_primary_text},
    {"button_secondary_bg", &ColorTokens::button_secondary_bg},
    {"button_secondary_text", &ColorTokens::button_secondary_text},
    {"button_disabled_bg", &ColorTokens::button_disabled_bg},
    {"button_disabled_border", &ColorTokens::button_disabled_border},
    {"button_disabled_text", &ColorTokens::button_disabled_text},
    {"knob_body", &ColorTokens::knob_body},
    {"knob_notch", &ColorTokens::knob_notch},
    {"knob_dot_active", &ColorTokens::knob_dot_active},
    {"knob_dot_inactive", &ColorTokens::knob_dot_inactive},
    {"slider_track", &ColorTokens::slider_track},
    {"slider_tick", &ColorTokens::slider_tick},
    {"slider_thumb", &ColorTokens::slider_thumb},
    {"slider_thumb_neutral", &ColorTokens::slider_thumb_neutral},
    {"shadow_offset", &ColorTokens::shadow_offset},
    {"cable.audio", &ColorTokens::cable_audio},
    {"cable.modulation", &ColorTokens::cable_modulation},
    {"cable.selected", &ColorTokens::cable_selected},
    {"cable.feedback", &ColorTokens::cable_feedback},
    {"cable.invalid", &ColorTokens::cable_invalid},
    {"status.error", &ColorTokens::status_error},
    {"status.warning", &ColorTokens::status_warning},
    {"status.ok", &ColorTokens::status_ok},
};

const char* category_label(IconCategory c) {
  switch (c) {
    case IconCategory::Modules: return "modules";
    case IconCategory::Filter: return "filter";
    case IconCategory::Lfo: return "lfo";
    case IconCategory::Ui: return "ui";
  }
  return "";
}

void fill_rect(ImDrawList* dl, float x0, float y0, float x1, float y1, Color c) {
  dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), to_u32(c));
}

void stroke_rect(ImDrawList* dl, float x0, float y0, float x1, float y1, Color c, float thickness) {
  dl->AddRect(ImVec2(x0, y0), ImVec2(x1, y1), to_u32(c), 0.0f, 0, thickness);
}

ImVec2 text_size(ImFont* font, float size, const char* text) {
  return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text);
}

void draw_text(ImDrawList* dl, ImFont* font, float size, float x, float y, Color c, const char* text) {
  dl->AddText(font, size, ImVec2(x, y), to_u32(c), text);
}

}

const std::vector<std::string>& swatch_names() {
  static const std::vector<std::string> names = [] {
    std::vector<std::string> out;
    for (const NamedColor& nc : kSwatches) out.emplace_back(nc.name);
    return out;
  }();
  return names;
}

void draw_specimen(SpecimenState& state, int width, int height) {
  ImGuiIO& io = ImGui::GetIO();
  if (!state.fonts_loaded) {
    state.fonts = pmo::ui::load_tad_fonts(io, false);
    state.fonts_loaded = true;
  }
  state.theme.apply_to_context(&state.fonts);
  ImGui::SetFontRasterizerDensity(io.DisplayFramebufferScale.x > 0.0f ? io.DisplayFramebufferScale.x : 1.0f);
  const ColorTokens& col = state.theme.colors().color;
  const pmo::ui::Theme& theme = state.theme;
  const float s = theme.scale();
  const float w = float(width);
  const float h = float(height);
  ImDrawList* dl = ImGui::GetBackgroundDrawList();
  fill_rect(dl, 0, 0, w, h, col.bg);

  ImFont* f_ui_bold = state.fonts.ui_bold;
  ImFont* f_mono = state.fonts.mono;
  const float sz_micro = theme.font_size(FontSize::Micro);
  const float sz_label = theme.font_size(FontSize::Label);
  const float sz_title = theme.font_size(FontSize::Title);

  const float top_h = pmo::ui::kTokens.space.topbar_height * s;
  fill_rect(dl, 0, 0, w, top_h, col.panel);
  fill_rect(dl, 0, top_h - pmo::ui::kTokens.stroke.border * s, w, top_h, col.border);
  name_rect("specimen/topbar", {0, 0, w, top_h});
  const float shadow_h = pmo::ui::kTokens.shadow.header_bar_flat.height * s;
  fill_rect(dl, 0, top_h + pmo::ui::kTokens.stroke.border * s, w, top_h + pmo::ui::kTokens.stroke.border * s + shadow_h,
            col.shadow_offset);

  const float brand_x = 16.0f * s;
  const float brand_y = 10.0f * s;
  const float brand_w = 112.0f * s;
  const float brand_h = 24.0f * s;
  const float elem_dx = pmo::ui::kTokens.shadow.element_flat.dx * s;
  const float elem_dy = pmo::ui::kTokens.shadow.element_flat.dy * s;
  fill_rect(dl, brand_x + elem_dx, brand_y + elem_dy, brand_x + brand_w + elem_dx, brand_y + brand_h + elem_dy,
            col.shadow_offset);
  fill_rect(dl, brand_x, brand_y, brand_x + brand_w, brand_y + brand_h, col.badge_bg);
  name_rect("specimen/brand", {brand_x, brand_y, brand_x + brand_w, brand_y + brand_h});
  {
    const char* text = "PM ORCHESTRA";
    const ImVec2 ts = text_size(f_ui_bold, sz_label, text);
    draw_text(dl, f_ui_bold, sz_label, brand_x + (brand_w - ts.x) * 0.5f, brand_y + (brand_h - ts.y) * 0.5f, col.badge_text,
              text);
  }
  const char* title = "TAD FOUNDATION SPECIMEN";
  {
    const float tx = brand_x + brand_w + pmo::ui::kTokens.space.m * s;
    const ImVec2 ts = text_size(f_ui_bold, sz_title, title);
    const float ty = (top_h - ts.y) * 0.5f;
    draw_text(dl, f_ui_bold, sz_title, tx, ty, col.ink, title);
    name_rect("specimen/title", {tx, ty, tx + ts.x, ty + ts.y});
  }
  {
    const std::string status = std::string(theme.mode() == pmo::ui::ThemeMode::Light ? "LIGHT" : "DARK") + "  " +
                               theme.accent_hex() + "  " + std::to_string(theme.scale_percent()) + "%";
    const ImVec2 ts = text_size(f_mono, sz_label, status.c_str());
    const float sx = w - 16.0f * s - ts.x;
    const float sy = (top_h - ts.y) * 0.5f;
    draw_text(dl, f_mono, sz_label, sx, sy, col.ink_muted, status.c_str());
    name_rect("specimen/status_line", {sx, sy, sx + ts.x, sy + ts.y});
  }

  const float content_x = 16.0f * s;
  const float content_y = (pmo::ui::kTokens.space.topbar_height + pmo::ui::kTokens.space.m) * s;
  const float right_x = content_x + (300.0f + 12.0f) * s;

  {
    const char* heading = "COLOUR TOKENS";
    const ImVec2 ts = text_size(f_ui_bold, sz_label, heading);
    draw_text(dl, f_ui_bold, sz_label, content_x, content_y, col.ink_muted, heading);
    name_rect("specimen/heading/colors", {content_x, content_y, content_x + ts.x, content_y + ts.y});
  }

  const float sw_start_y = content_y + 20.0f * s;
  const float cell_w = 72.0f * s;
  const float cell_h = 16.0f * s;
  const float gap_x = 4.0f * s;
  const float gap_y = 2.0f * s;
  for (size_t i = 0; i < std::size(kSwatches); ++i) {
    const int col_idx = int(i % 4);
    const int row_idx = int(i / 4);
    const float cx = content_x + float(col_idx) * (cell_w + gap_x);
    const float cy = sw_start_y + float(row_idx) * (cell_h + gap_y);
    const float sx0 = cx;
    const float sy0 = cy + 2.0f * s;
    const float sx1 = sx0 + 16.0f * s;
    const float sy1 = sy0 + 12.0f * s;
    const Color c = col.*(kSwatches[i].member);
    fill_rect(dl, sx0, sy0, sx1, sy1, c);
    const std::string name = std::string("specimen/swatch/") + kSwatches[i].name;
    name_rect(name.c_str(), {sx0, sy0, sx1, sy1});
    dl->PushClipRect(ImVec2(sx1 + 3.0f * s, cy), ImVec2(cx + cell_w, cy + cell_h), true);
    draw_text(dl, f_mono, sz_micro, sx1 + 4.0f * s, cy + 2.0f * s, col.ink_muted, kSwatches[i].name);
    dl->PopClipRect();
  }

  const float typography_y = content_y + 224.0f * s;
  {
    const char* heading = "TYPOGRAPHY";
    const ImVec2 ts = text_size(f_ui_bold, sz_label, heading);
    draw_text(dl, f_ui_bold, sz_label, content_x, typography_y, col.ink_muted, heading);
    name_rect("specimen/heading/typography", {content_x, typography_y, content_x + ts.x, typography_y + ts.y});
  }
  {
    struct FontRow {
      const char* name;
      FontRole role;
      FontSize size;
      const char* text;
    };
    const FontRow rows[] = {
        {"specimen/font/ui", FontRole::Ui, FontSize::Body, "IBM Plex Sans Regular 0123456789"},
        {"specimen/font/ui_bold", FontRole::UiBold, FontSize::Nav, "IBM Plex Sans SemiBold TAD"},
        {"specimen/font/mono", FontRole::Mono, FontSize::Label, "IBM Plex Mono Regular 0123456789"},
        {"specimen/font/mono_bold", FontRole::MonoBold, FontSize::Micro, "IBM Plex Mono SemiBold SPECIMEN"},
    };
    float y = typography_y + 20.0f * s;
    for (const FontRow& row : rows) {
      ImFont* font = state.fonts.get(row.role);
      const float sz = theme.font_size(row.size);
      const ImVec2 ts = text_size(font, sz, row.text);
      draw_text(dl, font, sz, content_x, y, col.ink, row.text);
      name_rect(row.name, {content_x, y, content_x + ts.x, y + ts.y});
      y += 18.0f * s;
    }
  }

  {
    const char* heading = "ICONS";
    const ImVec2 ts = text_size(f_ui_bold, sz_label, heading);
    draw_text(dl, f_ui_bold, sz_label, right_x, content_y, col.ink_muted, heading);
    name_rect("specimen/heading/icons", {right_x, content_y, right_x + ts.x, content_y + ts.y});
  }
  const auto& entries = pmo::ui::IconAtlas::instance().entries();
  {
    const float grid_x = right_x;
    const float grid_y = content_y + 16.0f * s;
    const float icon_cell = 24.0f * s;
    const float icon_gap = 2.0f * s;
    const float density_hint = io.DisplayFramebufferScale.x * s;
    for (size_t i = 0; i < entries.size(); ++i) {
      const int col_idx = int(i % 17);
      const int row_idx = int(i / 17);
      const float cx = grid_x + float(col_idx) * (icon_cell + icon_gap) + 4.0f * s;
      const float cy = grid_y + float(row_idx) * (icon_cell + icon_gap) + 4.0f * s;
      const auto& e = entries[i];
      pmo::ui::IconAtlas::instance().draw(dl, e.category, e.name, ImVec2(cx, cy), 16.0f * s, to_u32(col.ink),
                                          density_hint);
      const std::string name = std::string("specimen/icon/") + category_label(e.category) + "/" + e.name;
      name_rect(name.c_str(), {cx, cy, cx + 16.0f * s, cy + 16.0f * s});
    }
  }

  const float controls_y = content_y + 178.0f * s;
  {
    const char* heading = "THEME & CONTROLS";
    const ImVec2 ts = text_size(f_ui_bold, sz_label, heading);
    draw_text(dl, f_ui_bold, sz_label, right_x, controls_y, col.ink_muted, heading);
    name_rect("specimen/heading/theme", {right_x, controls_y, right_x + ts.x, controls_y + ts.y});
  }
  {
    const float btn_y = content_y + 196.0f * s;
    const float btn_w = 72.0f * s;
    const float btn_h = 20.0f * s;
    const float gap = 4.0f * s;
    struct ButtonSpec {
      const char* name;
      Color bg;
      Color border;
      Color text;
      const char* label;
    };
    const ButtonSpec buttons[] = {
        {"specimen/button/primary", col.button_primary_bg, col.border, col.button_primary_text, "PRIMARY"},
        {"specimen/button/secondary", col.button_secondary_bg, col.border, col.button_secondary_text, "SECONDARY"},
        {"specimen/button/accent", col.accent, col.accent, col.ink_inverted, "ACCENT"},
        {"specimen/button/disabled", col.button_disabled_bg, col.button_disabled_border, col.button_disabled_text, "DISABLED"},
    };
    float x = right_x;
    for (const ButtonSpec& b : buttons) {
      fill_rect(dl, x + elem_dx, btn_y + elem_dy, x + btn_w + elem_dx, btn_y + btn_h + elem_dy, col.shadow_offset);
      fill_rect(dl, x, btn_y, x + btn_w, btn_y + btn_h, b.bg);
      stroke_rect(dl, x, btn_y, x + btn_w, btn_y + btn_h, b.border, pmo::ui::kTokens.stroke.border * s);
      const ImVec2 ts = text_size(f_ui_bold, sz_micro, b.label);
      draw_text(dl, f_ui_bold, sz_micro, x + (btn_w - ts.x) * 0.5f, btn_y + (btn_h - ts.y) * 0.5f, b.text, b.label);
      name_rect(b.name, {x, btn_y, x + btn_w, btn_y + btn_h});
      x += btn_w + gap;
    }
  }
  {
    const float st_y = content_y + 222.0f * s;
    const float st_w = 58.0f * s;
    const float st_h = 16.0f * s;
    const float gap = 4.0f * s;
    struct StatusSpec {
      const char* name;
      Color color;
    };
    const StatusSpec specs[] = {
        {"specimen/status/error", col.status_error},
        {"specimen/status/warning", col.status_warning},
        {"specimen/status/ok", col.status_ok},
        {"specimen/status/feedback", col.cable_feedback},
        {"specimen/status/modulation", col.cable_modulation},
    };
    float x = right_x;
    for (const StatusSpec& spec : specs) {
      fill_rect(dl, x, st_y, x + st_w, st_y + st_h, spec.color);
      name_rect(spec.name, {x, st_y, x + st_w, st_y + st_h});
      x += st_w + gap;
    }
  }
  {
    const auto& names = pmo::ui::glyph_names();
    const float gy = content_y + 246.0f * s;
    const float cell_w = 22.0f * s;
    const float gap = 2.0f * s;
    for (size_t i = 0; i < names.size(); ++i) {
      const float x = right_x + float(i) * (cell_w + gap);
      const pmo::ui::Glyph& g = pmo::ui::glyph(names[i]);
      pmo::ui::draw_glyph(dl, g, x, gy, x + 20.0f * s, gy + 24.0f * s, to_u32(col.ink), to_u32(col.accent),
                          pmo::ui::kTokens.stroke.glyph_default * s);
      const std::string name = std::string("specimen/glyph/") + names[i];
      name_rect(name.c_str(), {x, gy, x + 20.0f * s, gy + 24.0f * s});
    }
  }
  {
    const std::string line1 = "TAD FOUNDATION - TOKENS / FONTS / ICONS / GLYPHS";
    const std::string line2 = std::string(theme.mode() == pmo::ui::ThemeMode::Light ? "LIGHT" : "DARK") + "  ACCENT " +
                              theme.accent_hex() + "  SCALE " + std::to_string(theme.scale_percent()) + "%";
    const std::string line3 = "RADIUS 0  STROKE 1.0  SHADOW -2,2";
    float y = content_y + 276.0f * s;
    draw_text(dl, f_mono, sz_micro, right_x, y, col.ink, line1.c_str());
    y += 14.0f * s;
    draw_text(dl, f_mono, sz_micro, right_x, y, col.ink_muted, line2.c_str());
    y += 14.0f * s;
    draw_text(dl, f_mono, sz_micro, right_x, y, col.ink_muted, line3.c_str());
  }
}

}
