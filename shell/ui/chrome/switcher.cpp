// SPDX-License-Identifier: GPL-3.0-or-later
#include <chrome/switcher.h>

#include <tad/focus.h>
#include <tad/shadow.h>
#include <tad/tokens.h>
#include <tad/fill.h>

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace pmo::ui::chrome {

namespace {

float line_h(float size) { return size * 1.35f; }

float text_w(ImFont* font, float size, const std::string& text) {
  if (font == nullptr || text.empty()) return 0.0f;
  return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.data(), text.data() + text.size()).x;
}

std::string upper(const char* s) {
  std::string out(s == nullptr ? "" : s);
  for (char& c : out)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  return out;
}

void fill_rect(ImDrawList* dl, float x0, float y0, float x1, float y1, Color c) {
  fill::rect(dl, x0, y0, x1, y1, c);
}

void fill_border(ImDrawList* dl, const Rect& r, Color c, float t) {
  fill::outline(dl, r, c, t);
}

float pad_x(const Theme& theme) { return 12.0f * theme.scale(); }

float seg_width(const Theme& theme, const FontSet& fonts, const char* label, bool has_border) {
  const float s = theme.scale();
  return text_w(fonts.mono_bold, theme.font_size(FontSize::Label), upper(label)) + 2.0f * pad_x(theme) +
         (has_border ? kTokens.stroke.border * s : 0.0f);
}

}

const char* bay_label(Bay bay) {
  switch (bay) {
    case Bay::Control: return "CONTROL";
    case Bay::Patch: return "PATCH";
    case Bay::Preset: return "PRESET";
  }
  return "";
}

float bay_switcher_height(const Theme& theme) {
  const float s = theme.scale();
  return std::ceil(line_h(theme.font_size(FontSize::Label))) + 10.0f * s + 2.0f * kTokens.stroke.border * s;
}

float bay_switcher_width(const Theme& theme, const FontSet& fonts) {
  const float s = theme.scale();
  float w = 2.0f * kTokens.stroke.border * s;
  for (int i = 0; i < kBayCount; ++i) w += seg_width(theme, fonts, bay_label(Bay(i)), i < kBayCount - 1);
  return w;
}

BaySwitcherResult draw_bay_switcher(const char* id, const Rect& rect, BaySwitcherState& state, const Theme& theme,
                                    const FontSet& fonts) {
  ImGuiIO& io = ImGui::GetIO();
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ColorTokens& c = theme.colors().color;
  const float s = theme.scale();
  const float border = kTokens.stroke.border * s;
  const float sz = theme.font_size(FontSize::Label);
  const std::string base(id == nullptr ? "switcher" : id);
  draw_shadow(dl, rect, kTokens.shadow.element_flat, theme);
  fill_rect(dl, rect.x0, rect.y0, rect.x1, rect.y1, c.button_secondary_bg);
  fill_border(dl, rect, c.border, border);
  pmo::gui::name_rect(base.c_str(), rect);

  Rect segs[kBayCount];
  float x = rect.x0 + border;
  const float y0 = rect.y0 + border;
  const float y1 = rect.y1 - border;
  for (int i = 0; i < kBayCount; ++i) {
    const float w = seg_width(theme, fonts, bay_label(Bay(i)), i < kBayCount - 1);
    segs[i] = {x, y0, x + w, y1};
    x += w;
  }
  segs[kBayCount - 1].x1 = rect.x1 - border;

  BaySwitcherResult result;
  bool pressed[kBayCount] = {};
  bool hovered[kBayCount] = {};
  bool focused[kBayCount] = {};
  for (int i = 0; i < kBayCount; ++i) {
    const std::string name = base + "/seg/" + std::to_string(i);
    pmo::gui::name_rect(name.c_str(), segs[i]);
    ImGui::PushID(id == nullptr ? "switcher" : id);
    ImGui::PushID(i);
    ImGui::SetCursorScreenPos(ImVec2(segs[i].x0, segs[i].y0));
    pressed[i] = ImGui::InvisibleButton("##segment", ImVec2(segs[i].w(), segs[i].h()), ImGuiButtonFlags_EnableNav);
    hovered[i] = ImGui::IsItemHovered();
    focused[i] = keyboard_focused();
    ImGui::PopID();
    ImGui::PopID();
  }
  for (int i = 0; i < kBayCount; ++i) {
    const bool active = state.active == i;
    const Color bg = active ? c.button_primary_bg : (hovered[i] ? c.surface_elevated : c.button_secondary_bg);
    const Color fg = active ? c.button_primary_text : c.button_secondary_text;
    fill_rect(dl, segs[i].x0, segs[i].y0, segs[i].x1, segs[i].y1, bg);
    if (i < kBayCount - 1) fill_rect(dl, segs[i].x1 - border, segs[i].y0, segs[i].x1, segs[i].y1, c.border);
    const std::string text = upper(bay_label(Bay(i)));
    const float th = fonts.mono_bold != nullptr
                         ? fonts.mono_bold->CalcTextSizeA(sz, FLT_MAX, 0.0f, text.data(), text.data() + text.size()).y
                         : line_h(sz);
    const float tw = text_w(fonts.mono_bold, sz, text);
    const float tx = segs[i].x0 + (segs[i].w() - tw) * 0.5f;
    const float ty = segs[i].y0 + (segs[i].h() - th) * 0.5f;
    dl->PushClipRect(ImVec2(segs[i].x0 + border, segs[i].y0), ImVec2(segs[i].x1 - border, segs[i].y1), true);
    if (!text.empty()) dl->AddText(fonts.mono_bold, sz, ImVec2(tx, ty), to_u32(fg), text.c_str());
    dl->PopClipRect();
    if (focused[i]) draw_focus_ring(dl, segs[i], theme);
  }
  for (int i = 0; i < kBayCount; ++i) {
    if (!pressed[i]) continue;
    if (state.active != i) {
      state.active = i;
      result.changed = true;
    }
  }
  return result;
}

}
