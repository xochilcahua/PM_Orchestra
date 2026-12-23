// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/module.h>
#include <tad/format.h>

#include <string>
#include <string_view>

namespace pmo::ui {

struct ParamFormatSpec {
  ValueSpec spec;
  double to_display = 1.0;
  double to_engine = 1.0;
};

struct ParamTextCommit {
  bool valid = false;
  bool changed = false;
  double engine_value = 0.0;
};

ParamFormatSpec param_format_spec(const ParamInfo& param);
std::string format_param_engine_value(const ParamInfo& param, double engine_value);
bool parse_param_engine_value(const ParamInfo& param, std::string_view text, double& engine_value);
ParamTextCommit commit_param_engine_text(const ParamInfo& param, double current_engine, std::string_view text);

}
