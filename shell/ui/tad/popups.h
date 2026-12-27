// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/gui/ui.h>
#include <tad/opening_input.h>
#include <tad/font.h>
#include <tad/icons.h>
#include <tad/scroll.h>
#include <tad/theme.h>

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace pmo::ui {

using gui::Rect;

enum class ButtonVariant { Primary, Secondary, Accent, Disabled };

bool draw_button(const char* id, const Rect& rect, const char* label, ButtonVariant variant, const Theme& theme,
                 const FontSet& fonts, IconCategory icon_category = IconCategory::Ui, const char* icon = nullptr,
                 bool compact = false);

bool draw_checkbox(const char* id, const Rect& rect, const char* label, bool* checked, const Theme& theme,
                   const FontSet& fonts, bool disabled = false);

bool draw_switcher(const char* id, const Rect& rect, const std::vector<std::string>& options, int* active,
                   const Theme& theme, const FontSet& fonts, bool compact = false, bool disabled = false);

struct StepperState {
  bool editing = false;
  bool invalid = false;
  std::string buffer;
  bool request_focus = false;
};

bool draw_stepper(const char* id, const Rect& rect, int* value, int min, int max, StepperState& state,
                  const Theme& theme, const FontSet& fonts, const std::vector<std::string>* choices = nullptr,
                  bool disabled = false);

struct DropdownState {
  bool open = false;
  int active = 0;
  int scroll_first = 0;
  float wheel_rest = 0.0f;
  ScrollbarDrag scrollbar;
  bool request_focus = false;
  bool activated = false;
  OpeningInput opening;
};

bool draw_dropdown(const char* id, const Rect& rect, const std::vector<std::string>& options, int* selected,
                   DropdownState& state, const Theme& theme, const FontSet& fonts, const Rect& viewport,
                   bool disabled = false, const std::vector<std::string>* icons = nullptr,
                   IconCategory icon_category = IconCategory::Ui);

struct MenuItem {
  std::string label;
  std::string shortcut;
  bool danger = false;
  bool separator = false;
  std::function<void()> on_click;
};

struct ContextMenuState {
  bool open = false;
  float x = 0.0f;
  float y = 0.0f;
  int active = 0;
  OpeningInput opening;
};

void open_context_menu(ContextMenuState& state, float x, float y);
void close_context_menu(ContextMenuState& state);
bool draw_context_menu(const char* id, ContextMenuState& state, const std::vector<MenuItem>& items, const Theme& theme,
                       const FontSet& fonts, const Rect& viewport);

struct TooltipState {
  bool visible = false;
  std::string text;
  Rect rect{};
};

void hide_tooltip(TooltipState& state);
void place_tooltip(TooltipState& state, std::string_view text, float x, float y, const Theme& theme,
                   const FontSet& fonts, const Rect& viewport);
void draw_tooltip_box(const char* id, const TooltipState& state, const Theme& theme, const FontSet& fonts);
void draw_tooltip(const char* id, TooltipState& state, const Rect& target, std::string_view text, const Theme& theme,
                  const FontSet& fonts, const Rect& viewport);

void mark_popup_open();
bool any_popup_open();

}
