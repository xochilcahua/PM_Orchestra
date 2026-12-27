// SPDX-License-Identifier: GPL-3.0-or-later
#include <chrome/app.h>

#include <tad/popups.h>
#include <tad/text_field.h>
#include <tad/tokens.h>

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cfloat>
#include <iterator>

namespace pmo::ui::chrome {

namespace {

struct FileButton {
  const char* name;
  const char* label;
  ButtonVariant variant;
};

enum FileAction { New, Open, Save, SaveAs };

constexpr FileButton kButtons[] = {{"file/new", "NEW", ButtonVariant::Secondary},
                                   {"file/open", "OPEN", ButtonVariant::Secondary},
                                   {"file/save", "SAVE", ButtonVariant::Primary},
                                   {"file/save_as", "SAVE AS", ButtonVariant::Secondary}};

constexpr float kRow = 30.0f;
constexpr float kRowGap = 12.0f;
constexpr float kGap = 8.0f;

float button_width(const char* label, const Theme& theme, const FontSet& fonts) {
  return fonts.mono_bold->CalcTextSizeA(theme.font_size(FontSize::Label), FLT_MAX, 0.0f, label).x +
         22.0f * theme.scale();
}

float buttons_width(const Theme& theme, const FontSet& fonts) {
  float width = 0.0f;
  for (const FileButton& button : kButtons) width += button_width(button.label, theme, fonts) + kGap * theme.scale();
  return width;
}

std::array<gui::Rect, std::size(kButtons)> stacked_buttons(const gui::Rect& area, const Theme& theme,
                                                          const FontSet& fonts) {
  const float s = theme.scale();
  std::array<gui::Rect, std::size(kButtons)> places;
  float x = area.x0;
  float y = area.y0 + (kRow + kRowGap) * s;
  for (size_t i = 0; i < places.size(); ++i) {
    const float w = std::min(area.w(), button_width(kButtons[i].label, theme, fonts));
    if (x > area.x0 && x + w > area.x1) {
      x = area.x0;
      y += (kRow + kRowGap) * s;
    }
    places[i] = {x, y, x + w, y + kRow * s};
    x += w + kGap * s;
  }
  return places;
}

}

float file_controls_height(const Theme& theme, const FontSet& fonts, float width) {
  if (width >= file_controls_min_width(theme, fonts)) return kRow * theme.scale();
  return stacked_buttons({0.0f, 0.0f, width, 0.0f}, theme, fonts).back().y1;
}

float file_controls_min_width(const Theme& theme, const FontSet& fonts) {
  return 120.0f * theme.scale() + buttons_width(theme, fonts);
}

void App::draw_file_controls(const gui::Rect& rect, const Theme& theme, const FontSet& fonts) {
  const bool stacked = rect.w() < file_controls_min_width(theme, fonts);
  const float row_h = kRow * theme.scale();
  const gui::Rect field{rect.x0, rect.y0, stacked ? rect.x1 : rect.x1 - buttons_width(theme, fonts), rect.y0 + row_h};
  if (focus_path_) ImGui::SetKeyboardFocusHere();
  focus_path_ = false;
  draw_text_field("file/path", field, state_.file_path.data(), state_.file_path.size(), "NOT SAVED YET", theme, fonts);
  const bool entered = text_field_entered();
  std::array<gui::Rect, std::size(kButtons)> places = stacked_buttons(rect, theme, fonts);
  float x = field.x1;
  for (size_t i = 0; !stacked && i < places.size(); ++i) {
    x += kGap * theme.scale();
    places[i] = {x, field.y0, x + button_width(kButtons[i].label, theme, fonts), field.y1};
    x = places[i].x1;
  }
  std::array<bool, std::size(kButtons)> pressed{};
  for (size_t i = 0; i < places.size(); ++i)
    pressed[i] = draw_button(kButtons[i].name, places[i], kButtons[i].label, kButtons[i].variant, theme, fonts);
  if (pressed[New]) request_new();
  if (pressed[Open] || entered) request_open();
  if (pressed[Save]) request_save();
  if (pressed[SaveAs]) request_save_as();
}

}
