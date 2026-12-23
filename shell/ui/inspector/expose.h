// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <patchbay/patch_editor.h>
#include <pmo/patch.h>
#include <tad/format.h>

#include <string>
#include <string_view>

namespace pmo::ui {

struct ParamFormat {
  ValueSpec spec;
  double to_display = 1.0;
  double to_engine = 1.0;
};

ParamFormat make_param_format(const ParamInfo& param);
std::string format_param_value(const ParamInfo& param, double engine_value);
bool parse_param_value(const ParamInfo& param, std::string_view text, double& engine_value);
bool is_param_disabled(const PatchEditor& editor, uint32_t module, std::string_view param);

struct ExposedDefaults {
  std::string group;
  ControlWidget widget = ControlWidget::Knob;
  ControlCurve curve = ControlCurve::Linear;
  bool visible = true;
};

std::string module_effective_label(const PatchEditor& editor, uint32_t module);
ExposedDefaults exposed_defaults(const PatchEditor& editor, const ExposedControl& control);
const char* control_widget_name(ControlWidget widget);
const char* control_curve_name(ControlCurve curve);

struct ExposeResult {
  bool ok = false;
  int slot = -1;
  std::string error;
};

ExposeResult expose_param(PatchEditor& editor, uint32_t module, std::string_view param);
bool unexpose_param(PatchEditor& editor, uint32_t module, std::string_view param);
bool set_exposed_group(PatchEditor& editor, int slot, std::string_view group);
bool set_exposed_widget(PatchEditor& editor, int slot, ControlWidget widget);
bool set_exposed_curve(PatchEditor& editor, int slot, ControlCurve curve);
bool set_exposed_visible(PatchEditor& editor, int slot, bool visible);

}
