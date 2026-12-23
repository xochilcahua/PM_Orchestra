// SPDX-License-Identifier: GPL-3.0-or-later
#include "gallery.h"

#include <imgui.h>
#include <imgui_internal.h>
#include <pmo/gui/ui.h>
#include <tad/tokens.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

namespace t2atest {

using pmo::gui::name_rect;
using pmo::ui::Color;
using pmo::ui::ColorTokens;
using pmo::ui::FontRole;
using pmo::ui::FontSize;
using pmo::ui::ValueSpec;
using pmo::ui::ValueWidgetOptions;
using pmo::ui::ValueWidgetState;
using pmo::ui::to_u32;

namespace {

ValueSpec spec(double min, double max, double def, std::string unit = "", std::string display = "-",
               pmo::ui::Taper taper = pmo::ui::Taper::Linear, bool centred = false) {
  ValueSpec s;
  s.min = min;
  s.max = max;
  s.default_value = def;
  s.unit = std::move(unit);
  s.display_unit = std::move(display);
  s.taper = taper;
  s.centred = centred;
  return s;
}

void add_widget(GalleryState& st, std::string kind, std::string id, std::string label, ValueSpec sp, double value) {
  GalleryWidget w;
  w.kind = std::move(kind);
  w.id = std::move(id);
  w.spec = std::move(sp);
  w.options.label = std::move(label);
  w.options.name = w.id;
  w.value = value;
  st.widgets.push_back(std::move(w));
}

std::string upper(std::string s) {
  for (char& c : s)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  return s;
}

void fill_rect(ImDrawList* dl, float x0, float y0, float x1, float y1, Color c) {
  dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), to_u32(c));
}

ImVec2 text_size(ImFont* font, float size, const char* text) {
  return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text);
}

void draw_text(ImDrawList* dl, ImFont* font, float size, float x, float y, Color c, const char* text) {
  dl->AddText(font, size, ImVec2(x, y), to_u32(c), text);
}

void draw_label(ImDrawList* dl, ImFont* font, float size, float x, float y, float line_h, Color c, const char* text,
                const char* name) {
  const std::string label = upper(text);
  const ImVec2 ts = text_size(font, size, label.c_str());
  const float ty = y + (line_h - ts.y) * 0.5f;
  draw_text(dl, font, size, x, ty, c, label.c_str());
  if (name) name_rect(name, {x, ty, x + ts.x, ty + ts.y});
}

float label_content_width(ImFont* font, float font_size, const std::string& label, bool modulated, bool exposed,
                           float badge, float gap) {
  const std::string text = upper(label);
  float w = font->CalcTextSizeA(font_size, FLT_MAX, 0.0f, text.c_str()).x;
  if (modulated) w += badge + gap;
  if (exposed) w += badge + gap;
  return w;
}

float knob_wrap_width(GalleryState& st, const GalleryWidget& gw, float s) {
  const float micro = st.theme.font_size(FontSize::Micro);
  const float logical_size = gw.options.size > 0.0f ? gw.options.size : float(pmo::ui::kTokens.component.knob_size);
  const float lw = label_content_width(st.fonts.mono_bold, micro, gw.options.label, gw.options.modulated,
                                       gw.options.exposed, 5.0f * s, 3.0f * s);
  const std::string readout = pmo::ui::format_spec_value(gw.value, gw.spec);
  const float ro =
      logical_size >= 40.0f
          ? std::max(44.0f * s, st.fonts.mono->CalcTextSizeA(micro, FLT_MAX, 0.0f, readout.c_str()).x)
          : 0.0f;
  return std::max({logical_size * s, lw, ro});
}

float fader_wrap_width(GalleryState& st, const GalleryWidget& gw, float s) {
  const float micro = st.theme.font_size(FontSize::Micro);
  const float lw = label_content_width(st.fonts.mono_bold, micro, gw.options.label, gw.options.modulated,
                                       gw.options.exposed, 5.0f * s, 3.0f * s);
  return std::max(26.0f * s, lw);
}

void draw_help(GalleryState& st, const GalleryLayout& lay, float x, float y, float w, float h) {
  const ColorTokens& col = st.theme.colors().color;
  const float s = lay.scale;
  const float line_h = st.theme.font_size(FontSize::Micro) * 1.35f;
  const char* lines[] = {"DRAG / SHIFT FINE", "DOUBLE-CLICK / BACKSPACE RESET", "ARROWS / HOME / END",
                         "CLICK READOUT / ENTER TO TYPE", "TAB MOVES KEYBOARD FOCUS"};
  ImDrawList* dl = ImGui::GetWindowDrawList();
  fill_rect(dl, x, y, x + w, y + h, col.bg);
  float ly = y + 2.0f * s;
  for (const char* line : lines) {
    draw_text(dl, st.fonts.mono, st.theme.font_size(FontSize::Micro), x, ly, col.ink_muted, line);
    ly += line_h;
  }
}

}

GalleryState::GalleryState() { rebuild_gallery(); }

void GalleryState::rebuild_gallery() {
  widgets.clear();
  add_widget(*this, "knob", "gallery/knob/default", "DEFAULT", spec(0, 100, 50), 50);
  add_widget(*this, "knob", "gallery/knob/centred", "CENTRED", spec(-12, 12, 0, "Decibels", "dB", pmo::ui::Taper::Linear, true), 6);
  add_widget(*this, "knob", "gallery/knob/taper", "FINE TAPER", spec(0.01, 100, 1, "", "Hz", pmo::ui::Taper::Fine), 1);
  add_widget(*this, "knob", "gallery/knob/modulated", "MODULATED", spec(0, 1, 0.5), 0.5);
  widgets.back().options.modulated = true;
  add_widget(*this, "knob", "gallery/knob/exposed", "EXPOSED", spec(0, 100, 25), 25);
  widgets.back().options.exposed = true;
  add_widget(*this, "knob", "gallery/knob/selected", "SELECTED", spec(0, 100, 50), 75);
  widgets.back().options.selected = true;
  add_widget(*this, "knob", "gallery/knob/disabled", "DISABLED", spec(0, 100, 40), 40);
  widgets.back().options.disabled = true;
  add_widget(*this, "knob", "gallery/knob/focus", "FOCUS", spec(0, 127, 69, "Semitones", "Hz", pmo::ui::Taper::Fine), 69);

  add_widget(*this, "fader", "gallery/fader/default", "DEFAULT", spec(-60, 6, 0, "Decibels", "dB"), 0);
  add_widget(*this, "fader", "gallery/fader/selected", "SELECTED", spec(-60, 6, 0, "Decibels", "dB"), -12);
  widgets.back().options.selected = true;
  add_widget(*this, "fader", "gallery/fader/modulated", "MODULATED", spec(-60, 6, 0, "Decibels", "dB"), 3);
  widgets.back().options.modulated = true;
  widgets.back().options.exposed = true;
  add_widget(*this, "fader", "gallery/fader/disabled", "DISABLED", spec(-60, 6, 0, "Decibels", "dB"), -30);
  widgets.back().options.disabled = true;

  add_widget(*this, "tick", "gallery/tick/linear", "LINEAR", spec(0, 100, 50), 50);
  add_widget(*this, "tick", "gallery/tick/centred", "CENTRED", spec(-12, 12, 0, "Decibels", "dB", pmo::ui::Taper::Linear, true), 0);
  widgets.back().options.accent_thumb = true;
  add_widget(*this, "tick", "gallery/tick/taper", "FINE", spec(0, 127, 69, "Semitones", "Hz", pmo::ui::Taper::Fine), 69);
  add_widget(*this, "tick", "gallery/tick/stepped", "STEPPED", spec(0, 100, 35, "", "%"), 35);
  widgets.back().options.step = 5.0f;
  add_widget(*this, "tick", "gallery/tick/modulated", "MODULATED", spec(-1, 1, 0, "", "-", pmo::ui::Taper::Linear, true), 0.5);
  widgets.back().options.modulated = true;
  add_widget(*this, "tick", "gallery/tick/exposed", "EXPOSED", spec(0, 1, 0.25), 0.25);
  widgets.back().options.exposed = true;
  add_widget(*this, "tick", "gallery/tick/disabled", "DISABLED", spec(0, 100, 30), 30);
  widgets.back().options.disabled = true;
  add_widget(*this, "tick", "gallery/tick/typed", "TYPED OK", spec(0, 100, 25), 25);
  widgets.back().state.editing = true;
  std::snprintf(widgets.back().state.edit_text, sizeof widgets.back().state.edit_text, "%s", "25.00");
  widgets.back().state.invalid_seconds = 100.0f;
  add_widget(*this, "tick", "gallery/tick/invalid", "INVALID", spec(0, 100, 60), 60);
  widgets.back().state.editing = true;
  widgets.back().state.invalid = true;
  widgets.back().state.invalid_seconds = 100.0f;
  std::snprintf(widgets.back().state.edit_text, sizeof widgets.back().state.edit_text, "%s", "999.99");
}

void GalleryState::rebuild_stress_200() {
  widgets.clear();
  for (int i = 0; i < 200; ++i) {
    char id[32];
    char label[16];
    std::snprintf(id, sizeof id, "stress/%d", i);
    std::snprintf(label, sizeof label, "P %d", i);
    ValueSpec sp = spec(0, 100, 50);
    add_widget(*this, "knob", id, label, sp, double((i * 37) % 101));
    widgets.back().options.size = 32.0f;
  }
}

GalleryLayout gallery_layout(int width, int height, float scale) {
  GalleryLayout l;
  l.scale = scale;
  const float s = scale;
  l.margin = 16.0f * s;
  l.content_w = float(width) - 2.0f * l.margin;
  l.content_y = 60.0f * s;
  l.heading_h = 11.0f * s * 1.35f;
  l.knob_top = l.content_y + l.heading_h + 8.0f * s;
  l.knob_pitch = l.content_w / 8.0f;
  l.knob_wrap_h = 62.0f * s + 3.0f * s + 10.0f * s * 1.35f + 3.0f * s + 10.0f * s * 1.35f;
  l.lower_heading_y = l.knob_top + l.knob_wrap_h + 16.0f * s;
  l.left_w = (l.content_w - 24.0f * s) * 0.5f;
  l.right_x = l.margin + l.left_w + 24.0f * s;
  l.right_w = l.left_w;
  l.lower_y = l.lower_heading_y + l.heading_h + 8.0f * s;
  l.footer_y = float(height) - l.margin - 10.0f * s * 1.35f;
  const float bottom = l.footer_y - 12.0f * s;
  const float help_h = 5.0f * (10.0f * s * 1.35f);
  l.fader_h = std::clamp((bottom - l.lower_y) - (4.0f * s + 10.0f * s * 1.35f + 12.0f * s + help_h), 96.0f * s, 220.0f * s);
  l.fader_pitch = l.left_w / 4.0f;
  l.tick_col_gap = 16.0f * s;
  l.tick_w = (l.right_w - l.tick_col_gap) / 2.0f;
  const float row = 15.0f * s + 3.0f * s + 18.0f * s;
  l.tick_row_gap = std::clamp((bottom - l.lower_y - 5.0f * row) / 4.0f, 10.0f * s, 80.0f * s);
  return l;
}

void draw_gallery(GalleryState& state, int width, int height) {
  ImGuiIO& io = ImGui::GetIO();
  if (!state.fonts_loaded) {
    state.fonts = pmo::ui::load_tad_fonts(io, false);
    state.fonts_loaded = true;
  }
  state.theme.apply_to_context(&state.fonts);
  ImGui::SetFontRasterizerDensity(io.DisplayFramebufferScale.x > 0.0f ? io.DisplayFramebufferScale.x : 1.0f);
  const pmo::ui::Theme& theme = state.theme;
  const ColorTokens& col = theme.colors().color;
  const float s = theme.scale();
  const float w = float(width);
  const float h = float(height);
  const GalleryLayout lay = gallery_layout(width, height, s);

  ImDrawList* bgdl = ImGui::GetBackgroundDrawList();
  fill_rect(bgdl, 0, 0, w, h, col.bg);
  const float top_h = pmo::ui::kTokens.space.topbar_height * s;
  fill_rect(bgdl, 0, 0, w, top_h, col.panel);
  fill_rect(bgdl, 0, top_h - pmo::ui::kTokens.stroke.border * s, w, top_h, col.border);
  fill_rect(bgdl, 0, top_h + pmo::ui::kTokens.stroke.border * s, w,
            top_h + pmo::ui::kTokens.stroke.border * s + pmo::ui::kTokens.shadow.header_bar_flat.height * s,
            col.shadow_offset);
  name_rect("gallery/topbar", {0, 0, w, top_h});
  {
    const ImVec2 ts = text_size(state.fonts.ui_bold, theme.font_size(FontSize::Title), "TAD VALUE WIDGETS");
    const float x = lay.margin;
    const float y = (top_h - ts.y) * 0.5f;
    draw_text(bgdl, state.fonts.ui_bold, theme.font_size(FontSize::Title), x, y, col.ink, "TAD VALUE WIDGETS");
    name_rect("gallery/title", {x, y, x + ts.x, y + ts.y});
  }
  {
    const std::string status = std::string(theme.mode() == pmo::ui::ThemeMode::Light ? "LIGHT" : "DARK") + "  " +
                               theme.accent_hex() + "  " + std::to_string(theme.scale_percent()) + "%";
    const ImVec2 ts = text_size(state.fonts.mono, theme.font_size(FontSize::Label), status.c_str());
    const float x = w - lay.margin - ts.x;
    const float y = (top_h - ts.y) * 0.5f;
    draw_text(bgdl, state.fonts.mono, theme.font_size(FontSize::Label), x, y, col.ink_muted, status.c_str());
    name_rect("gallery/status", {x, y, x + ts.x, y + ts.y});
  }

  ImGui::SetNextWindowPos(ImVec2(0, 0));
  ImGui::SetNextWindowSize(ImVec2(w, h));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground |
                                      ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
                                      ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus |
                                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
  ImGui::Begin("##value_gallery", nullptr, kFlags);
  ImDrawList* dl = ImGui::GetWindowDrawList();

  draw_label(dl, state.fonts.ui_bold, theme.font_size(FontSize::Label), lay.margin, lay.content_y, lay.heading_h,
             col.ink_muted, "KNOBS", "gallery/heading/knobs");
  draw_label(dl, state.fonts.ui_bold, theme.font_size(FontSize::Label), lay.margin, lay.lower_heading_y, lay.heading_h,
             col.ink_muted, "VERTICAL FADERS", "gallery/heading/faders");
  draw_label(dl, state.fonts.ui_bold, theme.font_size(FontSize::Label), lay.right_x, lay.lower_heading_y, lay.heading_h,
             col.ink_muted, "TICK SLIDERS", "gallery/heading/ticks");

  const pmo::ui::ValueUi vui{theme, state.fonts};
  int knob_i = 0, fader_i = 0, tick_i = 0;
  for (GalleryWidget& gw : state.widgets) {
    if (gw.kind == "knob") {
      const float cx = lay.margin + lay.knob_pitch * (float(knob_i) + 0.5f);
      const float ww = knob_wrap_width(state, gw, s);
      ImGui::SetCursorScreenPos(ImVec2(cx - ww * 0.5f, lay.knob_top));
      if (gw.id == "gallery/knob/focus") ImGui::SetKeyboardFocusHere();
      pmo::ui::draw_knob(vui, gw.id.c_str(), gw.spec, gw.value, gw.options, gw.state);
      ++knob_i;
    } else if (gw.kind == "fader") {
      const float cx = lay.margin + lay.fader_pitch * (float(fader_i) + 0.5f);
      const float ww = fader_wrap_width(state, gw, s);
      gw.options.height = lay.fader_h / s;
      ImGui::SetCursorScreenPos(ImVec2(cx - ww * 0.5f, lay.lower_y));
      pmo::ui::draw_vslider(vui, gw.id.c_str(), gw.spec, gw.value, gw.options, gw.state);
      ++fader_i;
    } else {
      const int col_i = tick_i % 2;
      const int row_i = tick_i / 2;
      const float x = lay.right_x + float(col_i) * (lay.tick_w + lay.tick_col_gap);
      const float y = lay.lower_y + float(row_i) * (36.0f * s + lay.tick_row_gap);
      gw.options.width = lay.tick_w / s;
      ImGui::SetCursorScreenPos(ImVec2(x, y));
      if (gw.state.editing) gw.state.invalid_seconds = std::max(gw.state.invalid_seconds, 100.0f);
      pmo::ui::draw_tick_slider(vui, gw.id.c_str(), gw.spec, gw.value, gw.options, gw.state);
      ++tick_i;
    }
  }

  const float help_top = lay.lower_y + lay.fader_h + 4.0f * s + 10.0f * s * 1.35f + 12.0f * s;
  draw_help(state, lay, lay.margin, help_top, lay.left_w, 5.0f * (10.0f * s * 1.35f));
  name_rect("gallery/help", {lay.margin, help_top, lay.margin + lay.left_w, help_top + 5.0f * (10.0f * s * 1.35f)});

  {
    const char* footer = "DRAG / SHIFT FINE / DOUBLE-CLICK OR BACKSPACE RESET / ARROWS HOME END / CLICK READOUT TO TYPE";
    const ImVec2 ts = text_size(state.fonts.mono, theme.font_size(FontSize::Micro), footer);
    draw_text(dl, state.fonts.mono, theme.font_size(FontSize::Micro), lay.margin, lay.footer_y, col.ink_muted, footer);
    name_rect("gallery/footer", {lay.margin, lay.footer_y, lay.margin + ts.x, lay.footer_y + ts.y});
  }
  ImGui::End();
  ImGui::PopStyleVar();
}

void draw_stress_200(GalleryState& state, int width, int height) {
  ImGuiIO& io = ImGui::GetIO();
  if (!state.fonts_loaded) {
    state.fonts = pmo::ui::load_tad_fonts(io, false);
    state.fonts_loaded = true;
  }
  state.theme.apply_to_context(&state.fonts);
  ImGui::SetFontRasterizerDensity(io.DisplayFramebufferScale.x > 0.0f ? io.DisplayFramebufferScale.x : 1.0f);
  const ColorTokens& col = state.theme.colors().color;
  const float s = state.theme.scale();
  ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0, 0), ImVec2(float(width) * s, float(height) * s),
                                                to_u32(col.bg));
  ImGui::SetNextWindowPos(ImVec2(0, 0));
  ImGui::SetNextWindowSize(ImVec2(float(width) * s, float(height) * s));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground |
                                      ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize |
                                      ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus |
                                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
  ImGui::Begin("##value_stress", nullptr, kFlags);
  const pmo::ui::ValueUi vui{state.theme, state.fonts};
  const float margin = 16.0f * s;
  const float pitch_x = (float(width) * s - 2.0f * margin) / 20.0f;
  const float pitch_y = (float(height) * s - 2.0f * margin) / 10.0f;
  for (size_t i = 0; i < state.widgets.size(); ++i) {
    GalleryWidget& gw = state.widgets[i];
    const int c = int(i % 20), r = int(i / 20);
    ImGui::SetCursorScreenPos(ImVec2(margin + float(c) * pitch_x, margin + float(r) * pitch_y));
    pmo::ui::draw_knob(vui, gw.id.c_str(), gw.spec, gw.value, gw.options, gw.state);
  }
  ImGui::End();
  ImGui::PopStyleVar();
}

}
