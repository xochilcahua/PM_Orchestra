// SPDX-License-Identifier: GPL-3.0-or-later
#include <tad/popups.h>

#include <tad/icons.h>
#include <tad/tokens.h>

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace pmo::ui {

namespace {

void enable_nav() {
  ImGuiIO& io = ImGui::GetIO();
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
}

float line_h(float size) { return size * 1.35f; }

float text_width(ImFont* font, float size, std::string_view text) {
  if (text.empty()) return 0.0f;
  return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.data(), text.data() + text.size()).x;
}

ImVec2 text_size(ImFont* font, float size, std::string_view text) {
  if (text.empty()) return ImVec2(0.0f, size);
  return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.data(), text.data() + text.size());
}

std::string upper(std::string_view s) {
  std::string out(s);
  for (char& c : out)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  return out;
}

std::string trim(std::string_view s) {
  size_t a = 0, b = s.size();
  while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
  while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
  return std::string(s.substr(a, b - a));
}

Color fade(Color fg, Color bg, float alpha) {
  auto ch = [alpha](uint8_t f, uint8_t b) {
    return uint8_t(std::clamp(int(std::lround(float(f) * alpha + float(b) * (1.0f - alpha))), 0, 255));
  };
  return {ch(fg.r, bg.r), ch(fg.g, bg.g), ch(fg.b, bg.b), 255};
}

float clampf(float v, float lo, float hi) {
  if (hi < lo) return lo;
  return std::max(lo, std::min(hi, v));
}

bool point_in(const Rect& r, const ImVec2& p) { return p.x >= r.x0 && p.x < r.x1 && p.y >= r.y0 && p.y < r.y1; }

void fill_rect(ImDrawList* dl, float x0, float y0, float x1, float y1, Color c) {
  if (x1 > x0 && y1 > y0) dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), to_u32(c));
}

void outline_rect_solid(ImDrawList* dl, const Rect& r, Color c, float thickness) {
  fill_rect(dl, r.x0, r.y0, r.x1, r.y0 + thickness, c);
  fill_rect(dl, r.x0, r.y1 - thickness, r.x1, r.y1, c);
  fill_rect(dl, r.x0, r.y0 + thickness, r.x0 + thickness, r.y1 - thickness, c);
  fill_rect(dl, r.x1 - thickness, r.y0 + thickness, r.x1, r.y1 - thickness, c);
}

void fill_border(ImDrawList* dl, const Rect& r, Color c, float t) { outline_rect_solid(dl, r, c, t); }

void draw_shadow(ImDrawList* dl, const Rect& r, const Theme& theme, bool popover) {
  const Tokens& t = kTokens;
  const float s = theme.scale();
  const float dx = float(popover ? t.shadow.popover_flat.dx : t.shadow.element_flat.dx) * s;
  const float dy = float(popover ? t.shadow.popover_flat.dy : t.shadow.element_flat.dy) * s;
  fill_rect(dl, r.x0 + dx, r.y0 + dy, r.x1 + dx, r.y1 + dy, theme.colors().color.shadow_offset);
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

void draw_icon(ImDrawList* dl, IconCategory category, const char* name, float x, float y, float size, Color c) {
  if (name == nullptr || name[0] == '\0') return;
  const float density = ImGui::GetIO().DisplayFramebufferScale.x >= 1.5f ? 2.0f : 1.0f;
  IconAtlas::instance().draw(dl, category, name, ImVec2(x, y), size, to_u32(c), density);
}

void draw_caret_down(ImDrawList* dl, float cx, float cy, float size, Color c) {
  dl->AddTriangleFilled(ImVec2(cx - size, cy - size * 0.5f), ImVec2(cx + size, cy - size * 0.5f),
                        ImVec2(cx, cy + size * 0.65f), to_u32(c));
}

void clamp_box(float& x, float& y, float w, float h, const Rect& viewport, float margin) {
  const float lo_x = viewport.x0 + margin;
  const float hi_x = viewport.x1 - margin - w;
  const float lo_y = viewport.y0 + margin;
  const float hi_y = viewport.y1 - margin - h;
  x = hi_x >= lo_x ? clampf(x, lo_x, hi_x) : viewport.x0;
  y = hi_y >= lo_y ? clampf(y, lo_y, hi_y) : viewport.y0;
}

bool parse_int_strict(std::string_view sv, int& out) {
  const std::string s = trim(sv);
  if (s.empty()) return false;
  errno = 0;
  char* end = nullptr;
  const long v = std::strtol(s.c_str(), &end, 10);
  if (end != s.c_str() + s.size() || errno == ERANGE || v < INT_MIN || v > INT_MAX) return false;
  out = int(v);
  return true;
}

struct TooltipLayout {
  std::vector<std::string> lines;
  float width = 0.0f;
  float height = 0.0f;
};

TooltipLayout layout_tooltip(std::string_view text, const Theme& theme, const FontSet& fonts) {
  const Tokens& t = kTokens;
  const float s = theme.scale();
  const float sz = theme.font_size(FontSize::Micro);
  const float pad_x = 8.0f * s;
  const float pad_y = 5.0f * s;
  const float border = t.stroke.border * s;
  const float max_content = 280.0f * s - 2.0f * pad_x - 2.0f * border;
  ImFont* mono = fonts.mono != nullptr ? fonts.mono : ImGui::GetFont();
  auto width_of = [&](const std::string& str) {
    return mono != nullptr ? text_width(mono, sz, str) : float(str.size()) * sz * 0.6f;
  };
  TooltipLayout out;
  size_t pos = 0;
  while (pos <= text.size()) {
    size_t nl = text.find('\n', pos);
    const std::string_view paragraph = text.substr(pos, nl == std::string_view::npos ? text.size() - pos : nl - pos);
    std::string line;
    size_t i = 0;
    while (i < paragraph.size()) {
      while (i < paragraph.size() && paragraph[i] == ' ') ++i;
      if (i >= paragraph.size()) break;
      size_t j = i;
      while (j < paragraph.size() && paragraph[j] != ' ') ++j;
      const std::string word(paragraph.substr(i, j - i));
      const std::string candidate = line.empty() ? word : line + " " + word;
      if (!line.empty() && width_of(candidate) > max_content) {
        out.lines.push_back(line);
        line = word;
      } else {
        line = candidate;
      }
      i = j;
    }
    if (!line.empty() || out.lines.empty()) out.lines.push_back(line);
    if (nl == std::string_view::npos) break;
    pos = nl + 1;
  }
  float max_w = 0.0f;
  for (const auto& line : out.lines) max_w = std::max(max_w, width_of(line));
  out.width = max_w + 2.0f * pad_x + 2.0f * border;
  out.height = float(out.lines.size()) * line_h(sz) + 2.0f * pad_y + 2.0f * border;
  return out;
}

void ensure_scroll_visible(DropdownState& state, int active, int visible_rows, int n) {
  const int max_scroll = std::max(0, n - visible_rows);
  if (active < state.scroll_first) state.scroll_first = active;
  if (active >= state.scroll_first + visible_rows) state.scroll_first = active - visible_rows + 1;
  state.scroll_first = std::max(0, std::min(max_scroll, state.scroll_first));
}

int next_menu_index(const std::vector<MenuItem>& items, int from, int dir) {
  const int n = int(items.size());
  if (n == 0) return -1;
  int i = from;
  for (int step = 0; step < n; ++step) {
    i = (i + dir + n) % n;
    if (!items[size_t(i)].separator) return i;
  }
  return -1;
}

int first_menu_index(const std::vector<MenuItem>& items) {
  for (size_t i = 0; i < items.size(); ++i)
    if (!items[i].separator) return int(i);
  return -1;
}

}

bool draw_button(const char* id, const Rect& rect, const char* label, ButtonVariant variant, const Theme& theme,
                 const FontSet& fonts, IconCategory icon_category, const char* icon, bool compact) {
  enable_nav();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ColorTokens& c = theme.colors().color;
  const float s = theme.scale();
  const float border = kTokens.stroke.border * s;
  const float sz = theme.font_size(compact ? FontSize::Micro : FontSize::Label);
  const std::string text = upper(label == nullptr ? "" : label);
  pmo::gui::name_rect(id, rect);
  bool pressed = false;
  bool hovered = false;
  bool active = false;
  bool focused = false;
  if (variant != ButtonVariant::Disabled) {
    ImGui::PushID(id);
    ImGui::SetCursorScreenPos(ImVec2(rect.x0, rect.y0));
    pressed = ImGui::InvisibleButton("##button", ImVec2(rect.w(), rect.h()), ImGuiButtonFlags_EnableNav);
    hovered = ImGui::IsItemHovered();
    active = ImGui::IsItemActive();
    focused = ImGui::IsItemFocused();
    ImGui::PopID();
  }
  const float dx = float(kTokens.shadow.element_flat.dx) * s;
  const float dy = float(kTokens.shadow.element_flat.dy) * s;
  if (active) {
    fill_rect(dl, rect.x0 + s, rect.y0 + s, rect.x1 + s, rect.y1 + s, c.shadow_offset);
  } else {
    fill_rect(dl, rect.x0 + dx, rect.y0 + dy, rect.x1 + dx, rect.y1 + dy, c.shadow_offset);
  }
  const Rect draw_rect = active ? Rect{rect.x0 + s, rect.y0 + s, rect.x1 + s, rect.y1 + s} : rect;
  Color bg = c.button_primary_bg;
  Color fg = c.button_primary_text;
  Color bd = c.border;
  if (variant == ButtonVariant::Primary) {
    bg = c.button_primary_bg;
    fg = c.button_primary_text;
  } else if (variant == ButtonVariant::Secondary) {
    bg = hovered ? c.surface_elevated : c.button_secondary_bg;
    fg = c.button_secondary_text;
  } else if (variant == ButtonVariant::Accent) {
    bg = hovered ? c.accent_hover : c.accent;
    fg = c.ink_inverted;
    bd = bg;
  } else {
    bg = c.button_disabled_bg;
    fg = c.button_disabled_text;
    bd = c.button_disabled_border;
  }
  fill_rect(dl, draw_rect.x0, draw_rect.y0, draw_rect.x1, draw_rect.y1, bg);
  fill_border(dl, draw_rect, bd, border);
  const float icon_sz = 12.0f * s;
  const float gap = 6.0f * s;
  const ImVec2 ts = text_size(fonts.mono_bold, sz, text);
  const float tw = ts.x;
  const bool has_icon = icon != nullptr && icon[0] != '\0';
  const float total = tw + (has_icon ? icon_sz + gap : 0.0f);
  float tx = draw_rect.x0 + (draw_rect.w() - total) * 0.5f;
  const float ty = draw_rect.y0 + (draw_rect.h() - ts.y) * 0.5f;
  if (has_icon) {
    draw_icon(dl, icon_category, icon, tx, draw_rect.y0 + (draw_rect.h() - icon_sz) * 0.5f, icon_sz, fg);
    tx += icon_sz + gap;
  }
  if (!text.empty()) dl->AddText(fonts.mono_bold, sz, ImVec2(tx, ty), to_u32(fg), text.c_str());
  if (focused) draw_focus_ring(dl, rect, theme);
  return pressed;
}

bool draw_checkbox(const char* id, const Rect& rect, const char* label, bool* checked, const Theme& theme,
                   const FontSet& fonts, bool disabled) {
  enable_nav();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ColorTokens& c = theme.colors().color;
  const float s = theme.scale();
  const float border = kTokens.stroke.border * s;
  const float box = 13.0f * s;
  const float gap = 7.0f * s;
  const Color bg = disabled ? fade(c.panel, c.bg, 0.42f) : c.panel;
  const Color fg = disabled ? fade(c.ink, c.bg, 0.42f) : c.ink;
  const Color bd = disabled ? fade(c.border, c.bg, 0.42f) : c.border;
  const Rect box_rect{rect.x0, rect.cy() - box * 0.5f, rect.x0 + box, rect.cy() + box * 0.5f};
  fill_rect(dl, box_rect.x0, box_rect.y0, box_rect.x1, box_rect.y1, bg);
  fill_border(dl, box_rect, bd, border);
  if (checked != nullptr && *checked) {
    const float inner = 7.0f * s;
    fill_rect(dl, box_rect.x0 + (box - inner) * 0.5f, box_rect.y0 + (box - inner) * 0.5f,
              box_rect.x0 + (box + inner) * 0.5f, box_rect.y0 + (box + inner) * 0.5f, fg);
  }
  const float sz = theme.font_size(FontSize::Micro);
  const std::string text = upper(label == nullptr ? "" : label);
  const ImVec2 ts = text_size(fonts.mono_bold, sz, text);
  const float tx = box_rect.x1 + gap;
  const float ty = rect.cy() - ts.y * 0.5f;
  if (!text.empty()) dl->AddText(fonts.mono_bold, sz, ImVec2(tx, ty), to_u32(fg), text.c_str());
  pmo::gui::name_rect(id, rect);
  pmo::gui::name_rect((std::string(id) + "/box").c_str(), box_rect);
  if (disabled) return false;
  bool pressed = false;
  bool focused = false;
  ImGui::PushID(id);
  ImGui::SetCursorScreenPos(ImVec2(rect.x0, rect.y0));
  pressed = ImGui::InvisibleButton("##checkbox", ImVec2(rect.w(), rect.h()), ImGuiButtonFlags_EnableNav);
  focused = ImGui::IsItemFocused();
  ImGui::PopID();
  if (focused) draw_focus_ring(dl, rect, theme);
  if (pressed && checked != nullptr) {
    *checked = !*checked;
    return true;
  }
  return false;
}

bool draw_switcher(const char* id, const Rect& rect, const std::vector<std::string>& options, int* active,
                   const Theme& theme, const FontSet& fonts, bool compact, bool disabled) {
  enable_nav();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ColorTokens& c = theme.colors().color;
  const float s = theme.scale();
  const float border = kTokens.stroke.border * s;
  const std::string base(id);
  const int n = int(options.size());
  const float sz = compact ? theme.font_size(FontSize::Micro) : theme.font_size(FontSize::Label);
  const float pad_x = (compact ? 8.0f : 12.0f) * s;
  const float a = disabled ? 0.42f : 1.0f;
  auto col = [&](Color x) { return disabled ? fade(x, c.bg, a) : x; };
  const Color bg_secondary = col(c.button_secondary_bg);
  const Color bg_primary = col(c.button_primary_bg);
  const Color bg_hover = col(c.surface_elevated);
  const Color fg_secondary = col(c.button_secondary_text);
  const Color fg_primary = col(c.button_primary_text);
  const Color bd = col(c.border);
  draw_shadow(dl, rect, theme, false);
  fill_rect(dl, rect.x0, rect.y0, rect.x1, rect.y1, bg_secondary);
  pmo::gui::name_rect(id, rect);
  bool changed = false;
  const float seg_w = n > 0 ? rect.w() / float(n) : rect.w();
  for (int i = 0; i < n; ++i) {
    const float x0 = rect.x0 + float(i) * seg_w;
    const Rect sr{x0, rect.y0, i == n - 1 ? rect.x1 : x0 + seg_w, rect.y1};
    pmo::gui::name_rect((base + "/seg/" + std::to_string(i)).c_str(), sr);
    bool hovered = false, pressed = false, focused = false;
    if (!disabled) {
      ImGui::PushID(id);
      ImGui::PushID(i);
      ImGui::SetCursorScreenPos(ImVec2(sr.x0, sr.y0));
      pressed = ImGui::InvisibleButton("##segment", ImVec2(sr.w(), sr.h()), ImGuiButtonFlags_EnableNav);
      hovered = ImGui::IsItemHovered();
      focused = ImGui::IsItemFocused();
      ImGui::PopID();
      ImGui::PopID();
    }
    const bool is_active = active != nullptr && *active == i;
    if (i > 0) fill_rect(dl, x0, rect.y0, x0 + border, rect.y1, bd);
    fill_rect(dl, sr.x0 + (i > 0 ? border : 0.0f), sr.y0, sr.x1, sr.y1,
              is_active ? bg_primary : (hovered && !disabled ? bg_hover : bg_secondary));
    const std::string text = upper(options[size_t(i)]);
    const ImVec2 ts = text_size(fonts.mono_bold, sz, text);
    const float max_text_x = sr.x1 - sr.x0 - 2.0f * pad_x;
    const float tx = sr.x0 + std::max(pad_x, (sr.w() - std::min(ts.x, max_text_x)) * 0.5f);
    const float ty = sr.y0 + (sr.h() - ts.y) * 0.5f;
    if (!text.empty()) {
      dl->PushClipRect(ImVec2(sr.x0 + pad_x * 0.5f, sr.y0), ImVec2(sr.x1 - pad_x * 0.5f, sr.y1), true);
      dl->AddText(fonts.mono_bold, sz, ImVec2(tx, ty), to_u32(is_active ? fg_primary : fg_secondary), text.c_str());
      dl->PopClipRect();
    }
    if (focused) draw_focus_ring(dl, sr, theme);
    if (pressed && active != nullptr && *active != i) {
      *active = i;
      changed = true;
    }
  }
  fill_border(dl, rect, bd, border);
  return changed;
}

bool draw_stepper(const char* id, const Rect& rect, int* value, int min, int max, StepperState& state,
                  const Theme& theme, const FontSet& fonts, const std::vector<std::string>* choices, bool disabled) {
  enable_nav();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ColorTokens& c = theme.colors().color;
  const float s = theme.scale();
  const float border = kTokens.stroke.border * s;
  const float btn_w = 24.0f * s;
  const Rect minus_rect{rect.x0, rect.y0, rect.x0 + btn_w, rect.y1};
  const Rect plus_rect{rect.x1 - btn_w, rect.y0, rect.x1, rect.y1};
  const Rect val_rect{minus_rect.x1, rect.y0, plus_rect.x0, rect.y1};
  const std::string base(id);
  pmo::gui::name_rect(id, rect);
  pmo::gui::name_rect((base + "/minus").c_str(), minus_rect);
  pmo::gui::name_rect((base + "/val").c_str(), val_rect);
  pmo::gui::name_rect((base + "/plus").c_str(), plus_rect);

  auto display_value = [&]() -> std::string {
    if (value == nullptr) return std::string();
    if (choices != nullptr) {
      if (*value >= 0 && *value < int(choices->size())) return (*choices)[size_t(*value)];
      return std::string();
    }
    return std::to_string(*value);
  };

  const float a = disabled ? 0.42f : 1.0f;
  auto col = [&](Color x) { return disabled ? fade(x, c.bg, a) : x; };
  const Color bg_panel = col(c.panel);
  const Color bg_button = col(c.button_secondary_bg);
  const Color fg = col(c.ink);
  const Color bd = col(c.border);

  bool minus_pressed = false, val_pressed = false, plus_pressed = false;
  bool minus_focused = false, val_focused = false, plus_focused = false;
  bool input_return = false, input_deactivated = false;
  const bool was_editing = state.editing;
  if (was_editing && disabled) {
    state.editing = false;
    state.buffer.clear();
    state.invalid = false;
    state.request_focus = false;
  }
  const bool editing_now = state.editing && !disabled;

  draw_shadow(dl, rect, theme, false);
  fill_rect(dl, rect.x0, rect.y0, rect.x1, rect.y1, bg_panel);
  fill_rect(dl, minus_rect.x0, minus_rect.y0, minus_rect.x1, minus_rect.y1, bg_button);
  fill_rect(dl, plus_rect.x0, plus_rect.y0, plus_rect.x1, plus_rect.y1, bg_button);
  fill_rect(dl, val_rect.x0, val_rect.y0, val_rect.x1, val_rect.y1, bg_panel);
  const float line_t = std::max(1.0f, 1.5f * s);
  const float arm = 4.0f * s;
  fill_rect(dl, minus_rect.cx() - arm, minus_rect.cy() - line_t * 0.5f, minus_rect.cx() + arm,
            minus_rect.cy() + line_t * 0.5f, fg);
  fill_rect(dl, plus_rect.cx() - arm, plus_rect.cy() - line_t * 0.5f, plus_rect.cx() + arm,
            plus_rect.cy() + line_t * 0.5f, fg);
  fill_rect(dl, plus_rect.cx() - line_t * 0.5f, plus_rect.cy() - arm, plus_rect.cx() + line_t * 0.5f,
            plus_rect.cy() + arm, fg);
  fill_border(dl, rect, bd, border);

  if (!editing_now) {
    const std::string disp = display_value();
    const float sz = theme.font_size(FontSize::Label);
    const ImVec2 ts = text_size(fonts.mono_bold, sz, disp);
    dl->PushClipRect(ImVec2(val_rect.x0 + 2.0f * s, val_rect.y0), ImVec2(val_rect.x1 - 2.0f * s, val_rect.y1), true);
    dl->AddText(fonts.mono_bold, sz,
                ImVec2(val_rect.x0 + std::max(2.0f * s, (val_rect.w() - ts.x) * 0.5f),
                       val_rect.y0 + (val_rect.h() - ts.y) * 0.5f),
                to_u32(fg), disp.c_str());
    dl->PopClipRect();
    if (state.invalid) fill_border(dl, val_rect, c.status_error, border);
  }

  if (!disabled) {
    ImGui::PushID(id);
    ImGui::SetCursorScreenPos(ImVec2(minus_rect.x0, minus_rect.y0));
    minus_pressed = ImGui::InvisibleButton("minus", ImVec2(minus_rect.w(), minus_rect.h()), ImGuiButtonFlags_EnableNav);
    minus_focused = ImGui::IsItemFocused();
    char buf[64] = {};
    if (editing_now) {
      const size_t n = std::min<size_t>(state.buffer.size(), sizeof(buf) - 1);
      std::copy_n(state.buffer.data(), n, buf);
      buf[n] = '\0';
      const float sz = theme.font_size(FontSize::Label);
      ImGui::PushFont(fonts.mono_bold, sz);
      const float font_h = ImGui::GetFontSize();
      const float pad_y = std::max(0.0f, (val_rect.h() - font_h) * 0.5f);
      const float tw = text_width(fonts.mono_bold, sz, state.buffer);
      const float pad_x = std::max(2.0f * s, (val_rect.w() - tw) * 0.5f - 1.0f * s);
      ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(pad_x, pad_y));
      ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
      ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 0.0f);
      ImGui::PushStyleColor(ImGuiCol_FrameBg, to_vec4(c.panel));
      ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, to_vec4(c.surface_elevated));
      ImGui::PushStyleColor(ImGuiCol_FrameBgActive, to_vec4(c.surface_elevated));
      ImGui::PushStyleColor(ImGuiCol_Border, to_vec4(state.invalid ? c.status_error : c.accent));
      ImGui::PushStyleColor(ImGuiCol_Text, to_vec4(state.invalid ? c.status_error : c.ink));
      ImGui::PushStyleColor(ImGuiCol_TextSelectedBg, to_vec4(c.accent));
      ImGui::SetCursorScreenPos(ImVec2(val_rect.x0, val_rect.y0));
      if (state.request_focus) {
        ImGui::SetKeyboardFocusHere();
        state.request_focus = false;
      }
      ImGui::SetNextItemWidth(val_rect.w());
      input_return = ImGui::InputText("##input", buf, sizeof buf,
                                      ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
      state.buffer = buf;
      val_focused = ImGui::IsItemFocused();
      input_deactivated = ImGui::IsItemDeactivated();
      ImGui::PopStyleColor(6);
      ImGui::PopStyleVar(3);
      ImGui::PopFont();
      fill_border(dl, val_rect, state.invalid ? c.status_error : c.accent, border);
      pmo::gui::name_rect((base + "/input").c_str(), val_rect);
    } else {
      ImGui::SetCursorScreenPos(ImVec2(val_rect.x0, val_rect.y0));
      val_pressed = ImGui::InvisibleButton("val", ImVec2(val_rect.w(), val_rect.h()), ImGuiButtonFlags_EnableNav);
      val_focused = ImGui::IsItemFocused();
    }
    ImGui::SetCursorScreenPos(ImVec2(plus_rect.x0, plus_rect.y0));
    plus_pressed = ImGui::InvisibleButton("plus", ImVec2(plus_rect.w(), plus_rect.h()), ImGuiButtonFlags_EnableNav);
    plus_focused = ImGui::IsItemFocused();
    ImGui::PopID();
    if (minus_focused) draw_focus_ring(dl, minus_rect, theme);
    if (val_focused && !editing_now) draw_focus_ring(dl, val_rect, theme);
    if (plus_focused) draw_focus_ring(dl, plus_rect, theme);
  }

  if (disabled || value == nullptr) return false;

  bool changed = false;
  if (editing_now) {
    if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
      state.editing = false;
      state.invalid = false;
      state.buffer.clear();
      state.request_focus = false;
      return false;
    }
    if (input_return || input_deactivated) {
      const std::string text = trim(state.buffer);
      bool valid = false;
      int next = *value;
      if (choices != nullptr) {
        for (size_t i = 0; i < choices->size(); ++i) {
          if ((*choices)[i] == text) {
            next = int(i);
            valid = true;
            break;
          }
        }
      } else {
        int parsed = 0;
        if (parse_int_strict(text, parsed) && parsed >= min && parsed <= max) {
          next = parsed;
          valid = true;
        }
      }
      state.editing = false;
      state.buffer.clear();
      state.request_focus = false;
      if (valid) {
        state.invalid = false;
        if (next != *value) {
          *value = next;
          changed = true;
        }
      } else {
        state.invalid = true;
      }
      return changed;
    }
  } else {
    if (val_pressed) {
      state.editing = true;
      state.invalid = false;
      state.buffer = display_value();
      state.request_focus = true;
    }
  }
  if (minus_pressed) {
    if (*value > min) {
      --(*value);
      state.invalid = false;
      changed = true;
    }
  }
  if (plus_pressed) {
    if (*value < max) {
      ++(*value);
      state.invalid = false;
      changed = true;
    }
  }
  return changed;
}

bool draw_dropdown(const char* id, const Rect& rect, const std::vector<std::string>& options, int* selected,
                   DropdownState& state, const Theme& theme, const FontSet& fonts, const Rect& viewport,
                   bool disabled, const std::vector<std::string>* icons, IconCategory icon_category) {
  enable_nav();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ColorTokens& c = theme.colors().color;
  const float s = theme.scale();
  const float border = kTokens.stroke.border * s;
  const float sz_micro = theme.font_size(FontSize::Micro);
  const float row_h = std::ceil(line_h(sz_micro)) + 10.0f * s;
  const float max_h = 220.0f * s;
  const int n = int(options.size());
  const std::string base(id);
  state.activated = false;
  pmo::gui::name_rect(id, rect);
  const float a = disabled ? 0.42f : 1.0f;
  auto col = [&](Color x) { return disabled ? fade(x, c.bg, a) : x; };
  const Color bg_panel = col(c.panel);
  const Color fg = col(c.ink);
  const Color bd = col(c.border);
  const Color fg_muted = col(c.ink_muted);

  bool pressed = false, hovered = false, focused = false;
  if (!disabled) {
    const bool was_open = state.open;
    ImGui::PushID(id);
    if (was_open) ImGui::PushID("open_trigger");
    if (!was_open && state.request_focus) {
      ImGui::SetKeyboardFocusHere();
      ImGui::SetNavCursorVisible(true);
      state.request_focus = false;
    }
    ImGui::SetCursorScreenPos(ImVec2(rect.x0, rect.y0));
    pressed = ImGui::InvisibleButton("trigger", ImVec2(rect.w(), rect.h()), ImGuiButtonFlags_EnableNav);
    hovered = ImGui::IsItemHovered();
    focused = ImGui::IsItemFocused();
    if (was_open) ImGui::PopID();
    ImGui::PopID();
  }

  draw_shadow(dl, rect, theme, false);
  fill_rect(dl, rect.x0, rect.y0, rect.x1, rect.y1, hovered && !disabled ? col(c.surface_elevated) : bg_panel);
  fill_border(dl, rect, bd, border);
  const float sz = sz_micro;
  const float icon_sz = 13.0f * s;
  const int sel_index = selected == nullptr ? -1 : std::clamp(*selected, 0, std::max(0, n - 1));
  const std::string sel_text =
      (sel_index >= 0 && sel_index < n && selected != nullptr) ? upper(options[size_t(sel_index)]) : std::string();
  float tx = rect.x0 + 8.0f * s;
  const ImVec2 ts = text_size(fonts.mono_bold, sz, sel_text);
  const float ty = rect.y0 + (rect.h() - ts.y) * 0.5f;
  if (icons != nullptr && sel_index >= 0 && sel_index < int(icons->size()) && !(*icons)[size_t(sel_index)].empty()) {
    draw_icon(dl, icon_category, (*icons)[size_t(sel_index)].c_str(), tx, rect.y0 + (rect.h() - icon_sz) * 0.5f, icon_sz,
              fg);
    tx += icon_sz + 6.0f * s;
  }
  const float caret_x = rect.x1 - 10.0f * s;
  dl->PushClipRect(ImVec2(tx, rect.y0), ImVec2(caret_x - 4.0f * s, rect.y1), true);
  if (!sel_text.empty()) dl->AddText(fonts.mono_bold, sz, ImVec2(tx, ty), to_u32(fg), sel_text.c_str());
  dl->PopClipRect();
  draw_caret_down(dl, caret_x, rect.cy(), 3.0f * s, fg_muted);
  if (focused) draw_focus_ring(dl, rect, theme);
  if (disabled) return false;

  bool changed = false;
  bool just_opened = false;
  if (pressed) {

    if (!state.open) {
      state.open = true;
      just_opened = true;
      state.active = n > 0 ? std::clamp(selected == nullptr ? 0 : *selected, 0, n - 1) : 0;
      state.scroll_first = 0;
    } else {
      state.open = false;
      state.request_focus = true;
    }
  }
  if (!state.open || n == 0) return false;

  float max_content = 0.0f;
  for (const auto& opt : options) max_content = std::max(max_content, text_width(fonts.mono_bold, sz_micro, upper(opt)));
  if (icons != nullptr) {
    for (const auto& ic : *icons)
      if (!ic.empty()) max_content = std::max(max_content, icon_sz + 7.0f * s + 0.0f);
  }
  const float pad = 8.0f * s;
  const float avail_h = max_h - 2.0f * border;
  const int visible_rows = std::max(1, int(std::floor(avail_h / row_h + 1e-4f)));
  const int shown_rows = std::min(n, visible_rows);
  const bool has_scrollbar = n > shown_rows;
  const float scroll_w = has_scrollbar ? float(kTokens.space.s) * s : 0.0f;
  const float popup_w = std::max(std::max(rect.w(), 110.0f * s), max_content + 16.0f * s + 2.0f * border +
                                                                                  ((icons != nullptr && !icons->empty()) ? icon_sz + 7.0f * s : 0.0f)) +
                         scroll_w;
  const float popup_h = float(shown_rows) * row_h + 2.0f * border;
  float px = rect.x0;
  float py = rect.y1 + 2.0f * s;
  if (py + popup_h > viewport.y1 - pad && rect.y0 - 2.0f * s - popup_h >= viewport.y0 + pad) {
    py = rect.y0 - 2.0f * s - popup_h;
  }
  clamp_box(px, py, popup_w, popup_h, viewport, pad);
  const Rect popup{px, py, px + popup_w, py + popup_h};
  pmo::gui::name_rect((base + "/popup").c_str(), popup);

  const int max_scroll = std::max(0, n - shown_rows);
  if (state.scroll_first < 0) state.scroll_first = 0;
  if (state.scroll_first > max_scroll) state.scroll_first = max_scroll;
  if (state.active < 0) state.active = 0;
  if (state.active >= n) state.active = n - 1;

  bool option_clicked = false;
  int clicked_index = -1;
  if (state.open) {
    const ImGuiID owner = ImGui::GetID(id);
    for (const ImGuiKey key : {ImGuiKey_UpArrow, ImGuiKey_DownArrow, ImGuiKey_Home, ImGuiKey_End, ImGuiKey_Escape,
                               ImGuiKey_Enter, ImGuiKey_Space})
      ImGui::SetKeyOwner(key, owner);
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    if (point_in(popup, mouse) && ImGui::GetIO().MouseWheel != 0.0f) {
      const float wheel = ImGui::GetIO().MouseWheel;
      state.scroll_first -= wheel > 0.0f ? 1 : -1;
      state.scroll_first = std::clamp(state.scroll_first, 0, max_scroll);
    }
    if (!just_opened) {
      if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) {

        state.active = std::max(0, state.active - 1);
        ensure_scroll_visible(state, state.active, shown_rows, n);
      }
      if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) {
        state.active = std::min(n - 1, state.active + 1);
        ensure_scroll_visible(state, state.active, shown_rows, n);
      }
      if (ImGui::IsKeyPressed(ImGuiKey_Home)) {
        state.active = 0;
        ensure_scroll_visible(state, state.active, shown_rows, n);
      }
      if (ImGui::IsKeyPressed(ImGuiKey_End)) {
        state.active = n - 1;
        ensure_scroll_visible(state, state.active, shown_rows, n);
      }
      if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        state.open = false;
        return false;
      }
      if (ImGui::IsKeyPressed(ImGuiKey_Enter) && state.active >= 0 && state.active < n) {
        state.activated = true;
        if (selected != nullptr && *selected != state.active) {
          *selected = state.active;
          changed = true;
        }
        state.open = false;
        return changed;
      }
    }
  }

  draw_shadow(dl, popup, theme, true);
  fill_rect(dl, popup.x0, popup.y0, popup.x1, popup.y1, c.panel);
  fill_border(dl, popup, c.border, border);
  const int first = state.scroll_first;
  const int last = std::min(n, first + shown_rows);
  for (int i = first; i < last; ++i) {
    const float y0 = popup.y0 + border + float(i - first) * row_h;
    const Rect orow{popup.x0 + border, y0, popup.x1 - border - scroll_w, y0 + row_h};
    pmo::gui::name_rect((base + "/option/" + std::to_string(i)).c_str(), orow);
    bool ohover = false;
    bool opressed = false;
    ImGui::PushID(id);
    ImGui::PushID(i);
    ImGui::SetCursorScreenPos(ImVec2(orow.x0, orow.y0));
    opressed = ImGui::InvisibleButton("option", ImVec2(orow.w(), orow.h()));
    ohover = ImGui::IsItemHovered();
    ImGui::PopID();
    ImGui::PopID();
    if (ohover && (ImGui::GetIO().MouseDelta.x != 0.0f || ImGui::GetIO().MouseDelta.y != 0.0f)) state.active = i;
    const bool is_active = i == state.active;
    Color row_bg = is_active ? c.button_primary_bg : (ohover ? c.surface_elevated : c.panel);
    Color row_fg = is_active ? c.button_primary_text : c.ink;
    fill_rect(dl, orow.x0, orow.y0, orow.x1, orow.y1, row_bg);
    const std::string text = upper(options[size_t(i)]);
    float ox = orow.x0 + 8.0f * s;
    if (icons != nullptr && i < int(icons->size()) && !(*icons)[size_t(i)].empty()) {
      draw_icon(dl, icon_category, (*icons)[size_t(i)].c_str(), ox, orow.y0 + (row_h - icon_sz) * 0.5f, icon_sz, row_fg);
      ox += icon_sz + 7.0f * s;
    }
    const ImVec2 ots = text_size(fonts.mono_bold, sz_micro, text);
    dl->PushClipRect(ImVec2(orow.x0 + border, orow.y0), ImVec2(orow.x1 - border, orow.y1), true);
    dl->AddText(fonts.mono_bold, sz_micro, ImVec2(ox, orow.y0 + (row_h - ots.y) * 0.5f), to_u32(row_fg),
                text.c_str());
    dl->PopClipRect();
    if (opressed) {
      option_clicked = true;
      clicked_index = i;
    }
  }
  if (has_scrollbar) {
    const Rect sb{popup.x1 - border - scroll_w, popup.y0 + border, popup.x1 - border, popup.y1 - border};
    pmo::gui::name_rect((base + "/scrollbar").c_str(), sb);
    fill_rect(dl, sb.x0, sb.y0, sb.x1, sb.y1, c.bg);
    const float track_h = std::max(1.0f, sb.h());
    const float thumb_h = std::min(track_h, std::max(16.0f * s, track_h * float(shown_rows) / float(n)));
    const float max_scroll_f = float(std::max(1, n - shown_rows));
    const float progress = float(state.scroll_first) / max_scroll_f;
    const float ty0 = sb.y0 + progress * (track_h - thumb_h);
    const Rect thumb{sb.x0, ty0, sb.x1, ty0 + thumb_h};
    pmo::gui::name_rect((base + "/scrollbar/thumb").c_str(), thumb);
    fill_rect(dl, thumb.x0, thumb.y0, thumb.x1, thumb.y1, c.border_subtle);
    fill_border(dl, thumb, c.border, border);
  }
  if (option_clicked) {
    state.activated = true;
    if (selected != nullptr && *selected != clicked_index) {
      *selected = clicked_index;
      changed = true;
    }
    state.open = false;
    state.request_focus = true;
    return changed;
  }
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  if (!just_opened && ImGui::IsMouseClicked(0) && !point_in(popup, mouse) && !point_in(rect, mouse)) {
    state.open = false;
    state.request_focus = true;
  }
  return changed;
}

void open_context_menu(ContextMenuState& state, float x, float y) {
  state.open = true;
  state.x = x;
  state.y = y;
  state.active = 0;
}

void close_context_menu(ContextMenuState& state) {
  state.open = false;
  state.active = 0;
}

bool draw_context_menu(const char* id, ContextMenuState& state, const std::vector<MenuItem>& items, const Theme& theme,
                       const FontSet& fonts, const Rect& viewport) {
  if (!state.open) return false;
  enable_nav();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ColorTokens& c = theme.colors().color;
  const float s = theme.scale();
  const float border = kTokens.stroke.border * s;
  const float sz_label = theme.font_size(FontSize::Micro);
  const float item_h = std::ceil(line_h(sz_label)) + 12.0f * s;
  const float sep_h = 7.0f * s;
  const float pad_x = 12.0f * s;
  const float pad_y = 4.0f * s;
  const float gap_shortcut = 16.0f * s;
  float max_content = 0.0f;
  for (const auto& it : items) {
    if (it.separator) continue;
    float w = text_width(fonts.mono_bold, sz_label, upper(it.label));
    if (!it.shortcut.empty()) w += gap_shortcut + text_width(fonts.mono, sz_label, upper(it.shortcut));
    max_content = std::max(max_content, w);
  }
  const float width = std::max(215.0f * s, max_content + 2.0f * pad_x + 2.0f * border);
  float height = 2.0f * border + 2.0f * pad_y;
  for (const auto& it : items) height += it.separator ? sep_h : item_h;
  float x = state.x;
  float y = state.y;
  clamp_box(x, y, width, height, viewport, 8.0f * s);
  const Rect menu{x, y, x + width, y + height};
  pmo::gui::name_rect(id, menu);
  draw_shadow(dl, menu, theme, true);
  fill_rect(dl, menu.x0, menu.y0, menu.x1, menu.y1, c.panel);

  int active = state.active;
  if (active < 0 || active >= int(items.size()) || items[size_t(active)].separator) {
    active = first_menu_index(items);
  }
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  bool activated = false;
  int activated_index = -1;
  float cy = menu.y0 + border + pad_y;
  for (size_t i = 0; i < items.size(); ++i) {
    const MenuItem& it = items[i];
    if (it.separator) {
      const Rect sr{menu.x0 + border, cy + 3.0f * s, menu.x1 - border, cy + 3.0f * s + border};
      pmo::gui::name_rect((std::string(id) + "/sep/" + std::to_string(i)).c_str(), sr);
      fill_rect(dl, sr.x0, sr.y0, sr.x1, sr.y1, c.border_subtle);
      cy += sep_h;
      continue;
    }
    const Rect ir{menu.x0 + border, cy, menu.x1 - border, cy + item_h};
    pmo::gui::name_rect((std::string(id) + "/item/" + std::to_string(i)).c_str(), ir);
    const bool hovered = point_in(ir, mouse);
    const bool mouse_moved = ImGui::GetIO().MouseDelta.x != 0.0f || ImGui::GetIO().MouseDelta.y != 0.0f;
    if (hovered && (mouse_moved || (int(i) == active && active < 0))) active = int(i);
    if (int(i) == active) fill_rect(dl, ir.x0, ir.y0, ir.x1, ir.y1, c.surface_elevated);
    if (it.danger) fill_rect(dl, ir.x0, ir.y0, ir.x0 + 2.0f * s, ir.y1, c.status_error);
    const Color fg = it.danger ? c.status_error : c.ink;
    const std::string label = upper(it.label);
    const ImVec2 ts = text_size(fonts.mono_bold, sz_label, label);
    dl->PushClipRect(ImVec2(ir.x0 + pad_x, ir.y0), ImVec2(ir.x1 - pad_x, ir.y1), true);
    dl->AddText(fonts.mono_bold, sz_label, ImVec2(ir.x0 + pad_x, ir.y0 + (ir.h() - ts.y) * 0.5f), to_u32(fg),
                label.c_str());
    dl->PopClipRect();
    if (!it.shortcut.empty()) {
      const std::string sc = upper(it.shortcut);
      const ImVec2 ss = text_size(fonts.mono, sz_label, sc);
      dl->AddText(fonts.mono, sz_label, ImVec2(ir.x1 - pad_x - ss.x, ir.y0 + (ir.h() - ss.y) * 0.5f),
                  to_u32(c.ink_muted), sc.c_str());
    }
    cy += item_h;
  }
  fill_border(dl, menu, c.border, border);

  const ImGuiID menu_owner = ImGui::GetID(id);
  for (const ImGuiKey key : {ImGuiKey_UpArrow, ImGuiKey_DownArrow, ImGuiKey_Escape, ImGuiKey_Enter, ImGuiKey_Space})
    ImGui::SetKeyOwner(key, menu_owner);
  if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
    close_context_menu(state);
    return false;
  }
  if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) active = next_menu_index(items, active, -1);
  if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) active = next_menu_index(items, active, +1);
  state.active = active;
  if (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_Space)) {
    if (active >= 0 && active < int(items.size()) && !items[size_t(active)].separator) {
      activated = true;
      activated_index = active;
    }
  }
  if (ImGui::IsMouseClicked(0)) {
    bool hit_item = false;
    for (size_t i = 0; i < items.size(); ++i) {
      if (items[i].separator) continue;
      float iy = menu.y0 + border + pad_y;
      for (size_t j = 0; j < i; ++j) iy += items[j].separator ? sep_h : item_h;
      const Rect ir{menu.x0 + border, iy, menu.x1 - border, iy + item_h};
      if (point_in(ir, mouse)) {
        hit_item = true;
        activated = true;
        activated_index = int(i);
        break;
      }
    }
    if (!hit_item && !point_in(menu, mouse)) {
      close_context_menu(state);
      return false;
    }
  }
  if (activated && activated_index >= 0) {
    close_context_menu(state);
    const auto cb = items[size_t(activated_index)].on_click;
    if (cb) cb();
    return true;
  }
  return false;
}

void hide_tooltip(TooltipState& state) {
  state.visible = false;
  state.text.clear();
  state.rect = {};
}

void place_tooltip(TooltipState& state, std::string_view text, float x, float y, const Theme& theme,
                   const FontSet& fonts, const Rect& viewport) {
  const TooltipLayout layout = layout_tooltip(text, theme, fonts);
  const float s = theme.scale();
  clamp_box(x, y, layout.width, layout.height, viewport, 8.0f * s);
  state.text = std::string(text);
  state.rect = {x, y, x + layout.width, y + layout.height};
  state.visible = true;
}

void draw_tooltip_box(const char* id, const TooltipState& state, const Theme& theme, const FontSet& fonts) {
  if (!state.visible || state.text.empty()) return;
  ImDrawList* dl = ImGui::GetForegroundDrawList();
  const ColorTokens& c = theme.colors().color;
  const float s = theme.scale();
  const float sz = theme.font_size(FontSize::Micro);
  const float pad_x = 8.0f * s;
  const float pad_y = 5.0f * s;
  const TooltipLayout layout = layout_tooltip(state.text, theme, fonts);
  const Rect r = state.rect;
  pmo::gui::name_rect(id, r);
  draw_shadow(dl, r, theme, false);
  fill_rect(dl, r.x0, r.y0, r.x1, r.y1, c.panel);
  fill_border(dl, r, c.border, kTokens.stroke.border * s);
  float y = r.y0 + kTokens.stroke.border * s + pad_y;
  dl->PushClipRect(ImVec2(r.x0 + pad_x, r.y0), ImVec2(r.x1 - pad_x, r.y1), true);
  for (const auto& line : layout.lines) {
    dl->AddText(fonts.mono, sz, ImVec2(r.x0 + kTokens.stroke.border * s + pad_x, y), to_u32(c.ink), line.c_str());
    y += line_h(sz);
  }
  dl->PopClipRect();
}

void draw_tooltip(const char* id, TooltipState& state, const Rect& target, std::string_view text, const Theme& theme,
                  const FontSet& fonts, const Rect& viewport) {
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  const bool down = ImGui::IsMouseDown(0);
  if (!point_in(target, mouse) || down || text.empty()) {
    hide_tooltip(state);
    return;
  }
  const float s = theme.scale();
  const TooltipLayout layout = layout_tooltip(text, theme, fonts);
  const float pad = 14.0f * s;
  float x = mouse.x + pad;
  float y = mouse.y + pad;
  if (mouse.y > viewport.y0 + viewport.h() * 0.74f || mouse.y + layout.height + pad > viewport.y1 - 10.0f * s) {
    y = mouse.y - layout.height - pad;
  }
  state.text = std::string(text);
  clamp_box(x, y, layout.width, layout.height, viewport, 8.0f * s);
  state.rect = {x, y, x + layout.width, y + layout.height};
  state.visible = true;
  draw_tooltip_box(id, state, theme, fonts);
}

}
