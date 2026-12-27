// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/finite.h>
#include <pmo/dsp/gate.h>
#include <pmo/dsp/lane_mask.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <type_traits>

namespace pmo::chance {

struct ChanceInfo {
  enum In { kIn };
  enum Param { kChance };
  enum Out { kOut, kOther };
  static constexpr PortInfo inlets[] = {{"in", "In"}};
  static constexpr PortInfo outlets[] = {{"out", "Pass"}, {"other", "Other"}};
  static constexpr ParamInfo params[] = {
      {"chance", "Chance", 0.0f, 1.0f, 0.5f, Unit::Plain, {}, Curve::linear()}};
};

template <class T>
struct ChanceState {
  using Cond = pmo::dsp::LaneMask<T>;
  using Gate = pmo::dsp::GateFor<T>;
  Gate gate;
  Cond passed = pmo::dsp::none_mask<T>();

  void reset_all() {
    pmo::dsp::gate_reset_all(gate);
    passed = pmo::dsp::none_mask<T>();
  }
  void reset_lanes(Cond lanes) {
    pmo::dsp::gate_reset_lanes(gate, lanes);
    passed = pmo::dsp::mask_and(passed, pmo::dsp::mask_not(lanes));
  }
};

template <class Io>
inline void process_chance(const Io& io,
                           ChanceState<std::remove_pointer_t<decltype(io.out(0))>>& state) {
  if (io.frames <= 0) return;
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  using Cond = pmo::dsp::LaneMask<T>;
  const T* in_p = io.in(ChanceInfo::kIn);
  const T* chance_p = io.param(ChanceInfo::kChance);
  T* out = io.out(ChanceInfo::kOut);
  T* other = io.out(ChanceInfo::kOther);
  Cond passed = state.passed;
  for (int i = 0; i < io.frames; ++i) {
    const T x = pmo::dsp::finite(in_p[i]);
    const T p = chance_p[i];
    const T u = io.rng().uniform();
    const Cond rise = pmo::dsp::gate_rise(state.gate, x);
    const Cond high = state.gate.high();
    passed = pmo::dsp::mask_select(rise, u < p, passed);
    const Cond to_out = pmo::dsp::mask_and(high, passed);
    const Cond to_other = pmo::dsp::mask_and(high, pmo::dsp::mask_not(passed));
    out[i] = pmo::dsp::finite(math::select(to_out, x, T(0.0f)));
    other[i] = pmo::dsp::finite(math::select(to_other, x, T(0.0f)));
  }
  state.passed = passed;
}

struct ChanceScalar : ChanceInfo {
  static constexpr ModuleInfo info = {
      "chance", "Chance", inlets, outlets, params, "Logic",
      "Randomly routes each incoming gate to Pass or Other."};
  void prepare(const pmo::Setup&) { state_.reset_all(); }
  void reset() { state_.reset_all(); }
  void process(const pmo::LaneIo& io) { process_chance(io, state_); }

 private:
  ChanceState<float> state_;
};

struct Chance : ChanceInfo {
  static constexpr ModuleInfo info = {
      "chance", "Chance", inlets, outlets, params, "Logic",
      "Randomly routes each incoming gate to Pass or Other."};
  void prepare(const pmo::Setup&) { state_.reset_all(); }
  void reset(m4 lanes) { state_.reset_lanes(lanes); }
  void process(const pmo::GroupIo& io) { process_chance(io, state_); }

 private:
  ChanceState<f4> state_;
};

}
