// SPDX-License-Identifier: GPL-3.0-or-later
#include "gallery.h"

#include <imgui.h>
#include <tad/icons.h>
#include <tad/tokens.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace t2btest {

using pmo::ui::ButtonVariant;
using pmo::ui::Color;
using pmo::ui::ColorTokens;
using pmo::ui::FontSet;
using pmo::ui::FontSize;
using pmo::ui::IconCategory;
using pmo::ui::Rect;
using pmo::ui::Theme;
using pmo::ui::to_u32;

namespace {

float line_h(float size) { return size * 1.35f; }

float text_w(ImFont* font, float size, std::string_view text) {
  return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.data(), text.data() + text.size()).x;
}

std::string upper(std::string_view s) {
  std::string out(s);
  for (char& c : out)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  return out;
}

std::vector<std::string> wrap_words(ImFont* font, float size, std::string_view text, float max_w) {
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
    if (!line.empty() && text_w(font, size, candidate) > max_w) {
      lines.push_back(line);
      line = word;
    } else {
      line = candidate;
    }
    i = j;
    while (i < text.size() && text[i] == ' ') ++i;
  }
  if (!line.empty()) lines.push_back(line);
  if (lines.empty()) lines.push_back("");
  return lines;
}

float caption_height(const Theme& theme, const FontSet& fonts, std::string_view text, float max_w) {
  const float sz = theme.font_size(FontSize::Label);
  const auto lines = wrap_words(fonts.ui_bold, sz, upper(text), max_w);
  return float(lines.size()) * line_h(sz);
}

void draw_caption(ImDrawList* dl, const Theme& theme, const FontSet& fonts, const ColorTokens& c, const std::string& key,
                  std::string_view text, float x, float y, float max_w) {
  const float sz = theme.font_size(FontSize::Label);
  const auto lines = wrap_words(fonts.ui_bold, sz, upper(text), max_w);
  const float lh = line_h(sz);
  float max_line = 0.0f;
  for (size_t i = 0; i < lines.size(); ++i) {
    max_line = std::max(max_line, text_w(fonts.ui_bold, sz, lines[i]));
    dl->AddText(fonts.ui_bold, sz, ImVec2(x, y + float(i) * lh), to_u32(c.ink_muted), lines[i].c_str());
  }
  pmo::gui::name_rect(("gallery/caption/" + key).c_str(), {x, y, x + max_line, y + float(lines.size()) * lh});
}

struct Tile {
  std::string key;
  std::string caption;
  float widget_h = 0.0f;
  std::function<void(float x, float y, float w)> draw;
};

void layout_column(ImDrawList* dl, const Theme& theme, const FontSet& fonts, const ColorTokens& c,
                   const std::vector<Tile>& tiles, float x, float y0, float y1, float col_w, float min_gap) {
  float total = 0.0f;
  for (const Tile& t : tiles) total += caption_height(theme, fonts, t.caption, col_w) + 4.0f + t.widget_h;
  const float avail = y1 - y0;
  float gap = min_gap;
  if (tiles.size() > 1) gap = std::max(min_gap, (avail - total) / float(tiles.size() - 1));
  float y = y0;
  for (const Tile& t : tiles) {
    const float ch = caption_height(theme, fonts, t.caption, col_w);
    draw_caption(dl, theme, fonts, c, t.key, t.caption, x, y, col_w);
    y += ch + 4.0f;
    t.draw(x, y, col_w);
    y += t.widget_h + gap;
  }
}

void draw_glyph_box(ImDrawList* dl, const Theme& theme, const ColorTokens& c, const char* name,
                    const pmo::ui::Glyph& g, float x, float y, float size) {
  const float s = theme.scale();
  const float dx = float(pmo::ui::kTokens.shadow.element_flat.dx) * s;
  const float dy = float(pmo::ui::kTokens.shadow.element_flat.dy) * s;
  dl->AddRectFilled(ImVec2(x + dx, y + dy), ImVec2(x + size + dx, y + size + dy), to_u32(c.shadow_offset));
  dl->AddRectFilled(ImVec2(x, y), ImVec2(x + size, y + size), to_u32(c.bg));
  dl->AddRect(ImVec2(x, y), ImVec2(x + size, y + size), to_u32(c.border), 0.0f, 0, pmo::ui::kTokens.stroke.border * s);
  const float pad = 18.0f * s;
  pmo::ui::draw_glyph(dl, g, x + pad, y + pad, x + size - pad, y + size - pad, to_u32(c.ink), to_u32(c.accent),
                      pmo::ui::kTokens.stroke.glyph_default * s);
  pmo::gui::name_rect(name, {x, y, x + size, y + size});
}

const std::vector<std::array<const char*, 4>>& context_items_data() {
  static const std::vector<std::array<const char*, 4>> data = {
      {"ADD MODULE", "SHIFT+D", "0", "0"},
      {"", "", "1", "0"},
      {"BYPASS MODULE", "D", "0", "0"},
      {"DELETE MODULE", "X", "0", "1"},
  };
  return data;
}

std::vector<pmo::ui::MenuItem> make_context_items() {
  std::vector<pmo::ui::MenuItem> items;
  for (const auto& d : context_items_data()) {
    pmo::ui::MenuItem it;
    it.label = d[0];
    it.shortcut = d[1];
    it.separator = d[2][0] == '1';
    it.danger = d[3][0] == '1';
    items.push_back(it);
  }
  return items;
}

void draw_page_popups(GalleryState& state, int width, int height) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  Theme& theme = state.theme;
  FontSet& fonts = state.fonts;
  const ColorTokens& c = theme.colors().color;
  const float s = theme.scale();
  const float t = 10.0f * s;
  const float w = float(width);

  dl->AddRectFilled(ImVec2(0, 0), ImVec2(float(width), float(height)), to_u32(c.bg));

  const float margin = (width >= 1000 ? 16.0f : 8.0f) * s;
  const float gap = (width >= 1000 ? 16.0f : 8.0f) * s;
  const float col_w = (w - 2.0f * margin - 2.0f * gap) / 3.0f;
  const float top = 30.0f * s;
  const float bottom = float(height) - margin;

  {
    const std::string title = "T2B WIDGET GALLERY · POPUPS & CONTROLS";
    const float sz = theme.font_size(FontSize::Label);
    dl->AddText(fonts.ui_bold, sz, ImVec2(margin, 7.0f * s), to_u32(c.ink), title.c_str());
    const std::string status = upper(std::string(theme.mode() == pmo::ui::ThemeMode::Light ? "LIGHT" : "DARK")) + " · " +
                               theme.accent_hex() + " · " + std::to_string(theme.scale_percent()) + "%";
    const float sw = text_w(fonts.mono, t, status);
    dl->AddText(fonts.mono, t, ImVec2(w - margin - sw, 8.0f * s), to_u32(c.ink_muted), status.c_str());
  }

  std::vector<Tile> col1;
  std::vector<Tile> col2;
  std::vector<Tile> col3;

  col1.push_back({"buttons", "BUTTONS · PRIMARY (FOCUS) / SECONDARY / ACCENT / DISABLED", (16.0f * s) + 8.0f * s,
                  [&state, s](float x, float y, float cw) {
                    const float bw = (cw - 3.0f * 6.0f * s) / 4.0f;
                    const float bh = 16.0f * s + 8.0f * s;
                    const ButtonVariant variants[4] = {ButtonVariant::Primary, ButtonVariant::Secondary,
                                                       ButtonVariant::Accent, ButtonVariant::Disabled};
                    const char* labels[4] = {"PRIMARY", "SECONDARY", "ACCENT", "DISABLED"};
                    const char* ids[4] = {"g/button/primary", "g/button/secondary", "g/button/accent",
                                          "g/button/disabled"};
                    for (int i = 0; i < 4; ++i)
                      if (pmo::ui::draw_button(ids[i], {x + float(i) * (bw + 6.0f * s), y, x + float(i) * (bw + 6.0f * s) + bw,
                                                        y + bh},
                                               labels[i], variants[i], state.theme, state.fonts))
                        ++state.button_clicks;
                  }});
  col1.push_back({"checkboxes", "CHECKBOXES · UNCHECKED / CHECKED / DISABLED", 3.0f * 18.0f * s + 2.0f * 4.0f * s,
                  [&state, s](float x, float y, float cw) {
                    const float rh = 18.0f * s;
                    pmo::ui::draw_checkbox("g/check/unchecked", {x, y, x + cw, y + rh}, "UNCHECKED",
                                           &state.check_unchecked, state.theme, state.fonts);
                    pmo::ui::draw_checkbox("g/check/checked", {x, y + rh + 4.0f * s, x + cw, y + 2.0f * rh + 4.0f * s},
                                           "CHECKED", &state.check_checked, state.theme, state.fonts);
                    pmo::ui::draw_checkbox("g/check/disabled",
                                           {x, y + 2.0f * rh + 8.0f * s, x + cw, y + 3.0f * rh + 8.0f * s},
                                           "DISABLED", &state.check_disabled, state.theme, state.fonts, true);
                  }});
  col1.push_back({"switchers", "SWITCHERS · ACTIVE / DISABLED", 24.0f * s + 6.0f * s + 20.0f * s,
                  [&state, s](float x, float y, float cw) {
                    pmo::ui::draw_switcher("g/switcher/main", {x, y, x + cw, y + 24.0f * s}, {"LOW", "MID", "HIGH"},
                                           &state.switcher_main, state.theme, state.fonts);
                    pmo::ui::draw_switcher("g/switcher/disabled",
                                           {x, y + 30.0f * s, x + cw, y + 50.0f * s}, {"LOW", "MID", "HIGH"},
                                           &state.switcher_disabled, state.theme, state.fonts, true, true);
                  }});
  col1.push_back({"steppers", "STEPPERS · NUMBER / CHOICES / DISABLED", 3.0f * 24.0f * s + 2.0f * 6.0f * s,
                  [&state, s](float x, float y, float cw) {
                    const std::vector<std::string> choices{"1/4", "1/8", "1/16"};
                    pmo::ui::draw_stepper("g/stepper/number", {x, y, x + cw, y + 24.0f * s}, &state.stepper_number, 1, 64,
                                          state.stepper_number_state, state.theme, state.fonts);
                    pmo::ui::draw_stepper("g/stepper/choices",
                                          {x, y + 30.0f * s, x + cw, y + 54.0f * s}, &state.stepper_choice, 0, 2,
                                          state.stepper_choice_state, state.theme, state.fonts, &choices);
                    pmo::ui::draw_stepper("g/stepper/disabled",
                                          {x, y + 60.0f * s, x + cw, y + 84.0f * s}, &state.stepper_disabled, 1, 7,
                                          state.stepper_disabled_state, state.theme, state.fonts, nullptr, true);
                  }});
  col1.push_back({"dropdown_closed", "DROPDOWNS · CLOSED / DISABLED", 2.0f * 24.0f * s + 6.0f * s,
                  [&state, s](float x, float y, float cw) {
                    const std::vector<std::string> shapes{"SINE", "TRIANGLE", "SAW", "SQUARE", "S&H", "SMOOTH"};
                    pmo::ui::draw_dropdown("g/dropdown/closed", {x, y, x + cw, y + 24.0f * s}, shapes,
                                           &state.dropdown_closed, state.dropdown_closed_state, state.theme, state.fonts,
                                           {0, 0, float(100000), float(100000)});
                    pmo::ui::draw_dropdown("g/dropdown/disabled",
                                           {x, y + 30.0f * s, x + cw, y + 54.0f * s}, shapes, &state.dropdown_disabled,
                                           state.dropdown_disabled_state, state.theme, state.fonts,
                                           {0, 0, float(100000), float(100000)}, true);
                  }});

  const bool wide = width >= 1000;
  if (wide) {
    col1.push_back({"stepper_invalid", "STEPPER · INVALID TYPED VALUE", 24.0f * s,
                    [&state](float x, float y, float cw) {
                      pmo::ui::draw_stepper("g/stepper/invalid", {x, y, x + cw, y + 24.0f}, &state.stepper_invalid, 1,
                                            64, state.stepper_invalid_state, state.theme, state.fonts);
                    }});
    col1.push_back({"buttons_compact", "BUTTONS · COMPACT WITH ICON", 24.0f * s,
                    [&state](float x, float y, float cw) {
                      const float bw = (cw - 8.0f) * 0.5f;
                      pmo::ui::draw_button("g/button/compact_save", {x, y, x + bw, y + 24.0f}, "SAVE",
                                           ButtonVariant::Secondary, state.theme, state.fonts, IconCategory::Ui, "save",
                                           true);
                      pmo::ui::draw_button("g/button/compact_delete", {x + bw + 8.0f, y, x + cw, y + 24.0f}, "DELETE",
                                           ButtonVariant::Accent, state.theme, state.fonts, IconCategory::Ui, "delete",
                                           true);
                    }});
  }
  col2.push_back({"dropdown_open", "DROPDOWN · OPEN / ACTIVE OPTION", 178.0f * s,
                  [&state, s](float x, float y, float cw) {
                    const std::vector<std::string> shapes{"SINE", "TRIANGLE", "SAW", "SQUARE", "S&H", "SMOOTH"};
                    pmo::ui::draw_dropdown("g/dropdown/open", {x, y, x + cw, y + 24.0f * s}, shapes,
                                           &state.dropdown_open, state.dropdown_open_state, state.theme, state.fonts,
                                           {0, 0, 100000, 100000});
                  }});
  col2.push_back({"dropdown_twenty", "DROPDOWN · 20 ENTRIES SCROLL", 24.0f * s + 2.0f * s + 220.0f * s,
                  [&state, s](float x, float y, float cw) {
                    const std::vector<std::string> divs{"1/32T", "1/32", "1/16T", "1/32.", "1/16", "1/8T", "1/16.",
                                                        "1/8",  "1/4T", "1/8.",  "1/4",   "1/2T", "1/4.", "1/2",
                                                        "1T",   "1/2.", "1",     "1.",    "2 BARS", "4 BARS"};
                    pmo::ui::draw_dropdown("g/dropdown/twenty", {x, y, x + cw, y + 24.0f * s}, divs,
                                           &state.dropdown_twenty, state.dropdown_twenty_state, state.theme,
                                           state.fonts, {0, 0, 100000, 100000});
                  }});

  if (wide) {
    col2.push_back({"dropdown_icons", "DROPDOWN · OPTION ICONS", 178.0f * s,
                    [&state](float x, float y, float cw) {
                      const std::vector<std::string> shapes{"SINE", "TRIANGLE", "SAW", "SQUARE", "S&H", "SMOOTH"};
                      const std::vector<std::string> icons{"sine", "triangle", "saw", "square", "sample-and-hold",
                                                           "smooth-random"};
                      pmo::ui::draw_dropdown("g/dropdown/icons", {x, y, x + cw, y + 24.0f}, shapes,
                                             &state.dropdown_icons, state.dropdown_icons_state, state.theme,
                                             state.fonts, {0, 0, 100000, 100000}, false, &icons, IconCategory::Lfo);
                    }});
  }
  col3.push_back({"color_picker", "ACCENT COLOUR PICKER · SV / HUE / SWATCHES / HEX", 250.0f * s,
                  [&state, s](float x, float y, float cw) {
                    const float pw = 224.0f * s;
                    const float px = x + std::max(0.0f, (cw - pw) * 0.5f);
                    pmo::ui::draw_color_picker("g/color", px, y, state.color, gallery_swatches(), state.theme,
                                               state.fonts, {x - 12.0f * s, y - 12.0f * s, x + cw + 12.0f * s,
                                                             y + 262.0f * s});
                  }});
  col3.push_back({"context_menu", "CONTEXT MENU · SHORTCUT / SEPARATOR / DANGER", 100.0f * s,
                  [&state, s](float x, float y, float cw) {
                    state.context.open = true;
                    state.context.x = x;
                    state.context.y = y;
                    pmo::ui::draw_context_menu("g/context", state.context, make_context_items(), state.theme,
                                               state.fonts, {x - 12.0f * s, y - 12.0f * s, x + cw + 12.0f * s,
                                                             y + 112.0f * s});
                  }});
  col3.push_back({"tooltip", "TOOLTIP · MULTILINE", 48.0f * s,
                  [&state, s](float x, float y, float cw) {
                    place_tooltip(state.tooltip, "FREEZE: LOCKS NON-EXPOSED\nPARAMETERS TO CONSTANTS", x, y, state.theme,
                                  state.fonts, {x - 12.0f * s, y - 12.0f * s, x + cw + 12.0f * s, y + 64.0f * s});
                    pmo::ui::draw_tooltip_box("g/tooltip", state.tooltip, state.theme, state.fonts);
                  }});
  if (wide) {
    col3.push_back({"switcher_compact", "SWITCHER · COMPACT", 20.0f * s,
                    [&state](float x, float y, float cw) {
                      pmo::ui::draw_switcher("g/switcher/compact", {x, y, x + cw, y + 20.0f}, {"POLY", "MONO"},
                                             &state.switcher_compact, state.theme, state.fonts, true);
                    }});
    col3.push_back({"tooltip_edge", "TOOLTIP · EDGE CLAMPED", 48.0f * s,
                    [&state, s](float x, float y, float cw) {
                      place_tooltip(state.tooltip_edge, "CLAMPED TO VIEWPORT EDGE", x + cw - 4.0f * s, y + 10.0f * s,
                                    state.theme, state.fonts,
                                    {x - 4.0f * s, y - 12.0f * s, x + cw + 4.0f * s, y + 64.0f * s});
                      pmo::ui::draw_tooltip_box("g/tooltip_edge", state.tooltip_edge, state.theme, state.fonts);
                    }});
  }

  const float min_gap = 8.0f * s;
  layout_column(dl, theme, fonts, c, col1, margin, top, bottom, col_w, min_gap);
  layout_column(dl, theme, fonts, c, col2, margin + col_w + gap, top, bottom, col_w, min_gap);
  layout_column(dl, theme, fonts, c, col3, margin + 2.0f * (col_w + gap), top, bottom, col_w, min_gap);
}

void draw_page_dialogs(GalleryState& state, int width, int height) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  Theme& theme = state.theme;
  FontSet& fonts = state.fonts;
  const ColorTokens& c = theme.colors().color;
  const float s = theme.scale();
  const float t = 10.0f * s;
  const float w = float(width);

  dl->AddRectFilled(ImVec2(0, 0), ImVec2(float(width), float(height)), to_u32(c.bg));

  const float margin = (width >= 1000 ? 16.0f : 8.0f) * s;
  const float gap = (width >= 1000 ? 24.0f : 16.0f) * s;
  const float col_w = (w - 2.0f * margin - gap) * 0.5f;
  const float top = 30.0f * s;
  const float bottom = float(height) - margin;

  {
    const std::string title = "T2B WIDGET GALLERY · DIALOGS & MODALS";
    const float sz = theme.font_size(FontSize::Label);
    dl->AddText(fonts.ui_bold, sz, ImVec2(margin, 7.0f * s), to_u32(c.ink), title.c_str());
    const std::string status = upper(std::string(theme.mode() == pmo::ui::ThemeMode::Light ? "LIGHT" : "DARK")) + " · " +
                               theme.accent_hex() + " · " + std::to_string(theme.scale_percent()) + "%";
    const float sw = text_w(fonts.mono, t, status);
    dl->AddText(fonts.mono, t, ImVec2(w - margin - sw, 8.0f * s), to_u32(c.ink_muted), status.c_str());
  }

  std::vector<Tile> col1;
  std::vector<Tile> col2;
  col1.push_back({"dialog", "DIALOG · TITLE / TEXT / CANCEL (FOCUS) / CONFIRM", 150.0f * s,
                  [&state](float x, float y, float cw) {
                    state.dialog.open = true;
                    state.dialog.request_focus = false;
                    pmo::ui::draw_dialog("g/dialog", state.dialog, state.dialog_spec, state.theme, state.fonts,
                                         {x, y, x + cw, y + 150.0f});
                  }});
  const bool wide_dialogs = width >= 1000;
  if (wide_dialogs) {
    col1.push_back({"dialog_long", "DIALOG · LONG WRAPPED MESSAGE", 200.0f * s,
                    [&state](float x, float y, float cw) {
                      state.dialog_long.open = true;
                      state.dialog_long.request_focus = false;
                      pmo::ui::draw_dialog("g/dialog_long", state.dialog_long, state.dialog_long_spec, state.theme,
                                           state.fonts, {x, y, x + cw, y + 200.0f});
                    }});
  }
  col1.push_back({"folder_dialog", "FOLDER DIALOG · PATH / QUICK DIRS / CANCEL / CONFIRM", 250.0f * s,
                  [&state](float x, float y, float cw) {
                    state.folder.open = true;
                    state.folder.request_focus = false;
                    pmo::ui::draw_folder_dialog("g/folder", state.folder, state.theme, state.fonts,
                                                {x, y, x + cw, y + 250.0f});
                  }});
  col2.push_back({"add_module", "ADD MODULE MODAL · SEARCH / GROUPS / ACTIVE", 270.0f * s,
                  [&state, s](float x, float y, float cw) {
                    state.modal.open = true;
                    state.modal.request_focus = false;
                    state.modal.x = x + (cw - 252.0f * s) * 0.5f;
                    state.modal.y = y;
                    pmo::ui::draw_add_module_modal("g/add", state.modal, state.add_items, state.theme, state.fonts,
                                                   {x, y, x + cw, y + 270.0f * s});
                  }});
  if (wide_dialogs) {
    col2.push_back({"folder_invalid", "FOLDER DIALOG · EMPTY PATH ERROR", 250.0f * s,
                    [&state](float x, float y, float cw) {
                      state.folder_invalid.open = true;
                      state.folder_invalid.request_focus = false;
                      state.folder_invalid.invalid = true;
                      pmo::ui::draw_folder_dialog("g/folder_invalid", state.folder_invalid, state.theme, state.fonts,
                                                  {x, y, x + cw, y + 250.0f});
                    }});
  }
  col2.push_back({"add_module_empty", "ADD MODULE MODAL · NO MATCHING MODULES", 130.0f * s,
                  [&state, s](float x, float y, float cw) {
                    state.modal_empty.open = true;
                    state.modal_empty.request_focus = false;
                    state.modal_empty.x = x + (cw - 252.0f * s) * 0.5f;
                    state.modal_empty.y = y;
                    pmo::ui::draw_add_module_modal("g/add_empty", state.modal_empty, state.add_items, state.theme,
                                                   state.fonts, {x, y, x + cw, y + 130.0f * s});
                  }});

  const float min_gap = 12.0f * s;
  layout_column(dl, theme, fonts, c, col1, margin, top, bottom, col_w, min_gap);
  layout_column(dl, theme, fonts, c, col2, margin + col_w + gap, top, bottom, col_w, min_gap);
}

void draw_page_tables(GalleryState& state, int width, int height) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  Theme& theme = state.theme;
  FontSet& fonts = state.fonts;
  const ColorTokens& c = theme.colors().color;
  const float s = theme.scale();
  const float t = 10.0f * s;
  const float w = float(width);

  dl->AddRectFilled(ImVec2(0, 0), ImVec2(float(width), float(height)), to_u32(c.bg));

  const float margin = (width >= 1000 ? 16.0f : 8.0f) * s;
  const float gap = (width >= 1000 ? 24.0f : 16.0f) * s;
  const float left_w = std::max(0.0f, (w - 2.0f * margin - gap) * (width >= 1000 ? 0.60f : 0.58f));
  const float right_w = std::max(0.0f, w - 2.0f * margin - gap - left_w);
  const float top = 30.0f * s;
  const float bottom = float(height) - margin;

  {
    const std::string title = "T2B WIDGET GALLERY · TABLES, COLOUR & GLYPHS";
    const float sz = theme.font_size(FontSize::Label);
    dl->AddText(fonts.ui_bold, sz, ImVec2(margin, 7.0f * s), to_u32(c.ink), title.c_str());
    const std::string status = upper(std::string(theme.mode() == pmo::ui::ThemeMode::Light ? "LIGHT" : "DARK")) + " · " +
                               theme.accent_hex() + " · " + std::to_string(theme.scale_percent()) + "%";
    const float sw = text_w(fonts.mono, t, status);
    dl->AddText(fonts.mono, t, ImVec2(w - margin - sw, 8.0f * s), to_u32(c.ink_muted), status.c_str());
  }

  const float header_h = line_h(theme.font_size(FontSize::Micro)) + 10.0f * s;
  const float row_h = line_h(theme.font_size(FontSize::Label)) + 14.0f * s;
  const float main_table_h = 2.0f * s + header_h + 3.0f * row_h;
  const float invalid_table_h = 2.0f * s + header_h + 2.0f * row_h;

  std::vector<Tile> col1;
  std::vector<Tile> col2;
  col1.push_back({"table", "TABLE · FOCUSED CELL / TYPED INPUT", main_table_h,
                  [&state, main_table_h](float x, float y, float cw) {
                    pmo::ui::draw_table("g/table", {x, y, x + cw, y + main_table_h}, state.table, state.table_edit,
                                        state.table_state, state.theme, state.fonts);
                  }});
  col1.push_back({"table_invalid", "TABLE · INVALID CELL / ERROR BORDER", invalid_table_h,
                  [&state, invalid_table_h](float x, float y, float cw) {
                    pmo::ui::draw_table("g/table_invalid", {x, y, x + cw, y + invalid_table_h}, state.table_invalid,
                                        state.table_invalid_edit, state.table_invalid_state, state.theme, state.fonts);
                  }});
  const bool wide_tables = width >= 1000;
  const float scroll_h = 2.0f * s + header_h + (wide_tables ? 10.0f : 5.0f) * row_h;
  col1.push_back({"table_scroll", "TABLE · READ-ONLY / SCROLLED ROWS", scroll_h,
                  [&state, scroll_h, row_h](float x, float y, float cw) {
                    state.table_scroll_state.scroll_y = 2.0f * row_h;
                    pmo::ui::draw_table("g/table_scroll", {x, y, x + cw, y + scroll_h}, state.table_scroll,
                                        state.table_scroll_edit, state.table_scroll_state, state.theme, state.fonts,
                                        true);
                  }});
  const float preview = (wide_tables ? 156.0f : 104.0f) * s;
  col2.push_back({"glyph_builtin", "GLYPH RENDERER · BUILT-IN MARIMBA", preview,
                  [&state, preview](float x, float y, float cw) {
                    const float px = x + std::max(0.0f, (cw - preview) * 0.5f);
                    draw_glyph_box(ImGui::GetWindowDrawList(), state.theme, state.theme.colors().color,
                                   "g/glyph/builtin/preview", pmo::ui::glyph("marimba"), px, y, preview);
                  }});
  col2.push_back({"glyph_default", "GLYPH RENDERER · DEFAULT GLYPH", preview,
                  [&state, preview](float x, float y, float cw) {
                    const float px = x + std::max(0.0f, (cw - preview) * 0.5f);
                    draw_glyph_box(ImGui::GetWindowDrawList(), state.theme, state.theme.colors().color,
                                   "g/glyph/default/preview", pmo::ui::default_glyph(), px, y, preview);
                  }});
  col2.push_back({"glyph_parsed", "SVG GLYPH PARSER · PATH / LINE / ACCENT", preview,
                  [&state, preview](float x, float y, float cw) {
                    const float px = x + std::max(0.0f, (cw - preview) * 0.5f);
                    draw_glyph_box(ImGui::GetWindowDrawList(), state.theme, state.theme.colors().color,
                                   "g/glyph/parsed/preview", state.parsed.glyph, px, y, preview);
                  }});
  col2.push_back({"glyph_warning", "SVG STRIP WARNING · BITMAPS / GRADIENTS / TEXT", 18.0f * s,
                  [&state, s](float x, float y, float cw) {
                    ImDrawList* list = ImGui::GetWindowDrawList();
                    const float sz = state.theme.font_size(FontSize::Micro);
                    const std::string warn = state.parsed.warning.empty() ? "No stripped SVG features" : state.parsed.warning;
                    const auto lines = wrap_words(state.fonts.mono, sz, warn, cw);
                    float yy = y;
                    float max_w = 0.0f;
                    for (const auto& line : lines) {
                      max_w = std::max(max_w, text_w(state.fonts.mono, sz, line));
                      list->AddText(state.fonts.mono, sz, ImVec2(x, yy), to_u32(state.theme.colors().color.status_warning),
                                    line.c_str());
                      yy += line_h(sz);
                    }
                    pmo::gui::name_rect("g/glyph/warning",
                                        {x, y, x + max_w, y + std::max(1.0f, float(lines.size())) * line_h(sz)});
                    (void)s;
                  }});
  const float min_gap = 12.0f * s;
  layout_column(dl, theme, fonts, c, col1, margin, top, bottom, left_w, min_gap);
  layout_column(dl, theme, fonts, c, col2, margin + left_w + gap, top, bottom, right_w, min_gap);
}

}

const std::vector<std::string>& gallery_swatches() {
  static const std::vector<std::string> swatches{"#C93B2B", "#3B6EA5", "#1E6B63", "#B56E1E", "#6C3B8E", "#9E2235",
                                                 "#2F7D4A", "#C45525", "#2454A4", "#7A5C3E", "#B33951", "#52657A"};
  return swatches;
}

void init_gallery(GalleryState& state, GalleryPage page) {
  state = GalleryState{};
  state.page = page;
  state.button_clicks = 0;
  state.check_unchecked = false;
  state.check_checked = true;
  state.check_disabled = false;
  state.switcher_main = 1;
  state.switcher_disabled = 0;
  state.stepper_number = 8;
  state.stepper_choice = 1;
  state.stepper_disabled = 3;
  state.stepper_invalid = 8;
  state.stepper_invalid_state.editing = true;
  state.stepper_invalid_state.invalid = true;
  state.stepper_invalid_state.buffer = "99";
  state.switcher_compact = 0;
  state.dropdown_icons = 2;
  state.dropdown_icons_state.open = true;
  state.dropdown_icons_state.active = 2;
  state.dropdown_closed = 1;
  state.dropdown_disabled = 0;
  state.dropdown_open = 3;
  state.dropdown_open_state.open = true;
  state.dropdown_open_state.active = 3;
  state.dropdown_twenty = 8;
  state.dropdown_twenty_state.open = true;
  state.dropdown_twenty_state.active = 8;
  state.dropdown_twenty_state.scroll_first = 2;
  open_context_menu(state.context, 0, 0);
  open_color_picker(state.color, "#C93B2B");

  state.dialog_spec.title = "REPLACE UNSAVED PATCH?";
  state.dialog_spec.message = "Loading another Patch will discard unsaved changes to this one.";
  state.dialog_spec.cancel_label = "CANCEL";
  state.dialog_spec.confirm_label = "REPLACE";
  state.dialog_spec.danger = true;
  open_dialog(state.dialog);
  state.dialog_long_spec.title = "UNSAVED CHANGES";
  state.dialog_long_spec.message =
      "This Patch has unsaved changes. Switching to another Patch discards them, including Module positions, Cables, "
      "Exposed Controls and Patch Settings.";
  state.dialog_long_spec.cancel_label = "KEEP EDITING";
  state.dialog_long_spec.confirm_label = "DISCARD";
  state.dialog_long_spec.danger = false;
  open_dialog(state.dialog_long);
  open_folder_dialog(state.folder, "~/Documents/PM Orchestra");
  open_folder_dialog(state.folder_invalid, "   ");
  state.folder_invalid.invalid = true;

  state.add_items = {
      {"analog_osc", "ANALOG OSC", "OSCILLATORS", "analog_osc"},
      {"operator", "OPERATOR", "OSCILLATORS", "operator"},
      {"filter", "FILTER", "FILTERS", "filter"},
      {"eq", "EQ", "FILTERS", "eq"},
  };
  open_add_module_modal(state.modal, 0, 0);
  state.modal.search.clear();
  state.modal.active = 2;
  open_add_module_modal(state.modal_empty, 0, 0);
  state.modal_empty.search = "zzz";
  state.modal_empty.active = 0;

  state.table.columns = {{"BAND", 1.0f}, {"UPPER THRESHOLD", 1.7f}, {"RATIO", 1.0f}, {"GAIN", 1.0f}};
  state.table.rows = {{"LOW", "-20.0 DB", "4.0 :1", "0.0 DB"},
                      {"MID", "-20.0 DB", "4.0 :1", "0.0 DB"},
                      {"HIGH", "-20.0 DB", "4.0 :1", "0.0 DB"}};
  state.table.editable = {{false, true, true, true}, {false, true, true, true}, {false, true, true, true}};
  state.table_state.edit_row = 1;
  state.table_state.edit_col = 1;
  state.table_state.buffer = "-18.5";
  state.table_state.invalid = false;

  state.table_invalid.columns = {{"BAND", 1.0f}, {"THRESHOLD", 1.5f}};
  state.table_invalid.rows = {{"LOW", "-20.0 DB"}, {"MID", "-20.0 DB"}};
  state.table_invalid.editable = {{false, true}, {false, true}};
  state.table_invalid_state.edit_row = 0;
  state.table_invalid_state.edit_col = 1;
  state.table_invalid_state.buffer = "999";
  state.table_invalid_state.invalid = true;
  state.table_scroll.columns = {{"MODE", 0.8f}, {"FREQUENCY", 1.2f}, {"GAIN", 1.0f}, {"DECAY", 1.0f}};
  state.table_scroll.rows = {
      {"01", "120.0 HZ", "0.0 DB", "1.20 S"}, {"02", "240.0 HZ", "-3.0 DB", "0.92 S"},
      {"03", "360.0 HZ", "-6.0 DB", "0.81 S"}, {"04", "480.0 HZ", "-9.0 DB", "0.75 S"},
      {"05", "600.0 HZ", "-12.0 DB", "0.60 S"}, {"06", "720.0 HZ", "-15.0 DB", "0.52 S"},
      {"07", "840.0 HZ", "-18.0 DB", "0.46 S"}, {"08", "960.0 HZ", "-21.0 DB", "0.41 S"},
      {"09", "1080.0 HZ", "-24.0 DB", "0.37 S"}, {"10", "1200.0 HZ", "-27.0 DB", "0.33 S"},
      {"11", "1320.0 HZ", "-30.0 DB", "0.30 S"}, {"12", "1440.0 HZ", "-33.0 DB", "0.27 S"}};
  state.table_scroll.editable.assign(12, {false, false, false, false});
  state.table_scroll_state.scroll_y = 58.0f;

  state.parsed = pmo::ui::parse_svg_to_glyph(
      R"(<svg viewBox="0 0 120 120" width="120" height="120"><linearGradient id="g"><stop offset="0"/></linearGradient><image href="x.png" width="10" height="10"/><text x="5" y="5">X</text><path d="M 20 60 L 60 20 L 100 60 L 60 100 Z"/><line x1="10" y1="60" x2="110" y2="60"/><circle cx="60" cy="60" r="8"/></svg>)");
}

void draw_gallery(GalleryState& state, int width, int height) {
  ImGuiIO& io = ImGui::GetIO();
  if (!state.fonts_loaded) {
    state.fonts = pmo::ui::load_tad_fonts(io, false);
    state.fonts_loaded = true;
  }
  state.theme.apply_to_context(&state.fonts);
  const float density = io.DisplayFramebufferScale.x > 0.0f ? io.DisplayFramebufferScale.x : 1.0f;
  ImGui::SetFontRasterizerDensity(density);
  switch (state.page) {
    case GalleryPage::Popups: draw_page_popups(state, width, height); break;
    case GalleryPage::Dialogs: draw_page_dialogs(state, width, height); break;
    case GalleryPage::Tables: draw_page_tables(state, width, height); break;
  }
}

}
