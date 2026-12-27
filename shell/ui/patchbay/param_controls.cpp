// SPDX-License-Identifier: GPL-3.0-or-later
#include <patchbay/param_controls.h>

#include <patchbay/param_format.h>
#include <tad/icons.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>
#include <vector>

namespace pmo::ui {

namespace {

constexpr MainParamSpec kMainParams[] = {
    {"voice_mix", "max_tail", ParamWidgetKind::Knob, "s / ms", false},
    {"audio_out", "gain", ParamWidgetKind::Knob, "dB", true},
    {"envelope", "delay", ParamWidgetKind::Knob, "s / ms", false},
    {"envelope", "attack", ParamWidgetKind::Knob, "s / ms", false},
    {"envelope", "decay", ParamWidgetKind::Knob, "s / ms", false},
    {"envelope", "sustain", ParamWidgetKind::Knob, "-", false},
    {"envelope", "release", ParamWidgetKind::Knob, "s / ms", false},
    {"lfo", "shape", ParamWidgetKind::Dropdown, "list", false},
    {"lfo", "rate", ParamWidgetKind::Knob, "Hz", false},
    {"lfo", "sync", ParamWidgetKind::Switcher, "list", false},
    {"lfo", "division", ParamWidgetKind::Dropdown, "list", false},
    {"analog_osc", "coarse", ParamWidgetKind::Knob, "semitones", true},
    {"analog_osc", "shape", ParamWidgetKind::Knob, "-", false},
    {"analog_osc", "pulse_width", ParamWidgetKind::Knob, "-", false},
    {"analog_osc", "unison", ParamWidgetKind::Stepper, "list", false},
    {"wavetable", "frame", ParamWidgetKind::Knob, "-", false},
    {"wavetable", "warp_model", ParamWidgetKind::Dropdown, "list", false},
    {"wavetable", "warp_amount", ParamWidgetKind::Knob, "-", false},
    {"wavetable", "coarse", ParamWidgetKind::Knob, "semitones", true},
    {"wavetable", "fine", ParamWidgetKind::TickSlider, "cents", true},
    {"operator", "ratio", ParamWidgetKind::Knob, "x", false},
    {"operator", "level", ParamWidgetKind::Knob, "-", false},
    {"operator", "feedback", ParamWidgetKind::Knob, "-", false},
    {"operator", "warp_model", ParamWidgetKind::Dropdown, "list", false},
    {"additive", "model", ParamWidgetKind::Switcher, "list", false},
    {"additive", "centroid", ParamWidgetKind::Knob, "-", false},
    {"additive", "slope", ParamWidgetKind::Knob, "-", false},
    {"additive", "bumps", ParamWidgetKind::Knob, "-", false},
    {"noise", "color", ParamWidgetKind::Knob, "-", false},
    {"noise", "density", ParamWidgetKind::Knob, "per second", false},
    {"noise", "rate", ParamWidgetKind::Knob, "Hz", false},
    {"strike", "model", ParamWidgetKind::Switcher, "list", false},
    {"strike", "hardness", ParamWidgetKind::Knob, "Hz", false},
    {"strike", "length", ParamWidgetKind::Knob, "s / ms", false},
    {"strike", "level", ParamWidgetKind::Knob, "-", false},
    {"particles", "density", ParamWidgetKind::Knob, "per second", false},
    {"particles", "decay", ParamWidgetKind::Knob, "s / ms", false},
    {"particles", "grain", ParamWidgetKind::Knob, "-", false},
    {"particles", "level", ParamWidgetKind::Knob, "-", false},
    {"modal", "pitch", ParamWidgetKind::Knob, "Hz", false},
    {"modal", "decay", ParamWidgetKind::Knob, "s / ms", false},
    {"modal", "damping", ParamWidgetKind::Knob, "-", false},
    {"modal", "position", ParamWidgetKind::Knob, "-", false},
    {"string", "pitch", ParamWidgetKind::Knob, "Hz", false},
    {"string", "decay", ParamWidgetKind::Knob, "s / ms", false},
    {"string", "brightness", ParamWidgetKind::Knob, "-", false},
    {"string", "position", ParamWidgetKind::Knob, "-", false},
    {"string", "buzz", ParamWidgetKind::Knob, "-", false},
    {"string", "bow_speed", ParamWidgetKind::Knob, "-", true},
    {"string", "bow_force", ParamWidgetKind::Knob, "-", false},
    {"blown", "model", ParamWidgetKind::Switcher, "list", false},
    {"blown", "pitch", ParamWidgetKind::Knob, "Hz", false},
    {"blown", "breath", ParamWidgetKind::Knob, "-", false},
    {"blown", "tension", ParamWidgetKind::Knob, "-", false},
    {"filter", "response", ParamWidgetKind::Dropdown, "list", false},
    {"filter", "slope", ParamWidgetKind::Switcher, "list", false},
    {"filter", "cutoff", ParamWidgetKind::Knob, "Hz", false},
    {"filter", "resonance", ParamWidgetKind::Knob, "-", false},
    {"filter", "gain", ParamWidgetKind::TickSlider, "dB", true},
    {"analog_filter", "model", ParamWidgetKind::Switcher, "list", false},
    {"analog_filter", "cutoff", ParamWidgetKind::Knob, "Hz", false},
    {"analog_filter", "resonance", ParamWidgetKind::Knob, "-", false},
    {"analog_filter", "drive", ParamWidgetKind::Knob, "-", false},
    {"eq", "low_gain", ParamWidgetKind::Knob, "dB", true},
    {"eq", "bell1_gain", ParamWidgetKind::Knob, "dB", true},
    {"eq", "bell2_gain", ParamWidgetKind::Knob, "dB", true},
    {"eq", "high_gain", ParamWidgetKind::Knob, "dB", true},
    {"drive", "model", ParamWidgetKind::Dropdown, "list", false},
    {"drive", "drive", ParamWidgetKind::Knob, "dB", true},
    {"drive", "bias", ParamWidgetKind::Knob, "-", true},
    {"drive", "level", ParamWidgetKind::Knob, "-", false},
    {"chorus", "model", ParamWidgetKind::Dropdown, "list", false},
    {"chorus", "rate", ParamWidgetKind::Knob, "Hz", false},
    {"chorus", "amount", ParamWidgetKind::Knob, "-", false},
    {"chorus", "mix", ParamWidgetKind::Knob, "-", false},
    {"phaser", "center", ParamWidgetKind::Knob, "Hz", false},
    {"phaser", "feedback", ParamWidgetKind::Knob, "-", true},
    {"phaser", "rate", ParamWidgetKind::Knob, "Hz", false},
    {"phaser", "mix", ParamWidgetKind::Knob, "-", false},
    {"freq_shifter", "shift", ParamWidgetKind::Knob, "Hz", true},
    {"freq_shifter", "feedback", ParamWidgetKind::Knob, "-", false},
    {"freq_shifter", "mix", ParamWidgetKind::Knob, "-", false},
    {"delay", "time", ParamWidgetKind::Knob, "s / ms", false},
    {"delay", "division", ParamWidgetKind::Dropdown, "list", false},
    {"delay", "feedback", ParamWidgetKind::Knob, "-", false},
    {"delay", "mix", ParamWidgetKind::Knob, "-", false},
    {"reverb", "model", ParamWidgetKind::Switcher, "list", false},
    {"reverb", "size", ParamWidgetKind::Knob, "-", false},
    {"reverb", "decay", ParamWidgetKind::Knob, "s / ms", false},
    {"reverb", "mix", ParamWidgetKind::Knob, "-", false},
    {"compressor", "bands", ParamWidgetKind::Switcher, "list", false},
    {"compressor", "attack", ParamWidgetKind::Knob, "s / ms", false},
    {"compressor", "release", ParamWidgetKind::Knob, "s / ms", false},
    {"compressor", "output_gain", ParamWidgetKind::Knob, "dB", true},
    {"compressor", "mix", ParamWidgetKind::Knob, "-", false},
    {"vca", "gain", ParamWidgetKind::Knob, "-", true},
    {"mixer", "level1", ParamWidgetKind::VerticalSlider, "dB", true},
    {"mixer", "level2", ParamWidgetKind::VerticalSlider, "dB", true},
    {"mixer", "level3", ParamWidgetKind::VerticalSlider, "dB", true},
    {"mixer", "level4", ParamWidgetKind::VerticalSlider, "dB", true},
    {"math", "model", ParamWidgetKind::Dropdown, "list", false},
    {"math", "value", ParamWidgetKind::Knob, "-", true},
    {"range", "model", ParamWidgetKind::Dropdown, "list", false},
    {"range", "in_low", ParamWidgetKind::Knob, "-", true},
    {"range", "in_high", ParamWidgetKind::Knob, "-", true},
    {"range", "out_low", ParamWidgetKind::Knob, "-", true},
    {"range", "out_high", ParamWidgetKind::Knob, "-", true},
    {"compare", "model", ParamWidgetKind::Switcher, "list", false},
    {"compare", "value", ParamWidgetKind::Knob, "-", true},
    {"compare", "width", ParamWidgetKind::Knob, "-", false},
    {"hold", "model", ParamWidgetKind::Switcher, "list", false},
    {"slew", "model", ParamWidgetKind::Switcher, "list", false},
    {"slew", "rise", ParamWidgetKind::Knob, "s / ms", false},
    {"slew", "fall", ParamWidgetKind::Knob, "s / ms", false},
    {"comb", "model", ParamWidgetKind::Switcher, "list", false},
    {"comb", "pitch", ParamWidgetKind::Knob, "Hz", false},
    {"comb", "feedback", ParamWidgetKind::Knob, "-", true},
    {"function", "model", ParamWidgetKind::Dropdown, "list", false},
    {"convert", "model", ParamWidgetKind::Dropdown, "list", false},
    {"values", "value1", ParamWidgetKind::Knob, "-", true},
    {"values", "value2", ParamWidgetKind::Knob, "-", true},
    {"values", "value3", ParamWidgetKind::Knob, "-", true},
    {"values", "value4", ParamWidgetKind::Knob, "-", true},
    {"accumulate", "model", ParamWidgetKind::Switcher, "list", false},
    {"accumulate", "limit", ParamWidgetKind::Switcher, "list", false},
    {"accumulate", "low", ParamWidgetKind::Knob, "-", true},
    {"accumulate", "high", ParamWidgetKind::Knob, "-", true},
    {"statistics", "model", ParamWidgetKind::Switcher, "list", false},
    {"statistics", "window", ParamWidgetKind::Knob, "s / ms", false},
    {"logic", "model", ParamWidgetKind::Dropdown, "list", false},
    {"select", "select", ParamWidgetKind::Knob, "-", false},
    {"select", "model", ParamWidgetKind::Switcher, "list", false},
    {"route", "select", ParamWidgetKind::Knob, "-", false},
    {"route", "model", ParamWidgetKind::Switcher, "list", false},
    {"edge", "threshold", ParamWidgetKind::Knob, "-", true},
    {"edge", "amount", ParamWidgetKind::Knob, "-", false},
    {"chance", "chance", ParamWidgetKind::Knob, "-", false},
    {"clock", "sync", ParamWidgetKind::Switcher, "list", false},
    {"clock", "rate", ParamWidgetKind::Knob, "Hz", false},
    {"clock", "division", ParamWidgetKind::Dropdown, "list", false},
    {"clock", "swing", ParamWidgetKind::Knob, "-", false},
    {"divider", "model", ParamWidgetKind::Switcher, "list", false},
    {"divider", "amount", ParamWidgetKind::Knob, "-", false},
    {"divider", "offset", ParamWidgetKind::Knob, "-", false},
    {"counter", "length", ParamWidgetKind::Knob, "-", false},
    {"counter", "step", ParamWidgetKind::Knob, "-", true},
    {"counter", "limit", ParamWidgetKind::Switcher, "list", false},
    {"rhythm", "steps", ParamWidgetKind::Knob, "-", false},
    {"rhythm", "hits", ParamWidgetKind::Knob, "-", false},
    {"rhythm", "rotate", ParamWidgetKind::Knob, "-", false},
    {"gate_length", "model", ParamWidgetKind::Switcher, "list", false},
    {"gate_length", "length", ParamWidgetKind::Knob, "s / ms", false},
    {"gate_delay", "time", ParamWidgetKind::Knob, "s / ms", false},
    {"random", "model", ParamWidgetKind::Dropdown, "list", false},
    {"random", "rate", ParamWidgetKind::Knob, "Hz", false},
    {"random", "amount", ParamWidgetKind::Knob, "-", false},
    {"random", "length", ParamWidgetKind::Knob, "-", false},
    {"random", "change", ParamWidgetKind::Knob, "-", false},
    {"quantizer", "scale", ParamWidgetKind::Dropdown, "list", false},
    {"quantizer", "root", ParamWidgetKind::Dropdown, "list", false},
    {"quantizer", "transpose", ParamWidgetKind::Knob, "-", true},
    {"follower", "model", ParamWidgetKind::Switcher, "list", false},
    {"follower", "attack", ParamWidgetKind::Knob, "s / ms", false},
    {"follower", "release", ParamWidgetKind::Knob, "s / ms", false},
    {"follower", "gain", ParamWidgetKind::Knob, "-", false},
    {"table", "model", ParamWidgetKind::Switcher, "list", false},
    {"table", "length", ParamWidgetKind::Knob, "s / ms", false},
    {"table", "position_offset", ParamWidgetKind::Knob, "-", false},
    {"table", "read", ParamWidgetKind::Switcher, "list", false},
    {"one_pole", "model", ParamWidgetKind::Switcher, "list", false},
    {"one_pole", "cutoff", ParamWidgetKind::Knob, "Hz", false},
    {"crossfade", "mix", ParamWidgetKind::Knob, "-", false},
    {"crossfade", "model", ParamWidgetKind::Switcher, "list", false},
    {"pan", "pan", ParamWidgetKind::Knob, "-", true},
    {"pan", "model", ParamWidgetKind::Switcher, "list", false},
    {"mid_side", "model", ParamWidgetKind::Switcher, "list", false},
    {"mid_side", "width", ParamWidgetKind::Knob, "-", false},
    {"curve", "model", ParamWidgetKind::Switcher, "list", false},
    {"curve", "outside", ParamWidgetKind::Switcher, "list", false},
    {"sequencer", "model", ParamWidgetKind::Dropdown, "list", false},
    {"sequencer", "steps", ParamWidgetKind::Knob, "-", false},
    {"sequencer", "gate_length", ParamWidgetKind::Knob, "-", false},
    {"sequencer", "offset", ParamWidgetKind::Knob, "-", true},
    {"segments", "model", ParamWidgetKind::Switcher, "list", false},
    {"segments", "rate", ParamWidgetKind::Knob, "-", false},
    {"segments", "velocity_amount", ParamWidgetKind::Knob, "-", false},
    {"expression", "x", ParamWidgetKind::Knob, "-", true},
    {"expression", "y", ParamWidgetKind::Knob, "-", true},
    {"cc_in", "cc", ParamWidgetKind::Knob, "-", false},
    {"cc_in", "channel", ParamWidgetKind::Dropdown, "list", false},
    {"cc_in", "resolution", ParamWidgetKind::Switcher, "list", false},
    {"cc_in", "smooth", ParamWidgetKind::Knob, "s / ms", false},
    {"scope", "voice", ParamWidgetKind::Dropdown, "list", false},
    {"scope", "time", ParamWidgetKind::Knob, "s / ms", false},
    {"scope", "trigger", ParamWidgetKind::Dropdown, "list", false},
    {"scope", "level", ParamWidgetKind::Knob, "-", true},
    {"scope", "scale", ParamWidgetKind::Knob, "-", false},
    {"scope", "hold", ParamWidgetKind::Switcher, "list", false},
    {"meter", "voice", ParamWidgetKind::Dropdown, "list", false},
    {"meter", "scale", ParamWidgetKind::Switcher, "list", false},
    {"meter", "hold", ParamWidgetKind::Knob, "s / ms", false},
};

const ParamInfo* find_info_param(const ModuleInfo& info, std::string_view id) {
  for (const ParamInfo& p : info.params)
    if (id == p.id) return &p;
  return nullptr;
}

double param_value(const PatchModule& module, const ModuleInfo& info, std::string_view id) {
  const auto it = module.params.find(std::string(id));
  if (it != module.params.end()) return it->second;
  const ParamInfo* p = find_info_param(info, id);
  return p != nullptr ? double(p->def) : 0.0;
}

int choice_index(double value) { return int(std::lround(value)); }

std::string icon_slug(std::string_view text) {
  std::string out;
  bool last_dash = false;
  for (char c : text) {
    const unsigned char u = static_cast<unsigned char>(c);
    if (std::isalnum(u)) {
      out.push_back(char(std::tolower(u)));
      last_dash = false;
    } else if (!last_dash && !out.empty()) {
      out.push_back('-');
      last_dash = true;
    }
  }
  while (!out.empty() && out.back() == '-') out.pop_back();
  return out;
}

}

std::span<const MainParamSpec> main_param_specs() { return kMainParams; }

const MainParamSpec* find_main_param(std::string_view type, std::string_view param) {
  for (const MainParamSpec& spec : kMainParams)
    if (type == spec.type && param == spec.param) return &spec;
  return nullptr;
}

bool module_main_param_visible(const PatchModule& module, const ModuleInfo& info, const MainParamSpec& spec) {
  if (std::string_view(spec.type) == "filter" && std::string_view(spec.param) == "gain") {
    const int response = choice_index(param_value(module, info, "response"));
    return response == 6 || response == 7 || response == 8;
  }
  return true;
}

bool module_has_editor(std::string_view type) {
  return type == "wavetable" || type == "modal" || type == "eq" || type == "compressor" || type == "curve" ||
         type == "sequencer" || type == "segments" || type == "expression";
}

const char* module_editor_title(std::string_view type) {
  if (type == "wavetable") return "TABLE";
  if (type == "modal") return "MODES";
  if (type == "eq") return "CURVE";
  if (type == "compressor") return "BANDS";
  if (type == "curve") return "CURVE";
  if (type == "sequencer") return "STEPS";
  if (type == "segments") return "SEGMENTS";
  if (type == "expression") return "FORMULA";
  return "";
}

bool module_is_voice_boundary(std::string_view type) { return type == "voice_mix"; }

bool modal_table_b_present(const PatchModule& module) {
  if (!module.data.has_value()) return false;
  const Json& data = *module.data;
  if (!data.is_object() || !data.contains("table_b")) return false;
  const Json& table = data.at("table_b");
  if (table.is_null()) return false;
  if (table.is_array()) return !table.empty();
  if (!table.is_object() || table.empty()) return false;
  if (!table.contains("formula") && table.contains("modes") && table.at("modes").is_array() &&
      table.at("modes").empty())
    return false;
  return true;
}

bool param_disabled(const PatchModule& module, const ModuleInfo& info, std::string_view param) {
  const std::string_view type = info.type != nullptr ? std::string_view(info.type) : std::string_view(module.type);
  if (type == "strike" && param == "length") return choice_index(param_value(module, info, "model")) == 0;
  if (type == "filter" && param == "gain") {
    const int response = choice_index(param_value(module, info, "response"));
    return !(response == 6 || response == 7 || response == 8);
  }
  if (type == "drive" && param == "crush") {
    const int model = choice_index(param_value(module, info, "model"));
    return !(model == 6 || model == 7);
  }
  if (type == "lfo") {
    const bool tempo = choice_index(param_value(module, info, "sync")) != 0;
    if (param == "division") return !tempo;
    if (param == "rate") return tempo;
  }
  if (type == "delay") {
    const bool tempo = choice_index(param_value(module, info, "sync")) != 0;
    if (param == "division") return !tempo;
    if (param == "time") return tempo;
  }
  if (type == "modal" && (param == "b_ratio" || param == "coupling")) return !modal_table_b_present(module);
  return false;
}

bool param_is_wavetable_fine(std::string_view module_type, std::string_view param) {
  return module_type == "wavetable" && param == "fine";
}

ValueSpec param_value_spec(const ModuleInfo& info, std::string_view module_type, const ParamInfo& param) {
  (void)info;
  (void)module_type;
  return param_format_spec(param).spec;
}

double param_engine_to_display(std::string_view module_type, std::string_view param, double engine_value) {
  if (param_is_wavetable_fine(module_type, param)) return engine_value * 100.0;
  if (module_type == "lfo" && param == "phase_offset") return engine_value * 100.0;
  return engine_value;
}

double param_display_to_engine(std::string_view module_type, std::string_view param, double display_value) {
  if (param_is_wavetable_fine(module_type, param)) return display_value / 100.0;
  if (module_type == "lfo" && param == "phase_offset") return display_value / 100.0;
  return display_value;
}

std::string format_module_value(const ModuleInfo& info, std::string_view module_type, const ParamInfo& param,
                                double engine_value) {
  (void)info;
  (void)module_type;
  return format_param_engine_value(param, engine_value);
}

ParamControlResult draw_param_control(const ParamControlRequest& request, ParamControlState& state) {
  ParamControlResult res;
  if (request.display_value == nullptr) return res;
  const float s = request.theme.scale();
  const std::string& name = request.name;
  if (request.widget == ParamWidgetKind::Dropdown || request.widget == ParamWidgetKind::Switcher ||
      request.widget == ParamWidgetKind::Stepper) {
    int value = std::clamp(choice_index(*request.display_value), 0, std::max(0, int(request.spec.choices.size()) - 1));
    const std::vector<std::string>& choices = request.spec.choices;
    bool changed = false;
    if (request.widget == ParamWidgetKind::Dropdown) {
      std::vector<std::string> icons;
      IconCategory category = IconCategory::Ui;
      if (request.module_type == "filter" && std::string_view(request.param.id) == "response") {
        category = IconCategory::Filter;
        for (const std::string& option : choices) icons.push_back(icon_slug(option));
      } else if (request.module_type == "lfo" && std::string_view(request.param.id) == "shape") {
        category = IconCategory::Lfo;
        for (const std::string& option : choices) icons.push_back(icon_slug(option));
      }
      const std::vector<std::string>* icon_ptr = icons.empty() ? nullptr : &icons;
      changed = draw_dropdown(name.c_str(), request.rect, choices, &value, state.dropdown, request.theme,
                              request.fonts, request.viewport, request.disabled, icon_ptr, category);
      res.dropdown_open = state.dropdown.open;
    } else if (request.widget == ParamWidgetKind::Switcher) {
      changed = draw_switcher(name.c_str(), request.rect, choices, &value, request.theme, request.fonts, true,
                              request.disabled);
    } else {
      changed = draw_stepper(name.c_str(), request.rect, &value, 0, std::max(0, int(choices.size()) - 1),
                             state.stepper, request.theme, request.fonts, &choices, request.disabled);
      res.editing = state.stepper.editing;
    }
    if (changed) {
      if (request.on_before_change) request.on_before_change();
      *request.display_value = double(value);
      if (request.on_change) request.on_change(double(value));
      if (request.on_commit) request.on_commit(double(value));
      res.changed = true;
    }
    return res;
  }

  ValueWidgetOptions options;
  options.label = request.show_label && request.param.label != nullptr ? request.param.label : "";
  options.name = name;
  options.size = request.knob_size;
  options.height = request.slider_height;
  options.width = request.width;
  options.disabled = request.disabled;
  options.modulated = request.modulated;
  options.selected = request.selected;
  options.on_select = request.on_select;
  options.on_before_change = [&] {
    if (request.on_before_change) request.on_before_change();
  };
  options.on_change = [&](double v) {
    res.changed = true;
    if (request.on_change) request.on_change(v);
  };
  options.on_commit = [&](double v) {
    res.committed = true;
    if (request.on_commit) request.on_commit(v);
  };
  const ValueUi ui{request.theme, request.fonts};
  ImGui::SetCursorScreenPos(ImVec2(request.rect.x0, request.rect.y0));
  ValueWidgetResult wr;
  if (request.widget == ParamWidgetKind::VerticalSlider) {
    wr = draw_vslider(ui, name.c_str(), request.spec, *request.display_value, options, state.value);
  } else if (request.widget == ParamWidgetKind::TickSlider) {
    wr = draw_tick_slider(ui, name.c_str(), request.spec, *request.display_value, options, state.value);
  } else {
    wr = draw_knob(ui, name.c_str(), request.spec, *request.display_value, options, state.value);
  }
  (void)s;
  res.changed = res.changed || wr.changed;
  res.committed = res.committed || wr.committed;
  res.editing = wr.editing;
  res.focused = wr.focused;
  res.hovered = wr.hovered;
  res.modulation_mark = wr.modulation_mark;
  return res;
}

}
