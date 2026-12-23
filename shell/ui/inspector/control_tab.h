// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <inspector/expose.h>
#include <inspector/params_tab.h>
#include <patchbay/patch_editor.h>
#include <tad/font.h>
#include <tad/popups.h>
#include <tad/theme.h>

#include <map>
#include <string>

namespace pmo::ui {

struct TextFieldState {
  char buffer[128] = {};
  bool active = false;
  bool was_active = false;
  bool escape = false;
};

struct ControlTabState {
  StepperState slot_stepper;
  DropdownState widget_dropdown;
  DropdownState curve_dropdown;
  std::map<std::string, TextFieldState> fields;
};

std::string control_slot_label(int slot);
std::string control_heading_text(const ExposedControl& control);
std::string control_source_text(const PatchEditor& editor, const ExposedControl& control);
std::string control_range_text(const PatchEditor& editor, const ExposedControl& control);
std::string control_default_text(const PatchEditor& editor, const ExposedControl& control);

float draw_control_tab(const char* id, float x, float y, float width, const gui::Rect& clip, PatchEditor& editor,
                       InspectorState& state, ControlTabState& tab_state, const InspectorHooks& hooks,
                       const Theme& theme, const FontSet& fonts, const gui::Rect& viewport);

}
