// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <type_traits>

#include <pmo/dsp/lane_mask.h>
#include <pmo/module.h>

namespace pmo::dsp {

template <class T>
using GateFor = std::conditional_t<std::is_same_v<T, float>, GateReader, GateReader4>;

inline bool gate_rise(GateReader& g, float x) { return g.step(x) == Edge::Rise; }
inline m4 gate_rise(GateReader4& g, f4 x) { return g.step(x).rise; }
inline void gate_reset_all(GateReader& g) { g.reset(); }
inline void gate_reset_all(GateReader4& g) { g.reset(m4::all()); }
inline void gate_reset_lanes(GateReader& g, bool lanes) {
  if (lanes) g.reset();
}
inline void gate_reset_lanes(GateReader4& g, m4 lanes) { g.reset(lanes); }

}
