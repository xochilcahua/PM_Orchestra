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

namespace pmo::gate_length_block {

struct GateLengthInfo {
  enum In { kIn };
  enum Param { kModel, kLength };
  enum Out { kOut, kEnd };
  static constexpr PortInfo inlets[] = {{"in", "In"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}, {"end", "End"}};
  static constexpr const char* model_options[] = {"Fixed", "Extend", "Limit"};
  static constexpr ParamInfo params[] = {
      {"model", "Model", 0.0f, 2.0f, 0.0f, Unit::Choice, model_options},
      {"length", "Length", 0.001f, 10.0f, 0.1f, Unit::Seconds, {}, Curve::logarithmic()}};
};

template <class T>
struct GateLengthState {
  using Cond = pmo::dsp::LaneMask<T>;
  using Gate = pmo::dsp::GateFor<T>;
  Gate gate;
  pmo::dsp::Pulse<T> end_pulse;
  float sample_rate = 48000.0f;
  T elapsed = T(0.0f);
  Cond active = pmo::dsp::none_mask<T>();
  Cond prev_out = pmo::dsp::none_mask<T>();

  void prepare_state(float sr) {
    sample_rate = sr > 0.0f ? sr : 48000.0f;
    end_pulse.prepare(sr);
    reset_all();
  }

  void reset_all() {
    pmo::dsp::gate_reset_all(gate);
    end_pulse.reset_all();
    elapsed = T(0.0f);
    active = pmo::dsp::none_mask<T>();
    prev_out = pmo::dsp::none_mask<T>();
  }

  void reset_lanes(Cond lanes) {
    pmo::dsp::gate_reset_lanes(gate, lanes);
    end_pulse.reset_lanes(lanes);
    elapsed = pmo::math::select(lanes, T(0.0f), elapsed);
    active = pmo::dsp::mask_and(active, pmo::dsp::mask_not(lanes));
    prev_out = pmo::dsp::mask_and(prev_out, pmo::dsp::mask_not(lanes));
  }

  int max_silent(int lane) const {
    const Cond waiting = pmo::dsp::mask_or(active, end_pulse.remaining > T(0.0f));
    return pmo::dsp::lane_of(waiting, lane) ? pmo::kEventWaiting : 0;
  }
};

template <class Io>
inline void process_gate_length(
    const Io& io, GateLengthState<std::remove_pointer_t<decltype(io.out(0))>>& state) {
  if (io.frames <= 0) return;
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  using Cond = pmo::dsp::LaneMask<T>;
  const T model = io.value(GateLengthInfo::kModel);
  const Cond m_fixed = model == T(0.0f);
  const Cond m_extend = model == T(1.0f);
  const T sr(state.sample_rate);
  const T* in_p = io.in(GateLengthInfo::kIn);
  const T* len_p = io.param(GateLengthInfo::kLength);
  T* out_p = io.out(GateLengthInfo::kOut);
  T* end_p = io.out(GateLengthInfo::kEnd);
  T elapsed = state.elapsed;
  Cond active = state.active;
  Cond prev_out = state.prev_out;
  for (int i = 0; i < io.frames; ++i) {
    const T x = pmo::dsp::finite(in_p[i]);
    Cond rise = pmo::dsp::none_mask<T>();
    Cond fall = pmo::dsp::none_mask<T>();
    if constexpr (std::is_same_v<T, float>) {
      const Edge edge = state.gate.step(x);
      rise = edge == Edge::Rise;
      fall = edge == Edge::Fall;
    } else {
      const typename pmo::dsp::GateFor<T>::Edges edges = state.gate.step(x);
      rise = edges.rise;
      fall = edges.fall;
    }
    const Cond high = state.gate.high();
    const T len_frames = pmo::dsp::round_half_up(len_p[i] * sr);

    const Cond active_start0 = pmo::dsp::mask_or(active, rise);
    const T elapsed_start0 = pmo::math::select(rise, T(0.0f), elapsed);
    const Cond run0 = pmo::dsp::mask_and(active_start0, elapsed_start0 < len_frames);
    const T elapsed0 = pmo::math::select(run0, elapsed_start0 + T(1.0f), elapsed_start0);

    const Cond active_start1 = pmo::dsp::mask_or(active, fall);
    const T elapsed_start1 = pmo::math::select(fall, T(0.0f), elapsed);
    const Cond run1 = pmo::dsp::mask_and(active_start1, elapsed_start1 < len_frames);
    const Cond cur1 = pmo::dsp::mask_or(high, pmo::dsp::mask_and(pmo::dsp::mask_not(high), run1));
    const Cond active1 = pmo::dsp::mask_and(pmo::dsp::mask_not(high), run1);
    const T elapsed_low1 =
        pmo::math::select(run1, elapsed_start1 + T(1.0f), elapsed_start1);
    const T elapsed1 = pmo::math::select(high, T(0.0f), elapsed_low1);

    const Cond active_start2 = pmo::dsp::mask_or(active, rise);
    const T elapsed_start2 = pmo::math::select(rise, T(0.0f), elapsed);
    const Cond run2 = pmo::dsp::mask_and(active_start2, elapsed_start2 < len_frames);
    const Cond cur2 = pmo::dsp::mask_and(high, run2);
    const Cond active2 = cur2;
    const T elapsed_high2 =
        pmo::math::select(run2, elapsed_start2 + T(1.0f), elapsed_start2);
    const T elapsed2 = pmo::math::select(high, elapsed_high2, elapsed_start2);

    const Cond cur_out =
        pmo::dsp::mask_select(m_fixed, run0, pmo::dsp::mask_select(m_extend, cur1, cur2));
    active =
        pmo::dsp::mask_select(m_fixed, run0, pmo::dsp::mask_select(m_extend, active1, active2));
    elapsed = pmo::math::select(m_fixed, elapsed0, pmo::math::select(m_extend, elapsed1, elapsed2));
    const Cond fell = pmo::dsp::mask_and(prev_out, pmo::dsp::mask_not(cur_out));
    prev_out = cur_out;
    out_p[i] = pmo::math::select(cur_out, T(1.0f), T(0.0f));
    end_p[i] = pmo::dsp::finite(state.end_pulse.step(fell));
  }
  state.elapsed = elapsed;
  state.active = active;
  state.prev_out = prev_out;
}

struct GateLengthScalar : GateLengthInfo {
  static constexpr ModuleInfo info = {
      "gate_length", "Gate Length", inlets, outlets, params, "Clock",
      "Shapes gate duration to a fixed, extended, or limited length and pulses at the end."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset() { state_.reset_all(); }
  void process(const pmo::LaneIo& io) { process_gate_length(io, state_); }
  int max_silent_frames() const { return state_.max_silent(0); }

 private:
  GateLengthState<float> state_;
};

struct GateLength : GateLengthInfo {
  static constexpr ModuleInfo info = {
      "gate_length", "Gate Length", inlets, outlets, params, "Clock",
      "Shapes gate duration to a fixed, extended, or limited length and pulses at the end."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset(m4 lanes) { state_.reset_lanes(lanes); }
  void process(const pmo::GroupIo& io) { process_gate_length(io, state_); }
  int max_silent_frames(int lane) const { return state_.max_silent(lane); }

 private:
  GateLengthState<f4> state_;
};

}
