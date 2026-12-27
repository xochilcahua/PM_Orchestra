// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <inspector/expose.h>
#include <patchbay/patch_editor.h>
#include <tad/font.h>
#include <tad/popups.h>
#include <tad/theme.h>
#include <tad/value_widgets.h>

#include <functional>
#include <map>
#include <set>
#include <string>
#include <string_view>

namespace pmo::ui {

struct InspectorHooks {
  std::function<void(uint32_t)> open_editor;
  std::function<void(std::string_view)> before_edit;
  std::function<void(std::string_view)> error;
  std::function<void(std::string_view)> toast;
  std::function<float(uint32_t, float, float, float, const Theme&, const FontSet&)> bypass_row;
  std::function<float(float, float, float, const gui::Rect&, const Theme&, const FontSet&)> layout_row;
  std::function<float(const gui::Rect&)> draw_patch_tab;
  std::function<float(const gui::Rect&)> draw_settings_tab;
  std::function<float(const gui::Rect&)> draw_info_tab;
  std::function<float(const gui::Rect&)> draw_create_tab;
};

enum class InspectorBay { Patch, Control, Preset };
enum class InspectorTab { Parameters, Patch, Settings };
enum class PresetTab { Info, Create, Settings };

struct InspectorState {
  InspectorBay bay = InspectorBay::Patch;
  InspectorTab tab = InspectorTab::Parameters;
  PresetTab preset_tab = PresetTab::Info;
  int selected_cable = -1;
  std::set<uint32_t> selected_modules;
  uint32_t open_editor_module = 0;
  std::string selected_param;
  int selected_control_slot = 0;
};

struct InlineValueState {
  bool editing = false;
  bool invalid = false;
  float invalid_seconds = 0.0f;
  char edit_text[64] = {};
  bool focus_edit = false;
  bool edit_was_active = false;
  bool dragging = false;
  bool drag_moved = false;
  float drag_start_x = 0.0f;
  float drag_start_y = 0.0f;
  double drag_norm = 0.0;
  float drag_last_y = 0.0f;
  bool last_click_valid = false;
  double last_click_time = -1.0e9;
  float last_click_x = 0.0f;
  float last_click_y = 0.0f;
  bool refocus = false;
};

struct ParamsTabState {
  ValueWidgetState cable_amount;
  std::map<std::string, InlineValueState> inline_values;
  std::map<std::string, StepperState> steppers;
  std::map<std::string, DropdownState> dropdowns;
  TooltipState modulation_tooltip;
};

bool cable_is_feedback(const Patch& patch, size_t index);
std::string cable_kind_label(const Patch& patch, size_t index);
std::string cable_from_text(const PatchEditor& editor, const PatchCable& cable);
std::string cable_to_text(const PatchEditor& editor, const PatchCable& cable);
const char* editor_title_for_module(const ModuleInfo& info);

float draw_params_tab(const char* id, float x, float y, float width, const gui::Rect& clip, PatchEditor& editor,
                      InspectorState& state, ParamsTabState& tab_state, const InspectorHooks& hooks, const Theme& theme,
                      const FontSet& fonts, const gui::Rect& viewport);

}
