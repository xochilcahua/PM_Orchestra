// SPDX-License-Identifier: GPL-3.0-or-later
#include <patchbay/param_format.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>
#include <string_view>

namespace pmo::ui {

namespace {

std::string_view trim_view(std::string_view text) {
  while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) text.remove_prefix(1);
  while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.remove_suffix(1);
  return text;
}

std::string lower_trim(std::string_view text) {
  text = trim_view(text);
  std::string out;
  out.reserve(text.size());
  for (char c : text) out.push_back(char(std::tolower(static_cast<unsigned char>(c))));
  return out;
}

bool ends_with(std::string_view text, std::string_view suffix) {
  return text.size() >= suffix.size() && text.substr(text.size() - suffix.size()) == suffix;
}

std::string_view param_id(const ParamInfo& p) { return p.id != nullptr ? std::string_view(p.id) : std::string_view(); }

std::string display_unit_for(const ParamInfo& p) {
  const std::string_view id = param_id(p);
  if (p.unit == Unit::Choice) return "list";
  if (p.unit == Unit::Decibels) return "dB";
  if (p.unit == Unit::Seconds) return "s / ms";
  if (p.unit == Unit::Hertz) return "Hz";
  if (p.unit == Unit::Semitones) {
    if (id == "coarse" || id == "sweep") return "semitones";
    if (id == "fine" && p.min == -1.0f && p.max == 1.0f) return "cents";
    return "Hz";
  }
  if (id == "fine") return "cents";
  if (id == "density") return "per second";
  if (id == "rate") return "Hz";
  if (id == "shift") return "Hz";
  if (id == "ratio" || id == "b_ratio") return "x";
  if (ends_with(id, "_ratio")) return ": 1";
  if (id == "velocity_to_hardness") return "octaves";
  if (id == "phase_offset") return "%";
  if (id == "crush") return "bits or factor";
  return "-";
}

bool is_display_int(const ParamInfo& p) {
  if (p.unit == Unit::Choice) return false;
  const std::string_view id = param_id(p);
  return id == "harmonics" || id == "seed" || (id == "unison" && p.unit == Unit::Plain);
}

std::string unit_name(Unit unit) {
  switch (unit) {
    case Unit::Semitones: return "Semitones";
    case Unit::Decibels: return "Decibels";
    case Unit::Seconds: return "Seconds";
    case Unit::Hertz: return "Hertz";
    case Unit::Choice: return "Choice";
    case Unit::Plain: return "Plain";
  }
  return "Plain";
}

}

ParamFormatSpec param_format_spec(const ParamInfo& param) {
  ParamFormatSpec out;
  ValueSpec& spec = out.spec;
  spec.id = param.id != nullptr ? param.id : "";
  spec.unit = unit_name(param.unit);
  spec.min = double(param.min);
  spec.max = double(param.max);
  spec.default_value = double(param.def);
  spec.curve = param.curve;
  spec.centred = param.min < 0.0f && param.max > 0.0f;
  if (param.unit == Unit::Choice) {
    spec.type = "choice";
    spec.display_unit = "list";
    for (const char* option : param.options) spec.choices.emplace_back(option != nullptr ? option : "");
    return out;
  }
  spec.type = is_display_int(param) ? "int" : "float";
  spec.display_unit = display_unit_for(param);
  const std::string_view id = param_id(param);
  if (id == "fine") {
    if (param.unit == Unit::Semitones && param.min == -1.0f && param.max == 1.0f) {
      spec.unit = "Plain";
      spec.min = double(param.min) * 100.0;
      spec.max = double(param.max) * 100.0;
      spec.default_value = double(param.def) * 100.0;
      out.to_display = 100.0;
      out.to_engine = 0.01;
      spec.centred = true;
    }
    spec.display_unit = "cents";
  } else if (id == "phase_offset") {
    spec.unit = "Plain";
    spec.min = double(param.min) * 100.0;
    spec.max = double(param.max) * 100.0;
    spec.default_value = double(param.def) * 100.0;
    out.to_display = 100.0;
    out.to_engine = 0.01;
    spec.display_unit = "%";
  } else if (id == "coarse" || id == "sweep") {
    spec.unit = "Semitones";
    spec.display_unit = "semitones";
  }
  spec.curve = param.curve.scaled(out.to_display);
  return out;
}

std::string format_param_engine_value(const ParamInfo& param, double engine_value) {
  const ParamFormatSpec format = param_format_spec(param);
  return format_spec_value(engine_value * format.to_display, format.spec);
}

bool parse_param_engine_value(const ParamInfo& param, std::string_view text, double& engine_value) {
  const ParamFormatSpec format = param_format_spec(param);
  const double parsed = parse_user_typed_value(text, format.spec);
  if (std::isnan(parsed)) return false;
  if (format.spec.type == "choice") {
    if (parsed < 0.0 || parsed > double(format.spec.choices.size() - 1) + 0.5) return false;
    engine_value = std::round(parsed);
    return true;
  }
  const double lo = double(param.min);
  const double hi = double(param.max);
  double engine = parsed * format.to_engine;
  if (format.spec.type == "int") engine = std::round(engine);
  if (engine < lo || engine > hi) {
    const double clamped = std::clamp(engine, lo, hi);
    const std::string formatted = format_param_engine_value(param, clamped);
    if (lower_trim(text) != lower_trim(formatted)) return false;
    engine_value = clamped;
    return true;
  }
  engine_value = std::clamp(engine, lo, hi);
  return true;
}

ParamTextCommit commit_param_engine_text(const ParamInfo& param, double current_engine, std::string_view text) {
  ParamTextCommit out;
  out.engine_value = current_engine;
  if (trim_view(text) == std::string_view(format_param_engine_value(param, current_engine))) {
    out.valid = true;
    return out;
  }
  double parsed = 0.0;
  if (!parse_param_engine_value(param, text, parsed)) return out;
  out.valid = true;
  if (parsed == current_engine) {
    out.engine_value = current_engine;
    return out;
  }
  out.changed = true;
  out.engine_value = parsed;
  return out;
}

}
