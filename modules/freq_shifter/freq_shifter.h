// SPDX-License-Identifier: GPL-3.0-or-later
// Ported from sst-basic-blocks include/sst/basic-blocks/dsp/HilbertTransform.h and include/sst/basic-blocks/dsp/QuadratureOscillators.h at 50cedabd79b863e530e1906da2826946f1039c15 (GPL-3.0-or-later; HilbertTransform.h also states MIT) and from sst-effects include/sst/voice-effects/modulation/FreqShiftMod.h at 00ac1da5b18238f51a86dbbf4fe4a633510de0af (GPL-3.0-or-later), rearranged into Lanes as described in docs/modules/freq_shifter.md; the original headers follow.
/*
 * sst-basic-blocks - an open source library of core audio utilities
 * built by Surge Synth Team.
 *
 * Provides a collection of tools useful on the audio thread for blocks,
 * modulation, etc... or useful for adapting code to multiple environments.
 *
 * Copyright 2023, various authors, as described in the GitHub
 * transaction log. Parts of this code are derived from similar
 * functions original in Surge or ShortCircuit.
 *
 * sst-basic-blocks is released under the GNU General Public Licence v3
 * or later (GPL-3.0-or-later). The license is found in the "LICENSE"
 * file in the root of this repository, or at
 * https://www.gnu.org/licenses/gpl-3.0.en.html
 *
 * A very small number of explicitly chosen header files can also be
 * used in an MIT/BSD context. Please see the README.md file in this
 * repo or the comments in the individual files. Only headers with an
 * explicit mention that they are dual licensed may be copied and reused
 * outside the GPL3 terms.
 *
 * All source in sst-basic-blocks available at
 * https://github.com/surge-synthesizer/sst-basic-blocks
 */
/*
 * sst-effects - an open source library of audio effects
 * built by Surge Synth Team.
 *
 * Copyright 2018-2023, various authors, as described in the GitHub
 * transaction log.
 *
 * sst-effects is released under the GNU General Public Licence v3
 * or later (GPL-3.0-or-later). The license is found in the "LICENSE"
 * file in the root of this repository, or at
 * https://www.gnu.org/licenses/gpl-3.0.en.html
 *
 * The majority of these effects at initiation were factored from
 * Surge XT, and so git history prior to April 2023 is found in the
 * surge repo, https://github.com/surge-synthesizer/surge
 *
 * All source in sst-effects available at
 * https://github.com/surge-synthesizer/sst-effects
 */
/*
 * This file is available for use under the MIT license or
 * the GPL3 license, as described in README.
 *
 * Thanks to Sean Costello for the conversation which led
 * to BaconPaul understanding the hilbert transform in the
 * context of pitch shifters, and from sharing this
 * serial-biquad implementation with allpass coefficients.
 * The coefficients first appear in one of the
 * Electronotes series papers by Bernie Hutchins.
 *
 * The hilbert transform takes a real valued signal
 * and returns a complex valued signal which allows you
 * to create the "analytic signal" - namely the signal with
 * only positive frequencies. That is, take a real signal
 * u(t) = cos(wt) and imagine it as a complex signal
 * U(t) = 0.5 (e^iwt + e^-iwt).  The modified signal
 * v(t) = H(u(t)) contains only the positive
 * frequency. Basically at this point go read wikipedia
 * and stuff, but that gives you loads of cool properties
 * for modifying phase and pitch in the complex plane.
 *
 * The actual calculation of the hilbert transform numerically
 * is tricky, which is why we are particularly grateful to
 * Sean for sharing this implementation (which he shared
 * in float form, and which is presented here both in
 * mono-float form and in stereo-SSE form).
 */
#pragma once
#include <pmo/dsp/lane_mask.h>
#include <pmo/dsp/svf.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <type_traits>

namespace pmo::freq_shifter {

inline float pick(bool m, float a, float b) { return m ? a : b; }
inline f4 pick(m4 m, f4 a, f4 b) { return pmo::select(m, a, b); }
inline float lane_of(float v, int) { return v; }
inline float lane_of(f4 v, int lane) { return v[lane]; }

inline constexpr float kTwoPi = 6.283185307179586f;

template <class T>
struct Biquad {
  T a1{1.0f}, a2{}, b0{1.0f}, b1{}, b2{};
  T reg0{}, reg1{};
  void set(float na1, float na2, float nb0, float nb1, float nb2) {
    a1 = T(na1);
    a2 = T(na2);
    b0 = T(nb0);
    b1 = T(nb1);
    b2 = T(nb2);
  }
  T step(T in) {
    const T op = in * b0 + reg0;
    reg0 = in * b1 - a1 * op + reg1;
    reg1 = in * b2 - a2 * op;
    return op;
  }
  void reset_mask(pmo::dsp::LaneMask<T> lanes) {
    reg0 = pick(lanes, T{}, reg0);
    reg1 = pick(lanes, T{}, reg1);
  }
};

template <class T>
struct FreqShifterState {
  using Cond = pmo::dsp::LaneMask<T>;
  Biquad<T> real_bq[3];
  Biquad<T> imag_bq[3];
  dsp::Svf<T> dc_up;
  dsp::Svf<T> dc_down;
  T osc_u{1.0f};
  T osc_v{};
  T prior_up{};
  float sample_rate = 48000.0f;

  void prepare_state(float sr) {
    sample_rate = sr;
    const double poles[12] = {.3609, 2.7412, 11.1573, 44.7581, 179.6242, 798.4578,
                              1.2524, 5.5671, 22.3423, 89.6271, 364.7914, 2770.1114};
    const double pi = 3.141592653589793;
    float hc[12];
    for (int j = 0; j < 12; ++j) {
      const double x = (25.0 * pi * poles[j]) / double(sr);
      hc[j] = float((1.0 - x) / (1.0 + x));
    }
    for (int j = 0; j < 3; ++j) {
      const double a = double(hc[j]), b = double(hc[5 - j]);
      real_bq[j].set(float(-(a + b)), float(a * b), float(a * b), float(-(a + b)), 1.0f);
      const double c = double(hc[j + 6]), d = double(hc[11 - j]);
      imag_bq[j].set(float(-(c + d)), float(c * d), float(c * d), float(-(c + d)), 1.0f);
    }
    dc_up.prepare(sr);
    dc_down.prepare(sr);
    dc_up.set(dsp::SvfMode::Highpass, T(5.0f), T(0.5f));
    dc_down.set(dsp::SvfMode::Highpass, T(5.0f), T(0.5f));
    reset_lanes(pmo::dsp::all_mask<T>());
  }
  void reset_lanes(Cond lanes) {
    for (Biquad<T>& b : real_bq) b.reset_mask(lanes);
    for (Biquad<T>& b : imag_bq) b.reset_mask(lanes);
    osc_u = pick(lanes, T(1.0f), osc_u);
    osc_v = pick(lanes, T{}, osc_v);
    prior_up = pick(lanes, T{}, prior_up);
    if constexpr (std::is_same_v<T, f4>) {
      dc_up.reset(lanes);
      dc_down.reset(lanes);
    } else if (lanes) {
      dc_up.reset();
      dc_down.reset();
    }
  }
};

template <class T>
inline T saturate_feedback(T z) {
  const T az = math::abs(z);
  const T sat = pick(az < T(1.0f), az, T(1.0f) + T(0.2f) * math::tanh((az - T(1.0f)) * T(5.0f)));
  return pick(z < T(0.0f), T(-1.0f) * sat, sat);
}

template <class T>
inline T saturate_wet(T w) {
  const T w2 = w * w;
  return w / (T(1.0f) + (w2 * w2) * T(0.0016f));
}

struct FreqShifterInfo {
  enum In { kIn };
  enum Param { kShift, kFeedback, kMix };
  enum Out { kUp, kDown };
  static constexpr PortInfo inlets[] = {{"in", "In"}};
  static constexpr PortInfo outlets[] = {{"up", "Up"}, {"down", "Down"}};
  static constexpr ParamInfo params[] = {
      {"shift", "Shift", -5000.0f, 5000.0f, 0.0f, Unit::Plain, {}, Curve::two_sided(60.0f)},
      {"feedback", "Feedback", 0.0f, 0.95f, 0.0f, Unit::Plain},
      {"mix", "Mix", 0.0f, 1.0f, 1.0f, Unit::Plain}};
};

template <class Io>
inline void process_freq_shifter(const Io& io, FreqShifterState<std::remove_pointer_t<decltype(io.out(0))>>& state) {
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  const float inv_sr = 1.0f / state.sample_rate;
  const T* in = io.in(FreqShifterInfo::kIn);
  const T* shift_p = io.param(FreqShifterInfo::kShift);
  const T* fb_p = io.param(FreqShifterInfo::kFeedback);
  const T* mix_p = io.param(FreqShifterInfo::kMix);
  T* out_up = io.out(FreqShifterInfo::kUp);
  T* out_down = io.out(FreqShifterInfo::kDown);
  const bool shift_steady = io.frames > 0 && io.steady(FreqShifterInfo::kShift);
  T k1_const{}, k2_const{};
  if (shift_steady) {
    const T sh = io.value(FreqShifterInfo::kShift);
    k1_const = math::tan_pi(sh * T(inv_sr));
    k2_const = math::sin(T(kTwoPi) * sh * T(inv_sr));
  }
  T u = state.osc_u;
  T v = state.osc_v;
  T prior = state.prior_up;
  for (int i = 0; i < io.frames; ++i) {
    T k1 = k1_const;
    T k2 = k2_const;
    if (!shift_steady) {
      k1 = math::tan_pi(shift_p[i] * T(inv_sr));
      k2 = math::sin(T(kTwoPi) * shift_p[i] * T(inv_sr));
    }
    const T x = in[i] + saturate_feedback(fb_p[i] * prior);
    T re = x;
    T im = x;
    for (int j = 0; j < 3; ++j) re = state.real_bq[j].step(re);
    for (int j = 0; j < 3; ++j) im = state.imag_bq[j].step(im);
    const T w = u - k1 * v;
    v = v + k2 * w;
    u = w - k1 * v;
    const T up_wet = state.dc_up.process(saturate_wet(re * v - im * u));
    const T down_wet = state.dc_down.process(saturate_wet(T(-1.0f) * re * v - im * u));
    prior = up_wet;
    const T mix = mix_p[i];
    const T dry = T(1.0f) - mix;
    out_up[i] = dry * in[i] + mix * up_wet;
    out_down[i] = dry * in[i] + mix * down_wet;
  }
  state.osc_u = u;
  state.osc_v = v;
  state.prior_up = prior;
}

struct FreqShifterScalar : FreqShifterInfo {
  static constexpr ModuleInfo info = {"freq_shifter", "Frequency Shifter", inlets, outlets, params, "Effects", "Shifts all frequencies up or down."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset() { state_.reset_lanes(true); }
  void process(const pmo::LaneIo& io) { process_freq_shifter(io, state_); }

 private:
  FreqShifterState<float> state_;
};

struct FreqShifter : FreqShifterInfo {
  static constexpr ModuleInfo info = {"freq_shifter", "Frequency Shifter", inlets, outlets, params, "Effects", "Shifts all frequencies up or down."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset(m4 lanes) { state_.reset_lanes(lanes); }
  void process(const pmo::GroupIo& io) { process_freq_shifter(io, state_); }

 private:
  FreqShifterState<f4> state_;
};

}
