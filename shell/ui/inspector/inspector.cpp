// SPDX-License-Identifier: GPL-3.0-or-later
#include <inspector/inspector.h>

#include <patchbay/history.h>

#include <tad/popups.h>
#include <tad/tokens.h>

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace pmo::ui {

namespace {

constexpr float kRowPadY = 5.0f;
constexpr float kKeyWidth = 88.0f;
constexpr float kColGap = 8.0f;
constexpr float kScrollPad = 12.0f;
constexpr float kBadge = 5.0f;
constexpr float kBadgeGap = 4.0f;

float line_h(float size) { return size * 1.35f; }

float compact_height(const Theme& theme) {
  const float s = theme.scale();
  return line_h(theme.font_size(FontSize::Micro)) + 8.0f * s + 2.0f * kTokens.stroke.border * s;
}

std::vector<std::string> wrap_lines(ImFont* font, float size, std::string_view text, float max_w) {
  std::vector<std::string> lines;
  std::string line;
  size_t i = 0;
  while (i < text.size()) {
    if (text[i] == '\n') {
      lines.push_back(line);
      line.clear();
      ++i;
      continue;
    }
    size_t j = i;
    while (j < text.size() && text[j] != ' ' && text[j] != '\n') ++j;
    const std::string word(text.substr(i, j - i));
    const std::string candidate = line.empty() ? word : line + " " + word;
    if (!line.empty() && inspector_text_w(font, size, candidate) > max_w) {
      lines.push_back(line);
      line = word;
    } else {
      line = candidate;
    }
    i = j;
    while (i < text.size() && text[i] == ' ') ++i;
  }
  if (!line.empty() || lines.empty()) lines.push_back(line);
  return lines;
}

}

float inspector_line_h(float size) { return line_h(size); }

float inspector_text_w(ImFont* font, float size, std::string_view text) {
  if (font == nullptr || text.empty()) return 0.0f;
  return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.data(), text.data() + text.size()).x;
}

std::string inspector_upper(std::string_view text) {
  std::string out(text);
  for (char& c : out)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  return out;
}

std::string inspector_ellipsize(ImFont* font, float size, std::string_view text, float max_w) {
  if (max_w <= 0.0f || text.empty()) return "";
  if (inspector_text_w(font, size, text) <= max_w) return std::string(text);
  const std::string dots = "...";
  const float dots_w = inspector_text_w(font, size, dots);
  if (max_w <= dots_w) return "";
  std::string out(text);
  while (!out.empty() && inspector_text_w(font, size, out + dots) > max_w) out.pop_back();
  return out + dots;
}

Color inspector_blend(Color fg, Color bg, float alpha) {
  const int a = int(std::lround(double(alpha) * double(fg.a)));
  auto ch = [a](uint8_t f, uint8_t b) { return uint8_t((int(f) * a + int(b) * (255 - a) + 127) / 255); };
  return {ch(fg.r, bg.r), ch(fg.g, bg.g), ch(fg.b, bg.b), 255};
}

void inspector_fill_rect(ImDrawList* dl, float x0, float y0, float x1, float y1, Color c) {
  if (x1 > x0 && y1 > y0) dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), to_u32(c));
}

void inspector_outline(ImDrawList* dl, const gui::Rect& r, Color c, float t) {
  inspector_fill_rect(dl, r.x0, r.y0, r.x1, r.y0 + t, c);
  inspector_fill_rect(dl, r.x0, r.y1 - t, r.x1, r.y1, c);
  inspector_fill_rect(dl, r.x0, r.y0 + t, r.x0 + t, r.y1 - t, c);
  inspector_fill_rect(dl, r.x1 - t, r.y0 + t, r.x1, r.y1 - t, c);
}

void inspector_focus_ring(ImDrawList* dl, const gui::Rect& r, const Theme& theme) {
  const float s = theme.scale();
  const float off = 1.0f * s;
  const float t = 2.0f * s;
  const Color c = theme.colors().color.accent;
  inspector_fill_rect(dl, r.x0 - off - t, r.y0 - off - t, r.x1 + off + t, r.y0 - off, c);
  inspector_fill_rect(dl, r.x0 - off - t, r.y1 + off, r.x1 + off + t, r.y1 + off + t, c);
  inspector_fill_rect(dl, r.x0 - off - t, r.y0 - off, r.x0 - off, r.y1 + off, c);
  inspector_fill_rect(dl, r.x1 + off, r.y0 - off, r.x1 + off + t, r.y1 + off, c);
}

float inspector_heading_height(const Theme& theme) {
  const float s = theme.scale();
  return line_h(theme.font_size(FontSize::Label)) + 4.0f * s + kTokens.stroke.border * s;
}

void inspector_draw_heading(const char* id, const gui::Rect& rect, std::string_view left, std::string_view right,
                            const Theme& theme, const FontSet& fonts) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ColorTokens& c = theme.colors().color;
  const float s = theme.scale();
  const float border = kTokens.stroke.border * s;
  const float sz = theme.font_size(FontSize::Label);
  const std::string left_text = inspector_upper(left);
  const std::string right_text = inspector_upper(right);
  const float right_w = inspector_text_w(fonts.ui_bold, sz, right_text);
  const float gap = 8.0f * s;
  const float max_left = rect.w() - (right_text.empty() ? 0.0f : right_w + gap);
  const std::string shown_left = inspector_ellipsize(fonts.ui_bold, sz, left_text, max_left);
  const ImVec2 left_size = fonts.ui_bold->CalcTextSizeA(sz, FLT_MAX, 0.0f, shown_left.c_str());
  const ImVec2 right_size =
      right_text.empty() ? ImVec2(0.0f, 0.0f) : fonts.ui_bold->CalcTextSizeA(sz, FLT_MAX, 0.0f, right_text.c_str());
  const float line = line_h(sz);
  const float ty = rect.y0 + (line - left_size.y) * 0.5f;
  if (!shown_left.empty())
    dl->AddText(fonts.ui_bold, sz, ImVec2(rect.x0, ty), to_u32(c.ink), shown_left.c_str());
  if (!right_text.empty())
    dl->AddText(fonts.ui_bold, sz, ImVec2(rect.x1 - right_size.x, rect.y0 + (line - right_size.y) * 0.5f),
                to_u32(c.ink_muted), right_text.c_str());
  inspector_fill_rect(dl, rect.x0, rect.y1 - border, rect.x1, rect.y1, c.border);
  pmo::gui::name_rect(id, rect);
}

float inspector_note_height(const Theme& theme, const FontSet& fonts, std::string_view text, float width) {
  const float s = theme.scale();
  const float border = kTokens.stroke.border * s;
  const float sz = theme.font_size(FontSize::Micro);
  const float max_w = width - 16.0f * s - 2.0f * border;
  const auto lines = wrap_lines(fonts.mono, sz, text, max_w);
  return float(lines.size()) * (sz * 1.4f) + 12.0f * s + 2.0f * border;
}

void inspector_draw_note(const char* id, const gui::Rect& rect, std::string_view text, const Theme& theme,
                         const FontSet& fonts) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ColorTokens& c = theme.colors().color;
  const float s = theme.scale();
  const float border = kTokens.stroke.border * s;
  const float sz = theme.font_size(FontSize::Micro);
  inspector_fill_rect(dl, rect.x0, rect.y0, rect.x1, rect.y1, c.bg);
  inspector_outline(dl, rect, c.border_subtle, border);
  const float max_w = rect.w() - 16.0f * s - 2.0f * border;
  const auto lines = wrap_lines(fonts.mono, sz, text, max_w);
  const float lh = sz * 1.4f;
  float y = rect.y0 + 6.0f * s + border;
  for (const std::string& line : lines) {
    dl->AddText(fonts.mono, sz, ImVec2(rect.x0 + 8.0f * s + border, y), to_u32(c.ink_muted), line.c_str());
    y += lh;
  }
  pmo::gui::name_rect(id, rect);
}

bool inspector_visible(const gui::Rect& rect, const gui::Rect& clip) {
  return rect.y1 > clip.y0 && rect.y0 < clip.y1 && rect.x1 > clip.x0 && rect.x0 < clip.x1;
}

float inspector_row_height(const Theme& theme, float control_height) {
  const float s = theme.scale();
  const float key_h = line_h(theme.font_size(FontSize::Micro));
  return std::max(key_h, control_height) + 10.0f * s + kTokens.stroke.border * s;
}

void inspector_draw_row(const gui::Rect& row, const InspectorRowSpec& spec, const Theme& theme, const FontSet& fonts,
                        ImDrawList* dl) {
  const ColorTokens& c = theme.colors().color;
  const float s = theme.scale();
  const float border = kTokens.stroke.border * s;
  const float micro = theme.font_size(FontSize::Micro);
  const float label = theme.font_size(FontSize::Label);
  const float pad_y = kRowPadY * s;
  const float key_w = kKeyWidth * s;
  const float col_gap = kColGap * s;
  const gui::Rect content{row.x0, row.y0 + pad_y, row.x1, row.y1 - border - pad_y};
  const gui::Rect key{row.x0, content.y0, row.x0 + key_w, content.y1};
  const float control_h = spec.control_height;
  const float vy0 = content.y0 + (content.h() - control_h) * 0.5f;
  const gui::Rect value{key.x1 + col_gap, vy0, row.x1, vy0 + control_h};
  pmo::gui::name_rect(spec.base.c_str(), row);
  pmo::gui::name_rect((spec.base + "/key").c_str(), key);
  pmo::gui::name_rect((spec.base + "/value").c_str(), value);

  const ImVec2 mouse = ImGui::GetIO().MousePos;
  if (spec.selectable && ImGui::IsWindowHovered() && row.contains(mouse.x, mouse.y))
    inspector_fill_rect(dl, row.x0, row.y0, row.x1, row.y1, c.surface_elevated);

  const Color key_color = spec.disabled ? inspector_blend(spec.selected ? c.accent : c.ink_muted, c.panel, 0.42f)
                                        : (spec.selected ? c.accent : c.ink_muted);
  const Color value_color = spec.disabled ? inspector_blend(c.ink, c.panel, 0.42f) : c.ink;
  const Color badge_accent = spec.disabled ? inspector_blend(c.accent, c.panel, 0.42f) : c.accent;
  const Color badge_ink = spec.disabled ? inspector_blend(c.ink, c.panel, 0.42f) : c.ink;

  const std::string label_text = inspector_upper(spec.key);
  const float badge = kBadge * s;
  const float badge_gap = kBadgeGap * s;
  const float badges_w = (spec.modulated ? badge + badge_gap : 0.0f) + (spec.exposed ? badge + badge_gap : 0.0f);
  ImFont* key_font = spec.selected ? fonts.mono_bold : fonts.mono;
  const std::string shown_key = inspector_ellipsize(key_font, micro, label_text, key.w() - badges_w);
  const float text_w = inspector_text_w(key_font, micro, shown_key);
  const ImVec2 text_size = fonts.mono->CalcTextSizeA(micro, FLT_MAX, 0.0f, "Ag");
  float x = key.x1 - badges_w - text_w;
  if (x < key.x0) x = key.x0;
  const float by = key.cy() - badge * 0.5f;
  dl->PushClipRect(ImVec2(key.x0, key.y0), ImVec2(key.x1, key.y1), true);
  if (spec.modulated) {
    const gui::Rect br{x, by, x + badge, by + badge};
    const ImVec2 center{br.cx(), br.cy()};
    const float rad = badge * 0.70710678f;
    const ImVec2 pts[4] = {{center.x, center.y - rad}, {center.x + rad, center.y}, {center.x, center.y + rad},
                           {center.x - rad, center.y}};
    dl->AddConvexPolyFilled(pts, 4, to_u32(badge_accent));
    pmo::gui::name_rect((spec.base + "/badge/modulated").c_str(), br);
    x += badge + badge_gap;
  }
  if (spec.exposed) {
    const gui::Rect br{x, by, x + badge, by + badge};
    inspector_fill_rect(dl, br.x0, br.y0, br.x1, br.y1, c.panel);
    dl->AddRect(ImVec2(br.x0 + 0.5f * s, br.y0 + 0.5f * s), ImVec2(br.x1 - 0.5f * s, br.y1 - 0.5f * s),
                to_u32(badge_ink), 0.0f, 0, 1.0f * s);
    pmo::gui::name_rect((spec.base + "/badge/exposed").c_str(), br);
    x += badge + badge_gap;
  }
  if (!shown_key.empty()) {
    const float ty = key.y0 + (key.h() - text_size.y) * 0.5f;
    dl->AddText(key_font, micro, ImVec2(x, ty), to_u32(key_color), shown_key.c_str());
  }
  dl->PopClipRect();

  if (spec.selectable && spec.on_select) {
    ImGui::PushID((spec.base + "/key").c_str());
    ImGui::SetCursorScreenPos(ImVec2(key.x0, key.y0));
    const bool pressed = ImGui::InvisibleButton("##key", ImVec2(key.w(), key.h()), ImGuiButtonFlags_EnableNav);
    const bool focused = ImGui::IsItemFocused();
    ImGui::PopID();
    if (focused) inspector_focus_ring(dl, key, theme);
    if (pressed) spec.on_select();
  }

  if (spec.draw_value) {
    spec.draw_value(value);
  } else if (!spec.value_text.empty()) {
    const std::string shown = inspector_ellipsize(fonts.mono_bold, label, spec.value_text, value.w());
    const ImVec2 ts = fonts.mono_bold->CalcTextSizeA(label, FLT_MAX, 0.0f, shown.c_str());
    const float ty = value.y0 + (value.h() - ts.y) * 0.5f;
    dl->PushClipRect(ImVec2(value.x0, value.y0), ImVec2(value.x1, value.y1), true);
    dl->AddText(fonts.mono_bold, label, ImVec2(value.x0, ty), to_u32(value_color), shown.c_str());
    dl->PopClipRect();
  }
  inspector_fill_rect(dl, row.x0, row.y1 - border, row.x1, row.y1, c.border_subtle);
}

InspectorPanel::InspectorPanel(PatchEditor& editor) : ed_(editor) {}

void InspectorPanel::clear_messages() {
  last_error_.clear();
  last_toast_.clear();
}

float InspectorPanel::tabs_height(const Theme& theme) {
  const float s = theme.scale();
  return 12.0f * s + compact_height(theme) + 12.0f * s + kTokens.stroke.hairline * s;
}

void InspectorPanel::draw_tabs(const gui::Rect& rect, const Theme& theme, const FontSet& fonts) {
  const float s = theme.scale();
  const gui::Rect switcher{rect.x0 + 12.0f * s, rect.y0 + 12.0f * s, rect.x1 - 12.0f * s,
                           rect.y0 + 12.0f * s + compact_height(theme)};
  const std::vector<std::string> options = {"PARAMETERS", "PATCH", "SETTINGS"};
  int active = int(state_.tab);
  if (draw_switcher("inspector/tabs_switcher", switcher, options, &active, theme, fonts, true, false)) {
    state_.tab = InspectorTab(active);
    scroll_y_ = 0.0f;
    last_content_height_ = 0.0f;
  }
}

void InspectorPanel::draw_content(const gui::Rect& rect, const Theme& theme, const FontSet& fonts) {
  const float s = theme.scale();
  const gui::Rect inner{rect.x0 + kScrollPad * s, rect.y0 + kScrollPad * s, rect.x1 - kScrollPad * s,
                        rect.y1 - kScrollPad * s};
  const ColorTokens& c = theme.colors().color;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float max_scroll = std::max(0.0f, last_content_height_ - inner.h());
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  if (rect.contains(mouse.x, mouse.y) && ImGui::GetIO().MouseWheel != 0.0f && max_scroll > 0.0f)
    scroll_y_ -= ImGui::GetIO().MouseWheel * 40.0f * s;
  scroll_y_ = std::clamp(scroll_y_, 0.0f, max_scroll);
  const gui::Rect body{inner.x0, inner.y0 - scroll_y_, inner.x1, inner.y1 - scroll_y_};

  const gui::Rect viewport{0.0f, 0.0f, ImGui::GetIO().DisplaySize.x, ImGui::GetIO().DisplaySize.y};
  InspectorHooks active = hooks_;
  active.error = [this](std::string_view message) { report_error(message); };
  if (history_ != nullptr) active.before_edit = [this](std::string_view label) { history_->record(label); };
  active.toast = [this](std::string_view message) { report_toast(message); };
  active.open_editor = [this](uint32_t module) { open_editor(module); };
  dl->PushClipRect(ImVec2(rect.x0, rect.y0), ImVec2(rect.x1, rect.y1), true);
  float height = 0.0f;
  if (state_.tab == InspectorTab::Patch) {
    if (active.draw_patch_tab) height = active.draw_patch_tab(body);
  } else if (state_.tab == InspectorTab::Settings) {
    if (active.draw_settings_tab) height = active.draw_settings_tab(body);
  } else if (state_.bay == InspectorBay::Patch) {
    height = draw_params_tab("inspector", inner.x0, body.y0, inner.w(), rect, ed_, state_, params_, active, theme,
                             fonts, viewport);
  } else {
    height = draw_control_tab("inspector", inner.x0, body.y0, inner.w(), rect, ed_, state_, control_, active, theme,
                              fonts, viewport);
  }
  dl->PopClipRect();
  last_content_height_ = height;
  const float new_max = std::max(0.0f, height - inner.h());
  scroll_y_ = std::clamp(scroll_y_, 0.0f, new_max);

  if (height > inner.h()) {
    const float bar_w = 8.0f * s;
    const gui::Rect track{rect.x1 - bar_w, rect.y0, rect.x1, rect.y1};
    pmo::gui::name_rect("inspector/scrollbar", track);
    inspector_fill_rect(dl, track.x0, track.y0, track.x1, track.y1, c.bg);
    const float thumb_h = std::max(20.0f * s, inner.h() * inner.h() / height);
    const float thumb_y = rect.y0 + (rect.h() - thumb_h) * (new_max > 0.0f ? scroll_y_ / new_max : 0.0f);
    const gui::Rect thumb{track.x0, thumb_y, track.x1, thumb_y + thumb_h};
    pmo::gui::name_rect("inspector/scrollbar/thumb", thumb);
    inspector_fill_rect(dl, thumb.x0, thumb.y0, thumb.x1, thumb.y1, c.border_subtle);
    inspector_outline(dl, thumb, c.border, kTokens.stroke.border * s);
  }
}

chrome::InspectorContent InspectorPanel::content(const Theme& theme, const FontSet& fonts) {
  chrome::InspectorContent out;
  out.tabs_height = tabs_height(theme);
  out.draw_tabs = [this, theme, fonts](const gui::Rect& rect) { draw_tabs(rect, theme, fonts); };
  out.draw_content = [this, theme, fonts](const gui::Rect& rect) { draw_content(rect, theme, fonts); };
  return out;
}

void InspectorPanel::report_error(std::string_view message) {
  last_error_ = std::string(message);
  if (hooks_.error) hooks_.error(message);
}

void InspectorPanel::report_toast(std::string_view message) {
  last_toast_ = std::string(message);
  if (hooks_.toast) hooks_.toast(message);
}

void InspectorPanel::open_editor(uint32_t module) {
  if (hooks_.open_editor) hooks_.open_editor(module);
}

}
