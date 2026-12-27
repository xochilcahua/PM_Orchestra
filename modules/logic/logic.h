// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/finite.h>
#include <pmo/dsp/gate.h>
#include <pmo/dsp/lane_mask.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <type_traits>

namespace pmo::logic_block {

struct LogicInfo {
  enum In { kA, kB };
  enum Param { kModel };
  enum Out { kOut, kNot };
  static constexpr PortInfo inlets[] = {{"a", "A"}, {"b", "B"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}, {"not", "Not"}};
  static constexpr const char* model_options[] = {
      "And", "Or", "Exclusive Or", "Toggle", "Latch"};
  static constexpr ParamInfo params[] = {
      {"model", "Model", 0.0f, 4.0f, 0.0f, Unit::Choice, model_options}};
};

template <class T>
struct LogicState {
  using Cond = pmo::dsp::LaneMask<T>;
  using Gate = pmo::dsp::GateFor<T>;
  Cond latched = pmo::dsp::none_mask<T>();
  Gate gate_a;
  Gate gate_b;

  void reset_all() {
    latched = pmo::dsp::none_mask<T>();
    pmo::dsp::gate_reset_all(gate_a);
    pmo::dsp::gate_reset_all(gate_b);
  }
  void reset_lanes(Cond lanes) {
    latched = pmo::dsp::mask_and(latched, pmo::dsp::mask_not(lanes));
    pmo::dsp::gate_reset_lanes(gate_a, lanes);
    pmo::dsp::gate_reset_lanes(gate_b, lanes);
  }
};

template <class Io>
inline void process_logic(const Io& io,
                          LogicState<std::remove_pointer_t<decltype(io.out(0))>>& state) {
  if (io.frames <= 0) return;
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  using Cond = pmo::dsp::LaneMask<T>;
  const T model = io.value(LogicInfo::kModel);
  const Cond m_and = model == T(0.0f);
  const Cond m_or = model == T(1.0f);
  const Cond m_xor = model == T(2.0f);
  const Cond m_toggle = model == T(3.0f);
  const Cond m_latch = model == T(4.0f);
  const bool any_and = pmo::dsp::mask_any(m_and);
  const bool any_or = pmo::dsp::mask_any(m_or);
  const bool any_xor = pmo::dsp::mask_any(m_xor);
  const bool any_toggle = pmo::dsp::mask_any(m_toggle);
  const bool any_latch = pmo::dsp::mask_any(m_latch);
  const T* in_a = io.in(LogicInfo::kA);
  const T* in_b = io.in(LogicInfo::kB);
  T* out = io.out(LogicInfo::kOut);
  T* out_not = io.out(LogicInfo::kNot);
  Cond latched = state.latched;
  for (int i = 0; i < io.frames; ++i) {
    const T a = pmo::dsp::finite(in_a[i]);
    const T b = pmo::dsp::finite(in_b[i]);
    const Cond rise_a = pmo::dsp::gate_rise(state.gate_a, a);
    const Cond rise_b = pmo::dsp::gate_rise(state.gate_b, b);
    const Cond high_a = state.gate_a.high();
    const Cond high_b = state.gate_b.high();
    Cond next_latched = latched;
    if (any_toggle) {
      const Cond tog = pmo::dsp::mask_and(pmo::dsp::mask_xor(latched, rise_a),
                                          pmo::dsp::mask_not(rise_b));
      next_latched = pmo::dsp::mask_select(m_toggle, tog, next_latched);
    }
    if (any_latch) {
      const Cond lat = pmo::dsp::mask_and(pmo::dsp::mask_or(latched, rise_a),
                                          pmo::dsp::mask_not(rise_b));
      next_latched = pmo::dsp::mask_select(m_latch, lat, next_latched);
    }
    latched = next_latched;
    Cond res = pmo::dsp::none_mask<T>();
    if (any_and) {
      res = pmo::dsp::mask_or(res, pmo::dsp::mask_and(m_and, pmo::dsp::mask_and(high_a, high_b)));
    }
    if (any_or) {
      res = pmo::dsp::mask_or(res, pmo::dsp::mask_and(m_or, pmo::dsp::mask_or(high_a, high_b)));
    }
    if (any_xor) {
      res = pmo::dsp::mask_or(res, pmo::dsp::mask_and(m_xor, pmo::dsp::mask_xor(high_a, high_b)));
    }
    if (any_toggle || any_latch) {
      res = pmo::dsp::mask_or(
          res, pmo::dsp::mask_and(pmo::dsp::mask_or(m_toggle, m_latch), latched));
    }
    out[i] = pmo::dsp::finite(math::select(res, T(1.0f), T(0.0f)));
    out_not[i] = pmo::dsp::finite(math::select(res, T(0.0f), T(1.0f)));
  }
  state.latched = latched;
}

struct LogicScalar : LogicInfo {
  static constexpr ModuleInfo info = {
      "logic", "Logic", inlets, outlets, params, "Logic",
      "Boolean logic, toggle flip-flop, and set-reset latch on two gate signals."};
  void prepare(const pmo::Setup&) { state_.reset_all(); }
  void reset() { state_.reset_all(); }
  void process(const pmo::LaneIo& io) { process_logic(io, state_); }

 private:
  LogicState<float> state_;
};

struct Logic : LogicInfo {
  static constexpr ModuleInfo info = {
      "logic", "Logic", inlets, outlets, params, "Logic",
      "Boolean logic, toggle flip-flop, and set-reset latch on two gate signals."};
  void prepare(const pmo::Setup&) { state_.reset_all(); }
  void reset(m4 lanes) { state_.reset_lanes(lanes); }
  void process(const pmo::GroupIo& io) { process_logic(io, state_); }

 private:
  LogicState<f4> state_;
};

}
