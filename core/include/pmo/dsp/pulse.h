// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/lane_mask.h>
#include <pmo/math.h>

namespace pmo::dsp {

template <class T>
struct Pulse {
  using Cond = LaneMask<T>;
  T remaining = T(0.0f);
  float length = 1.0f;

  void prepare(float sample_rate) {
    const float sr = sample_rate > 0.0f ? sample_rate : 48000.0f;
    const int n = int(sr * 0.001f + 0.5f);
    length = float(n > 1 ? n : 1);
    reset_all();
  }

  void reset_all() { remaining = T(0.0f); }

  void reset_lanes(Cond lanes) { remaining = math::select(lanes, T(0.0f), remaining); }

  T step(Cond trigger) {
    remaining = math::select(trigger, T(length), remaining);
    const Cond active = remaining > T(0.0f);
    remaining = math::max(remaining - T(1.0f), T(0.0f));
    return math::select(active, T(1.0f), T(0.0f));
  }
};

}
