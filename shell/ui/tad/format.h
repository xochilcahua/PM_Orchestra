// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string>
#include <string_view>
#include <vector>

namespace pmo::ui {

enum class Taper { Linear, Fine };

struct ValueSpec {
  double min = 0.0;
  double max = 1.0;
  double default_value = 0.0;
  std::string id;
  std::string unit;
  std::string display_unit;
  std::string type = "float";
  Taper taper = Taper::Linear;
  bool centred = false;
  std::vector<std::string> choices;
};

double semitones_to_hz(double semitones);
double hz_to_semitones(double hz);
std::string format_hz(double hz);
std::string format_sec(double sec);
std::string format_spec_value(double value, const ValueSpec& spec);
double parse_user_typed_value(std::string_view raw, const ValueSpec& spec);
double val_to_norm(double val, double min, double max, Taper taper, bool centred);
double norm_to_val(double norm, double min, double max, Taper taper, bool centred);

}
