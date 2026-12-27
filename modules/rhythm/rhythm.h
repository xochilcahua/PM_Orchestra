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

namespace pmo::rhythm_block {

struct RhythmInfo {
  enum In { kClock, kReset };
  enum Param { kSteps, kHits, kRotate };
  enum Out { kOut, kRest, kPhase };
  static constexpr PortInfo inlets[] = {{"clock", "Clock"}, {"reset", "Reset"}};
  static constexpr PortInfo outlets[] = {{"out", "Hit"}, {"rest", "Rest"}, {"phase", "Position"}};
  static constexpr ParamInfo params[] = {
      {"steps", "Steps", 1.0f, 32.0f, 16.0f, Unit::Plain, {}, Curve::linear()},
      {"hits", "Hits", 0.0f, 32.0f, 5.0f, Unit::Plain, {}, Curve::linear()},
      {"rotate", "Rotate", 0.0f, 31.0f, 0.0f, Unit::Plain, {}, Curve::linear()}};
};

template <class T>
struct RhythmState {
  using Cond = pmo::dsp::LaneMask<T>;
  using Gate = pmo::dsp::GateFor<T>;
  Gate clock_gate;
  Gate reset_gate;
  pmo::dsp::Pulse<T> hit_pulse;
  pmo::dsp::Pulse<T> rest_pulse;
  T step = T(0.0f);
  Cond has_stepped = pmo::dsp::none_mask<T>();

  void prepare_state(float sr) {
    hit_pulse.prepare(sr);
    rest_pulse.prepare(sr);
    reset_all();
  }

  void reset_all() {
    pmo::dsp::gate_reset_all(clock_gate);
    pmo::dsp::gate_reset_all(reset_gate);
    hit_pulse.reset_all();
    rest_pulse.reset_all();
    step = T(0.0f);
    has_stepped = pmo::dsp::none_mask<T>();
  }

  void reset_lanes(Cond lanes) {
    pmo::dsp::gate_reset_lanes(clock_gate, lanes);
    pmo::dsp::gate_reset_lanes(reset_gate, lanes);
    hit_pulse.reset_lanes(lanes);
    rest_pulse.reset_lanes(lanes);
    step = pmo::math::select(lanes, T(0.0f), step);
    has_stepped = pmo::dsp::mask_and(has_stepped, pmo::dsp::mask_not(lanes));
  }
};

template <class Io>
inline void process_rhythm(const Io& io,
                           RhythmState<std::remove_pointer_t<decltype(io.out(0))>>& state) {
  if (io.frames <= 0) return;
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  using Cond = pmo::dsp::LaneMask<T>;
  const T* clock_p = io.in(RhythmInfo::kClock);
  const T* reset_p = io.in(RhythmInfo::kReset);
  const T* steps_p = io.param(RhythmInfo::kSteps);
  const T* hits_p = io.param(RhythmInfo::kHits);
  const T* rotate_p = io.param(RhythmInfo::kRotate);
  T* out_p = io.out(RhythmInfo::kOut);
  T* rest_p = io.out(RhythmInfo::kRest);
  T* phase_p = io.out(RhythmInfo::kPhase);
  T step = state.step;
  Cond has_stepped = state.has_stepped;
  for (int i = 0; i < io.frames; ++i) {
    const Cond reset_rise =
        pmo::dsp::gate_rise(state.reset_gate, pmo::dsp::finite(reset_p[i]));
    const Cond clock_rise =
        pmo::dsp::gate_rise(state.clock_gate, pmo::dsp::finite(clock_p[i]));
    const T steps = pmo::math::min(
        pmo::math::max(pmo::dsp::round_half_up(steps_p[i]), T(1.0f)), T(32.0f));
    const T hits = pmo::math::min(
        pmo::math::max(pmo::dsp::round_half_up(hits_p[i]), T(0.0f)), steps);
    const T rotate = pmo::math::min(
        pmo::math::max(pmo::dsp::round_half_up(rotate_p[i]), T(0.0f)), T(31.0f));
    const Cond shrink = step >= steps;
    const T reduced = step - pmo::math::floor(step / steps) * steps;
    step = pmo::math::select(shrink, reduced, step);
    step = pmo::math::select(reset_rise, T(0.0f), step);
    has_stepped = pmo::dsp::mask_and(has_stepped, pmo::dsp::mask_not(reset_rise));
    const Cond first = pmo::dsp::mask_and(clock_rise, pmo::dsp::mask_not(has_stepped));
    const Cond advance = pmo::dsp::mask_and(clock_rise, has_stepped);
    const T incremented = step + T(1.0f);
    const T wrapped = pmo::math::select(incremented >= steps, incremented - steps, incremented);
    step = pmo::math::select(advance, wrapped, step);
    step = pmo::math::select(first, T(0.0f), step);
    has_stepped = pmo::dsp::mask_or(has_stepped, clock_rise);
    const T total = (step + rotate) * hits;
    const T rem = total - pmo::math::floor(total / steps) * steps;
    const Cond is_hit = rem < hits;
    const Cond hit_trig = pmo::dsp::mask_and(clock_rise, is_hit);
    const Cond rest_trig = pmo::dsp::mask_and(clock_rise, pmo::dsp::mask_not(is_hit));
    out_p[i] = pmo::dsp::finite(state.hit_pulse.step(hit_trig));
    rest_p[i] = pmo::dsp::finite(state.rest_pulse.step(rest_trig));
    const T ph = pmo::math::select(has_stepped, step / steps, T(0.0f));
    phase_p[i] = pmo::dsp::finite(ph);
  }
  state.step = step;
  state.has_stepped = has_stepped;
}

struct RhythmScalar : RhythmInfo {
  static constexpr ModuleInfo info = {
      "rhythm", "Rhythm", inlets, outlets, params, "Clock",
      "Euclidean rhythm generator emitting hit and rest pulses with step position."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset() { state_.reset_all(); }
  void process(const pmo::LaneIo& io) { process_rhythm(io, state_); }

 private:
  RhythmState<float> state_;
};

struct Rhythm : RhythmInfo {
  static constexpr ModuleInfo info = {
      "rhythm", "Rhythm", inlets, outlets, params, "Clock",
      "Euclidean rhythm generator emitting hit and rest pulses with step position."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset(m4 lanes) { state_.reset_lanes(lanes); }
  void process(const pmo::GroupIo& io) { process_rhythm(io, state_); }

 private:
  RhythmState<f4> state_;
};

}
