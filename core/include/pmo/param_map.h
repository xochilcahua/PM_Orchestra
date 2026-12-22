// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/module.h>

#include <cmath>

namespace pmo {

inline float param_from_slot(const ParamInfo& p, float slot) {
  if (!(slot > 0.0f)) slot = 0.0f;
  if (slot > 1.0f) slot = 1.0f;
  if (slot == 0.0f) return p.min;
  if (slot == 1.0f) return p.max;
  if (p.unit == Unit::Choice) return float(int(slot * p.max + 0.5f));
  if (p.taper == Taper::Fine) slot = slot * slot * slot * slot;
  return p.min + slot * (p.max - p.min);
}

inline float slot_from_param(const ParamInfo& p, float value) {
  if (!(p.max > p.min)) return 0.0f;
  float s = (value - p.min) / (p.max - p.min);
  if (!(s > 0.0f)) s = 0.0f;
  if (s > 1.0f) s = 1.0f;
  if (p.unit != Unit::Choice && p.taper == Taper::Fine) s = std::sqrt(std::sqrt(s));
  return s;
}

}
