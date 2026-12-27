// SPDX-License-Identifier: GPL-3.0-or-later
#include <tad/focus.h>
#include <tad/dialogs.h>
#include <tad/fill.h>

#include <tad/icons.h>
#include <tad/popups.h>
#include <tad/shadow.h>
#include <tad/tokens.h>

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cmath>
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

std::string lower(std::string_view s) {
  std::string out(s);
  for (char& c : out)
    if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
  return out;
}

std::string trim(std::string_view s) {
  size_t a = 0, b = s.size();
  while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
  while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
  return std::string(s.substr(a, b - a));
}

float clampf(float v, float lo, float hi) {
  if (hi < lo) return lo;
  return std::max(lo, std::min(hi, v));
}

bool point_in(const Rect& r, const ImVec2& p) { return p.x >= r.x0 && p.x < r.x1 && p.y >= r.y0 && p.y < r.y1; }

void fill_rect(ImDrawList* dl, float x0, float y0, float x1, float y1, Color c) {
  fill::rect(dl, x0, y0, x1, y1, c);
}

void fill_border_solid(ImDrawList* dl, const Rect& r, Color c, float t) {
  fill::outline(dl, r, c, t);
}

std::vector<std::string> wrap_lines(ImFont* font, float size, std::string_view text, float max_w) {
  std::vector<std::string> lines;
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
      if (!line.empty() && text_width(font, size, candidate) > max_w) {
        lines.push_back(line);
        line = word;
      } else {
        line = candidate;
      }
      i = j;
    }
    if (!line.empty() || lines.empty()) lines.push_back(line);
    if (nl == std::string_view::npos) break;
    pos = nl + 1;
  }
  return lines;
}

void clamp_box(float& x, float& y, float w, float h, const Rect& viewport, float margin) {
  const float lo_x = viewport.x0 + margin;
  const float hi_x = viewport.x1 - margin - w;
  const float lo_y = viewport.y0 + margin;
  const float hi_y = viewport.y1 - margin - h;
  x = hi_x >= lo_x ? clampf(x, lo_x, hi_x) : viewport.x0;
  y = hi_y >= lo_y ? clampf(y, lo_y, hi_y) : viewport.y0;
}

void draw_modal_frame(ImDrawList* dl, const Rect& dialog, const Theme& theme, const Rect& header_rect,
                      const ColorTokens& c) {
  draw_shadow(dl, dialog, kTokens.shadow.popover_flat, theme);
  fill_rect(dl, dialog.x0, dialog.y0, dialog.x1, dialog.y1, c.panel);
  fill_rect(dl, header_rect.x0, header_rect.y0, header_rect.x1, header_rect.y1, c.module_header_bg);
}

void draw_header_title(ImDrawList* dl, const Rect& header_rect, std::string_view title, const Theme& theme,
                       const FontSet& fonts, const ColorTokens& c) {
  const float s = theme.scale();
  const float sz = theme.font_size(FontSize::Body);
  const std::string text = upper(title);
  const ImVec2 ts = text_size(fonts.ui_bold, sz, text);
  const float x = header_rect.x0 + 12.0f * s;
  const float y = header_rect.y0 + (header_rect.h() - ts.y) * 0.5f;
  dl->PushClipRect(ImVec2(header_rect.x0 + 6.0f * s, header_rect.y0),
                   ImVec2(header_rect.x1 - 6.0f * s, header_rect.y1), true);
  dl->AddText(fonts.ui_bold, sz, ImVec2(x, y), to_u32(c.module_header_text), text.c_str());
  dl->PopClipRect();
}

}

void open_dialog(DialogState& state) {
  state.open = true;
  state.request_focus = true;
  state.opening.arm();
}

void close_dialog(DialogState& state) {
  state.open = false;
  state.request_focus = false;
}

DialogResult draw_dialog(const char* id, DialogState& state, const DialogSpec& spec, const Theme& theme,
                         const FontSet& fonts, const Rect& viewport) {
  enable_nav();
  if (!state.open) return DialogResult::None;
  mark_popup_open();
  state.opening.update();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ColorTokens& c = theme.colors().color;
  const float s = theme.scale();
  const float border = kTokens.stroke.border * s;
  const std::string base(id);
  const float width = std::min(380.0f * s, viewport.w() * 0.92f);
  const float inner_w = width - 2.0f * border;
  const float sz_title = theme.font_size(FontSize::Body);
  const float title_band_h = border + line_h(sz_title) + 14.0f * s;
  const float sz_body = theme.font_size(FontSize::Body);
  const float body_line = sz_body * 1.45f;
  const std::string msg = spec.message;
  const auto lines = wrap_lines(fonts.ui, sz_body, msg, inner_w - 24.0f * s);
  const float message_h = float(lines.size()) * body_line;
  const float body_h = message_h + 28.0f * s;
  const float sz_btn = theme.font_size(FontSize::Micro);
  const float btn_h = line_h(sz_btn) + 8.0f * s;
  const float btn_gap = 8.0f * s;
  const float cancel_w = text_width(fonts.mono_bold, sz_btn, upper(spec.cancel_label)) + 18.0f * s;
  const float confirm_w = text_width(fonts.mono_bold, sz_btn, upper(spec.confirm_label)) + 18.0f * s;
  const float actions_h = btn_h + 20.0f * s + border;
  const float total_h = title_band_h + body_h + actions_h;
  const float x0 = viewport.x0 + (viewport.w() - width) * 0.5f;
  const float y0 = viewport.y0 + (viewport.h() - total_h) * 0.5f;
  const Rect dialog{x0, y0, x0 + width, y0 + total_h};
  const Rect header_rect{x0, y0, x0 + width, y0 + title_band_h};
  const Rect body_rect{x0 + border, y0 + title_band_h, x0 + width - border, y0 + title_band_h + body_h};
  const Rect actions_rect{x0 + border, body_rect.y1, x0 + width - border, body_rect.y1 + actions_h};
  pmo::gui::name_rect((base + "/backdrop").c_str(), viewport);
  fill_rect(dl, viewport.x0, viewport.y0, viewport.x1, viewport.y1, c.shadow_offset);
  pmo::gui::name_rect(id, dialog);
  pmo::gui::name_rect((base + "/header").c_str(), header_rect);
  pmo::gui::name_rect((base + "/body").c_str(), body_rect);
  const Rect message_rect{body_rect.x0 + 12.0f * s, body_rect.y0 + 14.0f * s, body_rect.x1 - 12.0f * s,
                          body_rect.y0 + 14.0f * s + message_h};
  pmo::gui::name_rect((base + "/message").c_str(), message_rect);
  draw_modal_frame(dl, dialog, theme, header_rect, c);
  draw_header_title(dl, header_rect, spec.title, theme, fonts, c);
  float my = message_rect.y0;
  dl->PushClipRect(ImVec2(body_rect.x0, body_rect.y0), ImVec2(body_rect.x1, body_rect.y1), true);
  for (const auto& line : lines) {
    dl->AddText(fonts.ui, sz_body, ImVec2(message_rect.x0, my), to_u32(c.ink), line.c_str());
    my += body_line;
  }
  dl->PopClipRect();
  fill_rect(dl, actions_rect.x0, actions_rect.y0, actions_rect.x1, actions_rect.y0 + border, c.border_subtle);
  const float by = actions_rect.y0 + 10.0f * s;
  const Rect confirm_rect{actions_rect.x1 - 12.0f * s - confirm_w, by, actions_rect.x1 - 12.0f * s, by + btn_h};
  const Rect cancel_rect{confirm_rect.x0 - btn_gap - cancel_w, by, confirm_rect.x0 - btn_gap, by + btn_h};
  const bool has_discard = !spec.discard_label.empty();
  const float discard_w = text_width(fonts.mono_bold, sz_btn, upper(spec.discard_label)) + 18.0f * s;
  const Rect discard_rect{cancel_rect.x0 - btn_gap - discard_w, by, cancel_rect.x0 - btn_gap, by + btn_h};
  const bool discard_pressed =
      has_discard && draw_button((base + "/discard").c_str(), discard_rect, spec.discard_label.c_str(),
                                 ButtonVariant::Secondary, theme, fonts, IconCategory::Ui, nullptr, true);
  if (state.request_focus) {
    ImGui::SetKeyboardFocusHere();
    state.request_focus = false;
  }
  const bool cancel_pressed =
      draw_button((base + "/cancel").c_str(), cancel_rect, spec.cancel_label.c_str(), ButtonVariant::Secondary, theme,
                  fonts, IconCategory::Ui, nullptr, true);
  const bool confirm_pressed =
      draw_button((base + "/confirm").c_str(), confirm_rect, spec.confirm_label.c_str(),
                  spec.danger ? ButtonVariant::Accent : ButtonVariant::Primary, theme, fonts, IconCategory::Ui,
                  nullptr, true);
  fill_border_solid(dl, dialog, c.border, border);
  DialogResult result = DialogResult::None;
  const bool may_press = !state.opening.holds_activation();
  if (cancel_pressed && may_press) result = DialogResult::Cancel;
  if (confirm_pressed && may_press) result = DialogResult::Confirm;
  if (discard_pressed && may_press) result = DialogResult::Discard;
  if (!spec.danger && !focus_ring_visible() && state.opening.enter(false))
    result = DialogResult::Confirm;
  if (state.opening.pressed(ImGuiKey_Escape)) result = DialogResult::Cancel;
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  if (state.opening.clicked() && !point_in(dialog, mouse)) result = DialogResult::Cancel;
  if (result != DialogResult::None) {
    close_dialog(state);
  }
  return result;
}

void open_folder_dialog(FolderDialogState& state, std::string_view current_path) {
  state.open = true;
  state.request_focus = true;
  state.opening.arm();
  state.invalid = false;
  state.path = std::string(current_path);
}

void close_folder_dialog(FolderDialogState& state) {
  state.open = false;
  state.request_focus = false;
  state.invalid = false;
}

FolderDialogResult draw_folder_dialog(const char* id, FolderDialogState& state, const Theme& theme,
                                      const FontSet& fonts, const Rect& viewport) {
  enable_nav();
  FolderDialogResult out;
  if (!state.open) return out;
  mark_popup_open();
  state.opening.update();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ColorTokens& c = theme.colors().color;
  const float s = theme.scale();
  const float border = kTokens.stroke.border * s;
  const std::string base(id);
  const float width = std::min(380.0f * s, viewport.w() * 0.92f);
  const float inner_w = width - 2.0f * border;
  const float content_w = inner_w - 24.0f * s;
  const float sz_title = theme.font_size(FontSize::Body);
  const float title_band_h = border + line_h(sz_title) + 14.0f * s;
  const float sz_body = theme.font_size(FontSize::Body);
  const float body_line = sz_body * 1.45f;
  const std::string message = "Select a preset library directory:";
  const auto lines = wrap_lines(fonts.ui, sz_body, message, content_w);
  const float message_h = float(lines.size()) * body_line;
  const float sz_label = theme.font_size(FontSize::Label);
  const float sz_micro = theme.font_size(FontSize::Micro);
  const float gap = 10.0f * s;
  const float input_h = line_h(sz_label) + 8.0f * s + 2.0f * border;
  const float quick_item_h = line_h(sz_label) + 8.0f * s + 2.0f * border;
  const float quick_gap = 4.0f * s;
  const float quick_h = 3.0f * quick_item_h + 2.0f * quick_gap;
  const float body_content_h = message_h + gap + input_h + gap + quick_h;
  const float body_h = body_content_h + 28.0f * s;
  const float btn_h = line_h(sz_micro) + 8.0f * s;
  const float btn_gap = 8.0f * s;
  const std::string cancel_label = "CANCEL";
  const std::string confirm_label = "SELECT FOLDER";
  const float cancel_w = text_width(fonts.mono_bold, sz_micro, cancel_label) + 18.0f * s;
  const float confirm_w = text_width(fonts.mono_bold, sz_micro, confirm_label) + 18.0f * s;
  const float actions_h = btn_h + 20.0f * s + border;
  const float total_h = title_band_h + body_h + actions_h;
  const float x0 = viewport.x0 + (viewport.w() - width) * 0.5f;
  const float y0 = viewport.y0 + (viewport.h() - total_h) * 0.5f;
  const Rect dialog{x0, y0, x0 + width, y0 + total_h};
  const Rect header_rect{x0, y0, x0 + width, y0 + title_band_h};
  const Rect body_rect{x0 + border, y0 + title_band_h, x0 + width - border, y0 + title_band_h + body_h};
  const Rect actions_rect{x0 + border, body_rect.y1, x0 + width - border, body_rect.y1 + actions_h};
  pmo::gui::name_rect((base + "/backdrop").c_str(), viewport);
  fill_rect(dl, viewport.x0, viewport.y0, viewport.x1, viewport.y1, c.shadow_offset);
  pmo::gui::name_rect(id, dialog);
  pmo::gui::name_rect((base + "/header").c_str(), header_rect);
  pmo::gui::name_rect((base + "/body").c_str(), body_rect);
  draw_modal_frame(dl, dialog, theme, header_rect, c);
  draw_header_title(dl, header_rect, "CHOOSE LIBRARY FOLDER", theme, fonts, c);
  const float content_x0 = body_rect.x0 + 12.0f * s;
  const float content_x1 = body_rect.x1 - 12.0f * s;
  float cy = body_rect.y0 + 14.0f * s;
  const Rect message_rect{content_x0, cy, content_x1, cy + message_h};
  pmo::gui::name_rect((base + "/message").c_str(), message_rect);
  dl->PushClipRect(ImVec2(body_rect.x0, body_rect.y0), ImVec2(body_rect.x1, body_rect.y1), true);
  for (const auto& line : lines) {
    dl->AddText(fonts.ui, sz_body, ImVec2(content_x0, cy), to_u32(c.ink), line.c_str());
    cy += body_line;
  }
  dl->PopClipRect();
  cy = message_rect.y1 + gap;
  const Rect path_rect{content_x0, cy, content_x1, cy + input_h};
  pmo::gui::name_rect((base + "/path").c_str(), path_rect);
  char buf[512] = {};
  const size_t ncopy = std::min<size_t>(state.path.size(), sizeof(buf) - 1);
  std::copy_n(state.path.data(), ncopy, buf);
  buf[ncopy] = '\0';
  ImGui::PushID(id);
  ImGui::PushFont(fonts.mono, sz_label);
  const float fh = ImGui::GetFontSize();
  const float pad_y = std::max(0.0f, (input_h - fh) * 0.5f - border);
  ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(6.0f * s, pad_y));
  ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
  fill::push_input_frame("##path_input", path_rect, c.panel, c.surface_elevated);
  ImGui::PushStyleColor(ImGuiCol_Text, to_vec4(state.invalid ? c.status_error : c.ink));
  ImGui::PushStyleColor(ImGuiCol_TextDisabled, to_vec4(c.ink_muted));
  ImGui::PushStyleColor(ImGuiCol_TextSelectedBg, to_vec4(c.accent));
  ImGui::PushStyleColor(ImGuiCol_NavCursor, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
  ImGui::SetCursorScreenPos(ImVec2(path_rect.x0, path_rect.y0));
  if (state.request_focus) {
    ImGui::SetKeyboardFocusHere();
    state.request_focus = false;
  }
  ImGui::SetNextItemWidth(path_rect.w());
  ImGui::InputText("##path_input", buf, sizeof buf, ImGuiInputTextFlags_AutoSelectAll);
  state.path = buf;
  ImGui::PopStyleColor(7);
  ImGui::PopStyleVar(2);
  ImGui::PopFont();
  ImGui::PopID();
  fill_border_solid(dl, path_rect, state.invalid ? c.status_error : c.border, border);
  pmo::gui::name_rect((base + "/path").c_str(), path_rect);
  cy += input_h + gap;
  const char* quick_dirs[3] = {"~/Documents/PM Orchestra", "~/Music/PM Orchestra Library", "/Users/Shared/PM Orchestra"};
  bool quick_clicked = false;
  std::string quick_value;
  for (int i = 0; i < 3; ++i) {
    const Rect qr{content_x0, cy + float(i) * (quick_item_h + quick_gap), content_x1,
                  cy + float(i) * (quick_item_h + quick_gap) + quick_item_h};
    pmo::gui::name_rect((base + "/quick/" + std::to_string(i)).c_str(), qr);
    bool pressed = false, hovered = false, focused = false;
    ImGui::PushID(id);
    ImGui::PushID(100 + i);
    ImGui::SetCursorScreenPos(ImVec2(qr.x0, qr.y0));
    pressed = ImGui::InvisibleButton("quick", ImVec2(qr.w(), qr.h()), ImGuiButtonFlags_EnableNav);
    hovered = ImGui::IsItemHovered();
    focused = keyboard_focused();
    ImGui::PopID();
    ImGui::PopID();
    const Color qbg = hovered || pressed ? c.button_primary_bg : c.panel;
    const Color qfg = hovered || pressed ? c.button_primary_text : c.ink;
    fill_rect(dl, qr.x0, qr.y0, qr.x1, qr.y1, qbg);
    const float icon_sz = 13.0f * s;
    const float ix = qr.x0 + 6.0f * s;
    const float iy = qr.y0 + (qr.h() - icon_sz) * 0.5f;
    IconAtlas::instance().draw(dl, IconCategory::Ui, "folder", ImVec2(ix, iy), icon_sz, to_u32(qfg),
                               ImGui::GetIO().DisplayFramebufferScale.x >= 1.5f ? 2.0f : 1.0f);
    const std::string text = quick_dirs[i];
    const ImVec2 ts = text_size(fonts.mono_bold, sz_label, text);
    dl->PushClipRect(ImVec2(qr.x0 + 6.0f * s, qr.y0), ImVec2(qr.x1 - 6.0f * s, qr.y1), true);
    dl->AddText(fonts.mono_bold, sz_label, ImVec2(ix + icon_sz + 8.0f * s, qr.y0 + (qr.h() - ts.y) * 0.5f),
                to_u32(qfg), text.c_str());
    dl->PopClipRect();
    if (focused) draw_focus_ring(dl, qr, theme);
    if (pressed) {
      quick_clicked = true;
      quick_value = quick_dirs[i];
    }
  }
  fill_rect(dl, actions_rect.x0, actions_rect.y0, actions_rect.x1, actions_rect.y0 + border, c.border_subtle);
  const float by = actions_rect.y0 + 10.0f * s;
  const Rect confirm_rect{actions_rect.x1 - 12.0f * s - confirm_w, by, actions_rect.x1 - 12.0f * s, by + btn_h};
  const Rect cancel_rect{confirm_rect.x0 - btn_gap - cancel_w, by, confirm_rect.x0 - btn_gap, by + btn_h};
  const bool cancel_pressed =
      draw_button((base + "/cancel").c_str(), cancel_rect, cancel_label.c_str(), ButtonVariant::Secondary, theme, fonts,
                  IconCategory::Ui, nullptr, true);
  const bool confirm_pressed =
      draw_button((base + "/confirm").c_str(), confirm_rect, confirm_label.c_str(), ButtonVariant::Primary, theme,
                  fonts, IconCategory::Ui, nullptr, true);
  fill_border_solid(dl, dialog, c.border, border);

  const bool may_press = !state.opening.holds_activation();
  if (quick_clicked && may_press) {
    state.path = quick_value;
    state.invalid = false;
  }
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  if (state.opening.pressed(ImGuiKey_Escape)) {
    close_folder_dialog(state);
    out.result = DialogResult::Cancel;
    return out;
  }
  if ((cancel_pressed && may_press) || (state.opening.clicked() && !point_in(dialog, mouse))) {
    close_folder_dialog(state);
    out.result = DialogResult::Cancel;
    return out;
  }
  if (confirm_pressed && may_press) {
    const std::string trimmed = trim(state.path);
    if (trimmed.empty()) {
      state.invalid = true;
    } else {
      out.result = DialogResult::Confirm;
      out.path = trimmed;
      close_folder_dialog(state);
      return out;
    }
  }
  return out;
}

void open_add_module_modal(AddModuleModalState& state, float x, float y) {
  state.open = true;
  state.request_focus = true;
  state.opening.arm();
  state.search.clear();
  state.active = 0;
  state.scroll = 0.0f;
  state.x = x;
  state.y = y;
}

void close_add_module_modal(AddModuleModalState& state) {
  state.open = false;
  state.request_focus = false;
  state.search.clear();
  state.active = 0;
  state.scroll = 0.0f;
}

std::string draw_add_module_modal(const char* id, AddModuleModalState& state, const std::vector<AddModuleItem>& items,
                                  const Theme& theme, const FontSet& fonts, const Rect& viewport) {
  enable_nav();
  if (!state.open) return std::string();
  mark_popup_open();
  state.opening.update();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ColorTokens& c = theme.colors().color;
  const float s = theme.scale();
  const float border = kTokens.stroke.border * s;
  const std::string base(id);
  const float width = 252.0f * s;
  const float sz_title = theme.font_size(FontSize::Label);
  const float sz_input = theme.font_size(FontSize::Label);
  const float sz_group = theme.font_size(FontSize::Micro);
  const float sz_item = theme.font_size(FontSize::Label);
  const float header_h = line_h(sz_title) + 10.0f * s;
  const float input_h = line_h(sz_input) + 10.0f * s + 2.0f * border;
  const float search_pad = 8.0f * s;
  const float search_wrap_h = search_pad * 2.0f + input_h;
  const float list_pad_x = 8.0f * s;
  const float list_pad_top = 6.0f * s;
  const float list_pad_bottom = 8.0f * s;
  const float row_gap = 4.0f * s;
  const float group_h = line_h(sz_group) + 3.0f * s;
  const float item_h = line_h(sz_item) + 8.0f * s + 2.0f * border;
  const float empty_h = line_h(sz_group) + 24.0f * s;
  const float max_h = 400.0f * s;

  struct Group {
    std::string name;
    std::vector<int> items;
  };
  struct Row {
    bool group = false;
    int item = -1;
    int group_index = -1;
    float y = 0.0f;
    float h = 0.0f;
  };
  auto build = [&](const std::string& query_lower, std::vector<Group>& groups, std::vector<int>& flat_items,
                   std::vector<Row>& rows, float& content_h) {
    groups.clear();
    flat_items.clear();
    rows.clear();
    for (int i = 0; i < int(items.size()); ++i) {
      const AddModuleItem& it = items[size_t(i)];
      if (!query_lower.empty()) {
        if (lower(it.title).find(query_lower) == std::string::npos &&
            lower(it.id).find(query_lower) == std::string::npos &&
            lower(it.group).find(query_lower) == std::string::npos)
          continue;
      }
      int gi = -1;
      for (size_t g = 0; g < groups.size(); ++g)
        if (groups[g].name == it.group) {
          gi = int(g);
          break;
        }
      if (gi < 0) {
        groups.push_back({it.group, {}});
        gi = int(groups.size()) - 1;
      }
      groups[size_t(gi)].items.push_back(i);
    }
    float y = list_pad_top;
    int flat = 0;
    for (size_t g = 0; g < groups.size(); ++g) {
      Row gr;
      gr.group = true;
      gr.group_index = int(g);
      gr.y = y;
      gr.h = group_h;
      rows.push_back(gr);
      y += group_h + row_gap;
      for (int item_idx : groups[g].items) {
        Row ir;
        ir.group = false;
        ir.item = flat++;
        ir.y = y;
        ir.h = item_h;
        rows.push_back(ir);
        flat_items.push_back(item_idx);
        y += item_h + row_gap;
      }
    }
    if (!rows.empty()) y -= row_gap;
    if (rows.empty()) {
      content_h = list_pad_top + empty_h + list_pad_bottom;
    } else {
      content_h = y + list_pad_bottom;
    }
  };

  std::vector<Group> groups;
  std::vector<int> flat_items;
  std::vector<Row> rows;
  float list_content_h = 0.0f;
  build(lower(trim(state.search)), groups, flat_items, rows, list_content_h);
  const float max_list_h = std::max(0.0f, max_h - 2.0f * border - header_h - search_wrap_h);
  const float list_h = std::min(list_content_h, max_list_h);
  const float modal_h = 2.0f * border + header_h + search_wrap_h + list_h;
  float x = state.x;
  float y = state.y;
  clamp_box(x, y, width, modal_h, viewport, 12.0f * s);
  const Rect modal{x, y, x + width, y + modal_h};
  pmo::gui::name_rect(id, modal);
  const float inner_x0 = modal.x0 + border;
  const float inner_x1 = modal.x1 - border;
  const float inner_y0 = modal.y0 + border;
  const Rect header_rect{inner_x0, inner_y0, inner_x1, inner_y0 + header_h};
  const float search_y = header_rect.y1;
  const Rect search_input{inner_x0 + search_pad, search_y + search_pad, inner_x1 - search_pad,
                          search_y + search_pad + input_h};
  const float list_y = search_y + search_wrap_h;
  const Rect list_rect{inner_x0, list_y, inner_x1, list_y + list_h};
  pmo::gui::name_rect((base + "/header").c_str(), header_rect);
  pmo::gui::name_rect((base + "/search").c_str(), search_input);
  pmo::gui::name_rect((base + "/list").c_str(), list_rect);

  draw_shadow(dl, modal, kTokens.shadow.popover_flat, theme);
  fill_rect(dl, modal.x0, modal.y0, modal.x1, modal.y1, c.panel);
  fill_rect(dl, header_rect.x0, header_rect.y0, header_rect.x1, header_rect.y1, c.module_header_bg);
  const std::string title = "ADD MODULE";
  {
    const ImVec2 ts = text_size(fonts.ui_bold, sz_title, title);
    dl->PushClipRect(ImVec2(header_rect.x0 + 6.0f * s, header_rect.y0),
                     ImVec2(header_rect.x1 - 6.0f * s, header_rect.y1), true);
    dl->AddText(fonts.ui_bold, sz_title, ImVec2(header_rect.x0 + 10.0f * s, header_rect.y0 + (header_rect.h() - ts.y) * 0.5f),
                to_u32(c.module_header_text), title.c_str());
    dl->PopClipRect();
  }
  fill_rect(dl, inner_x0, search_y + search_wrap_h - kTokens.stroke.hairline * s, inner_x1, search_y + search_wrap_h,
            c.border_subtle);
  char search_buf[128] = {};
  const size_t scopy = std::min<size_t>(state.search.size(), sizeof(search_buf) - 1);
  std::copy_n(state.search.data(), scopy, search_buf);
  search_buf[scopy] = '\0';
  ImGui::PushID(id);
  ImGui::PushFont(fonts.mono, sz_input);
  ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.0f * s, 5.0f * s));
  ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
  fill::push_input_frame("##search", {search_input.x0, search_input.y0, search_input.x1,
                                      search_input.y0 + ImGui::GetFrameHeight()},
                         c.panel, c.surface_elevated);
  ImGui::PushStyleColor(ImGuiCol_Text, to_vec4(c.ink));
  ImGui::PushStyleColor(ImGuiCol_TextDisabled, to_vec4(c.ink_muted));
  ImGui::PushStyleColor(ImGuiCol_TextSelectedBg, to_vec4(c.accent));
  ImGui::PushStyleColor(ImGuiCol_NavCursor, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
  ImGui::SetCursorScreenPos(ImVec2(search_input.x0, search_input.y0));
  if (state.request_focus) {
    ImGui::SetKeyboardFocusHere();
    state.request_focus = false;
  }
  ImGui::SetNextItemWidth(search_input.w());
  const bool input_return = ImGui::InputTextWithHint("##search", "SEARCH MODULES...", search_buf, sizeof search_buf,
                                                     ImGuiInputTextFlags_EnterReturnsTrue);
  const bool search_changed = ImGui::IsItemEdited();
  fill::item_outline(c.border, border);
  state.search = search_buf;
  ImGui::PopStyleColor(7);
  ImGui::PopStyleVar(2);
  ImGui::PopFont();
  ImGui::PopID();
  if (search_changed) {
    state.active = 0;
    state.scroll = 0.0f;
    build(lower(trim(state.search)), groups, flat_items, rows, list_content_h);
  }
  const int active_before = state.active;
  const int flat_count = int(flat_items.size());

  const bool opener_held = state.opening.holds_activation();
  if (input_return && opener_held) state.request_focus = true;
  const bool enter = !opener_held && (input_return || state.opening.enter());
  if (ImGui::IsKeyPressed(ImGuiKey_UpArrow) && flat_count > 0) state.active = std::max(0, state.active - 1);
  if (ImGui::IsKeyPressed(ImGuiKey_DownArrow) && flat_count > 0) state.active = std::min(flat_count - 1, state.active + 1);
  if (flat_count == 0) state.active = 0;
  else state.active = std::clamp(state.active, 0, flat_count - 1);

  const float max_scroll = std::max(0.0f, list_content_h - list_h);
  if (flat_count > 0 && (search_changed || state.active != active_before)) {
    for (size_t ri = 0; ri < rows.size(); ++ri) {
      const Row& row = rows[ri];
      if (row.group || row.item != state.active) continue;
      float top = row.y;
      if (ri > 0 && rows[ri - 1].group) top = rows[ri - 1].y - (ri == 1 ? list_pad_top : 0.0f);
      if (top < state.scroll) state.scroll = top;
      if (row.y + row.h + list_pad_bottom > state.scroll + list_h)
        state.scroll = row.y + row.h + list_pad_bottom - list_h;
      break;
    }
  }
  state.scroll = std::max(0.0f, std::min(max_scroll, state.scroll));
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  if (point_in(list_rect, mouse) && ImGui::GetIO().MouseWheel != 0.0f) {
    state.scroll -= ImGui::GetIO().MouseWheel * item_h;
    state.scroll = std::max(0.0f, std::min(max_scroll, state.scroll));
  }

  std::string picked;
  bool picked_this_frame = false;
  if (state.opening.pressed(ImGuiKey_Escape) || state.opening.pressed(ImGuiKey_Tab)) {
    close_add_module_modal(state);
    return std::string();
  }
  if (enter && flat_count > 0) {
    picked = items[size_t(flat_items[size_t(state.active)])].id;
    picked_this_frame = true;
  } else if (state.opening.clicked()) {
    for (const Row& row : rows) {
      if (row.group) continue;
      const float ry0 = list_y - state.scroll + row.y;
      const Rect ir{inner_x0 + list_pad_x, ry0, inner_x1 - list_pad_x, ry0 + row.h};
      if (ry0 + row.h > list_y && ry0 < list_y + list_h && point_in(ir, mouse)) {
        picked = items[size_t(flat_items[size_t(row.item)])].id;
        picked_this_frame = true;
        break;
      }
    }
    if (!picked_this_frame && !point_in(modal, mouse)) {
      close_add_module_modal(state);
      return std::string();
    }
  }

  if (rows.empty()) {
    const Rect er{inner_x0 + list_pad_x + 12.0f * s, list_y + list_pad_top, inner_x1 - list_pad_x - 12.0f * s,
                  list_y + list_pad_top + line_h(sz_group) + 24.0f * s};
    pmo::gui::name_rect((base + "/empty").c_str(), er);
    const std::string text = "NO MATCHING MODULES";
    dl->AddText(fonts.mono, sz_group, ImVec2(er.x0 + 12.0f * s, er.y0 + 12.0f * s), to_u32(c.ink_muted), text.c_str());
  } else {
    dl->PushClipRect(ImVec2(list_rect.x0, list_rect.y0), ImVec2(list_rect.x1, list_rect.y1), true);
    int hovered_item = -1;
    bool click_hovered = false;
    for (const Row& row : rows) {
      const float ry0 = list_y - state.scroll + row.y;
      const float ry1 = ry0 + row.h;
      if (ry1 <= list_y || ry0 >= list_y + list_h) continue;
      if (row.group) {
        const Rect gr{inner_x0 + list_pad_x, ry0, inner_x1 - list_pad_x, ry1};
        pmo::gui::name_rect((base + "/group/" + std::to_string(row.group_index)).c_str(), gr);
        const std::string gname = upper(groups[size_t(row.group_index)].name);
        fill_rect(dl, gr.x0, ry1 - kTokens.stroke.hairline * s, gr.x1, ry1, c.border_subtle);
        dl->PushClipRect(ImVec2(gr.x0, gr.y0), ImVec2(gr.x1, gr.y1), true);
        dl->AddText(fonts.mono_bold, sz_group, ImVec2(gr.x0, ry0 + 1.0f * s), to_u32(c.ink_muted), gname.c_str());
        dl->PopClipRect();
      } else {
        const AddModuleItem& item = items[size_t(flat_items[size_t(row.item)])];
        const Rect ir{inner_x0 + list_pad_x, ry0, inner_x1 - list_pad_x, ry1};
        const bool hovered = point_in(ir, mouse) && point_in(list_rect, mouse);
        if (hovered) {
          hovered_item = row.item;
          if (state.opening.clicked()) click_hovered = true;
        }
        const bool active_row = row.item == state.active;
        if (active_row) {
          pmo::gui::name_rect((base + "/item/" + item.id).c_str(), ir);
          const Color bg = c.button_primary_bg;
          const Color fg = c.button_primary_text;
          fill_rect(dl, ir.x0, ir.y0, ir.x1, ir.y1, bg);
          const float icon_sz = 13.0f * s;
          float tx = ir.x0 + 6.0f * s;
          if (!item.icon.empty()) {
            IconAtlas::instance().draw(dl, IconCategory::Modules, item.icon.c_str(),
                                       ImVec2(tx, ir.y0 + (ir.h() - icon_sz) * 0.5f), icon_sz, to_u32(fg),
                                       ImGui::GetIO().DisplayFramebufferScale.x >= 1.5f ? 2.0f : 1.0f);
            tx += icon_sz + 8.0f * s;
          }
          const std::string text = upper(item.title);
          const ImVec2 ts = text_size(fonts.mono_bold, sz_item, text);
          dl->PushClipRect(ImVec2(ir.x0 + 4.0f * s, ir.y0), ImVec2(ir.x1 - 4.0f * s, ir.y1), true);
          dl->AddText(fonts.mono_bold, sz_item, ImVec2(tx, ir.y0 + (ir.h() - ts.y) * 0.5f), to_u32(fg), text.c_str());
          dl->PopClipRect();
        } else {
          pmo::gui::name_rect((base + "/item/" + item.id).c_str(), ir);
          const float icon_sz = 13.0f * s;
          float tx = ir.x0 + 6.0f * s;
          if (!item.icon.empty()) {
            IconAtlas::instance().draw(dl, IconCategory::Modules, item.icon.c_str(),
                                       ImVec2(tx, ir.y0 + (ir.h() - icon_sz) * 0.5f), icon_sz, to_u32(c.ink),
                                       ImGui::GetIO().DisplayFramebufferScale.x >= 1.5f ? 2.0f : 1.0f);
            tx += icon_sz + 8.0f * s;
          }
          const std::string text = upper(item.title);
          const ImVec2 ts = text_size(fonts.mono_bold, sz_item, text);
          dl->PushClipRect(ImVec2(ir.x0 + 4.0f * s, ir.y0), ImVec2(ir.x1 - 4.0f * s, ir.y1), true);
          dl->AddText(fonts.mono_bold, sz_item, ImVec2(tx, ir.y0 + (ir.h() - ts.y) * 0.5f), to_u32(c.ink), text.c_str());
          dl->PopClipRect();
        }
      }
    }
    dl->PopClipRect();
    if (hovered_item >= 0 && (ImGui::GetIO().MouseDelta.x != 0.0f || ImGui::GetIO().MouseDelta.y != 0.0f))
      state.active = hovered_item;
    if (click_hovered && !picked_this_frame) {
      for (const Row& row : rows) {
        if (row.group || row.item != hovered_item) continue;
        picked = items[size_t(flat_items[size_t(row.item)])].id;
        picked_this_frame = true;
        break;
      }
    }
  }
  fill_border_solid(dl, modal, c.border, border);
  if (picked_this_frame) {
    close_add_module_modal(state);
    return picked;
  }
  return std::string();
}

}
