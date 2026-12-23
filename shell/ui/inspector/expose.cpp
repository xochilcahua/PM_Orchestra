// SPDX-License-Identifier: GPL-3.0-or-later
#include <inspector/expose.h>

#include <patchbay/param_format.h>

#include <algorithm>
#include <cmath>

namespace pmo::ui {

namespace {

bool empty_table_b(const Json& table) {
  if (table.is_null()) return true;
  if (table.is_array()) return table.empty();
  if (!table.is_object()) return false;
  if (table.empty()) return true;
  return !table.contains("formula") && table.contains("modes") && table["modes"].is_array() &&
         table["modes"].empty();
}

bool modal_has_table_b(const PatchModule& module) {
  if (!module.data || !module.data->is_object()) return false;
  const auto it = module.data->find("table_b");
  if (it == module.data->end()) return false;
  return !empty_table_b(*it);
}

double param_value(const PatchModule& module, const char* id, double fallback) {
  const auto it = module.params.find(id);
  return it == module.params.end() ? fallback : it->second;
}

}

ParamFormat make_param_format(const ParamInfo& param) {
  const ParamFormatSpec shared = param_format_spec(param);
  ParamFormat out;
  out.spec = shared.spec;
  out.to_display = shared.to_display;
  out.to_engine = shared.to_engine;
  return out;
}

std::string format_param_value(const ParamInfo& param, double engine_value) {
  return format_param_engine_value(param, engine_value);
}

bool parse_param_value(const ParamInfo& param, std::string_view text, double& engine_value) {
  return parse_param_engine_value(param, text, engine_value);
}

bool is_param_disabled(const PatchEditor& editor, uint32_t module, std::string_view param) {
  const PatchModule* m = editor.find_module(module);
  const ModuleInfo* info = editor.info_of(module);
  const ParamInfo* p = editor.param_info(module, param);
  if (m == nullptr || info == nullptr || p == nullptr) return false;
  const std::string_view type = info->type;
  if (type == "strike" && param == "length") return int(std::lround(param_value(*m, "model", 0.0))) == 0;
  if (type == "filter" && param == "gain") {
    const int response = int(std::lround(param_value(*m, "response", 0.0)));
    return !(response == 6 || response == 7 || response == 8);
  }
  if (type == "drive" && param == "crush") {
    const int model = int(std::lround(param_value(*m, "model", 0.0)));
    return !(model == 6 || model == 7);
  }
  if (type == "lfo" || type == "delay") {
    const int sync = int(std::lround(param_value(*m, "sync", 0.0)));
    if (param == "division") return sync != 1;
    if (type == "lfo" && param == "rate") return sync == 1;
    if (type == "delay" && param == "time") return sync == 1;
  }
  if (type == "modal" && (param == "b_ratio" || param == "coupling")) return !modal_has_table_b(*m);
  return false;
}

std::string module_effective_label(const PatchEditor& editor, uint32_t module) {
  const PatchModule* m = editor.find_module(module);
  if (m == nullptr) return std::to_string(module);
  if (m->label) return *m->label;
  if (const ModuleInfo* info = editor.info_of(module); info != nullptr && info->label != nullptr)
    return info->label;
  return m->type;
}

ExposedDefaults exposed_defaults(const PatchEditor& editor, const ExposedControl& control) {
  ExposedDefaults out;
  out.group = control.group ? *control.group : module_effective_label(editor, control.module);
  const ParamInfo* p = editor.param_info(control.module, control.param);
  if (control.widget)
    out.widget = *control.widget;
  else
    out.widget = p != nullptr && p->unit == Unit::Choice ? ControlWidget::Dropdown : ControlWidget::Knob;
  out.curve = control.curve.value_or(ControlCurve::Linear);
  out.visible = control.visible.value_or(true);
  return out;
}

const char* control_widget_name(ControlWidget widget) {
  switch (widget) {
    case ControlWidget::Knob: return "knob";
    case ControlWidget::VerticalSlider: return "vslider";
    case ControlWidget::TickSlider: return "tick";
    case ControlWidget::Dropdown: return "dropdown";
    case ControlWidget::Switcher: return "switcher";
  }
  return "knob";
}

const char* control_curve_name(ControlCurve curve) {
  switch (curve) {
    case ControlCurve::Linear: return "LINEAR";
    case ControlCurve::Log: return "LOG";
    case ControlCurve::Exp: return "EXP";
  }
  return "LINEAR";
}

ExposeResult expose_param(PatchEditor& editor, uint32_t module, std::string_view param) {
  editor.clear_message();
  const int slot = editor.expose(module, param);
  ExposeResult result;
  result.slot = slot;
  result.ok = slot >= 0;
  if (!result.ok) result.error = editor.message();
  return result;
}

bool unexpose_param(PatchEditor& editor, uint32_t module, std::string_view param) {
  return editor.unexpose(module, param);
}

bool set_exposed_group(PatchEditor& editor, int slot, std::string_view group) {
  return editor.set_exposed_group(slot, group);
}

bool set_exposed_widget(PatchEditor& editor, int slot, ControlWidget widget) {
  return editor.set_exposed_widget(slot, widget);
}

bool set_exposed_curve(PatchEditor& editor, int slot, ControlCurve curve) {
  return editor.set_exposed_curve(slot, curve);
}

bool set_exposed_visible(PatchEditor& editor, int slot, bool visible) {
  return editor.set_exposed_visible(slot, visible);
}

}
