// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/lane_mask.h>
#include <pmo/dsp/svf.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <type_traits>

namespace pmo::filter {

inline constexpr float kQMin = 0.70710678118654752440f;
inline constexpr float kQMax = 12.0f;

template <class T>
inline T q_from_resonance(T r) {
  const T ratio = T(kQMax) / T(kQMin);
  return T(kQMin) * math::exp2(r * math::log2(ratio));
}

template <class T>
inline T sqrt_t(T x) {
  return math::exp2(math::log2(x) * T(0.5f));
}

inline int choice_of(float v) { return int(v); }
inline int choice_of(f4 v) { return int(v[0]); }

template <class T>
struct FilterState {
  using Svf = pmo::dsp::Svf<T>;
  Svf taps_;
  Svf lp2_;
  Svf bp2_;
  Svf hp2_;
  Svf out1_;
  Svf out2_;
  int cached_response = 0;
  int cached_slope = 0;

  void prepare_state(float sr) {
    taps_.prepare(sr);
    lp2_.prepare(sr);
    bp2_.prepare(sr);
    hp2_.prepare(sr);
    out1_.prepare(sr);
    out2_.prepare(sr);
  }

  void reset_all() {
    taps_.reset();
    lp2_.reset();
    bp2_.reset();
    hp2_.reset();
    out1_.reset();
    out2_.reset();
  }

  void reset_lanes(pmo::dsp::LaneMask<T> lanes) {
    if constexpr (std::is_same_v<T, f4>) {
      taps_.reset(lanes);
      lp2_.reset(lanes);
      bp2_.reset(lanes);
      hp2_.reset(lanes);
      out1_.reset(lanes);
      out2_.reset(lanes);
    } else {
      reset_all();
    }
  }
};

inline pmo::dsp::SvfMode mode_of(int response) {
  switch (response) {
    case 0: return pmo::dsp::SvfMode::Lowpass;
    case 1: return pmo::dsp::SvfMode::Highpass;
    case 2: return pmo::dsp::SvfMode::Bandpass;
    case 3: return pmo::dsp::SvfMode::Notch;
    case 4: return pmo::dsp::SvfMode::Peak;
    case 5: return pmo::dsp::SvfMode::Allpass;
    case 6: return pmo::dsp::SvfMode::Bell;
    case 7: return pmo::dsp::SvfMode::LowShelf;
    default: return pmo::dsp::SvfMode::HighShelf;
  }
}

template <class T>
inline T stage_q(int mode, bool slope24, T q12) {
  if (!slope24) return q12;
  if (mode == 6 || mode == 7 || mode == 8) return q12;
  return sqrt_t(q12);
}

struct FilterInfo {
  enum In { kIn };
  enum Param { kResponse, kSlope, kCutoff, kResonance, kGain };
  enum Out { kOut, kLP, kBP, kHP };
  static constexpr PortInfo inlets[] = {{"in", "In"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}, {"lp", "LP"}, {"bp", "BP"}, {"hp", "HP"}};
  static constexpr const char* response_options[] = {"Low-pass", "High-pass", "Band-pass", "Notch",
                                                     "Peak", "All-pass", "Bell", "Low Shelf",
                                                     "High Shelf"};
  static constexpr const char* slope_options[] = {"12 dB", "24 dB"};
  static constexpr ParamInfo params[] = {
      {"response", "Response", 0.0f, 8.0f, 0.0f, Unit::Choice, response_options},
      {"slope", "Slope", 0.0f, 1.0f, 0.0f, Unit::Choice, slope_options},
      {"cutoff", "Cutoff", 0.0f, 127.0f, 69.0f, Unit::Semitones, {}, Taper::Fine},
      {"resonance", "Resonance", 0.0f, 1.0f, 0.0f, Unit::Plain},
      {"gain", "Gain", -12.0f, 12.0f, 0.0f, Unit::Decibels}};
};

template <class Io>
inline void process_filter(const Io& io, FilterState<std::remove_pointer_t<decltype(io.out(0))>>& state) {
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  const int response = choice_of(io.value(FilterInfo::kResponse));
  const bool slope24 = choice_of(io.value(FilterInfo::kSlope)) != 0;
  if (response != state.cached_response || (slope24 ? 1 : 0) != state.cached_slope) {
    if constexpr (std::is_same_v<T, f4>) {
      state.reset_lanes(pmo::m4::all());
    } else {
      state.reset_all();
    }
    state.cached_response = response;
    state.cached_slope = slope24 ? 1 : 0;
  }
  const pmo::dsp::SvfMode mode = mode_of(response);
  const bool out_is_tap = response < 3;
  const bool use_gain_stage =
      slope24 && (response == 6 || response == 7 || response == 8);
  auto set_coeffs = [&](T cutoff_note, T resonance, T gain_db) {
    const T fc = math::note_to_freq(cutoff_note);
    const T q12 = q_from_resonance(resonance);
    const T q_lp_stage = stage_q<T>(0, slope24, q12);
    const T q_out_stage = stage_q<T>(response, slope24, q12);
    const T gain_stage = use_gain_stage ? gain_db * T(0.5f) : gain_db;
    state.taps_.set(pmo::dsp::SvfMode::Lowpass, fc, q_lp_stage);
    if (slope24) {
      state.lp2_.set(pmo::dsp::SvfMode::Lowpass, fc, q_lp_stage);
      state.bp2_.set(pmo::dsp::SvfMode::Bandpass, fc, q_lp_stage);
      state.hp2_.set(pmo::dsp::SvfMode::Highpass, fc, q_lp_stage);
    }
    if (!out_is_tap) {
      state.out1_.set(mode, fc, q_out_stage, gain_stage);
      if (slope24) state.out2_.set(mode, fc, q_out_stage, gain_stage);
    }
  };
  const bool steady_all = io.steady(FilterInfo::kCutoff) && io.steady(FilterInfo::kResonance) &&
                          io.steady(FilterInfo::kGain);
  if (steady_all) {
    set_coeffs(io.value(FilterInfo::kCutoff), io.value(FilterInfo::kResonance),
               io.value(FilterInfo::kGain));
  }
  const T* in = io.in(FilterInfo::kIn);
  const T* cutoff_p = io.param(FilterInfo::kCutoff);
  const T* resonance_p = io.param(FilterInfo::kResonance);
  const T* gain_p = io.param(FilterInfo::kGain);
  T* out = io.out(FilterInfo::kOut);
  T* lp = io.out(FilterInfo::kLP);
  T* bp = io.out(FilterInfo::kBP);
  T* hp = io.out(FilterInfo::kHP);
  T taps_k_inv{};
  if (steady_all) {
    const T q12 = q_from_resonance(io.value(FilterInfo::kResonance));
    taps_k_inv = T(1.0f) / stage_q<T>(0, slope24, q12);
  }
  for (int i = 0; i < io.frames; ++i) {
    T kinv;
    if (!steady_all) {
      set_coeffs(cutoff_p[i], resonance_p[i], gain_p[i]);
      const T q12 = q_from_resonance(resonance_p[i]);
      kinv = T(1.0f) / stage_q<T>(0, slope24, q12);
    } else {
      kinv = taps_k_inv;
    }
    const T x = in[i];
    const auto taps = state.taps_.process_taps(x);
    const T lp1 = taps.v2;
    const T bp1 = taps.v1;
    const T hp1 = x - kinv * taps.v1 - taps.v2;
    const T lp_out = slope24 ? state.lp2_.process(lp1) : lp1;
    const T bp_out = slope24 ? state.bp2_.process(bp1) : bp1;
    const T hp_out = slope24 ? state.hp2_.process(hp1) : hp1;
    T out_v;
    if (response == 0) {
      out_v = lp_out;
    } else if (response == 1) {
      out_v = hp_out;
    } else if (response == 2) {
      out_v = bp_out;
    } else if (slope24) {
      out_v = state.out2_.process(state.out1_.process(x));
    } else {
      out_v = state.out1_.process(x);
    }
    lp[i] = lp_out;
    bp[i] = bp_out;
    hp[i] = hp_out;
    out[i] = out_v;
  }
}

struct FilterScalar : FilterInfo {
  static constexpr ModuleInfo info = {"filter", "Filter", inlets, outlets, params, "Filters", "Clean state-variable filter, low/band/high-pass Outlets."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset() { state_.reset_all(); }
  void process(const pmo::LaneIo& io) { process_filter(io, state_); }

 private:
  FilterState<float> state_;
};

struct Filter : FilterInfo {
  static constexpr ModuleInfo info = {"filter", "Filter", inlets, outlets, params, "Filters", "Clean state-variable filter, low/band/high-pass Outlets."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset(m4 lanes) { state_.reset_lanes(lanes); }
  void process(const pmo::GroupIo& io) { process_filter(io, state_); }

 private:
  FilterState<f4> state_;
};

}
