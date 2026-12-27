// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/gui/ui.h>
#include <pmo/module.h>
#include <pmo/patch.h>
#include <tad/font.h>
#include <tad/format.h>
#include <tad/popups.h>
#include <tad/theme.h>
#include <tad/value_widgets.h>

#include <functional>
#include <span>
#include <string>
#include <string_view>

namespace pmo::ui {

using gui::Rect;

enum class ParamWidgetKind { Knob, VerticalSlider, TickSlider, Dropdown, Switcher, Stepper };

struct MainParamSpec {
  const char* type;
  const char* param;
  ParamWidgetKind widget;
  const char* display_unit;
  bool centred;
};

std::span<const MainParamSpec> main_param_specs();
const MainParamSpec* find_main_param(std::string_view type, std::string_view param);
bool module_main_param_visible(const PatchModule& module, const ModuleInfo& info, const MainParamSpec& spec);
bool module_has_editor(std::string_view type);
const char* module_editor_title(std::string_view type);
bool module_is_voice_boundary(std::string_view type);
bool modal_table_b_present(const PatchModule& module);
bool param_disabled(const PatchModule& module, const ModuleInfo& info, std::string_view param);
bool param_is_wavetable_fine(std::string_view module_type, std::string_view param);
ValueSpec param_value_spec(const ModuleInfo& info, std::string_view module_type, const ParamInfo& param);
std::string format_module_value(const ModuleInfo& info, std::string_view module_type, const ParamInfo& param,
                                double engine_value);
double param_engine_to_display(std::string_view module_type, std::string_view param, double engine_value);
double param_display_to_engine(std::string_view module_type, std::string_view param, double display_value);

struct ParamControlState {
  ValueWidgetState value;
  ValueWidgetState value_entry;
  StepperState stepper;
  DropdownState dropdown;
};

struct ParamControlRequest {
  ParamControlRequest(const Theme& t, const FontSet& f, const ParamInfo& p, const ModuleInfo& in,
                      std::string_view type)
      : theme(t), fonts(f), param(p), info(in), module_type(type) {}
  const Theme& theme;
  const FontSet& fonts;
  Rect viewport{};
  Rect rect{};
  const ParamInfo& param;
  const ModuleInfo& info;
  std::string_view module_type;
  ValueSpec spec;
  ParamWidgetKind widget = ParamWidgetKind::Knob;
  double* display_value = nullptr;
  bool disabled = false;
  bool modulated = false;
  bool selected = false;
  bool show_label = true;
  float width = 200.0f;
  float knob_size = 38.0f;
  float slider_height = 72.0f;
  std::string name;
  std::function<void()> on_before_change;
  std::function<void(double)> on_change;
  std::function<void(double)> on_commit;
  std::function<void()> on_select;
};

struct ParamControlResult {
  bool changed = false;
  bool committed = false;
  bool editing = false;
  bool dropdown_open = false;
  bool focused = false;
  bool hovered = false;
  Rect modulation_mark{};
};

ParamControlResult draw_param_control(const ParamControlRequest& request, ParamControlState& state);

}
