// SPDX-License-Identifier: GPL-3.0-or-later
#include <chrome/topbar.h>

#include <chrome/switcher.h>
#include <tad/icons.h>
#include <tad/popups.h>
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

float text_h(ImFont* font, float size, const std::string& text) {
  if (font == nullptr || text.empty()) return line_h(size);
  return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.data(), text.data() + text.size()).y;
}

std::string upper(const std::string& s) {
  std::string out(s);
  for (char& c : out)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  return out;
}

std::string ellipsize(ImFont* font, float size, const std::string& text, float max_w) {
  if (max_w <= 0.0f || text.empty()) return "";
  if (text_w(font, size, text) <= max_w) return text;
  const std::string dots = "...";
  const float dots_w = text_w(font, size, dots);
  if (max_w <= dots_w) return "";
  std::string out = text;
  while (!out.empty() && text_w(font, size, out + dots) > max_w) out.pop_back();
  return out + dots;
}

void fill_rect(ImDrawList* dl, float x0, float y0, float x1, float y1, Color c) {
  fill::rect(dl, x0, y0, x1, y1, c);
}

void outline(ImDrawList* dl, const Rect& r, Color c, float t) {
  fill::outline(dl, r, c, t);
}

struct Metrics {
  float s = 1.0f;
  float border = 0.0f;
  float pad = 0.0f;
  float gap = 0.0f;
  float label = 0.0f;
  float micro = 0.0f;
  float nav = 0.0f;
  float brand_w = 0.0f;
  float brand_h = 0.0f;
  float divider_w = 0.0f;
  float sw_w = 0.0f;
  float sw_h = 0.0f;
  float keys_w = 0.0f;
  float min_name_w = 0.0f;
  float row2_h = 0.0f;
};

Metrics topbar_metrics(const Theme& theme, const FontSet& fonts, bool keys_on) {
  Metrics m;
  m.s = theme.scale();
  m.border = kTokens.stroke.border * m.s;
  m.pad = 16.0f * m.s;
  m.gap = 12.0f * m.s;
  m.label = theme.font_size(FontSize::Label);
  m.micro = theme.font_size(FontSize::Micro);
  m.nav = theme.font_size(FontSize::Nav);
  m.brand_w = text_w(fonts.ui_bold, m.label, "PM ORCHESTRA") + 20.0f * m.s;
  m.brand_h = std::ceil(line_h(m.label)) + 10.0f * m.s;
  m.divider_w = 1.0f * m.s;
  m.sw_w = bay_switcher_width(theme, fonts);
  m.sw_h = bay_switcher_height(theme);
  if (keys_on) m.keys_w = std::ceil(text_w(fonts.mono_bold, m.micro, "KEYS C-1"));
  m.min_name_w = 80.0f * m.s;
  m.row2_h = m.sw_h + 12.0f * m.s;
  return m;
}

bool needs_two_rows(const Theme& theme, const FontSet& fonts, float width, bool keys_on) {
  const Metrics m = topbar_metrics(theme, fonts, keys_on);
  const float content_w = width - 2.0f * m.pad;
  const float min_left = m.brand_w + m.gap + m.divider_w + m.gap + m.min_name_w;
  const float keys = keys_on ? m.keys_w + m.gap : 0.0f;
  return content_w < m.sw_w + keys + m.gap + min_left;
}

}

float topbar_height(const Theme& theme) { return float(kTokens.space.topbar_height) * theme.scale(); }

float topbar_height(const Theme& theme, const FontSet& fonts, float width, bool keys_on) {
  const float single = topbar_height(theme);
  if (!needs_two_rows(theme, fonts, width, keys_on)) return single;
  return single + topbar_metrics(theme, fonts, keys_on).row2_h;
}

TopbarResult draw_topbar(const char* id, const Rect& rect, TopbarState& state, bool inspector_open,
                         const Theme& theme, const FontSet& fonts) {
  TopbarResult result;
  ImGuiIO& io = ImGui::GetIO();
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ColorTokens& c = theme.colors().color;
  const bool keys_on = !state.first_note.empty();
  const Metrics m = topbar_metrics(theme, fonts, keys_on);
  const float s = m.s;
  const float base_width = rect.w();
  const bool wrapped = needs_two_rows(theme, fonts, base_width, keys_on);
  const float row1_h = wrapped ? topbar_height(theme) : rect.h();
  const float row1_y0 = rect.y0;
  const float row1_y1 = row1_y0 + row1_h;
  const float row2_y0 = row1_y1;
  const float row2_y1 = rect.y1;
  const float center_y = 0.5f * (row1_y0 + row1_y1);
  const float row2_center_y = 0.5f * (row2_y0 + row2_y1);
  const std::string base(id == nullptr ? "topbar" : id);

  fill_rect(dl, rect.x0, rect.y0, rect.x1, rect.y1, c.panel);
  fill::bottom_line(dl, rect, c.border, m.border);
  pmo::gui::name_rect(base.c_str(), rect);

  const float inset = float(inspector_open ? kTokens.space.inspector_width + 1 : kTokens.space.inspector_collapsed_strip + 1) * s;
  const float shadow_y0 = rect.y1 + 1.0f * s;
  const Rect shadow{rect.x0, shadow_y0, rect.x1 - inset, shadow_y0 + 3.0f * s};
  pmo::gui::name_rect((base + "/shadow").c_str(), shadow);
  if (shadow.x1 > shadow.x0) {
    fill::rect(ImGui::GetForegroundDrawList(), shadow.x0, shadow.y0, shadow.x1, shadow.y1, c.shadow_offset);
  }

  const std::string brand_text = "PM ORCHESTRA";
  const Rect brand{rect.x0 + m.pad, center_y - m.brand_h * 0.5f, rect.x0 + m.pad + m.brand_w,
                   center_y + m.brand_h * 0.5f};
  pmo::gui::name_rect((base + "/brand").c_str(), brand);
  draw_shadow(dl, brand, kTokens.shadow.element_flat, theme);
  fill_rect(dl, brand.x0, brand.y0, brand.x1, brand.y1, c.badge_bg);
  {
    const float th = text_h(fonts.ui_bold, m.label, brand_text);
    const float tw = text_w(fonts.ui_bold, m.label, brand_text);
    dl->AddText(fonts.ui_bold, m.label, ImVec2(brand.x0 + (brand.w() - tw) * 0.5f, brand.y0 + (brand.h() - th) * 0.5f),
                to_u32(c.badge_text), brand_text.c_str());
  }

  const Rect divider{brand.x1 + m.gap, center_y - 9.0f * s, brand.x1 + m.gap + m.divider_w, center_y + 9.0f * s};
  pmo::gui::name_rect((base + "/divider").c_str(), divider);
  fill_rect(dl, divider.x0, divider.y0, divider.x1, divider.y1, c.border_subtle);

  const float sw_center_y = wrapped ? row2_center_y : center_y;
  const Rect sw{rect.x1 - m.pad - m.sw_w, sw_center_y - m.sw_h * 0.5f, rect.x1 - m.pad,
                sw_center_y + m.sw_h * 0.5f};
  const Rect keys{sw.x0 - m.gap - m.keys_w, sw.y0, sw.x0 - m.gap, sw.y1};
  const float controls_x0 = keys_on ? keys.x0 : sw.x0;

  const std::string patch_text = upper(state.patch_name.empty() ? std::string("NO PRESET") : state.patch_name);
  const float dot_gap = 6.0f * s;
  const float dot_size = 6.0f * s;
  const float dot_ext = state.unsaved ? dot_gap + dot_size : 0.0f;
  const float natural_name = std::min(text_w(fonts.ui_bold, m.nav, patch_text), 300.0f * s);
  const float name_x0 = divider.x1 + m.gap;
  const std::string toast_text = upper(state.toast);
  const bool has_toast = !state.toast.empty();
  const bool error_toast = state.toast_kind == ToastKind::Error;
  const float toast_icon_w = error_toast ? 12.0f * s + 6.0f * s : 0.0f;
  const float toast_natural = 16.0f * s + 2.0f * m.border + text_w(fonts.mono_bold, m.micro, toast_text) + toast_icon_w;
  const float toast_h = std::ceil(line_h(m.micro)) + 6.0f * s + 2.0f * m.border;

  const float row_end = wrapped ? rect.x1 - m.pad : controls_x0 - m.gap;
  const float name_room = std::max(0.0f, row_end - name_x0 - dot_ext);
  const float toast_room =
      wrapped ? controls_x0 - m.gap - (rect.x0 + m.pad) : name_room - std::min(natural_name, m.min_name_w) - m.gap;
  const float toast_w = has_toast ? std::max(0.0f, std::min(toast_natural, toast_room)) : 0.0f;
  const bool draw_toast = toast_w > 0.0f;
  const float name_box_w = std::min(natural_name, name_room - (draw_toast && !wrapped ? toast_w + m.gap : 0.0f));

  const float name_h = line_h(m.nav);
  const Rect name_rect{name_x0, center_y - name_h * 0.5f, name_x0 + name_box_w, center_y + name_h * 0.5f};
  pmo::gui::name_rect((base + "/name").c_str(), name_rect);
  {
    const float th = text_h(fonts.ui_bold, m.nav, patch_text);
    const std::string shown = ellipsize(fonts.ui_bold, m.nav, patch_text, name_box_w);
    dl->PushClipRect(ImVec2(name_rect.x0, name_rect.y0), ImVec2(name_rect.x1, name_rect.y1), true);
    if (!shown.empty())
      dl->AddText(fonts.ui_bold, m.nav, ImVec2(name_rect.x0, center_y - th * 0.5f), to_u32(c.ink), shown.c_str());
    dl->PopClipRect();
  }
  if (state.unsaved) {
    const float cx = name_x0 + name_box_w + dot_gap + dot_size * 0.5f;
    const Rect dot{cx - dot_size * 0.5f, center_y - dot_size * 0.5f, cx + dot_size * 0.5f, center_y + dot_size * 0.5f};
    pmo::gui::name_rect((base + "/unsaved").c_str(), dot);
    dl->AddCircleFilled(ImVec2(cx, center_y), dot_size * 0.5f, to_u32(c.accent));
    result.unsaved_rect = dot;
    result.unsaved_visible = true;
  }

  const float toast_x1 = controls_x0 - m.gap;
  const Rect toast_rect{toast_x1 - toast_w, sw_center_y - toast_h * 0.5f, toast_x1, sw_center_y + toast_h * 0.5f};
  if (draw_toast) {
    pmo::gui::name_rect((base + "/toast").c_str(), toast_rect);
    const Color toast_fg = state.toast_kind == ToastKind::Error
                               ? c.status_error
                               : (state.toast_kind == ToastKind::Warning ? c.status_warning : c.ink);
    const Color toast_bd = state.toast_kind == ToastKind::Error
                               ? c.status_error
                               : (state.toast_kind == ToastKind::Warning ? c.status_warning : c.border);
    fill_rect(dl, toast_rect.x0, toast_rect.y0, toast_rect.x1, toast_rect.y1, c.bg);
    outline(dl, toast_rect, toast_bd, m.border);
    float tx = toast_rect.x0 + 8.0f * s;
    if (error_toast) {
      const float isz = 12.0f * s;
      const Rect icon{tx, sw_center_y - isz * 0.5f, tx + isz, sw_center_y + isz * 0.5f};
      pmo::gui::name_rect((base + "/toast/icon").c_str(), icon);
      const float density = io.DisplayFramebufferScale.x >= 1.5f ? 2.0f : 1.0f;
      IconAtlas::instance().draw(dl, IconCategory::Ui, "error", ImVec2(icon.x0, icon.y0), isz, to_u32(toast_fg), density);
      tx = icon.x1 + 6.0f * s;
    }
    const float max_text = std::max(0.0f, toast_rect.x1 - 8.0f * s - tx);
    const std::string shown = ellipsize(fonts.mono_bold, m.micro, toast_text, max_text);
    const float th = text_h(fonts.mono_bold, m.micro, shown);
    if (!shown.empty())
      dl->AddText(fonts.mono_bold, m.micro, ImVec2(tx, sw_center_y - th * 0.5f), to_u32(toast_fg), shown.c_str());
  }

  if (keys_on) {
    const std::string label = "KEYS " + state.first_note;
    const float w = text_w(fonts.mono_bold, m.micro, label), h = text_h(fonts.mono_bold, m.micro, label);
    result.keys_rect = keys;
    result.keys_visible = true;
    pmo::gui::name_rect((base + "/keys").c_str(), keys);
    dl->AddText(fonts.mono_bold, m.micro, ImVec2(keys.x1 - w, keys.cy() - h * 0.5f), to_u32(c.ink_muted), label.c_str());
  }

  BaySwitcherState bs;
  bs.active = state.bay;
  const std::string sw_id = base + "/bay";
  const BaySwitcherResult sr = draw_bay_switcher(sw_id.c_str(), sw, bs, theme, fonts);
  if (sr.changed) {
    state.bay = bs.active;
    result.bay_changed = true;
  }
  return result;
}

}
