// SPDX-License-Identifier: GPL-3.0-or-later
// Ported from vital src/synthesis/filters/phaser_filter.h, phaser_filter.cpp, src/synthesis/effects/phaser.h and phaser.cpp at 636ca0ef517a4db087a6a08a6a8a5e704e21f836 (GPL-3.0-or-later), with the Processor framework and coefficient lookup replaced as described in docs/modules/phaser.md; the original header follows.
/* Copyright 2013-2019 Matt Tytel
 *
 * vital is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * vital is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with vital.  If not, see <http://www.gnu.org/licenses/>.
 */
#pragma once
#include <pmo/dsp/lane_mask.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <type_traits>

namespace pmo::phaser {

inline float pick(bool m, float a, float b) { return m ? a : b; }
inline f4 pick(m4 m, f4 a, f4 b) { return pmo::select(m, a, b); }
inline float lane_of(float v, int) { return v; }
inline float lane_of(f4 v, int lane) { return v[lane]; }

inline constexpr float kPi = 3.141592653589793f;

template <class T>
struct LowpassStage {
  T state{};
  T tick(T in, T coeff) {
    const T p = T(1.0f) - T(2.0f) * coeff;
    const T out = coeff * in + state;
    state = coeff * in + p * out;
    return out;
  }
  void reset_mask(pmo::dsp::LaneMask<T> lanes) { state = pick(lanes, T{}, state); }
};

template <class T>
struct AllpassStage {
  T state{};
  T tick(T in, T a, T r) {
    const T out = a * in + r * state;
    state = r * in - a * state;
    return out;
  }
  void reset_mask(pmo::dsp::LaneMask<T> lanes) { state = pick(lanes, T{}, state); }
};

template <class T>
struct ChannelState {
  AllpassStage<T> stages[12];
  LowpassStage<T> lows;
  LowpassStage<T> highs;
  T ap_prev{};
  void reset_mask(pmo::dsp::LaneMask<T> lanes) {
    for (int i = 0; i < 12; ++i) stages[i].reset_mask(lanes);
    lows.reset_mask(lanes);
    highs.reset_mask(lanes);
    ap_prev = pick(lanes, T{}, ap_prev);
  }
};

template <class T>
inline T clamp01(T v) { return math::min(math::max(v, T(0.0f)), T(1.0f)); }

inline float sqrt_fast(float x) {
  x = math::max(x, 0.0f);
  return simde_mm_cvtss_f32(simde_mm_sqrt_ss(simde_mm_set_ss(x))) * 0.999999f;
}

inline f4 sqrt_fast(f4 x) {
  x = math::max(x, f4(0.0f));
  return f4(simde_mm_sqrt_ps(x.v)) * f4(0.999999f);
}

template <class T>
inline T coefficient_for(T cutoff_note, float inv_sr) {
  const T freq = math::note_to_freq(cutoff_note);
  const T ratio = math::min(freq * T(inv_sr), T(0.4999f));
  const T g = math::tan_pi(ratio);
  return g / (T(1.0f) + g);
}

template <class T>
inline T saturate_input(T x) {
  const T a = T(1.0f);
  const T b = T(3.2f);
  const pmo::dsp::LaneMask<T> nonlinear = math::abs(x) > a;
  if (!pmo::dsp::mask_any(nonlinear)) return x;
  const T av = math::abs(x);
  const T t = math::max(av - a, T(0.0f)) * (T(1.0f) / b);
  const T mag = pick(av <= a, av, a + b * (T(1.0f) - math::exp2((-t - T(0.5f) * t * t) * T(1.44269504f))));
  return pick(x < T(0.0f), -mag, mag);
}
template <class T>
inline T tick_channel(ChannelState<T>& ch, T in, T coeff, T feedback, T peak1, T peak3, T peak5) {
  const T lows_out = ch.lows.tick(ch.ap_prev, math::min(coeff * T(20.0f), T(0.9f)));
  const T highs_out = ch.highs.tick(lows_out, coeff * T(0.05f));
  const T fb_state = math::tanh(feedback * (lows_out - highs_out));
  const T drive = T(1.0f) + T(0.5f) * feedback;
  T stage_in = saturate_input(drive * in + fb_state);
  const T a = T(2.0f) * coeff - T(1.0f);
  const T r = sqrt_fast(math::max(T(1.0f) - a * a, T(0.0f)));
  for (int i = 0; i < 4; ++i) stage_in = ch.stages[i].tick(stage_in, a, r);
  const T peak1_out = stage_in;
  for (int i = 4; i < 8; ++i) stage_in = ch.stages[i].tick(stage_in, a, r);
  const T peak3_out = stage_in;
  for (int i = 8; i < 12; ++i) stage_in = ch.stages[i].tick(stage_in, a, r);
  const T peak5_out = stage_in;
  const T ap_out = ((peak1 * peak1_out + peak3 * peak3_out) + peak5 * peak5_out);
  ch.ap_prev = ap_out;
  return ap_out;
}

template <class T>
struct PhaserState {
  using Cond = pmo::dsp::LaneMask<T>;
  ChannelState<T> left;
  ChannelState<T> right;
  T phase{};
  float sample_rate = 48000.0f;
  void prepare_state(float sr) {
    sample_rate = sr;
    reset_lanes(pmo::dsp::all_mask<T>());
  }
  void reset_lanes(Cond lanes) {
    left.reset_mask(lanes);
    right.reset_mask(lanes);
    phase = pick(lanes, T{}, phase);
  }
};

struct PhaserInfo {
  enum In { kInLeft, kInRight };
  enum Param { kCenter, kFeedback, kBlend, kRate, kSweep, kStereoPhase, kMix };
  enum Out { kLeft, kRight };
  static constexpr PortInfo inlets[] = {{"left", "Left"}, {"right", "Right", 0}};
  static constexpr PortInfo outlets[] = {{"left", "Left"}, {"right", "Right"}};
  static constexpr ParamInfo params[] = {
      {"center", "Center", 0.0f, 127.0f, 69.0f, Unit::Semitones},
      {"feedback", "Feedback", -1.0f, 1.0f, 0.0f, Unit::Plain},
      {"blend", "Blend", -1.0f, 1.0f, 0.0f, Unit::Plain},
      {"rate", "Rate", 0.0f, 20.0f, 0.5f, Unit::Plain, {}, Curve::middle(0.8f)},
      {"sweep", "Sweep", 0.0f, 48.0f, 12.0f, Unit::Semitones},
      {"stereo_phase", "Stereo Phase", 0.0f, 1.0f, 0.0f, Unit::Plain},
      {"mix", "Mix", 0.0f, 1.0f, 0.5f, Unit::Plain}};
};

template <class Io>
inline void process_phaser(const Io& io, PhaserState<std::remove_pointer_t<decltype(io.out(0))>>& state) {
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  const float inv_sr = 1.0f / state.sample_rate;
  const T* in_l = io.in(PhaserInfo::kInLeft);
  const T* in_r = io.in(PhaserInfo::kInRight);
  const T* center_p = io.param(PhaserInfo::kCenter);
  const T* fb_p = io.param(PhaserInfo::kFeedback);
  const T* blend_p = io.param(PhaserInfo::kBlend);
  const T* rate_p = io.param(PhaserInfo::kRate);
  const T* sweep_p = io.param(PhaserInfo::kSweep);
  const T* stereo_p = io.param(PhaserInfo::kStereoPhase);
  const T* mix_p = io.param(PhaserInfo::kMix);
  T* out_l = io.out(PhaserInfo::kLeft);
  T* out_r = io.out(PhaserInfo::kRight);
  T phase_l = state.phase;
  bool rate_zero = false;
  {
    const T rv = io.value(PhaserInfo::kRate);
    if constexpr (std::is_same_v<T, f4>) {
      rate_zero = true;
      for (int l = 0; l < 4; ++l) rate_zero = rate_zero && lane_of(rv, l) == 0.0f;
    } else {
      rate_zero = rv == T(0.0f);
    }
  }
  const bool coeff_cached =
      io.frames > 0 && io.steady(PhaserInfo::kRate) && io.steady(PhaserInfo::kCenter) &&
      io.steady(PhaserInfo::kSweep) && io.steady(PhaserInfo::kStereoPhase) && rate_zero;
  T coeff_l_const{}, coeff_r_const{};
  if (coeff_cached) {
    const T tri = pick(phase_l < T(0.5f), T(-1.0f) + T(4.0f) * phase_l, T(3.0f) - T(4.0f) * phase_l);
    T phase_r = phase_l + io.value(PhaserInfo::kStereoPhase) * T(0.5f);
    phase_r = pick(phase_r >= T(1.0f), phase_r - T(1.0f), phase_r);
    const T tri_r = pick(phase_r < T(0.5f), T(-1.0f) + T(4.0f) * phase_r, T(3.0f) - T(4.0f) * phase_r);
    const T ctr = io.value(PhaserInfo::kCenter);
    const T swp = io.value(PhaserInfo::kSweep);
    coeff_l_const = coefficient_for(ctr + tri * swp, inv_sr);
    coeff_r_const = coefficient_for(ctr + tri_r * swp, inv_sr);
  }
  for (int i = 0; i < io.frames; ++i) {
    const T tri = pick(phase_l < T(0.5f), T(-1.0f) + T(4.0f) * phase_l, T(3.0f) - T(4.0f) * phase_l);
    T phase_r = phase_l + stereo_p[i] * T(0.5f);
    phase_r = pick(phase_r >= T(1.0f), phase_r - T(1.0f), phase_r);
    const T tri_r = pick(phase_r < T(0.5f), T(-1.0f) + T(4.0f) * phase_r, T(3.0f) - T(4.0f) * phase_r);
    T coeff_l = coeff_l_const;
    T coeff_r = coeff_r_const;
    if (!coeff_cached) {
      coeff_l = coefficient_for(center_p[i] + tri * sweep_p[i], inv_sr);
      coeff_r = coefficient_for(center_p[i] + tri_r * sweep_p[i], inv_sr);
    }
    const T b = blend_p[i] + T(1.0f);
    const T peak1 = clamp01(T(1.0f) - b);
    const T peak5 = clamp01(b - T(1.0f));
    const T peak3 = T(1.0f) - peak1 - peak5;
    const T fb = fb_p[i];
    const T wet_l = tick_channel(state.left, in_l[i], coeff_l, fb, peak1, peak3, peak5);
    const T wet_r = tick_channel(state.right, in_r[i], coeff_r, fb, peak1, peak3, peak5);
    const T mix = mix_p[i];
    const T dry = T(1.0f) - mix;
    out_l[i] = math::min(math::max(dry * in_l[i] + mix * wet_l, T(-4.0f)), T(4.0f));
    out_r[i] = math::min(math::max(dry * in_r[i] + mix * wet_r, T(-4.0f)), T(4.0f));
    phase_l = phase_l + rate_p[i] * T(inv_sr);
    phase_l = pick(phase_l >= T(1.0f), phase_l - T(1.0f), phase_l);
  }
  state.phase = phase_l;
}

struct PhaserScalar : PhaserInfo {
  static constexpr ModuleInfo info = {"phaser", "Phaser", inlets, outlets, params, "Effects", "12-stage with feedback."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset() { state_.reset_lanes(true); }
  void process(const pmo::LaneIo& io) { process_phaser(io, state_); }

 private:
  PhaserState<float> state_;
};

struct Phaser : PhaserInfo {
  static constexpr ModuleInfo info = {"phaser", "Phaser", inlets, outlets, params, "Effects", "12-stage with feedback."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset(m4 lanes) { state_.reset_lanes(lanes); }
  void process(const pmo::GroupIo& io) { process_phaser(io, state_); }

 private:
  PhaserState<f4> state_;
};

}
