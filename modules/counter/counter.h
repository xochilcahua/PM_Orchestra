// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/finite.h>
#include <pmo/dsp/gate.h>
#include <pmo/dsp/lane_mask.h>
#include <pmo/dsp/pulse.h>
#include <pmo/dsp/rounding.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <type_traits>

namespace pmo::counter_block {

struct CounterInfo {
  enum In { kUp, kDown, kReset };
  enum Param { kLength, kStep, kLimit };
  enum Out { kOut, kWrap };
  static constexpr PortInfo inlets[] = {{"up", "Up"}, {"down", "Down"}, {"reset", "Reset"}};
  static constexpr PortInfo outlets[] = {{"out", "Count"}, {"wrap", "Wrap"}};
  static constexpr const char* limit_options[] = {"Wrap", "Stop"};
  static constexpr ParamInfo params[] = {
      {"length", "Length", 1.0f, 128.0f, 8.0f, Unit::Plain, {}, Curve::linear()},
      {"step", "Step", -24.0f, 24.0f, 1.0f, Unit::Plain, {}, Curve::linear()},
      {"limit", "At the End", 0.0f, 1.0f, 0.0f, Unit::Choice, limit_options}};
};

template <class T>
struct CounterState {
  using Cond = pmo::dsp::LaneMask<T>;
  using Gate = pmo::dsp::GateFor<T>;
  Gate up_gate;
  Gate down_gate;
  Gate reset_gate;
  pmo::dsp::Pulse<T> wrap_pulse;
  T count = T(0.0f);

  void prepare_state(float sr) {
    wrap_pulse.prepare(sr);
    reset_all();
  }

  void reset_all() {
    pmo::dsp::gate_reset_all(up_gate);
    pmo::dsp::gate_reset_all(down_gate);
    pmo::dsp::gate_reset_all(reset_gate);
    wrap_pulse.reset_all();
    count = T(0.0f);
  }

  void reset_lanes(Cond lanes) {
    pmo::dsp::gate_reset_lanes(up_gate, lanes);
    pmo::dsp::gate_reset_lanes(down_gate, lanes);
    pmo::dsp::gate_reset_lanes(reset_gate, lanes);
    wrap_pulse.reset_lanes(lanes);
    count = pmo::math::select(lanes, T(0.0f), count);
  }
};

template <class Io>
inline void process_counter(const Io& io,
                            CounterState<std::remove_pointer_t<decltype(io.out(0))>>& state) {
  if (io.frames <= 0) return;
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  using Cond = pmo::dsp::LaneMask<T>;
  const T limit = io.value(CounterInfo::kLimit);
  const Cond stop_mode = limit == T(1.0f);
  const T* up_p = io.in(CounterInfo::kUp);
  const T* down_p = io.in(CounterInfo::kDown);
  const T* reset_p = io.in(CounterInfo::kReset);
  const T* length_p = io.param(CounterInfo::kLength);
  const T* step_p = io.param(CounterInfo::kStep);
  T* out_p = io.out(CounterInfo::kOut);
  T* wrap_p = io.out(CounterInfo::kWrap);
  T count = state.count;
  for (int i = 0; i < io.frames; ++i) {
    const Cond up_rise = pmo::dsp::gate_rise(state.up_gate, pmo::dsp::finite(up_p[i]));
    const Cond down_rise = pmo::dsp::gate_rise(state.down_gate, pmo::dsp::finite(down_p[i]));
    const Cond reset_rise = pmo::dsp::gate_rise(state.reset_gate, pmo::dsp::finite(reset_p[i]));
    const T length = pmo::math::min(
        pmo::math::max(pmo::dsp::round_half_up(length_p[i]), T(1.0f)), T(128.0f));
    const Cond shrink = count >= length;
    if (pmo::dsp::mask_any(shrink)) {
      const T reduced = count - pmo::math::floor(count / length) * length;
      count = pmo::math::select(shrink, reduced, count);
    }
    const Cond up = pmo::dsp::mask_and(up_rise, pmo::dsp::mask_not(down_rise));
    const Cond down = pmo::dsp::mask_and(down_rise, pmo::dsp::mask_not(up_rise));
    const T up_next = count + T(1.0f);
    const Cond up_wrap = up_next >= length;
    const T up_count = pmo::math::select(
        up_wrap, pmo::math::select(stop_mode, length - T(1.0f), T(0.0f)), up_next);
    const T down_next = count - T(1.0f);
    const Cond down_wrap = count == T(0.0f);
    const T down_count = pmo::math::select(
        down_wrap, pmo::math::select(stop_mode, T(0.0f), length - T(1.0f)), down_next);
    const Cond wrap_trig =
        pmo::dsp::mask_and(pmo::dsp::mask_not(reset_rise),
                           pmo::dsp::mask_or(pmo::dsp::mask_and(up, up_wrap),
                                             pmo::dsp::mask_and(down, down_wrap)));
    count = pmo::math::select(down, down_count, count);
    count = pmo::math::select(up, up_count, count);
    count = pmo::math::select(reset_rise, T(0.0f), count);
    out_p[i] = pmo::dsp::finite(count * step_p[i]);
    wrap_p[i] = pmo::dsp::finite(state.wrap_pulse.step(wrap_trig));
  }
  state.count = count;
}

struct CounterScalar : CounterInfo {
  static constexpr ModuleInfo info = {
      "counter", "Counter", inlets, outlets, params, "Clock",
      "Counts pulses up and down within a length, wrapping or stopping at the ends."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset() { state_.reset_all(); }
  void process(const pmo::LaneIo& io) { process_counter(io, state_); }

 private:
  CounterState<float> state_;
};

struct Counter : CounterInfo {
  static constexpr ModuleInfo info = {
      "counter", "Counter", inlets, outlets, params, "Clock",
      "Counts pulses up and down within a length, wrapping or stopping at the ends."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset(m4 lanes) { state_.reset_lanes(lanes); }
  void process(const pmo::GroupIo& io) { process_counter(io, state_); }

 private:
  CounterState<f4> state_;
};

}
