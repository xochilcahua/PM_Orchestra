// SPDX-License-Identifier: GPL-3.0-or-later
#include <settings/accent_picker.h>

#include <tad/tokens.h>

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace pmo::ui {

namespace {

void enable_nav() {
  ImGuiIO& io = ImGui::GetIO();
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
}

void fill_rect(ImDrawList* dl, float x0, float y0, float x1, float y1, Color c) {
  if (x1 > x0 && y1 > y0) dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), to_u32(c));
}

void fill_border(ImDrawList* dl, const Rect& r, Color c, float t) {
  fill_rect(dl, r.x0, r.y0, r.x1, r.y0 + t, c);
  fill_rect(dl, r.x0, r.y1 - t, r.x1, r.y1, c);
  fill_rect(dl, r.x0, r.y0 + t, r.x0 + t, r.y1 - t, c);
  fill_rect(dl, r.x1 - t, r.y0 + t, r.x1, r.y1 - t, c);
}

void draw_focus_ring(ImDrawList* dl, const Rect& r, const Theme& theme) {
  const float s = theme.scale();
  const float off = 1.0f * s;
  const float t = 2.0f * s;
  const Color c = theme.colors().color.accent;
  fill_rect(dl, r.x0 - off - t, r.y0 - off - t, r.x1 + off + t, r.y0 - off, c);
  fill_rect(dl, r.x0 - off - t, r.y1 + off, r.x1 + off + t, r.y1 + off + t, c);
  fill_rect(dl, r.x0 - off - t, r.y0 - off, r.x0 - off, r.y1 + off, c);
  fill_rect(dl, r.x1 + off, r.y0 - off, r.x1 + off + t, r.y1 + off, c);
}

std::string upper(std::string_view s) {
  std::string out(s);
  for (char& c : out)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  return out;
}

}

const std::vector<std::string>& accent_swatches() {
  static const std::vector<std::string> swatches{"#C93B2B", "#3B6EA5", "#1E6B63", "#B56E1E", "#6C3B8E", "#9E2235",
                                                 "#2F7D4A", "#C45525", "#2454A4", "#7A5C3E", "#B33951", "#52657A"};
  return swatches;
}

void open_accent_picker(AccentPickerState& state, std::string_view current_hex) {
  state.open = true;
  open_color_picker(state.picker, current_hex);
}

void close_accent_picker(AccentPickerState& state) {
  state.open = false;
  state.picker.drag_sv = false;
  state.picker.drag_hue = false;
  state.picker.request_focus = false;
}

bool draw_accent_trigger(const char* id, const Rect& rect, AccentPickerState& state, std::string_view current_hex,
                         const Theme& theme, const FontSet& fonts) {
  enable_nav();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ColorTokens& c = theme.colors().color;
  const float s = theme.scale();
  const float border = kTokens.stroke.border * s;
  const std::string base(id);
  const std::string hex = normalize_accent(current_hex);
  const Color accent = parse_color(hex);

  state.trigger_rect = rect;
  pmo::gui::name_rect(id, rect);

  const float dx = float(kTokens.shadow.element_flat.dx) * s;
  const float dy = float(kTokens.shadow.element_flat.dy) * s;
  fill_rect(dl, rect.x0 + dx, rect.y0 + dy, rect.x1 + dx, rect.y1 + dy, c.shadow_offset);
  fill_rect(dl, rect.x0, rect.y0, rect.x1, rect.y1, c.panel);
  fill_border(dl, rect, c.border, border);

  const float swatch = 12.0f * s;
  const Rect sw{rect.x0 + 8.0f * s, rect.cy() - swatch * 0.5f, rect.x0 + 8.0f * s + swatch,
                rect.cy() - swatch * 0.5f + swatch};
  fill_rect(dl, sw.x0, sw.y0, sw.x1, sw.y1, accent);
  fill_border(dl, sw, c.border, border);
  pmo::gui::name_rect((base + "/swatch").c_str(), sw);

  const float sz = theme.font_size(FontSize::Label);
  const std::string label = upper(hex);
  const ImVec2 ts = fonts.mono_bold->CalcTextSizeA(sz, FLT_MAX, 0.0f, label.c_str());
  const float tx = sw.x1 + 8.0f * s;
  const float ty = rect.y0 + (rect.h() - ts.y) * 0.5f;
  dl->PushClipRect(ImVec2(tx, rect.y0), ImVec2(rect.x1 - 6.0f * s, rect.y1), true);
  dl->AddText(fonts.mono_bold, sz, ImVec2(tx, ty), to_u32(c.ink), label.c_str());
  dl->PopClipRect();
  pmo::gui::name_rect((base + "/hex").c_str(), {tx, ty, std::min(rect.x1 - 6.0f * s, tx + ts.x), ty + ts.y});

  bool pressed = false;
  bool focused = false;
  ImGui::PushID(id);
  ImGui::SetCursorScreenPos(ImVec2(rect.x0, rect.y0));
  pressed = ImGui::InvisibleButton("trigger", ImVec2(rect.w(), rect.h()), ImGuiButtonFlags_EnableNav);
  focused = ImGui::IsItemFocused();
  ImGui::PopID();
  if (focused) draw_focus_ring(dl, rect, theme);
  if (pressed) {
    if (state.open) {
      close_accent_picker(state);
    } else {
      open_accent_picker(state, hex);
    }
  }
  return pressed;
}

AccentPickerResult draw_accent_popover(const char* id, AccentPickerState& state, std::string_view current_hex,
                                       const Theme& theme, const FontSet& fonts, const Rect& viewport) {
  AccentPickerResult out;
  out.hex = normalize_accent(current_hex);
  if (!state.open) return out;
  enable_nav();
  const float s = theme.scale();
  const float width = 224.0f * s;
  const float px = state.trigger_rect.x1 - width;
  const float py = state.trigger_rect.y1 + 6.0f * s;
  const std::string old = normalize_accent(state.picker.hex);
  const Rect pop = draw_color_picker(id, px, py, state.picker, accent_swatches(), theme, fonts, viewport);
  const std::string now = normalize_accent(state.picker.hex);
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  const bool inside_pop = mouse.x >= pop.x0 && mouse.x < pop.x1 && mouse.y >= pop.y0 && mouse.y < pop.y1;
  const Rect& tr = state.trigger_rect;
  const bool inside_trigger = mouse.x >= tr.x0 && mouse.x < tr.x1 && mouse.y >= tr.y0 && mouse.y < tr.y1;
  ImGui::SetKeyOwner(ImGuiKey_Escape, ImGui::GetID(id));
  if (ImGui::IsKeyPressed(ImGuiKey_Escape) || (ImGui::IsMouseClicked(0) && !inside_pop && !inside_trigger)) {
    close_accent_picker(state);
    out.open = false;
    out.hex = now;
    return out;
  }
  out.open = true;
  out.hex = now;
  out.changed = now != old;
  return out;
}

}
