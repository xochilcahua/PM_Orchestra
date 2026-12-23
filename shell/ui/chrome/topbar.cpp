// SPDX-License-Identifier: GPL-3.0-or-later
#include <chrome/topbar.h>

#include <chrome/switcher.h>
#include <tad/icons.h>
#include <tad/popups.h>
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
  if (x1 > x0 && y1 > y0) dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), to_u32(c));
}

void outline(ImDrawList* dl, const Rect& r, Color c, float t) {
  fill_rect(dl, r.x0, r.y0, r.x1, r.y0 + t, c);
  fill_rect(dl, r.x0, r.y1 - t, r.x1, r.y1, c);
  fill_rect(dl, r.x0, r.y0 + t, r.x0 + t, r.y1 - t, c);
  fill_rect(dl, r.x1 - t, r.y0 + t, r.x1, r.y1 - t, c);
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
  float button_h = 0.0f;
  float open_w = 0.0f;
  float save_w = 0.0f;
  float small_gap = 0.0f;
  float field_h = 0.0f;
  float min_path_w = 0.0f;
  float max_path_w = 0.0f;
  float min_name_w = 0.0f;
  float row2_h = 0.0f;
};

Metrics topbar_metrics(const Theme& theme, const FontSet& fonts) {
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
  m.button_h = std::ceil(line_h(m.micro)) + 8.0f * m.s + 2.0f * m.border;
  m.open_w = text_w(fonts.mono_bold, m.micro, upper("OPEN")) + 18.0f * m.s + 2.0f * m.border;
  m.save_w = text_w(fonts.mono_bold, m.micro, upper("SAVE")) + 18.0f * m.s + 2.0f * m.border;
  m.small_gap = 4.0f * m.s;
  m.field_h = 24.0f * m.s;
  m.min_path_w = 64.0f * m.s;
  m.max_path_w = 260.0f * m.s;
  m.min_name_w = 80.0f * m.s;
  m.row2_h = std::max(m.sw_h, m.button_h) + 12.0f * m.s;
  return m;
}

bool needs_two_rows(const Theme& theme, const FontSet& fonts, float width) {
  const Metrics m = topbar_metrics(theme, fonts);
  const float content_w = width - 2.0f * m.pad;
  const float min_left = m.brand_w + m.gap + m.divider_w + m.gap + m.min_name_w + m.gap + m.min_path_w +
                         m.small_gap + m.open_w + m.small_gap + m.save_w;
  return content_w < m.sw_w + m.gap + min_left;
}

}

float topbar_height(const Theme& theme) { return float(kTokens.space.topbar_height) * theme.scale(); }

float topbar_height(const Theme& theme, const FontSet& fonts, float width) {
  const float single = topbar_height(theme);
  if (!needs_two_rows(theme, fonts, width)) return single;
  return single + topbar_metrics(theme, fonts).row2_h;
}

TopbarResult draw_topbar(const char* id, const Rect& rect, TopbarState& state, bool inspector_open,
                         const Theme& theme, const FontSet& fonts) {
  TopbarResult result;
  ImGuiIO& io = ImGui::GetIO();
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ColorTokens& c = theme.colors().color;
  const Metrics m = topbar_metrics(theme, fonts);
  const float s = m.s;
  const float base_width = rect.w();
  const bool wrapped = needs_two_rows(theme, fonts, base_width);
  const float row1_h = wrapped ? topbar_height(theme) : rect.h();
  const float row1_y0 = rect.y0;
  const float row1_y1 = row1_y0 + row1_h;
  const float row2_y0 = row1_y1;
  const float row2_y1 = rect.y1;
  const float center_y = 0.5f * (row1_y0 + row1_y1);
  const float row2_center_y = 0.5f * (row2_y0 + row2_y1);
  const std::string base(id == nullptr ? "topbar" : id);

  fill_rect(dl, rect.x0, rect.y0, rect.x1, rect.y1, c.panel);
  fill_rect(dl, rect.x0, rect.y1 - m.border, rect.x1, rect.y1, c.border);
  pmo::gui::name_rect(base.c_str(), rect);

  const float inset = float(inspector_open ? kTokens.space.inspector_width + 1 : kTokens.space.inspector_collapsed_strip + 1) * s;
  const float shadow_y0 = rect.y1 + 1.0f * s;
  const Rect shadow{rect.x0, shadow_y0, rect.x1 - inset, shadow_y0 + 3.0f * s};
  pmo::gui::name_rect((base + "/shadow").c_str(), shadow);
  if (shadow.x1 > shadow.x0) {
    ImGui::GetForegroundDrawList()->AddRectFilled(ImVec2(shadow.x0, shadow.y0), ImVec2(shadow.x1, shadow.y1),
                                                  to_u32(c.shadow_offset));
  }

  const std::string brand_text = "PM ORCHESTRA";
  const Rect brand{rect.x0 + m.pad, center_y - m.brand_h * 0.5f, rect.x0 + m.pad + m.brand_w,
                   center_y + m.brand_h * 0.5f};
  pmo::gui::name_rect((base + "/brand").c_str(), brand);
  fill_rect(dl, brand.x0 + float(kTokens.shadow.element_flat.dx) * s,
            brand.y0 + float(kTokens.shadow.element_flat.dy) * s,
            brand.x1 + float(kTokens.shadow.element_flat.dx) * s,
            brand.y1 + float(kTokens.shadow.element_flat.dy) * s, c.shadow_offset);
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

  const std::string patch_text = upper(state.patch_name.empty() ? std::string("NO PRESET") : state.patch_name);
  const float dot_gap = 6.0f * s;
  const float dot_size = 6.0f * s;
  const float dot_ext = state.unsaved ? dot_gap + dot_size : 0.0f;
  const float natural_name = std::min(text_w(fonts.ui_bold, m.nav, patch_text), 300.0f * s);
  const float name_x0 = divider.x1 + m.gap;
  const float content_w = rect.w() - 2.0f * m.pad;
  const std::string toast_text = upper(state.toast);
  const bool has_toast = !state.toast.empty();
  const bool error_toast = state.toast_kind == ToastKind::Error;
  const float toast_icon_w = error_toast ? 12.0f * s + 6.0f * s : 0.0f;
  const float toast_natural = 16.0f * s + 2.0f * m.border + text_w(fonts.mono_bold, m.micro, toast_text) + toast_icon_w;
  const float toast_h = std::ceil(line_h(m.micro)) + 6.0f * s + 2.0f * m.border;

  float name_box_w = 0.0f;
  float path_w = 0.0f;
  float toast_w = 0.0f;
  bool draw_toast = false;
  if (!wrapped) {
    const float min_left = m.brand_w + m.gap + m.divider_w + m.gap + m.min_name_w + m.gap + m.min_path_w +
                           m.small_gap + m.open_w + m.small_gap + m.save_w;
    if (has_toast) {
      const float max_toast = content_w - m.sw_w - m.gap - m.gap - min_left;
      if (max_toast > 0.0f) toast_w = std::min(toast_natural, max_toast);
    }
    draw_toast = has_toast && toast_w > 0.0f;
    const float left_w = content_w - m.sw_w - m.gap - (draw_toast ? toast_w + m.gap : 0.0f);
    const float fixed_no_name_path =
        m.brand_w + m.gap + m.divider_w + m.gap + m.gap + m.open_w + m.small_gap + m.save_w + m.small_gap;
    const float remaining = std::max(0.0f, left_w - fixed_no_name_path);
    name_box_w = natural_name;
    if (remaining - (name_box_w + dot_ext) < m.min_path_w)
      name_box_w = std::max(0.0f, std::min(name_box_w, remaining - m.min_path_w - dot_ext));
    path_w = remaining - (name_box_w + dot_ext);
    if (path_w > m.max_path_w) path_w = m.max_path_w;
    if (path_w < m.min_path_w) path_w = std::max(0.0f, std::min(m.min_path_w, remaining - (name_box_w + dot_ext)));
  } else {
    const float avail = std::max(0.0f, rect.x1 - m.pad - name_x0);
    const float room = std::max(0.0f, avail - dot_ext - m.gap);
    name_box_w = std::min(natural_name, std::max(0.0f, room - m.min_path_w));
    path_w = std::min(m.max_path_w, std::max(0.0f, room - name_box_w));
    if (path_w < m.min_path_w) path_w = std::min(m.min_path_w, room);
  }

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

  const float file_x = name_x0 + name_box_w + dot_ext + m.gap;
  const Rect path_rect{file_x, center_y - m.field_h * 0.5f, file_x + path_w, center_y + m.field_h * 0.5f};
  bool path_changed = false;
  if (state.file_path != nullptr && state.file_path_size > 0 && path_w > 0.0f) {
    ImGui::PushFont(fonts.mono, m.label);
    const float th = text_h(fonts.mono, m.label, "Ag");
    const float padding_y = std::max(1.0f, (m.field_h - th) * 0.5f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(6.0f * s, padding_y));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, m.border);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, to_vec4(c.panel));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, to_vec4(c.surface_elevated));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, to_vec4(c.surface_elevated));
    ImGui::PushStyleColor(ImGuiCol_Border, to_vec4(c.border));
    ImGui::PushStyleColor(ImGuiCol_Text, to_vec4(c.ink));
    ImGui::PushStyleColor(ImGuiCol_TextSelectedBg, to_vec4(c.accent));
    const std::string input_id = std::string("##") + base + "_filepath";
    ImGui::SetCursorScreenPos(ImVec2(path_rect.x0, path_rect.y0));
    ImGui::SetNextItemWidth(path_rect.w());
    path_changed = ImGui::InputText(input_id.c_str(), state.file_path, size_t(state.file_path_size),
                                    ImGuiInputTextFlags_AutoSelectAll);
    pmo::gui::name_item("file/path");
    ImGui::PopStyleColor(6);
    ImGui::PopStyleVar(2);
    ImGui::PopFont();
  } else {
    pmo::gui::name_rect("file/path", path_rect);
  }
  result.file_path_changed = path_changed;

  const float button_center_y = wrapped ? row2_center_y : center_y;
  const float open_x = wrapped ? rect.x0 + m.pad : path_rect.x1 + m.small_gap;
  const Rect open_rect{open_x, button_center_y - m.button_h * 0.5f, open_x + m.open_w,
                       button_center_y + m.button_h * 0.5f};
  if (draw_button("file/open", open_rect, "OPEN", ButtonVariant::Secondary, theme, fonts, IconCategory::Ui, nullptr,
                  true))
    result.open_clicked = true;
  const Rect save_rect{open_rect.x1 + m.small_gap, button_center_y - m.button_h * 0.5f,
                       open_rect.x1 + m.small_gap + m.save_w, button_center_y + m.button_h * 0.5f};
  if (draw_button("file/save", save_rect, "SAVE", ButtonVariant::Primary, theme, fonts, IconCategory::Ui, nullptr,
                  true))
    result.save_clicked = true;

  Rect toast_rect{};
  if (wrapped && has_toast) {
    const float max_between = std::max(0.0f, (sw.x0 - m.gap) - (save_rect.x1 + m.gap));
    if (max_between > 0.0f) {
      toast_w = std::min(toast_natural, max_between);
      draw_toast = toast_w > 0.0f;
    }
    if (draw_toast)
      toast_rect = {save_rect.x1 + m.gap, row2_center_y - toast_h * 0.5f, save_rect.x1 + m.gap + toast_w,
                    row2_center_y + toast_h * 0.5f};
  } else if (!wrapped && draw_toast) {
    toast_rect = {sw.x0 - m.gap - toast_w, center_y - toast_h * 0.5f, sw.x0 - m.gap, center_y + toast_h * 0.5f};
  }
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
      const Rect icon{tx, button_center_y - isz * 0.5f, tx + isz, button_center_y + isz * 0.5f};
      pmo::gui::name_rect((base + "/toast/icon").c_str(), icon);
      const float density = io.DisplayFramebufferScale.x >= 1.5f ? 2.0f : 1.0f;
      IconAtlas::instance().draw(dl, IconCategory::Ui, "error", ImVec2(icon.x0, icon.y0), isz, to_u32(toast_fg), density);
      tx = icon.x1 + 6.0f * s;
    }
    const float max_text = std::max(0.0f, toast_rect.x1 - 8.0f * s - tx);
    const std::string shown = ellipsize(fonts.mono_bold, m.micro, toast_text, max_text);
    const float th = text_h(fonts.mono_bold, m.micro, shown);
    if (!shown.empty())
      dl->AddText(fonts.mono_bold, m.micro, ImVec2(tx, button_center_y - th * 0.5f), to_u32(toast_fg), shown.c_str());
  }

  BaySwitcherState bs;
  bs.active = state.bay;
  bs.preset_enabled = state.preset_enabled;
  const std::string sw_id = base + "/bay";
  const BaySwitcherResult sr = draw_bay_switcher(sw_id.c_str(), sw, bs, theme, fonts);
  if (sr.changed) {
    state.bay = bs.active;
    result.bay_changed = true;
  }
  result.preset_blocked = sr.blocked;
  result.preset_rect = sr.preset_rect;
  return result;
}

}
