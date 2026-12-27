// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/finite.h>
#include <pmo/dsp/lane_mask.h>
#include <pmo/dsp/pulse.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <type_traits>

namespace pmo::edge {

struct EdgeInfo {
  enum In { kIn };
  enum Param { kThreshold, kAmount };
  enum Out { kRise, kFall, kChange };
  static constexpr PortInfo inlets[] = {{"in", "In"}};
  static constexpr PortInfo outlets[] = {
      {"rise", "Rise"}, {"fall", "Fall"}, {"change", "Change"}};
  static constexpr ParamInfo params[] = {
      {"threshold", "Threshold", -100.0f, 100.0f, 0.5f, Unit::Plain, {}, Curve::two_sided(1.0f)},
      {"amount", "Change By", 0.0f, 10.0f, 0.01f, Unit::Plain, {}, Curve::middle(0.5f)}};
};

template <class T>
struct EdgeState {
  using Cond = pmo::dsp::LaneMask<T>;
  Cond above = pmo::dsp::none_mask<T>();
  T last_val = T(0.0f);
  Cond fresh = pmo::dsp::all_mask<T>();
  pmo::dsp::Pulse<T> rise_pulse;
  pmo::dsp::Pulse<T> fall_pulse;
  pmo::dsp::Pulse<T> change_pulse;

  void prepare_state(float sr) {
    rise_pulse.prepare(sr);
    fall_pulse.prepare(sr);
    change_pulse.prepare(sr);
    reset_all();
  }
  void reset_all() {
    above = pmo::dsp::none_mask<T>();
    last_val = T(0.0f);
    fresh = pmo::dsp::all_mask<T>();
    rise_pulse.reset_all();
    fall_pulse.reset_all();
    change_pulse.reset_all();
  }
  void reset_lanes(Cond lanes) {
    above = pmo::dsp::mask_and(above, pmo::dsp::mask_not(lanes));
    last_val = math::select(lanes, T(0.0f), last_val);
    fresh = pmo::dsp::mask_or(fresh, lanes);
    rise_pulse.reset_lanes(lanes);
    fall_pulse.reset_lanes(lanes);
    change_pulse.reset_lanes(lanes);
  }
};

template <class Io>
inline void process_edge(const Io& io,
                         EdgeState<std::remove_pointer_t<decltype(io.out(0))>>& state) {
  if (io.frames <= 0) return;
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  using Cond = pmo::dsp::LaneMask<T>;
  const T* in_p = io.in(EdgeInfo::kIn);
  const T* thresh_p = io.param(EdgeInfo::kThreshold);
  const T* amt_p = io.param(EdgeInfo::kAmount);
  T* out_rise = io.out(EdgeInfo::kRise);
  T* out_fall = io.out(EdgeInfo::kFall);
  T* out_change = io.out(EdgeInfo::kChange);
  Cond above = state.above;
  T last_val = state.last_val;
  Cond fresh = state.fresh;
  for (int i = 0; i < io.frames; ++i) {
    const T x = pmo::dsp::finite(in_p[i]);
    const T thresh = thresh_p[i];
    const T amt = amt_p[i];
    const Cond now_above = x > thresh;
    const Cond is_rise = pmo::dsp::mask_and(now_above, pmo::dsp::mask_not(above));
    const Cond is_fall = pmo::dsp::mask_and(above, pmo::dsp::mask_not(now_above));
    above = now_above;
    const Cond differs = math::abs(x - last_val) > amt;
    const Cond is_change = pmo::dsp::mask_and(differs, pmo::dsp::mask_not(fresh));
    last_val = math::select(pmo::dsp::mask_or(fresh, is_change), x, last_val);
    fresh = pmo::dsp::none_mask<T>();
    out_rise[i] = pmo::dsp::finite(state.rise_pulse.step(is_rise));
    out_fall[i] = pmo::dsp::finite(state.fall_pulse.step(is_fall));
    out_change[i] = pmo::dsp::finite(state.change_pulse.step(is_change));
  }
  state.above = above;
  state.last_val = last_val;
  state.fresh = fresh;
}

struct EdgeScalar : EdgeInfo {
  static constexpr ModuleInfo info = {
      "edge", "Edge", inlets, outlets, params, "Logic",
      "Emits 1 ms pulses on rising edge, falling edge, or value change."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset() { state_.reset_all(); }
  void process(const pmo::LaneIo& io) { process_edge(io, state_); }

 private:
  EdgeState<float> state_;
};

struct Edge : EdgeInfo {
  static constexpr ModuleInfo info = {
      "edge", "Edge", inlets, outlets, params, "Logic",
      "Emits 1 ms pulses on rising edge, falling edge, or value change."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset(m4 lanes) { state_.reset_lanes(lanes); }
  void process(const pmo::GroupIo& io) { process_edge(io, state_); }

 private:
  EdgeState<f4> state_;
};

}
