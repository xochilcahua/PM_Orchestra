// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/finite.h>
#include <pmo/dsp/gate.h>
#include <pmo/dsp/lane_mask.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <type_traits>

namespace pmo::accumulate {

struct AccumulateInfo {
  enum In { kIn, kReset };
  enum Param { kModel, kLimit, kLow, kHigh };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"in", "In"}, {"reset", "Reset"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr const char* model_options[] = {"Sum", "Rate"};
  static constexpr const char* limit_options[] = {"Stop", "Wrap"};
  static constexpr ParamInfo params[] = {
      {"model", "Model", 0.0f, 1.0f, 0.0f, Unit::Choice, model_options},
      {"limit", "At the Limit", 0.0f, 1.0f, 0.0f, Unit::Choice, limit_options},
      {"low", "Low", -100.0f, 100.0f, 0.0f, Unit::Plain, {}, Curve::two_sided(1.0f)},
      {"high", "High", -100.0f, 100.0f, 1.0f, Unit::Plain, {}, Curve::two_sided(1.0f)}};
};

template <class T>
struct AccumulateState {
  using Cond = pmo::dsp::LaneMask<T>;
  using Gate = pmo::dsp::GateFor<T>;
  T acc = T(0.0f);
  T comp = T(0.0f);
  T prev_in = T(0.0f);
  Cond sum_fresh = pmo::dsp::all_mask<T>();
  Cond rate_fresh = pmo::dsp::all_mask<T>();
  Gate reset_gate;
  float sample_rate = 48000.0f;

  void prepare_state(float sr) {
    sample_rate = sr > 0.0f ? sr : 48000.0f;
    reset_all();
  }
  void reset_all() {
    acc = T(0.0f);
    comp = T(0.0f);
    prev_in = T(0.0f);
    sum_fresh = pmo::dsp::all_mask<T>();
    rate_fresh = pmo::dsp::all_mask<T>();
    pmo::dsp::gate_reset_all(reset_gate);
  }
  void reset_lanes(Cond lanes) {
    acc = math::select(lanes, T(0.0f), acc);
    comp = math::select(lanes, T(0.0f), comp);
    prev_in = math::select(lanes, T(0.0f), prev_in);
    sum_fresh = pmo::dsp::mask_or(sum_fresh, lanes);
    rate_fresh = pmo::dsp::mask_or(rate_fresh, lanes);
    pmo::dsp::gate_reset_lanes(reset_gate, lanes);
  }
};

template <class Io>
inline void process_accumulate(const Io& io,
                               AccumulateState<std::remove_pointer_t<decltype(io.out(0))>>& state) {
  if (io.frames <= 0) return;
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  using Cond = pmo::dsp::LaneMask<T>;
  const T model = io.value(AccumulateInfo::kModel);
  const T limit = io.value(AccumulateInfo::kLimit);
  const Cond m_sum = model == T(0.0f);
  const Cond m_rate = model == T(1.0f);
  const Cond m_stop = limit == T(0.0f);
  const Cond m_wrap = limit == T(1.0f);
  const bool any_sum = pmo::dsp::mask_any(m_sum);
  const bool any_rate = pmo::dsp::mask_any(m_rate);
  const bool any_stop = any_sum && pmo::dsp::mask_any(pmo::dsp::mask_and(m_sum, m_stop));
  const bool any_wrap = any_sum && pmo::dsp::mask_any(pmo::dsp::mask_and(m_sum, m_wrap));
  const T sr(state.sample_rate);
  const T* in_p = io.in(AccumulateInfo::kIn);
  const T* rst_p = io.in(AccumulateInfo::kReset);
  const T* low_p = io.param(AccumulateInfo::kLow);
  const T* high_p = io.param(AccumulateInfo::kHigh);
  T* out = io.out(AccumulateInfo::kOut);
  T acc = state.acc;
  T comp = state.comp;
  T prev_in = state.prev_in;
  Cond sum_fresh = state.sum_fresh;
  Cond rate_fresh = state.rate_fresh;
  for (int i = 0; i < io.frames; ++i) {
    const T x = pmo::dsp::finite(in_p[i]);
    const T rst = pmo::dsp::finite(rst_p[i]);
    const Cond rst_rise = pmo::dsp::gate_rise(state.reset_gate, rst);
    T y = T(0.0f);
    if (any_sum) {
      const T low = low_p[i];
      const T high = high_p[i];
      const Cond init = pmo::dsp::mask_or(sum_fresh, rst_rise);
      T cur_acc = math::select(init, low, acc);
      T cur_comp = math::select(init, T(0.0f), comp);
      const T delta = x / sr;
      const T adj = delta - cur_comp;
      const T t = cur_acc + adj;
      const T c = (t - cur_acc) - adj;
      cur_acc = t;
      cur_comp = c;
      const Cond degen = high <= low;
      T next_acc = cur_acc;
      T next_comp = cur_comp;
      if (any_stop) {
        const Cond below = cur_acc < low;
        const Cond above = cur_acc > high;
        const Cond clamped = pmo::dsp::mask_or(degen, pmo::dsp::mask_or(below, above));
        const T s_acc = math::select(
            degen, low, math::select(below, low, math::select(above, high, cur_acc)));
        const T s_comp = math::select(clamped, T(0.0f), cur_comp);
        next_acc = math::select(m_stop, s_acc, next_acc);
        next_comp = math::select(m_stop, s_comp, next_comp);
      }
      if (any_wrap) {
        const T span = high - low;
        const T safe_span = math::select(degen, T(1.0f), span);
        const Cond oob = pmo::dsp::mask_or(cur_acc < low, cur_acc >= high);
        const T k = math::floor((cur_acc - low) / safe_span);
        T wrapped = cur_acc - k * safe_span;
        wrapped = math::select(pmo::dsp::mask_or(wrapped < low, wrapped >= high), low, wrapped);
        const T w_acc = math::select(degen, low, math::select(oob, wrapped, cur_acc));
        const T w_comp = math::select(degen, T(0.0f), cur_comp);
        next_acc = math::select(m_wrap, w_acc, next_acc);
        next_comp = math::select(m_wrap, w_comp, next_comp);
      }
      acc = math::select(m_sum, next_acc, acc);
      comp = math::select(m_sum, next_comp, comp);
      sum_fresh = pmo::dsp::mask_and(sum_fresh, pmo::dsp::mask_not(m_sum));
      y = math::select(m_sum, acc, y);
    }
    if (any_rate) {
      const T rate = math::select(rate_fresh, T(0.0f), (x - prev_in) * sr);
      y = math::select(m_rate, rate, y);
    }
    prev_in = x;
    rate_fresh = pmo::dsp::none_mask<T>();
    out[i] = pmo::dsp::finite(y);
  }
  state.acc = acc;
  state.comp = comp;
  state.prev_in = prev_in;
  state.sum_fresh = sum_fresh;
  state.rate_fresh = rate_fresh;
}

struct AccumulateScalar : AccumulateInfo {
  static constexpr ModuleInfo info = {
      "accumulate", "Accumulate", inlets, outlets, params, "Math",
      "Integrates a signal over time with stop or wrap limits, or measures its rate of change."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset() { state_.reset_all(); }
  void process(const pmo::LaneIo& io) { process_accumulate(io, state_); }

 private:
  AccumulateState<float> state_;
};

struct Accumulate : AccumulateInfo {
  static constexpr ModuleInfo info = {
      "accumulate", "Accumulate", inlets, outlets, params, "Math",
      "Integrates a signal over time with stop or wrap limits, or measures its rate of change."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset(m4 lanes) { state_.reset_lanes(lanes); }
  void process(const pmo::GroupIo& io) { process_accumulate(io, state_); }

 private:
  AccumulateState<f4> state_;
};

}
