// SPDX-License-Identifier: GPL-3.0-or-later
#include <tad/color_picker.h>

#include <tad/tokens.h>

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace pmo::ui {

namespace {

void enable_nav() {
  ImGuiIO& io = ImGui::GetIO();
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
}

float line_h(float size) { return size * 1.35f; }

float clampf(float v, float lo, float hi) {
  if (hi < lo) return lo;
  return std::max(lo, std::min(hi, v));
}

void fill_rect(ImDrawList* dl, float x0, float y0, float x1, float y1, Color c) {
  if (x1 > x0 && y1 > y0) dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), to_u32(c));
}

void fill_border_solid(ImDrawList* dl, const Rect& r, Color c, float t) {
  fill_rect(dl, r.x0, r.y0, r.x1, r.y0 + t, c);
  fill_rect(dl, r.x0, r.y1 - t, r.x1, r.y1, c);
  fill_rect(dl, r.x0, r.y0 + t, r.x0 + t, r.y1 - t, c);
  fill_rect(dl, r.x1 - t, r.y0 + t, r.x1, r.y1 - t, c);
}

void draw_outline_filled(ImDrawList* dl, const Rect& r, Color c, float off, float t) {
  fill_rect(dl, r.x0 - off - t, r.y0 - off - t, r.x1 + off + t, r.y0 - off, c);
  fill_rect(dl, r.x0 - off - t, r.y1 + off, r.x1 + off + t, r.y1 + off + t, c);
  fill_rect(dl, r.x0 - off - t, r.y0 - off, r.x0 - off, r.y1 + off, c);
  fill_rect(dl, r.x1 + off, r.y0 - off, r.x1 + off + t, r.y1 + off, c);
}

void clamp_box(float& x, float& y, float w, float h, const Rect& viewport, float margin) {
  const float lo_x = viewport.x0 + margin;
  const float hi_x = viewport.x1 - margin - w;
  const float lo_y = viewport.y0 + margin;
  const float hi_y = viewport.y1 - margin - h;
  x = hi_x >= lo_x ? clampf(x, lo_x, hi_x) : viewport.x0;
  y = hi_y >= lo_y ? clampf(y, lo_y, hi_y) : viewport.y0;
}

}

std::string hsv_to_hex(float h, float s, float v) {
  const float c = v * s;
  const float hp = h / 60.0f;
  const float x = c * (1.0f - std::fabs(std::fmod(hp, 2.0f) - 1.0f));
  const float m = v - c;
  float r = 0.0f, g = 0.0f, b = 0.0f;
  if (h < 60.0f) {
    r = c;
    g = x;
  } else if (h < 120.0f) {
    r = x;
    g = c;
  } else if (h < 180.0f) {
    g = c;
    b = x;
  } else if (h < 240.0f) {
    g = x;
    b = c;
  } else if (h < 300.0f) {
    r = x;
    b = c;
  } else {
    r = c;
    b = x;
  }
  auto to_h = [m](float n) -> int { return std::clamp(int(std::lround((n + m) * 255.0f)), 0, 255); };
  const int ri = to_h(r), gi = to_h(g), bi = to_h(b);
  char buf[8];
  std::snprintf(buf, sizeof buf, "#%02X%02X%02X", ri, gi, bi);
  return buf;
}

void hex_to_hsv(std::string_view hex, float& h, float& s, float& v) {
  const std::string norm = normalize_accent(hex);
  const Color c = parse_color(norm);
  const float r = float(c.r) / 255.0f;
  const float g = float(c.g) / 255.0f;
  const float b = float(c.b) / 255.0f;
  const float mx = std::max(r, std::max(g, b));
  const float mn = std::min(r, std::min(g, b));
  const float d = mx - mn;
  h = 0.0f;
  if (d > 0.0f) {
    if (mx == r) {
      h = 60.0f * std::fmod((g - b) / d, 6.0f);
      if (h < 0.0f) h += 360.0f;
    } else if (mx == g) {
      h = 60.0f * ((b - r) / d + 2.0f);
    } else {
      h = 60.0f * ((r - g) / d + 4.0f);
    }
  }
  s = mx == 0.0f ? 0.0f : d / mx;
  v = mx;
}

void open_color_picker(ColorPickerState& state, std::string_view current_hex) {
  const std::string norm = normalize_accent(current_hex);
  state.hex = norm;
  state.hex_input = norm;
  hex_to_hsv(norm, state.h, state.s, state.v);
  state.drag_sv = false;
  state.drag_hue = false;
  state.request_focus = false;
}

Rect draw_color_picker(const char* id, float x, float y, ColorPickerState& state,
                       const std::vector<std::string>& swatches, const Theme& theme, const FontSet& fonts,
                       const Rect& viewport) {
  enable_nav();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ColorTokens& c = theme.colors().color;
  const float s = theme.scale();
  const float border = kTokens.stroke.border * s;
  const float pad = 10.0f * s;
  const float gap = 8.0f * s;
  const float width = 224.0f * s;
  const float sv_h = 112.0f * s;
  const float hue_h = 14.0f * s;
  const float sw_w = 26.0f * s;
  const float sw_h = 22.0f * s;
  const float sw_gap = 6.0f * s;
  const int n = int(swatches.size());
  const int rows = n == 0 ? 0 : (n + 5) / 6;
  const float grid_h = rows == 0 ? 0.0f : float(rows) * sw_h + float(rows - 1) * sw_gap;
  const float sz_label = theme.font_size(FontSize::Label);
  const float hex_h = line_h(sz_label) + 8.0f * s + 2.0f * border;
  const float inner_w = width - 2.0f * border - 2.0f * pad;
  const float height = 2.0f * border + 2.0f * pad + sv_h + gap + hue_h + gap + (rows > 0 ? grid_h + gap : 0.0f) +
                       hex_h;
  clamp_box(x, y, width, height, viewport, 8.0f * s);
  const Rect outer{x, y, x + width, y + height};
  const std::string base(id);
  pmo::gui::name_rect(id, outer);
  const float cx0 = outer.x0 + border + pad;
  const float cx1 = cx0 + inner_w;
  float cy = outer.y0 + border + pad;
  const Rect sv{cx0, cy, cx1, cy + sv_h};
  cy += sv_h + gap;
  const Rect hue{cx0, cy, cx1, cy + hue_h};
  cy += hue_h + gap;
  const float col_w = (inner_w - 5.0f * sw_gap) / 6.0f;
  Rect swatch_area{cx0, cy, cx1, cy};
  if (rows > 0) {
    swatch_area.y1 = cy + grid_h;
    cy += grid_h + gap;
  }
  const Rect hex_rect{cx0, cy, cx1, cy + hex_h};
  pmo::gui::name_rect((base + "/sv").c_str(), sv);
  pmo::gui::name_rect((base + "/hue").c_str(), hue);
  pmo::gui::name_rect((base + "/hex").c_str(), hex_rect);

  const float dx = float(kTokens.shadow.popover_flat.dx) * s;
  const float dy = float(kTokens.shadow.popover_flat.dy) * s;
  fill_rect(dl, outer.x0 + dx, outer.y0 + dy, outer.x1 + dx, outer.y1 + dy, c.shadow_offset);
  fill_rect(dl, outer.x0, outer.y0, outer.x1, outer.y1, c.panel);

  bool sv_pressed = false, sv_focused = false;
  bool hue_pressed = false, hue_focused = false;
  ImGui::PushID(id);
  ImGui::SetCursorScreenPos(ImVec2(sv.x0, sv.y0));
  sv_pressed = ImGui::InvisibleButton("sv_area", ImVec2(sv.w(), sv.h()), ImGuiButtonFlags_EnableNav);
  sv_focused = ImGui::IsItemFocused();
  const bool sv_active = ImGui::IsItemActive();
  ImGui::SetCursorScreenPos(ImVec2(hue.x0, hue.y0));
  hue_pressed = ImGui::InvisibleButton("hue_bar", ImVec2(hue.w(), hue.h()), ImGuiButtonFlags_EnableNav);
  hue_focused = ImGui::IsItemFocused();
  const bool hue_active = ImGui::IsItemActive();
  ImGui::PopID();
  state.drag_sv = sv_active;
  state.drag_hue = hue_active;

  bool changed = false;
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  if (sv_active) {
    const float ns = clampf((mouse.x - sv.x0) / std::max(1.0f, sv.w()), 0.0f, 1.0f);
    const float nv = 1.0f - clampf((mouse.y - sv.y0) / std::max(1.0f, sv.h()), 0.0f, 1.0f);
    if (ns != state.s || nv != state.v) {
      state.s = ns;
      state.v = nv;
      changed = true;
    }
    state.hex = hsv_to_hex(state.h, state.s, state.v);
    state.hex_input = state.hex;
  } else if (sv_focused) {
    const float step = 0.02f;
    float ns = state.s, nv = state.v;
    for (const ImGuiKey key : {ImGuiKey_LeftArrow, ImGuiKey_RightArrow, ImGuiKey_UpArrow, ImGuiKey_DownArrow})
      ImGui::SetKeyOwner(key, ImGui::GetID("##color_picker_keys"));
    if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) ns = clampf(ns - step, 0.0f, 1.0f);
    if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) ns = clampf(ns + step, 0.0f, 1.0f);
    if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) nv = clampf(nv - step, 0.0f, 1.0f);
    if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) nv = clampf(nv + step, 0.0f, 1.0f);
    if (ns != state.s || nv != state.v) {
      state.s = ns;
      state.v = nv;
      state.hex = hsv_to_hex(state.h, state.s, state.v);
      state.hex_input = state.hex;
      changed = true;
    }
  }
  if (hue_active) {
    const float nh = clampf((mouse.x - hue.x0) / std::max(1.0f, hue.w()) * 360.0f, 0.0f, 359.0f);
    if (nh != state.h) {
      state.h = nh;
      state.hex = hsv_to_hex(state.h, state.s, state.v);
      state.hex_input = state.hex;
      changed = true;
    }
  } else if (hue_focused) {
    float nh = state.h;
    for (const ImGuiKey key : {ImGuiKey_LeftArrow, ImGuiKey_RightArrow, ImGuiKey_UpArrow, ImGuiKey_DownArrow})
      ImGui::SetKeyOwner(key, ImGui::GetID("##color_picker_hue_keys"));
    if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) nh = clampf(nh - 2.0f, 0.0f, 359.0f);
    if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) nh = clampf(nh + 2.0f, 0.0f, 359.0f);
    if (nh != state.h) {
      state.h = nh;
      state.hex = hsv_to_hex(state.h, state.s, state.v);
      state.hex_input = state.hex;
      changed = true;
    }
  }
  (void)sv_pressed;
  (void)hue_pressed;

  const Color hue_col = parse_color(hsv_to_hex(state.h, 1.0f, 1.0f));
  fill_rect(dl, sv.x0, sv.y0, sv.x1, sv.y1, hue_col);
  dl->AddRectFilledMultiColor(ImVec2(sv.x0, sv.y0), ImVec2(sv.x1, sv.y1), IM_COL32(255, 255, 255, 255),
                              IM_COL32(255, 255, 255, 0), IM_COL32(255, 255, 255, 0), IM_COL32(255, 255, 255, 255));
  dl->AddRectFilledMultiColor(ImVec2(sv.x0, sv.y0), ImVec2(sv.x1, sv.y1), IM_COL32(0, 0, 0, 0),
                              IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 255), IM_COL32(0, 0, 0, 255));
  fill_border_solid(dl, sv, c.border, border);
  {
    const float px = sv.x0 + state.s * sv.w();
    const float py = sv.y0 + (1.0f - state.v) * sv.h();
    dl->AddRect(ImVec2(px - 4.0f * s, py - 4.0f * s), ImVec2(px + 4.0f * s, py + 4.0f * s), IM_COL32_WHITE, 0.0f, 0,
                2.0f * s);
    dl->AddRect(ImVec2(px - 5.0f * s, py - 5.0f * s), ImVec2(px + 5.0f * s, py + 5.0f * s), to_u32(c.ink), 0.0f, 0,
                1.0f * s);
  }
  if (sv_focused) draw_outline_filled(dl, sv, c.accent, 1.0f * s, 2.0f * s);

  for (int i = 0; i < 6; ++i) {
    const float xa = hue.x0 + hue.w() * (float(i) / 6.0f);
    const float xb = hue.x0 + hue.w() * (float(i + 1) / 6.0f);
    const Color c0 = parse_color(hsv_to_hex(float(i) * 60.0f, 1.0f, 1.0f));
    const Color c1 = parse_color(hsv_to_hex(float(i + 1) * 60.0f, 1.0f, 1.0f));
    dl->AddRectFilledMultiColor(ImVec2(xa, hue.y0), ImVec2(xb, hue.y1), to_u32(c0), to_u32(c1), to_u32(c1),
                                to_u32(c0));
  }
  fill_border_solid(dl, hue, c.border, border);
  {
    const float hx = hue.x0 + (state.h / 360.0f) * hue.w();
    dl->AddRect(ImVec2(hx - 2.0f * s, hue.y0 + 1.0f * s), ImVec2(hx + 2.0f * s, hue.y1 - 1.0f * s), IM_COL32_WHITE,
                0.0f, 0, 2.0f * s);
  }
  if (hue_focused) draw_outline_filled(dl, hue, c.accent, 1.0f * s, 2.0f * s);

  bool swatch_changed = false;
  for (int i = 0; i < n; ++i) {
    const int col = i % 6;
    const int row = i / 6;
    const Rect sw{swatch_area.x0 + float(col) * (col_w + sw_gap), swatch_area.y0 + float(row) * (sw_h + sw_gap),
                  swatch_area.x0 + float(col) * (col_w + sw_gap) + sw_w,
                  swatch_area.y0 + float(row) * (sw_h + sw_gap) + sw_h};
    pmo::gui::name_rect((base + "/swatch/" + std::to_string(i)).c_str(), sw);
    bool pressed = false;
    bool focused = false;
    ImGui::PushID(id);
    ImGui::PushID(i);
    ImGui::SetCursorScreenPos(ImVec2(sw.x0, sw.y0));
    pressed = ImGui::InvisibleButton("swatch", ImVec2(sw.w(), sw.h()), ImGuiButtonFlags_EnableNav);
    focused = ImGui::IsItemFocused();
    ImGui::PopID();
    ImGui::PopID();
    const Color sc = parse_color(normalize_accent(swatches[size_t(i)]));
    fill_rect(dl, sw.x0 + 1.0f * s, sw.y0 + 1.0f * s, sw.x1 + 1.0f * s, sw.y1 + 1.0f * s, c.shadow_offset);
    fill_rect(dl, sw.x0, sw.y0, sw.x1, sw.y1, sc);
    fill_border_solid(dl, sw, c.border, border);
    if (state.hex == normalize_accent(swatches[size_t(i)])) draw_outline_filled(dl, sw, c.ink, 1.0f * s, 2.0f * s);
    if (focused) draw_outline_filled(dl, sw, c.accent, 1.0f * s, 2.0f * s);
    if (pressed) {
      const std::string norm = normalize_accent(swatches[size_t(i)]);
      if (norm != state.hex) {
        state.hex = norm;
        state.hex_input = norm;
        hex_to_hsv(norm, state.h, state.s, state.v);
        swatch_changed = true;
      }
    }
  }
  if (swatch_changed) changed = true;

  char buf[64] = {};
  const size_t hcopy = std::min<size_t>(state.hex_input.size(), sizeof(buf) - 1);
  std::copy_n(state.hex_input.data(), hcopy, buf);
  buf[hcopy] = '\0';
  ImGui::PushID(id);
  ImGui::PushFont(fonts.mono, sz_label);
  const float fh = ImGui::GetFontSize();
  const float pad_y = std::max(0.0f, (hex_h - fh) * 0.5f - border);
  ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(6.0f * s, pad_y));
  ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
  ImGui::PushStyleColor(ImGuiCol_FrameBg, to_vec4(c.panel));
  ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, to_vec4(c.surface_elevated));
  ImGui::PushStyleColor(ImGuiCol_FrameBgActive, to_vec4(c.surface_elevated));
  ImGui::PushStyleColor(ImGuiCol_Text, to_vec4(c.ink));
  ImGui::PushStyleColor(ImGuiCol_TextSelectedBg, to_vec4(c.accent));
  ImGui::SetCursorScreenPos(ImVec2(hex_rect.x0, hex_rect.y0));
  ImGui::SetNextItemWidth(hex_rect.w());
  const bool hex_return =
      ImGui::InputText("##hex_input", buf, sizeof buf, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
  const bool hex_deactivated = ImGui::IsItemDeactivated();
  const bool hex_active = ImGui::IsItemActive();
  state.hex_input = buf;
  ImGui::PopStyleColor(5);
  ImGui::PopStyleVar(2);
  ImGui::PopFont();
  ImGui::PopID();
  if (hex_return || hex_deactivated) {
    const std::string norm = normalize_accent(state.hex_input);
    state.hex = norm;
    state.hex_input = norm;
    hex_to_hsv(norm, state.h, state.s, state.v);
    changed = true;
  }
  fill_border_solid(dl, hex_rect, hex_active ? c.accent : c.border, border);
  fill_border_solid(dl, outer, c.border, border);
  (void)changed;
  return outer;
}

}
