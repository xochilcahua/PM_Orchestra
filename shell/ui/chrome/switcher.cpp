// SPDX-License-Identifier: GPL-3.0-or-later
#include <chrome/switcher.h>

#include <tad/tokens.h>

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

Color fade(Color fg, Color bg, float alpha) {
  auto ch = [alpha](uint8_t f, uint8_t b) {
    return uint8_t(std::clamp(int(std::lround(float(f) * alpha + float(b) * (1.0f - alpha))), 0, 255));
  };
  return {ch(fg.r, bg.r), ch(fg.g, bg.g), ch(fg.b, bg.b), 255};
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

float pad_x(const Theme& theme) { return 12.0f * theme.scale(); }

float seg_width(const Theme& theme, const FontSet& fonts, const char* label, bool has_border) {
  const float s = theme.scale();
  return text_w(fonts.mono_bold, theme.font_size(FontSize::Label), upper(label)) + 2.0f * pad_x(theme) +
         (has_border ? kTokens.stroke.border * s : 0.0f);
}

bool inside(const Rect& r, const ImVec2& p) { return p.x >= r.x0 && p.x < r.x1 && p.y >= r.y0 && p.y < r.y1; }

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
  fill_rect(dl, rect.x0 + float(kTokens.shadow.element_flat.dx) * s, rect.y0 + float(kTokens.shadow.element_flat.dy) * s,
            rect.x1 + float(kTokens.shadow.element_flat.dx) * s, rect.y1 + float(kTokens.shadow.element_flat.dy) * s,
            c.shadow_offset);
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
    if (i == int(Bay::Preset)) result.preset_rect = segs[i];
    const bool enabled = i != int(Bay::Preset) || state.preset_enabled;
    if (!enabled) {
      if (ImGui::IsMouseClicked(0) && inside(segs[i], io.MousePos)) result.blocked = true;
      continue;
    }
    ImGui::PushID(id == nullptr ? "switcher" : id);
    ImGui::PushID(i);
    ImGui::SetCursorScreenPos(ImVec2(segs[i].x0, segs[i].y0));
    pressed[i] = ImGui::InvisibleButton("##segment", ImVec2(segs[i].w(), segs[i].h()), ImGuiButtonFlags_EnableNav);
    hovered[i] = ImGui::IsItemHovered();
    focused[i] = ImGui::IsItemFocused();
    ImGui::PopID();
    ImGui::PopID();
  }
  for (int i = 0; i < kBayCount; ++i) {
    const bool enabled = i != int(Bay::Preset) || state.preset_enabled;
    const bool active = state.active == i;
    Color bg = active ? c.button_primary_bg : (hovered[i] ? c.surface_elevated : c.button_secondary_bg);
    Color fg = active ? c.button_primary_text : c.button_secondary_text;
    Color bd = c.border;
    if (!enabled) {
      bg = fade(c.button_secondary_bg, c.panel, 0.42f);
      fg = fade(c.button_secondary_text, c.panel, 0.42f);
      bd = fade(c.border, c.panel, 0.42f);
    }
    fill_rect(dl, segs[i].x0, segs[i].y0, segs[i].x1, segs[i].y1, bg);
    if (i < kBayCount - 1) fill_rect(dl, segs[i].x1 - border, segs[i].y0, segs[i].x1, segs[i].y1, bd);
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
