// SPDX-License-Identifier: GPL-3.0-or-later
// Ported from DaisySP Source/Filters/ladder.h and ladder.cpp at 2c72eaf9eac5fc0dca1919d65d606da907832618 (MIT; the DaisySP licence is in DAISYSP_LICENSE beside this file), vital src/synthesis/filters/diode_filter.h and diode_filter.cpp at 636ca0ef517a4db087a6a08a6a8a5e704e21f836 (GPL-3.0-or-later), and sst-filters include/sst/filters/K35Filter.h at 67fcbae3888aabbd0dd52d4a6794d0d7faaa4038 (GPL-3.0-or-later), itself adapted from Odin 2 Source/audio/Filters/Korg35Filter.cpp at 265e9e227581357efb87ed7217381f8a40c5e2bf. The original headers follow.
/*
 * Ported from Audio Library for Teensy, Ladder Filter
 * Copyright (c) 2021, Richard van Hoesel
 * Copyright (c) 2024, Infrasonic Audio LLC
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice, development funding notice, and this permission
 * notice shall be included in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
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
/*
 * sst-filters - A header-only collection of SIMD filter
 * implementations by the Surge Synth Team
 *
 * Copyright 2019-2025, various authors, as described in the GitHub
 * transaction log.
 *
 * sst-filters is released under the Gnu General Public Licens
 * version 3 or later. Some of the filters in this package
 * originated in the version of Surge open sourced in 2018.
 *
 * All source in sst-filters available at
 * https://github.com/surge-synthesizer/sst-filters
 */
#pragma once
#include <pmo/dsp/lane_mask.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <type_traits>

namespace pmo::analog_filter {

inline constexpr float kTransistorSpan = 0.8f;
inline constexpr float kTransistorOnset = 0.56f;
inline constexpr float kTransistorSettle = 0.14f;
inline constexpr float kSallenKeyOctaves = -4.328085122666891f;
inline constexpr float kSallenKeySpan = 2.146889f;
inline constexpr float kDiodeDriveOctaves = 3.0f;
inline constexpr float kDiodeLevelOctaves = -1.4f;

inline int choice_of(float v) { return int(v); }
inline int choice_of(f4 v) { return int(v[0]); }

template <class T>
inline T pick_lane(pmo::dsp::LaneMask<T> m, T a, T b) {
  return math::select(m, a, b);
}

template <class T>
inline T fast_tanh_t(T x) {
  const T x2 = x * x;
  const T r = x * (T(27.0f) + x2) / (T(27.0f) + T(9.0f) * x2);
  return pick_lane<T>(x > T(3.0f), T(1.0f), pick_lane<T>(x < T(-3.0f), T(-1.0f), r));
}

template <class T>
struct TransistorState {
  T z0[4]{};
  T z1[4]{};
  T oldinput{};
  T alpha{};
  T qadjust{};
  T k{};
  T drive_scaled{};

  void reset_all() {
    for (int i = 0; i < 4; ++i) {
      z0[i] = T{};
      z1[i] = T{};
    }
    oldinput = T{};
  }
  void reset_lanes(pmo::dsp::LaneMask<T> lanes) {
    if constexpr (std::is_same_v<T, f4>) {
      for (int i = 0; i < 4; ++i) {
        z0[i] = pick_lane<T>(lanes, T{}, z0[i]);
        z1[i] = pick_lane<T>(lanes, T{}, z1[i]);
      }
      oldinput = pick_lane<T>(lanes, T{}, oldinput);
    } else {
      reset_all();
    }
  }
  T lpf(T s, int i) {
    T ft = s * T(0.76923077f) + T(0.23076923f) * z0[i] - z1[i];
    ft = ft * alpha + z1[i];
    z1[i] = ft;
    z0[i] = s;
    return ft;
  }
  T step(T x) {
    const T input = x * drive_scaled;
    T total{};
    T interp{};
    for (int os = 0; os < 4; ++os) {
      const T in_interp = interp * oldinput + (T(1.0f) - interp) * input;
      T u = in_interp - (z1[3] - T(0.5f) * in_interp) * k * qadjust;
      u = fast_tanh_t(u);
      const T s1 = lpf(u, 0);
      const T s2 = lpf(s1, 1);
      const T s3 = lpf(s2, 2);
      const T s4 = lpf(s3, 3);
      total += s4 * T(0.25f);
      interp += T(0.25f);
    }
    oldinput = input;
    return total;
  }
};

template <class T>
struct OnePole {
  T filter_state{};
  T current{};
  T sat_state{};

  void reset_all() {
    filter_state = T{};
    current = T{};
    sat_state = T{};
  }
  void reset_lanes(pmo::dsp::LaneMask<T> lanes) {
    if constexpr (std::is_same_v<T, f4>) {
      filter_state = pick_lane<T>(lanes, T{}, filter_state);
      current = pick_lane<T>(lanes, T{}, current);
      sat_state = pick_lane<T>(lanes, T{}, sat_state);
    } else {
      reset_all();
    }
  }
  T tick_basic(T x, T c) {
    const T delta = c * (x - filter_state);
    filter_state += delta;
    current = filter_state;
    filter_state += delta;
    return current;
  }
  T tick(T x, T c, int sat_kind) {
    const T delta = c * (x - sat_state);
    filter_state += delta;
    T sat_cur = filter_state;
    if (sat_kind == 1) sat_cur = math::tanh(filter_state);
    if (sat_kind == 2) sat_cur = math::min(math::max(filter_state, T(-1.0f)), T(1.0f));
    current = sat_cur;
    filter_state += delta;
    T sat_next = filter_state;
    if (sat_kind == 1) sat_next = math::tanh(filter_state);
    if (sat_kind == 2) sat_next = math::min(math::max(filter_state, T(-1.0f)), T(1.0f));
    sat_state = sat_next;
    return current;
  }
};

template <class T>
struct DiodeState {
  OnePole<T> hp1;
  OnePole<T> hp2;
  OnePole<T> hpfb;
  OnePole<T> stage1;
  OnePole<T> stage2;
  OnePole<T> stage3;
  OnePole<T> stage4;
  T coeff{};
  T hp_coeff{};
  T resonance{};
  T drive{};
  T post_multiply{};

  void reset_all() {
    hp1.reset_all();
    hp2.reset_all();
    hpfb.reset_all();
    stage1.reset_all();
    stage2.reset_all();
    stage3.reset_all();
    stage4.reset_all();
  }
  void reset_lanes(pmo::dsp::LaneMask<T> lanes) {
    hp1.reset_lanes(lanes);
    hp2.reset_lanes(lanes);
    hpfb.reset_lanes(lanes);
    stage1.reset_lanes(lanes);
    stage2.reset_lanes(lanes);
    stage3.reset_lanes(lanes);
    stage4.reset_lanes(lanes);
  }
  T step(T x) {
    const T hp_ratio = T(0.001953125f);
    const T hpc = coeff * hp_ratio;
    const T hpc2 = hpc * T(2.0f);
    const T hpcs = hpc * hpc;
    const T hpcd = hpcs - hpc;
    const T hpfm = hpc2 - hpcs - T(1.0f);
    const T hpn = T(1.0f) / (hpcd + T(1.0f));
    const T hpms2 = T(1.0f) - hpc;
    const T hp_feedback = hpfm * hp1.filter_state + hpms2 * hp2.filter_state;
    const T hp_input = (x - hp_feedback) * hpn;
    const T hp1_out = hp1.tick_basic(hp_input, hpc);
    const T hp2_out = hp2.tick_basic(hp1_out, hpc);
    const T hp_out = hp_input - hp1_out * T(2.0f) + hp2_out;
    const T filter_state = stage4.sat_state;
    const T filter_input = (drive * hp_out - resonance * filter_state) * T(0.5f);
    const T sat_input = math::tanh(filter_input);
    const T feedback_input = sat_input + stage2.sat_state;
    const T feedback = hpfb.tick_basic(feedback_input, hp_coeff);
    stage1.tick(feedback_input - feedback, coeff, 1);
    stage2.tick((stage1.current + stage3.sat_state) * T(0.5f), coeff, 0);
    stage3.tick((stage2.current + stage4.sat_state) * T(0.5f), coeff, 0);
    stage4.tick(stage3.current, coeff, 2);
    return stage4.current * post_multiply;
  }
};

template <class T>
struct K35State {
  T lz{};
  T hz{};
  T z2{};
  T g{};
  T lb{};
  T hb{};
  T mk{};
  T alpha{};
  T saturation{};
  T blend{};
  T blend_inv{};

  void reset_all() {
    lz = T{};
    hz = T{};
    z2 = T{};
  }
  void reset_lanes(pmo::dsp::LaneMask<T> lanes) {
    if constexpr (std::is_same_v<T, f4>) {
      lz = pick_lane<T>(lanes, T{}, lz);
      hz = pick_lane<T>(lanes, T{}, hz);
      z2 = pick_lane<T>(lanes, T{}, z2);
    } else {
      reset_all();
    }
  }
  T do_lpf(T input, T& z) {
    const T v = (input - z) * g;
    const T result = v + z;
    z = v + result;
    return result;
  }
  T step(T x) {
    const T y1 = do_lpf(x, lz);
    const T s35 = lb * z2 + hb * hz;
    const T u_clean = alpha * (y1 + s35);
    const T u_driven = math::tanh(u_clean * saturation);
    const T u = u_clean * blend_inv + u_driven * blend;
    const T y = mk * do_lpf(u, z2);
    (void)do_lpf(y, hz);
    return y / mk;
  }
};

template <class T>
struct AnalogState {
  TransistorState<T> transistor;
  DiodeState<T> diode;
  K35State<T> k35;
  float sample_rate = 48000.0f;
  float inv_sr = 1.0f / 48000.0f;
  int cached_model = 0;

  void prepare_state(float sr) {
    sample_rate = sr;
    inv_sr = 1.0f / sr;
    reset_all();
  }
  void reset_all() {
    transistor.reset_all();
    diode.reset_all();
    k35.reset_all();
  }
  void reset_lanes(pmo::dsp::LaneMask<T> lanes) {
    transistor.reset_lanes(lanes);
    diode.reset_lanes(lanes);
    k35.reset_lanes(lanes);
  }

  static T limited_cutoff(T cutoff_note, T resonance) {
    const T high_resonance = math::min(math::max((resonance - T(0.25f)) * T(4.0f), T(0.0f)), T(1.0f));
    return math::min(cutoff_note, T(135.0f) - T(8.0f) * high_resonance);
  }

  void set_transistor(T cutoff_note, T resonance, T drive) {
    const T res = math::min(math::max(resonance, T(0.0f)), T(1.0f)) * T(kTransistorSpan);
    const T drv = math::min(math::max(drive, T(0.0f)), T(1.0f));
    T fc = math::note_to_freq(limited_cutoff(cutoff_note, res));
    const T corr_cents = T(20.0f) * math::exp2(fc * T(-0.0007213475f));
    const T tune = math::exp2(corr_cents * T(0.0008333333f));
    const T one_minus_res = T(1.0f) - res;
    T below_onset = math::min(math::max((T(kTransistorOnset) - res) * T(1.0f / kTransistorSettle), T(0.0f)), T(1.0f));
    below_onset = below_onset * below_onset * (T(3.0f) - T(2.0f) * below_onset);
    const T res_scale = T(1.0f) + T(0.29f) * one_minus_res * one_minus_res * below_onset;
    fc = fc * tune * res_scale;
    fc = math::min(math::max(fc, T(5.0f)), T(sample_rate * 0.425f));
    const T wc = fc * T(1.57079632679f) * T(inv_sr);
    const T wc2 = wc * wc;
    transistor.alpha =
        T(0.9892f) * wc - T(0.4324f) * wc2 + T(0.1381f) * wc * wc2 - T(0.0202f) * wc2 * wc2;
    transistor.qadjust =
        T(1.006f) + T(0.0536f) * wc - T(0.095f) * wc2 - T(0.05f) * wc2 * wc2;
    const T res_daisy = T(1.8f) * res;
    transistor.k = T(4.0f) * math::min(math::max(res_daisy, T(0.0f)), T(1.8f));
    const T drive_daisy = T(1.0f) + T(3.0f) * drv;
    transistor.drive_scaled = pick_lane<T>(drive_daisy > T(1.0f),
                                           T(1.0f) + (drive_daisy - T(1.0f)) * T(0.5f),
                                           drive_daisy);
  }

  T diode_coeff_raw(T fc) const {
    const T scaled = T(3.14159265358979f) * fc * T(inv_sr);
    const T u = scaled / (scaled + T(1.0f));
    return math::tan_pi(u * T(0.31830988618f));
  }

  void set_diode(T cutoff_note, T resonance, T drive) {
    const T res = math::min(math::max(resonance, T(0.0f)), T(1.0f));
    const T drv = math::min(math::max(drive, T(0.0f)), T(1.0f));
    const T fc = math::note_to_freq(cutoff_note);
    const T l = math::log2(fc * T(0.00227272727f));
    const T r = fc * T(inv_sr);
    const T curve = T(440.0f) / (T(440.0f) + fc);
    const T k_old = T(1.2519478f) + T(0.1862166f) * l - T(0.0220798f) * l * l +
                    T(1.0820054f) * r + T(0.7981774f) * curve;
    const T k_new = T(1.3200409538303628f) + T(0.16134089954816266f) * l -
                    T(0.018735445971048814f) * l * l + T(0.7798772338099975f) * r +
                    T(2.8333357961352013f) * r * r + T(0.6681521805010836f) * curve;
    T blend = math::min(math::max((fc - T(500.0f)) * T(1.0f / 1500.0f), T(0.0f)), T(1.0f));
    blend = blend * blend * (T(3.0f) - T(2.0f) * blend);
    const T k_high = k_old + (k_new - k_old) * blend;
    const T k_base = math::min(math::max(k_old, T(1.2f)), T(2.2f));
    const T k_self = math::min(math::max(k_high, T(1.46f)), T(2.2f));
    T res_blend = math::min(math::max((res - T(0.5f)) * T(2.0f), T(0.0f)), T(1.0f));
    res_blend = res_blend * res_blend * (T(3.0f) - T(2.0f) * res_blend);
    const T kmult = k_base + (k_self - k_base) * res_blend;
    T c = diode_coeff_raw(fc) * kmult;
    c = math::min(c, T(0.9f));
    diode.coeff = c;
    const T hp_base = T(20.0f);
    const T hp_self = math::min(fc, T(120.0f)) * T(0.16666667f);
    diode.hp_coeff = diode_coeff_raw(hp_base + (hp_self - hp_base) * res_blend);
    const T rp = res * res * res;
    const T resmax = T(17.0f) + T(3.0f) * (T(440.0f) / (T(440.0f) + fc));
    diode.resonance = T(0.7f) + (resmax - T(0.7f)) * rp;
    const T drive_input = math::exp2(drv * T(kDiodeDriveOctaves));
    diode.drive = (diode.resonance * T(0.5f) + T(1.0f)) * drive_input;
    diode.post_multiply =
        (T(1.0f) + T(0.65f) * (T(440.0f) / (T(440.0f) + fc))) * math::exp2(drv * T(kDiodeLevelOctaves));
  }

  void set_k35(T cutoff_note, T resonance, T drive) {
    const T res = math::min(math::max(resonance, T(0.0f)), T(1.0f));
    const T drv = math::min(math::max(drive, T(0.0f)), T(1.0f));
    T fc = math::note_to_freq(limited_cutoff(cutoff_note, res));
    fc = math::min(math::max(fc, T(5.0f)), T(sample_rate * 0.3f));
    const T g = math::tan_pi(fc * T(inv_sr));
    const T gp1 = T(1.0f) + g;
    k35.g = g / gp1;
    const T mk = T(0.01f) + T(kSallenKeySpan) * (T(1.0f) - math::exp2(res * T(kSallenKeyOctaves)));
    k35.mk = mk;
    k35.lb = (mk - mk * k35.g) / gp1;
    k35.hb = T(-1.0f) / gp1;
    k35.alpha = T(1.0f) / (T(1.0f) - mk * k35.g + mk * k35.g * k35.g);
    k35.saturation = T(1.0f) + T(8.0f) * drv * drv;
    k35.blend = math::min(k35.saturation, T(1.0f));
    k35.blend_inv = T(1.0f) - k35.blend;
  }

  void set_model(int model, T cutoff_note, T resonance, T drive) {
    if (model == 0) set_transistor(cutoff_note, resonance, drive);
    if (model == 1) set_diode(cutoff_note, resonance, drive);
    if (model == 2) set_k35(cutoff_note, resonance, drive);
  }
};

struct AnalogInfo {
  enum In { kIn };
  enum Param { kModel, kCutoff, kResonance, kDrive };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"in", "In"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr const char* model_options[] = {"Transistor", "Diode", "Sallen-Key"};
  static constexpr ParamInfo params[] = {
      {"model", "Model", 0.0f, 2.0f, 0.0f, Unit::Choice, model_options},
      {"cutoff", "Cutoff", 0.0f, 135.0f, 69.0f, Unit::Semitones, {}},
      {"resonance", "Resonance", 0.0f, 1.0f, 0.0f, Unit::Plain},
      {"drive", "Drive", 0.0f, 1.0f, 0.0f, Unit::Plain}};
};

template <class Io>
inline void process_analog(const Io& io,
                           AnalogState<std::remove_pointer_t<decltype(io.out(0))>>& state) {
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  const int model = choice_of(io.value(AnalogInfo::kModel));
  if (model != state.cached_model) {
    if constexpr (std::is_same_v<T, f4>) {
      state.reset_lanes(pmo::m4::all());
    } else {
      state.reset_all();
    }
    state.cached_model = model;
  }
  const bool steady_all = io.steady(AnalogInfo::kCutoff) && io.steady(AnalogInfo::kResonance) &&
                          io.steady(AnalogInfo::kDrive);
  if (steady_all) {
    state.set_model(model, io.value(AnalogInfo::kCutoff), io.value(AnalogInfo::kResonance),
                    io.value(AnalogInfo::kDrive));
  }
  const T* in = io.in(AnalogInfo::kIn);
  const T* cutoff_p = io.param(AnalogInfo::kCutoff);
  const T* resonance_p = io.param(AnalogInfo::kResonance);
  const T* drive_p = io.param(AnalogInfo::kDrive);
  T* out = io.out(AnalogInfo::kOut);
  for (int i = 0; i < io.frames; ++i) {
    if (!steady_all) {
      state.set_model(model, cutoff_p[i], resonance_p[i], drive_p[i]);
    }
    const T x = in[i];
    if (model == 0) {
      out[i] = state.transistor.step(x);
    } else if (model == 1) {
      out[i] = state.diode.step(x);
    } else {
      out[i] = state.k35.step(x);
    }
  }
}

struct AnalogFilterScalar : AnalogInfo {
  static constexpr ModuleInfo info = {"analog_filter", "Analog Filter", inlets, outlets, params, "Filters", "Transistor ladder, Diode ladder or Sallen-Key models."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset() { state_.reset_all(); }
  void process(const pmo::LaneIo& io) { process_analog(io, state_); }

 private:
  AnalogState<float> state_;
};

struct AnalogFilter : AnalogInfo {
  static constexpr ModuleInfo info = {"analog_filter", "Analog Filter", inlets, outlets, params, "Filters", "Transistor ladder, Diode ladder or Sallen-Key models."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset(m4 lanes) { state_.reset_lanes(lanes); }
  void process(const pmo::GroupIo& io) { process_analog(io, state_); }

 private:
  AnalogState<f4> state_;
};

}
