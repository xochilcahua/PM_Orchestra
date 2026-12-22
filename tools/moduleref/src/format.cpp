// SPDX-License-Identifier: GPL-3.0-or-later
#if defined(__APPLE__)
#define _LIBCPP_DISABLE_AVAILABILITY
#endif
#include <pmo/moduleref/format.h>

#include <algorithm>
#include <charconv>
#include <string_view>
#include <vector>

namespace pmo::moduleref {

namespace {

std::string_view text(const char* value) { return value == nullptr ? std::string_view() : value; }

std::string number(float value) {
  if (value == 0.0f) return "0";
  char buffer[128];
  const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value, std::chars_format::fixed);
  return std::string(buffer, result.ptr);
}

std::string escape_cell(std::string_view value) {
  std::string out;
  out.reserve(value.size());
  for (const char c : value) {
    if (c == '\\') out += "\\\\";
    else if (c == '|') out += "\\|";
    else if (c == '\n') out += "<br>";
    else if (c != '\r') out.push_back(c);
  }
  return out;
}

const char* unit_name(Unit unit) {
  switch (unit) {
    case Unit::Plain: return "Plain";
    case Unit::Semitones: return "Semitones";
    case Unit::Decibels: return "Decibels";
    case Unit::Seconds: return "Seconds";
    case Unit::Choice: return "Choice";
  }
  return "Plain";
}

const char* taper_name(Taper taper) {
  switch (taper) {
    case Taper::Linear: return "Linear";
    case Taper::Fine: return "Fine";
  }
  return "Linear";
}

void write_ports(std::string& out, const char* title, std::span<const PortInfo> ports,
                 std::span<const PortInfo> all_inlets, bool show_copies) {
  out += "### ";
  out += title;
  out += "\n\n";
  if (ports.empty()) {
    out += "None.\n\n";
    return;
  }
  if (show_copies) {
    out += "| Id | Label | Copies |\n| --- | --- | --- |\n";
  } else {
    out += "| Id | Label |\n| --- | --- |\n";
  }
  for (const PortInfo& port : ports) {
    out += "| `";
    out += escape_cell(text(port.id));
    out += "` | ";
    out += escape_cell(text(port.label));
    out += " |";
    if (show_copies) {
      if (port.copies >= 0 && size_t(port.copies) < all_inlets.size()) {
        out += " `";
        out += escape_cell(text(all_inlets[size_t(port.copies)].id));
        out += "` |";
      } else if (port.copies >= 0) {
        out += " ";
        out += std::to_string(port.copies);
        out += " |";
      } else {
        out += " |";
      }
    }
    out += "\n";
  }
  out += "\n";
}

void write_parameters(std::string& out, const ModuleInfo& info) {
  out += "### Parameters\n\n";
  if (info.params.empty()) {
    out += "None.\n\n";
    return;
  }
  out += "| Id | Label | Range | Unit | Default | Taper |\n";
  out += "| --- | --- | --- | --- | --- | --- |\n";
  for (const ParamInfo& param : info.params) {
    out += "| `";
    out += escape_cell(text(param.id));
    out += "` | ";
    out += escape_cell(text(param.label));
    out += " | ";
    out += number(param.min);
    out += " .. ";
    out += number(param.max);
    out += " | ";
    out += unit_name(param.unit);
    out += " | ";
    out += number(param.def);
    out += " | ";
    out += taper_name(param.taper);
    out += " |\n";
  }
  out += "\n";
  bool any_choice = false;
  for (const ParamInfo& param : info.params)
    if (param.unit == Unit::Choice) any_choice = true;
  if (!any_choice) return;
  out += "### Choices\n\n";
  out += "| Parameter | Options |\n| --- | --- |\n";
  for (const ParamInfo& param : info.params) {
    if (param.unit != Unit::Choice) continue;
    out += "| `";
    out += escape_cell(text(param.id));
    out += "` (";
    out += escape_cell(text(param.label));
    out += ") | ";
    for (size_t i = 0; i < param.options.size(); ++i) {
      if (i != 0) out += "; ";
      out += std::to_string(i);
      out += " = ";
      out += escape_cell(text(param.options[i]));
    }
    if (param.structural) out += " (structural)";
    out += " |\n";
  }
  out += "\n";
}

}

std::string format_markdown(std::span<const ModuleInfo> modules) {
  std::vector<const ModuleInfo*> sorted;
  sorted.reserve(modules.size());
  for (const ModuleInfo& info : modules) sorted.push_back(&info);
  std::stable_sort(sorted.begin(), sorted.end(), [](const ModuleInfo* a, const ModuleInfo* b) {
    if (text(a->type) != text(b->type)) return text(a->type) < text(b->type);
    return text(a->label) < text(b->label);
  });
  std::string out = "# Modules\n\n";
  for (const ModuleInfo* info : sorted) {
    out += "## ";
    out += text(info->label);
    out += "\n\nType: `";
    out += escape_cell(text(info->type));
    out += "`\n\n";
    if (!text(info->group).empty()) {
      out += "Group: ";
      out += text(info->group);
      out += "\n\n";
    }
    if (!text(info->help).empty()) {
      out += text(info->help);
      out += "\n\n";
    }
    write_ports(out, "Inlets", info->inlets, info->inlets, true);
    write_ports(out, "Outlets", info->outlets, info->inlets, false);
    write_parameters(out, *info);
  }
  return out;
}

}
