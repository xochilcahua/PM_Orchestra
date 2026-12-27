// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/finite.h>
#include <pmo/dsp/lane_mask.h>
#include <pmo/dsp/one_pole.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <type_traits>

namespace pmo::one_pole_block {

struct OnePoleInfo {
  enum In { kIn };
  enum Param { kModel, kCutoff };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"in", "In"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr const char* model_options[] = {"Low-Pass", "High-Pass", "DC Blocker"};
  static constexpr ParamInfo params[] = {
      {"model", "Model", 0.0f, 2.0f, 0.0f, Unit::Choice, model_options},
      {"cutoff", "Cutoff", 0.0f, 135.0f, 100.0f, Unit::Semitones, {}, Curve::linear()}};
};

template <class T>
struct OnePoleState {
  using Cond = pmo::dsp::LaneMask<T>;
  pmo::dsp::OnePole<T> filter;
  T cached_fc = T(-1.0f);
  bool coeff_valid = false;

  void prepare_state(float sr) {
    const float rate = sr > 0.0f ? sr : 48000.0f;
    filter.prepare(rate);
    coeff_valid = false;
    cached_fc = T(-1.0f);
  }
  void reset_all() { filter.reset(); }
  void reset_lanes(Cond lanes) {
    if constexpr (std::is_same_v<T, f4>) {
      filter.reset(lanes);
    } else if (lanes) {
      filter.reset();
    }
  }
};

template <class Io>
inline void process_one_pole(const Io& io,
                             OnePoleState<std::remove_pointer_t<decltype(io.out(0))>>& state) {
  if (io.frames <= 0) return;
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  using Cond = pmo::dsp::LaneMask<T>;
  const T model = io.value(OnePoleInfo::kModel);
  const Cond m_lp = model == T(0.0f);
  const Cond m_dc = model == T(2.0f);
  const bool any_not_dc = pmo::dsp::mask_any(pmo::dsp::mask_not(m_dc));
  const bool steady_fc = !any_not_dc || io.steady(OnePoleInfo::kCutoff);
  if (steady_fc) {
    const T fc = any_not_dc ? math::select(m_dc, T(5.0f), math::note_to_freq(io.value(OnePoleInfo::kCutoff)))
                            : T(5.0f);
    if (!state.coeff_valid || pmo::dsp::mask_any(fc != state.cached_fc)) {
      state.filter.set(pmo::dsp::OnePoleMode::Lowpass, fc);
      state.cached_fc = fc;
      state.coeff_valid = true;
    }
  }
  const T* in_p = io.in(OnePoleInfo::kIn);
  const T* cut_p = io.param(OnePoleInfo::kCutoff);
  T* out = io.out(OnePoleInfo::kOut);
  for (int i = 0; i < io.frames; ++i) {
    if (!steady_fc) {
      const T fc = math::select(m_dc, T(5.0f), math::note_to_freq(cut_p[i]));
      state.filter.set(pmo::dsp::OnePoleMode::Lowpass, fc);
    }
    const T x = pmo::dsp::finite(in_p[i]);
    const T lp = state.filter.process(x);
    out[i] = pmo::dsp::finite(math::select(m_lp, lp, x - lp));
  }
  if (!steady_fc) state.coeff_valid = false;
}

struct OnePoleScalar : OnePoleInfo {
  static constexpr ModuleInfo info = {
      "one_pole", "One Pole", inlets, outlets, params, "Filters",
      "6 dB/oct one-pole low-pass, high-pass, or 5 Hz DC blocker."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset() { state_.reset_all(); }
  void process(const pmo::LaneIo& io) { process_one_pole(io, state_); }

 private:
  OnePoleState<float> state_;
};

struct OnePole : OnePoleInfo {
  static constexpr ModuleInfo info = {
      "one_pole", "One Pole", inlets, outlets, params, "Filters",
      "6 dB/oct one-pole low-pass, high-pass, or 5 Hz DC blocker."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset(m4 lanes) { state_.reset_lanes(lanes); }
  void process(const pmo::GroupIo& io) { process_one_pole(io, state_); }

 private:
  OnePoleState<f4> state_;
};

}
