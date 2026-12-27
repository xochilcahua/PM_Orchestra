// SPDX-License-Identifier: GPL-3.0-or-later
// Ported and adapted from eurorack plaits/dsp/oscillator/sine_oscillator.h, plaits/dsp/engine/fm_engine.cc, plaits/dsp/fm/operator.h, plaits/dsp/downsampler/4x_downsampler.h and plaits/dsp/engine2/phase_distortion_engine.cc at f4cfa7697095a28d292bff758beb51deb49b5a86 (MIT). Phase-warp functions adapted from src/synthesis/producers/synth_oscillator.cpp at 636ca0ef517a4db087a6a08a6a8a5e704e21f836 (GPL-3.0-or-later, Matt Tytel, 2013-2019). The original MIT and Vital headers follow.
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
/*
 * Copyright 2021 Emilie Gillet.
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

#include <cmath>
#include <type_traits>

namespace pmo::operator_mod {

inline constexpr float kTwoPi = 6.283185307179586f;
inline constexpr float kMaxPmRad = 201.06192982974676f;

using pmo::dsp::all_mask;
using pmo::dsp::mask_and;
using pmo::dsp::mask_any;
using pmo::dsp::mask_not;
using pmo::dsp::mask_or;
using pmo::dsp::none_mask;

template <class T>
using GateOf = std::conditional_t<std::is_same_v<T, f4>, GateReader4, GateReader>;

template <class T>
inline T frac(T x) {
  return x - math::floor(x);
}

template <class T>
inline T clamp01(T x) {
  return math::min(math::max(x, T(0.0f)), T(1.0f));
}

template <class T>
inline T lerp(T a, T b, float t) {
  return a + (b - a) * T(t);
}

template <class T>
inline T warp_bend(T p, T amount) {
  const T d = clamp01(amount);
  const T f = p;
  const T f2 = f * f;
  const T f3 = f2 * f;
  const T off = (d - d * d) * T(2.0f);
  const T scale = d * T(3.0f);
  const T mapped = f3 + (scale + off) * (f2 - f3) + (scale - off) * (f - T(2.0f) * f2 + f3);
  return p + amount * (frac(mapped) - p);
}

template <class T>
inline T warp_squeeze(T p, T amount) {
  const T d = math::min(math::max(T(1.0f) - T(0.9f) * clamp01(amount), T(0.1f)), T(1.0f));
  const T c = p - T(0.5f);
  const T ac = math::abs(c);
  const T pivot = d * T(0.25f);
  const T left = ac / d;
  const T right = T(0.5f) - (T(0.5f) - ac) / (T(2.0f) - d);
  T nc = math::select(ac <= pivot, left, right);
  nc = math::select(c < T(0.0f), -nc, nc);
  return p + amount * (frac(nc + T(0.5f)) - p);
}

template <class T>
inline T warp_quantize(T p, T amount) {
  const T q = (math::floor(p * T(8.0f)) + T(0.5f)) * T(0.125f);
  return p + amount * (q - p);
}

template <class T>
inline T warp_sync(T p, T amount) {
  const T q = math::floor(p * T(16.0f)) * T(0.0625f);
  return p + amount * (q - p);
}

template <class T>
inline T warp_pulse_width(T p, T amount) {
  const T w = T(0.5f) - T(0.4f) * clamp01(amount);
  const T lo = (p / w) * T(0.5f);
  const T hi = T(0.5f) + ((p - w) / (T(1.0f) - w)) * T(0.5f);
  const T mapped = math::select(p < w, lo, hi);
  return p + amount * (frac(mapped) - p);
}

template <class T>
struct OperatorState {
  using Cond = pmo::dsp::LaneMask<T>;
  T phase = T(0.0f);
  T comp = T(0.0f);
  T feedback_smooth = T(0.0f);
  T prev_freq = T(0.0f);
  T prev_fm = T(0.0f);
  T prev_pm = T(0.0f);
  T prev_feedback = T(0.0f);
  T prev_warp_amount = T(0.0f);
  T prev_sync = T(0.0f);
  T cache_note = T(0.0f);
  T cache_ratio = T(0.0f);
  T cache_freq = T(0.0f);
  Cond fresh = all_mask<T>();
  Cond cache_valid = none_mask<T>();
  Cond sync_valid = none_mask<T>();
  Cond sync_ramp = none_mask<T>();
  GateOf<T> reset_gate;
  GateOf<T> sync_gate;
  T hist[24] = {};
  float coeff2[24] = {};
  float coeff4[24] = {};
  int taps2 = 10;
  int taps4 = 22;
  int hist_pos = 0;
  int sub_count = 0;
  float sample_rate = 48000.0f;
  float feedback_coeff[3] = {0.18549375f, 0.0975f, 0.05f};
  float tame_offset = 0.0f;
  int cached_quality = -1;

  void configure_rate(float sr) {
    sample_rate = sr > 0.0f ? sr : 48000.0f;
    for (int q = 0; q < 3; ++q) {
      const double steps = 192000.0 / (double(sample_rate) * double(1 << q));
      feedback_coeff[q] = float(1.0 - std::pow(0.95, steps));
    }
    tame_offset = 12.0f * pmo::math::log2(sample_rate / 48000.0f);
  }

  void init_decimators() {
    float base2[4] = {};
    float base4[8] = {};
    init_fir(base2, 4, 0.25);
    init_fir(base4, 8, 0.125);
    taps2 = convolve_pow(coeff2, base2, 4, 3);
    taps4 = convolve_pow(coeff4, base4, 8, 3);
  }
  static int convolve_pow(float* out, const float* base, int base_taps, int passes) {
    double cur[24] = {};
    double nxt[24] = {};
    int len = base_taps;
    for (int i = 0; i < len; ++i) cur[i] = double(base[i]);
    for (int p = 1; p < passes; ++p) {
      for (int i = 0; i < len + base_taps - 1; ++i) nxt[i] = 0.0;
      for (int i = 0; i < len; ++i)
        for (int j = 0; j < base_taps; ++j) nxt[i + j] += cur[i] * double(base[j]);
      len += base_taps - 1;
      for (int i = 0; i < len; ++i) cur[i] = nxt[i];
    }
    double sum = 0.0;
    for (int i = 0; i < len; ++i) sum += cur[i];
    for (int i = 0; i < len; ++i) out[i] = float(cur[i] / sum);
    return len;
  }
  static void init_fir(float* coeff, int taps, double cutoff) {
    double raw[8] = {};
    double sum = 0.0;
    for (int k = 0; k < taps; ++k) {
      const double n = double(k) - double(taps - 1) * 0.5;
      const double x = 2.0 * cutoff * n;
      const double sinc = x == 0.0 ? 1.0 : std::sin(3.14159265358979323846 * x) / (3.14159265358979323846 * x);
      const double window = 0.5 + 0.5 * std::cos(3.14159265358979323846 * n / (double(taps) * 0.5));
      raw[k] = 2.0 * cutoff * sinc * window;
      sum += raw[k];
    }
    for (int k = 0; k < taps; ++k) coeff[taps - 1 - k] = float(raw[k] / sum);
  }

  void reset_all() { reset_mask(all_mask<T>()); }
  void reset_mask(Cond lanes) {
    phase = math::select(lanes, T(0.0f), phase);
    comp = math::select(lanes, T(0.0f), comp);
    feedback_smooth = math::select(lanes, T(0.0f), feedback_smooth);
    prev_sync = math::select(lanes, T(0.0f), prev_sync);
    fresh = mask_or(fresh, lanes);
    cache_valid = mask_and(cache_valid, mask_not(lanes));
    sync_valid = mask_and(sync_valid, mask_not(lanes));
    sync_ramp = mask_and(sync_ramp, mask_not(lanes));
    for (int k = 0; k < 24; ++k) hist[k] = math::select(lanes, T(0.0f), hist[k]);
    if constexpr (std::is_same_v<T, f4>) {
      reset_gate.reset(lanes);
      sync_gate.reset(lanes);
    } else if (lanes) {
      reset_gate.reset();
      sync_gate.reset();
      hist_pos = 0;
      sub_count = 0;
    }
  }
};

inline bool gate_rise(GateReader& g, float x) { return g.step(x) == Edge::Rise; }
inline m4 gate_rise(GateReader4& g, f4 x) { return g.step(x).rise; }

template <class T>
inline T warp_phase(T p, T model_value, T amount) {
  T warped = p;
  if (mask_any(model_value == T(1.0f)))
    warped = math::select(model_value == T(1.0f), warp_bend(p, amount), warped);
  if (mask_any(model_value == T(2.0f)))
    warped = math::select(model_value == T(2.0f), warp_squeeze(p, amount), warped);
  if (mask_any(model_value == T(3.0f)))
    warped = math::select(model_value == T(3.0f), warp_quantize(p, amount), warped);
  if (mask_any(model_value == T(4.0f)))
    warped = math::select(model_value == T(4.0f), warp_sync(p, amount), warped);
  if (mask_any(model_value == T(5.0f)))
    warped = math::select(model_value == T(5.0f), warp_pulse_width(p, amount), warped);
  return warped;
}

struct OperatorInfo {
  enum In { kPitch, kFm, kPm, kSync, kReset };
  enum Param { kRatio, kFine, kLevel, kFeedback, kWarpModel, kWarpAmount, kQuality };
  enum Out { kOut, kPhase };
  static constexpr PortInfo inlets[] = {{"pitch", "Pitch"}, {"fm", "FM"}, {"pm", "PM"}, {"sync", "Sync"}, {"reset", "Reset"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}, {"phase", "Phase"}};
  static constexpr const char* warp_options[] = {"Off", "Bend", "Squeeze", "Quantize", "Sync", "Pulse Width"};
  static constexpr const char* quality_options[] = {"1x", "2x", "4x"};
  static constexpr ParamInfo params[] = {
      {"ratio", "Ratio", 0.0625f, 32.0f, 1.0f, Unit::Plain, {}, Curve::logarithmic()},
      {"fine", "Fine", -100.0f, 100.0f, 0.0f, Unit::Plain, {}, Curve::two_sided(20.0f)},
      {"level", "Level", 0.0f, 1.0f, 1.0f, Unit::Plain, {}, Curve::middle(0.35f)},
      {"feedback", "Feedback", 0.0f, 1.0f, 0.0f, Unit::Plain},
      {"warp_model", "Warp Model", 0.0f, 5.0f, 0.0f, Unit::Choice, warp_options},
      {"warp_amount", "Warp Amount", 0.0f, 1.0f, 0.0f, Unit::Plain, {}, Curve::middle(0.3f)},
      {"quality", "Quality", 0.0f, 2.0f, 0.0f, Unit::Choice, quality_options}};
};

inline float lane0_of(float v) { return v; }
inline float lane0_of(f4 v) { return v[0]; }

template <class Io>
inline void process_operator(const Io& io, OperatorState<std::remove_pointer_t<decltype(io.out(0))>>& state) {
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  using Cond = pmo::dsp::LaneMask<T>;
  const T model_value = io.value(OperatorInfo::kWarpModel);
  const float quality_float = lane0_of(io.value(OperatorInfo::kQuality));
  int quality_index = int(quality_float + 0.5f);
  quality_index = quality_index < 0 ? 0 : quality_index > 2 ? 2 : quality_index;
  const int os = 1 << quality_index;
  if (quality_index != state.cached_quality) {
    for (int k = 0; k < 24; ++k) state.hist[k] = T(0.0f);
    state.hist_pos = 0;
    state.sub_count = 0;
    state.cached_quality = quality_index;
  }
  const float inv_sr_os = 1.0f / (state.sample_rate * float(os));
  const float fb_coeff = state.feedback_coeff[quality_index];
  const bool pitch_connected = io.connected(OperatorInfo::kPitch);
  const bool sync_connected = io.connected(OperatorInfo::kSync);
  const T* pitch_in = io.in(OperatorInfo::kPitch);
  const T* fm_in = io.in(OperatorInfo::kFm);
  const T* pm_in = io.in(OperatorInfo::kPm);
  const T* sync_in = io.in(OperatorInfo::kSync);
  const T* reset_in = io.in(OperatorInfo::kReset);
  const T* ratio_p = io.param(OperatorInfo::kRatio);
  const T* fine_p = io.param(OperatorInfo::kFine);
  const T* level_p = io.param(OperatorInfo::kLevel);
  const T* feedback_p = io.param(OperatorInfo::kFeedback);
  const T* warp_amount_p = io.param(OperatorInfo::kWarpAmount);
  T* out = io.out(OperatorInfo::kOut);
  T* phase_out = io.out(OperatorInfo::kPhase);
  for (int i = 0; i < io.frames; ++i) {
    const T pitch_note = pitch_connected ? pitch_in[i] : T(60.0f);
    const T ratio_i = ratio_p[i];
    const T note_i = pitch_note + fine_p[i] * T(0.01f);
    Cond same = mask_and(state.cache_valid, note_i == state.cache_note);
    same = mask_and(same, ratio_i == state.cache_ratio);
    if (mask_any(mask_not(same))) {
      const T freq = math::note_to_freq(note_i) * ratio_i;
      state.cache_freq = math::select(same, state.cache_freq, freq);
      state.cache_note = math::select(same, state.cache_note, note_i);
      state.cache_ratio = math::select(same, state.cache_ratio, ratio_i);
      state.cache_valid = mask_or(state.cache_valid, mask_not(same));
    }
    const T base_freq = state.cache_freq;
    const T fm_i = fm_in[i];
    T pm_i = pm_in[i];
    pm_i = math::min(math::max(pm_i, T(-kMaxPmRad)), T(kMaxPmRad));
    const T feedback_i = feedback_p[i];
    const T warp_amount_i = warp_amount_p[i];
    const Cond fresh = state.fresh;
    state.prev_freq = math::select(fresh, base_freq, state.prev_freq);
    state.prev_fm = math::select(fresh, fm_i, state.prev_fm);
    state.prev_pm = math::select(fresh, pm_i, state.prev_pm);
    state.prev_feedback = math::select(fresh, feedback_i, state.prev_feedback);
    state.prev_warp_amount = math::select(fresh, warp_amount_i, state.prev_warp_amount);
    const Cond rise = gate_rise(state.reset_gate, reset_in[i]);
    if (mask_any(rise)) {
      state.phase = math::select(rise, T(0.0f), state.phase);
      state.comp = math::select(rise, T(0.0f), state.comp);
      state.feedback_smooth = math::select(rise, T(0.0f), state.feedback_smooth);
    }
    if (sync_connected) {
      const T sync_i = sync_in[i];
      const Cond wrap = mask_and(state.sync_valid, (state.prev_sync - sync_i) > T(0.5f));
      const Cond gate_edge = gate_rise(state.sync_gate, sync_i);
      if (mask_any(wrap)) {
        state.sync_ramp = mask_or(state.sync_ramp, wrap);
        const T target = frac(sync_i);
        state.phase = math::select(wrap, target, state.phase);
        state.comp = math::select(wrap, T(0.0f), state.comp);
      }
      const Cond edge = mask_and(gate_edge, mask_not(state.sync_ramp));
      if (mask_any(edge)) {
        state.phase = math::select(edge, T(0.0f), state.phase);
        state.comp = math::select(edge, T(0.0f), state.comp);
      }
      state.prev_sync = sync_i;
      state.sync_valid = all_mask<T>();
    }
    phase_out[i] = state.phase;
    const T tame_note = note_i + T(12.0f) * math::log2(ratio_i);
    const T tame_raw = T(1.0f) - math::max(tame_note - T(72.0f) - T(state.tame_offset), T(0.0f)) * T(0.025f);
    const T tame = clamp01(tame_raw);
    T sample = T(0.0f);
    for (int j = 0; j < os; ++j) {
      const float frac_t = float(j + 1) / float(os);
      const T freq_base = lerp(state.prev_freq, base_freq, frac_t);
      const T fm_v = lerp(state.prev_fm, fm_i, frac_t);
      const T pm_v = lerp(state.prev_pm, pm_i, frac_t);
      const T fb_v = lerp(state.prev_feedback, feedback_i, frac_t);
      const T wa_v = lerp(state.prev_warp_amount, warp_amount_i, frac_t);
      const T warped = warp_phase(state.phase, model_value, wa_v);
      const T fb_cycles = fb_v * fb_v * T(0.25f) * tame * tame;
      const T angle_cycles = warped + pm_v * T(1.0f / kTwoPi) + fb_cycles * state.feedback_smooth;
      T y = math::sin(angle_cycles * T(kTwoPi));
      y = math::min(math::max(y, T(-1.0f)), T(1.0f));
      state.feedback_smooth = state.feedback_smooth + (y - state.feedback_smooth) * T(fb_coeff);
      if (os > 1) {
        const int taps = os == 2 ? state.taps2 : state.taps4;
        state.hist[size_t(state.hist_pos)] = y;
        state.hist_pos = (state.hist_pos + 1) % taps;
        if (++state.sub_count == os) {
          state.sub_count = 0;
          const float* coeff = os == 2 ? state.coeff2 : state.coeff4;
          T acc = T(0.0f);
          for (int d = 0; d < taps; ++d) {
            int idx = state.hist_pos - 1 - d;
            idx %= taps;
            if (idx < 0) idx += taps;
            acc = acc + state.hist[size_t(idx)] * T(coeff[d]);
          }
          sample = acc;
        }
      } else {
        sample = y;
      }
      const T inc = freq_base * (T(1.0f) + fm_v) * T(inv_sr_os);
      const T y_inc = inc - state.comp;
      const T t = state.phase + y_inc;
      state.comp = (t - state.phase) - y_inc;
      state.phase = frac(t);
    }
    const T level_i = level_p[i];
    out[i] = sample * level_i;
    state.prev_freq = base_freq;
    state.prev_fm = fm_i;
    state.prev_pm = pm_i;
    state.prev_feedback = feedback_i;
    state.prev_warp_amount = warp_amount_i;
    state.fresh = none_mask<T>();
  }
}

struct OperatorScalar : OperatorInfo {
  static constexpr ModuleInfo info = {"operator", "Operator", inlets, outlets, params, "Oscillators", "FM/PM sine with feedback and Warp.", true};
  void prepare(const pmo::Setup& setup) {
    state_.configure_rate(setup.sample_rate);
    state_.init_decimators();
    state_.reset_all();
  }
  void reset() { state_.reset_all(); }
  void process(const pmo::LaneIo& io) { process_operator(io, state_); }

 private:
  OperatorState<float> state_;
};

struct Operator : OperatorInfo {
  static constexpr ModuleInfo info = {"operator", "Operator", inlets, outlets, params, "Oscillators", "FM/PM sine with feedback and Warp.", true};
  void prepare(const pmo::Setup& setup) {
    state_.configure_rate(setup.sample_rate);
    state_.init_decimators();
    state_.reset_all();
  }
  void reset(m4 lanes) { state_.reset_mask(lanes); }
  void process(const pmo::GroupIo& io) { process_operator(io, state_); }

 private:
  OperatorState<f4> state_;
};

}
