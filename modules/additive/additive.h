// SPDX-License-Identifier: GPL-3.0-or-later
// Ported and adapted from eurorack plaits/dsp/oscillator/harmonic_oscillator.h and plaits/dsp/engine/additive_engine.cc at f4cfa7697095a28d292bff758beb51deb49b5a86 (MIT). The original MIT header follows.
/*
 * Copyright 2016 Emilie Gillet.
 *
 * Author: Emilie Gillet (emilie.o.gillet@gmail.com)
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 *
 * See http://creativecommons.org/licenses/MIT/ for more information.
 */
#pragma once
#include <pmo/dsp/lane_mask.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <cmath>
#include <type_traits>

namespace pmo::additive {

inline constexpr float kTwoPi = 6.283185307179586f;
inline constexpr float kMiddleSteepness = 0.01f + 0.995f * 0.25f;
inline constexpr float kSteepOctaves = 0.8f;
inline constexpr int kOrganByHarmonic[12] = {0, 1, 2, 3, -1, 4, -1, 5, -1, 6, -1, 7};

using pmo::dsp::all_mask;
using pmo::dsp::mask_and;
using pmo::dsp::mask_any;
using pmo::dsp::mask_not;
using pmo::dsp::mask_or;
using pmo::dsp::none_mask;

template <class T>
inline void spectrum_targets(T centroid, T slope, T bumps, int count, T* out) {
  const T raw_slope = slope * (T(1.0f) - T(0.6f) * bumps);
  const T steep = T(1.0f) - T(1.0f - kMiddleSteepness) * math::exp2((T(0.5f) - raw_slope) * T(kSteepOctaves));
  const T slope_p = math::select(raw_slope > T(0.5f), steep, T(0.01f) + T(0.995f) * raw_slope * raw_slope);
  const T bumps_p = T(16.0f) * bumps * bumps;
  const T margin = (T(1.0f) / slope_p - T(1.0f)) / (T(1.0f) + bumps_p);
  const T center = centroid * (T(float(count - 1)) + margin) - T(0.5f) * margin;
  T sum = T(0.001f);
  for (int i = 0; i < count; ++i) {
    const T order = math::abs(T(float(i)) - center) * slope_p;
    T gain = T(1.0f) - order;
    gain = gain + math::abs(gain);
    gain = gain * gain;
    const T b = T(0.25f) + order * bumps_p;
    gain = gain * (T(1.0f) + math::sin(T(kTwoPi) * b));
    gain = gain * gain;
    gain = gain * gain;
    out[i] = gain;
    sum = sum + gain;
  }
  for (int i = 0; i < count; ++i) out[i] = out[i] / sum;
}

template <class T>
struct AdditiveState {
  using Cond = pmo::dsp::LaneMask<T>;
  T phase = T(0.0f);
  T comp = T(0.0f);
  T amp_int[24] = {};
  T amp_org[12] = {};
  T amp_aux[12] = {};
  T tgt_int[24] = {};
  T tgt_org[12] = {};
  T tgt_aux[12] = {};
  T prev_centroid = T(0.0f);
  T prev_slope = T(0.0f);
  T prev_bumps = T(0.0f);
  T cache_note = T(0.0f);
  T cache_freq = T(0.0f);
  Cond valid = none_mask<T>();
  Cond cache_valid = none_mask<T>();
  float sample_rate = 48000.0f;
  float smooth_coeff = 0.002f;

  void prepare_state(float sr) {
    sample_rate = sr > 0.0f ? sr : 48000.0f;
    smooth_coeff = float(1.0 - std::exp(-1.0 / (0.01 * double(sample_rate))));
    reset_mask(all_mask<T>());
  }
  void reset_mask(Cond lanes) {
    phase = math::select(lanes, T(0.0f), phase);
    comp = math::select(lanes, T(0.0f), comp);
    for (int i = 0; i < 24; ++i) amp_int[i] = math::select(lanes, T(0.0f), amp_int[i]);
    for (int i = 0; i < 12; ++i) amp_org[i] = math::select(lanes, T(0.0f), amp_org[i]);
    for (int i = 0; i < 12; ++i) amp_aux[i] = math::select(lanes, T(0.0f), amp_aux[i]);
    valid = mask_and(valid, mask_not(lanes));
    cache_valid = mask_and(cache_valid, mask_not(lanes));
  }
};

struct AdditiveInfo {
  enum In { kPitch, kFm };
  enum Param { kModel, kCentroid, kSlope, kBumps, kHarmonics, kCoarse, kFine };
  enum Out { kOut, kAux };
  static constexpr PortInfo inlets[] = {{"pitch", "Pitch"}, {"fm", "FM"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}, {"aux", "Aux"}};
  static constexpr const char* model_options[] = {"Integer", "Organ"};
  static constexpr ParamInfo params[] = {
      {"model", "Model", 0.0f, 1.0f, 0.0f, Unit::Choice, model_options},
      {"centroid", "Centroid", 0.0f, 1.0f, 0.5f, Unit::Plain},
      {"slope", "Slope", 0.0f, 1.0f, 0.5f, Unit::Plain},
      {"bumps", "Bumps", 0.0f, 1.0f, 0.0f, Unit::Plain},
      {"harmonics", "Harmonics", 1.0f, 24.0f, 24.0f, Unit::Plain},
      {"coarse", "Coarse", -48.0f, 48.0f, 0.0f, Unit::Semitones},
      {"fine", "Fine", -100.0f, 100.0f, 0.0f, Unit::Plain, {}, Curve::two_sided(20.0f)}};
};

template <class Io>
inline void process_additive(const Io& io, AdditiveState<std::remove_pointer_t<decltype(io.out(0))>>& state) {
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  using Cond = pmo::dsp::LaneMask<T>;
  const bool pitch_connected = io.connected(AdditiveInfo::kPitch);
  const T* pitch_in = io.in(AdditiveInfo::kPitch);
  const T* fm_in = io.in(AdditiveInfo::kFm);
  const T* model_p = io.param(AdditiveInfo::kModel);
  const T* centroid_p = io.param(AdditiveInfo::kCentroid);
  const T* slope_p = io.param(AdditiveInfo::kSlope);
  const T* bumps_p = io.param(AdditiveInfo::kBumps);
  const T* harmonics_p = io.param(AdditiveInfo::kHarmonics);
  const T* coarse_p = io.param(AdditiveInfo::kCoarse);
  const T* fine_p = io.param(AdditiveInfo::kFine);
  T* out = io.out(AdditiveInfo::kOut);
  T* aux = io.out(AdditiveInfo::kAux);
  const T inv_sr = T(1.0f / state.sample_rate);
  const T coeff = T(state.smooth_coeff);
  for (int i = 0; i < io.frames; ++i) {
    const T pitch_note = pitch_connected ? pitch_in[i] : T(60.0f);
    const T note_i = pitch_note + coarse_p[i] + fine_p[i] * T(0.01f);
    Cond same = mask_and(state.cache_valid, note_i == state.cache_note);
    if (mask_any(mask_not(same))) {
      const T freq = math::note_to_freq(note_i);
      state.cache_freq = math::select(same, state.cache_freq, freq);
      state.cache_note = math::select(same, state.cache_note, note_i);
      state.cache_valid = mask_or(state.cache_valid, mask_not(same));
    }
    const T centroid_i = centroid_p[i];
    const T slope_i = slope_p[i];
    const T bumps_i = bumps_p[i];
    Cond changed = mask_or(mask_not(state.valid), centroid_i != state.prev_centroid);
    changed = mask_or(changed, slope_i != state.prev_slope);
    changed = mask_or(changed, bumps_i != state.prev_bumps);
    if (mask_any(changed)) {
      T spec24[24] = {};
      T spec8[8] = {};
      spectrum_targets(centroid_i, slope_i, bumps_i, 24, spec24);
      spectrum_targets(centroid_i, slope_i, bumps_i, 8, spec8);
      for (int k = 0; k < 24; ++k) state.tgt_int[k] = math::select(changed, spec24[k], state.tgt_int[k]);
      for (int k = 0; k < 12; ++k) {
        const int pos = kOrganByHarmonic[k];
        const T org_tgt = pos >= 0 ? spec8[pos] : T(0.0f);
        state.tgt_org[k] = math::select(changed, org_tgt, state.tgt_org[k]);
        state.tgt_aux[k] = math::select(changed, org_tgt, state.tgt_aux[k]);
      }
      state.prev_centroid = math::select(changed, centroid_i, state.prev_centroid);
      state.prev_slope = math::select(changed, slope_i, state.prev_slope);
      state.prev_bumps = math::select(changed, bumps_i, state.prev_bumps);
      state.valid = mask_or(state.valid, changed);
    }
    for (int k = 0; k < 24; ++k)
      state.amp_int[k] = state.amp_int[k] + (state.tgt_int[k] - state.amp_int[k]) * coeff;
    for (int k = 0; k < 12; ++k) {
      state.amp_org[k] = state.amp_org[k] + (state.tgt_org[k] - state.amp_org[k]) * coeff;
      state.amp_aux[k] = state.amp_aux[k] + (state.tgt_aux[k] - state.amp_aux[k]) * coeff;
    }
    const T inst_freq = state.cache_freq * (T(1.0f) + fm_in[i]);
    const T base2f = T(2.0f) * math::abs(inst_freq) * inv_sr;
    const T harmonics_i = harmonics_p[i];
    const T x = math::sin(state.phase * T(kTwoPi));
    const T two_x = T(2.0f) * x;
    T u_prev = T(1.0f);
    T u_cur = x;
    T sum_int = T(0.0f);
    T sum_org = T(0.0f);
    T sum_aux = T(0.0f);
    for (int k = 1; k <= 24; ++k) {
      const T fade = math::max(T(1.0f) - base2f * T(float(k)), T(0.0f));
      T eff_int = state.amp_int[k - 1] * fade;
      eff_int = math::select(T(float(k)) <= harmonics_i, eff_int, T(0.0f));
      sum_int = sum_int + eff_int * u_cur;
      if (k <= 12) {
        T eff_org = state.amp_org[k - 1] * fade;
        eff_org = math::select(T(float(k)) <= harmonics_i, eff_org, T(0.0f));
        sum_org = sum_org + eff_org * u_cur;
        T eff_aux = state.amp_aux[k - 1] * fade;
        eff_aux = math::select(T(float(k)) <= harmonics_i, eff_aux, T(0.0f));
        sum_aux = sum_aux + eff_aux * u_cur;
      }
      const T u_next = two_x * u_cur - u_prev;
      u_prev = u_cur;
      u_cur = u_next;
    }
    const T is_organ = model_p[i];
    out[i] = math::select(is_organ == T(1.0f), sum_org, sum_int);
    aux[i] = sum_aux;
    const T inc = inst_freq * inv_sr;
    const T y_inc = inc - state.comp;
    const T t = state.phase + y_inc;
    state.comp = (t - state.phase) - y_inc;
    state.phase = t - math::floor(t);
  }
}

struct AdditiveScalar : AdditiveInfo {
  static constexpr ModuleInfo info = {"additive", "Additive", inlets, outlets, params, "Oscillators", "24 harmonics plus 8 drawbars; Centroid, Slope, Bumps.", true};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset() { state_.reset_mask(true); }
  void process(const pmo::LaneIo& io) { process_additive(io, state_); }

 private:
  AdditiveState<float> state_;
};

struct Additive : AdditiveInfo {
  static constexpr ModuleInfo info = {"additive", "Additive", inlets, outlets, params, "Oscillators", "24 harmonics plus 8 drawbars; Centroid, Slope, Bumps.", true};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset(m4 lanes) { state_.reset_mask(lanes); }
  void process(const pmo::GroupIo& io) { process_additive(io, state_); }

 private:
  AdditiveState<f4> state_;
};

}
