// SPDX-License-Identifier: GPL-3.0-or-later
// Ported from DaisySP Source/Effects/chorus.h, chorus.cpp, flanger.h and flanger.cpp at 2c72eaf9eac5fc0dca1919d65d606da907832618 (MIT; the DaisySP licence is in DAISYSP_LICENSE beside this file) and from eurorack plaits/dsp/fx/ensemble.h at f4cfa7697095a28d292bff758beb51deb49b5a86 (MIT); the original headers follow.
/*
Copyright (c) 2020 Electrosmith, Corp

Use of this source code is governed by an MIT-style
license that can be found in the LICENSE file or at
https://opensource.org/licenses/MIT.
*/
// Copyright 2014 Emilie Gillet.
//
// Author: Emilie Gillet (emilie.o.gillet@gmail.com)
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
// THE SOFTWARE.
//
// See http://creativecommons.org/licenses/MIT/ for more information.
#pragma once
#include <pmo/dsp/delay_line.h>
#include <pmo/dsp/lane_mask.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <type_traits>

namespace pmo::chorus {

inline float pick(bool m, float a, float b) { return m ? a : b; }
inline f4 pick(m4 m, f4 a, f4 b) { return pmo::select(m, a, b); }
inline float lane_of(float v, int) { return v; }
inline float lane_of(f4 v, int lane) { return v[lane]; }

inline constexpr float kTwoPi = 6.283185307179586f;
inline constexpr float kFastRatio = 589980.0f / 67289.0f;
inline constexpr float kSin120 = 0.8660254037844386f;

template <class T>
struct ChorusState {
  using Cond = pmo::dsp::LaneMask<T>;
  dsp::DelayLine<T> line_l;
  dsp::DelayLine<T> line_r;
  T phase{};
  T fast_phase{};
#ifdef PMO_CHORUS_TEST_TAPS
  T tap_samples[3]{};
#endif
  float sample_rate = 48000.0f;

  void prepare_state(float sr) {
    sample_rate = sr;
    const int max_delay = int(0.012f * sr) + 16;
    line_l.prepare(max_delay);
    line_r.prepare(max_delay);
    reset_lanes(pmo::dsp::all_mask<T>());
  }
  void reset_lanes(Cond lanes) {
    phase = pick(lanes, T{}, phase);
    fast_phase = pick(lanes, T{}, fast_phase);
#ifdef PMO_CHORUS_TEST_TAPS
    for (int i = 0; i < 3; ++i) tap_samples[i] = pick(lanes, T{}, tap_samples[i]);
#endif
    if constexpr (std::is_same_v<T, f4>) {
      line_l.reset(lanes);
      line_r.reset(lanes);
    } else if (lanes) {
      line_l.reset();
      line_r.reset();
    }
  }
};

struct ChorusInfo {
  enum In { kInLeft, kInRight };
  enum Param { kModel, kRate, kAmount, kDelay, kFeedback, kMix };
  enum Out { kLeft, kRight };
  static constexpr PortInfo inlets[] = {{"left", "Left"}, {"right", "Right", 0}};
  static constexpr PortInfo outlets[] = {{"left", "Left"}, {"right", "Right"}};
  static constexpr const char* model_options[] = {"Chorus", "Ensemble", "Flanger", "Vibrato"};
  static constexpr ParamInfo params[] = {
      {"model", "Model", 0.0f, 3.0f, 0.0f, Unit::Choice, model_options},
      {"rate", "Rate", 0.0f, 20.0f, 0.5f, Unit::Plain, {}, Curve::middle(0.8f)},
      {"amount", "Amount", 0.0f, 1.0f, 0.5f, Unit::Plain, {}, Curve::middle(0.35f)},
      {"delay", "Delay", 0.0001f, 0.008f, 0.0035f, Unit::Seconds, {}, Curve::logarithmic()},
      {"feedback", "Feedback", -1.0f, 1.0f, 0.0f, Unit::Plain},
      {"mix", "Mix", 0.0f, 1.0f, 0.5f, Unit::Plain}};
};

template <bool Guarded, class Line, class T>
inline T chorus_line_read(Line& line, const T& tap) {
  if constexpr (Guarded) return line.read_lagrange3_guarded(tap);
  else return line.read_lagrange3_clean(tap);
}

#if defined(_MSC_VER)
#define PMO_CHORUS_NOINLINE __declspec(noinline)
#else
#define PMO_CHORUS_NOINLINE __attribute__((noinline))
#endif

template <bool Guarded, class Io>
PMO_CHORUS_NOINLINE inline void process_chorus_impl(const Io& io, ChorusState<std::remove_pointer_t<decltype(io.out(0))>>& state) {
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  using Cond = pmo::dsp::LaneMask<T>;
  const float sr = state.sample_rate;
  const T sr_t(sr);
  const T inv_sr_t(1.0f / sr);
  const T min_samp(0.0001f * sr);
  const T max_chorus(0.008f * sr);
  const T max_flanger(0.007f * sr);
  const T max_ens(0.0115f * sr);
  const T ens_slow_dev(0.0033333333f * sr);
  const T ens_fast_dev(0.0003333333f * sr);
  bool any_ens = false;
  bool any_flanger = false;
  {
    const T mv = io.value(ChorusInfo::kModel);
    if constexpr (std::is_same_v<T, f4>) {
      for (int l = 0; l < pmo::kLanes; ++l) {
        any_ens = any_ens || lane_of(mv, l) == 1.0f;
        any_flanger = any_flanger || lane_of(mv, l) == 2.0f;
      }
    } else {
      any_ens = mv == T(1.0f);
      any_flanger = mv == T(2.0f);
    }
  }
  const T* in_l = io.in(ChorusInfo::kInLeft);
  const T* in_r = io.in(ChorusInfo::kInRight);
  const T* model_p = io.param(ChorusInfo::kModel);
  const T* rate_p = io.param(ChorusInfo::kRate);
  const T* amount_p = io.param(ChorusInfo::kAmount);
  const T* delay_p = io.param(ChorusInfo::kDelay);
  const T* fb_p = io.param(ChorusInfo::kFeedback);
  const T* mix_p = io.param(ChorusInfo::kMix);
  T* out_l = io.out(ChorusInfo::kLeft);
  T* out_r = io.out(ChorusInfo::kRight);
  T phase_l = state.phase;
  T fast_l = state.fast_phase;
  for (int i = 0; i < io.frames; ++i) {
    const Cond is_flanger = model_p[i] == T(2.0f);
    const Cond is_ens = model_p[i] == T(1.0f);
    const T tri = pick(phase_l < T(0.5f), T(-1.0f) + T(4.0f) * phase_l, T(3.0f) - T(4.0f) * phase_l);
    const T centre = delay_p[i] * sr_t;
    const T ratio = pick(is_flanger, T(0.97f), T(0.975f));
    T tap_single = centre + tri * (amount_p[i] * ratio * centre);
    tap_single = math::min(math::max(tap_single, min_samp), pick(is_flanger, max_flanger, max_chorus));
    T wet_l = chorus_line_read<Guarded>(state.line_l, tap_single);
    T wet_r = chorus_line_read<Guarded>(state.line_r, tap_single);
    T tap_e[3] = {tap_single, tap_single, tap_single};
    if (any_ens) {
      const T s_slow = math::sin(T(kTwoPi) * phase_l);
      const T c_slow = math::cos(T(kTwoPi) * phase_l);
      const T s_fast = math::sin(T(kTwoPi) * fast_l);
      const T c_fast = math::cos(T(kTwoPi) * fast_l);
      const T k120 = T(kSin120);
      const T sin_slow[3] = {s_slow,
                             T(-0.5f) * s_slow + k120 * c_slow,
                             T(-0.5f) * s_slow - k120 * c_slow};
      const T sin_fast[3] = {s_fast,
                             T(-0.5f) * s_fast + k120 * c_fast,
                             T(-0.5f) * s_fast - k120 * c_fast};
      for (int t = 0; t < 3; ++t) {
        T tap = centre + sin_slow[t] * (amount_p[i] * ens_slow_dev) +
                sin_fast[t] * (amount_p[i] * ens_fast_dev);
        tap_e[t] = math::min(math::max(tap, T(2.0f)), max_ens);
      }
      const T ens_l = (chorus_line_read<Guarded>(state.line_l, tap_e[0]) +
                       chorus_line_read<Guarded>(state.line_l, tap_e[1]) +
                       chorus_line_read<Guarded>(state.line_r, tap_e[2])) *
                      T(0.33f);
      const T ens_r = (chorus_line_read<Guarded>(state.line_r, tap_e[0]) +
                       chorus_line_read<Guarded>(state.line_r, tap_e[1]) +
                       chorus_line_read<Guarded>(state.line_l, tap_e[2])) *
                      T(0.33f);
#ifdef PMO_CHORUS_TEST_TAPS
      state.tap_samples[0] = chorus_line_read<Guarded>(state.line_l, tap_e[0]);
      state.tap_samples[1] = chorus_line_read<Guarded>(state.line_l, tap_e[1]);
      state.tap_samples[2] = chorus_line_read<Guarded>(state.line_r, tap_e[2]);
#endif
      wet_l = pick(is_ens, ens_l, wet_l);
      wet_r = pick(is_ens, ens_r, wet_r);
    }
    T write_l = in_l[i];
    T write_r = in_r[i];
    if (any_flanger) {
      const T fb_gain = pick(is_flanger, fb_p[i] * T(0.97f), T(0.0f));
      write_l = in_l[i] + (T(2.0f) * math::tanh(wet_l * T(0.5f))) * fb_gain;
      write_r = in_r[i] + (T(2.0f) * math::tanh(wet_r * T(0.5f))) * fb_gain;
    }
    state.line_l.push(write_l);
    state.line_r.push(write_r);
    const T mix = mix_p[i];
    const T dry = T(1.0f) - mix;
    out_l[i] = dry * in_l[i] + mix * wet_l;
    out_r[i] = dry * in_r[i] + mix * wet_r;
    const T inc = rate_p[i] * inv_sr_t;
    phase_l = phase_l + inc;
    phase_l = pick(phase_l >= T(1.0f), phase_l - T(1.0f), phase_l);
    fast_l = fast_l + inc * T(kFastRatio);
    fast_l = pick(fast_l >= T(1.0f), fast_l - T(1.0f), fast_l);
  }
  state.phase = phase_l;
  state.fast_phase = fast_l;
}

template <class Io>
inline void process_chorus(const Io& io, ChorusState<std::remove_pointer_t<decltype(io.out(0))>>& state) {
  if (state.line_l.clean() && state.line_r.clean()) process_chorus_impl<false>(io, state);
  else process_chorus_impl<true>(io, state);
}

#undef PMO_CHORUS_NOINLINE

struct ChorusScalar : ChorusInfo {
  static constexpr ModuleInfo info = {"chorus", "Chorus", inlets, outlets, params, "Effects", "Chorus, Ensemble, Flanger, Vibrato."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset() { state_.reset_lanes(true); }
  void process(const pmo::LaneIo& io) { process_chorus(io, state_); }
#ifdef PMO_CHORUS_TEST_TAPS
  float tap_sample_for_test(int tap) const { return lane_of(state_.tap_samples[tap], 0); }
#endif

 private:
  ChorusState<float> state_;
};

struct Chorus : ChorusInfo {
  static constexpr ModuleInfo info = {"chorus", "Chorus", inlets, outlets, params, "Effects", "Chorus, Ensemble, Flanger, Vibrato."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset(m4 lanes) { state_.reset_lanes(lanes); }
  void process(const pmo::GroupIo& io) { process_chorus(io, state_); }
#ifdef PMO_CHORUS_TEST_TAPS
  float tap_sample_for_test(int tap) const { return lane_of(state_.tap_samples[tap], 0); }
#endif

 private:
  ChorusState<f4> state_;
};

}
