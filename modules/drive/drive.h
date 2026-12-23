// SPDX-License-Identifier: GPL-3.0-or-later
// Ported from sst-waveshapers include/sst/waveshapers/ADAA.h, Wavefolders.h, Rectifiers.h,
// Saturators.h and DCBlocker.h at dd12f31a5a9016c9895e52d1a00eee0e1eebe6ce, and from vital
// src/synthesis/effects/distortion.h/.cpp at 636ca0ef517a4db087a6a08a6a8a5e704e21f836; the
// asymmetric shape uses a deterministic two-slope tanh in place of the global LUT table, and
// the original headers follow.
/*
 * sst-waveshaper - an open source library of waveshaper algorithms
 * by the Surge Synth Team
 *
 * Copyright 2018-2025, various authors, as described in the GitHub
 * transaction log.
 *
 * sst-jucegui is released under the GNU General Public License 3 or later
 * as found in LICENSE.md in this repository.
 *
 * All source in sst-waveshapers available at
 * https://github.com/surge-synthesizer/sst-waveshapers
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
#include <pmo/dsp/dc_blocker.h>
#include <pmo/dsp/halfband.h>
#include <pmo/dsp/lane_mask.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <array>
#include <type_traits>

namespace pmo::drive {

inline constexpr float kPi = 3.14159265358979323846f;
inline constexpr float kLn2 = 0.69314718055994530942f;
inline constexpr float kFolderLimit = 9.999999f;
inline constexpr double kFolderX[14] = {-10.0, -2.0, -1.0919091909190919, -0.815881588158816,
                                        -0.5986598659865987, -0.3598359835983597, -0.11981198119811971,
                                        0.11981198119811971, 0.3598359835983597, 0.5986598659865987,
                                        0.8158815881588157, 1.0919091909190919, 2.0, 10.0};
inline constexpr double kFolderY[14] = {1.0, 0.9, -0.679765619488133, 0.5309659972270625,
                                        -0.6255506631744251, 0.5991799179917987, -0.5990599059905986,
                                        0.5990599059905986, -0.5991799179917987, 0.6255506631744251,
                                        -0.5309659972270642, 0.679765619488133, -0.9, -1.0};

struct FolderCoeffs {
  float slope[13];
  float intercept[14];
};

consteval FolderCoeffs make_folder_coeffs() {
  FolderCoeffs c{};
  double intercept = -kFolderX[0] * kFolderY[0];
  c.intercept[0] = float(intercept);
  for (int i = 0; i < 13; ++i) {
    const double dx = kFolderX[i + 1] - kFolderX[i];
    const double slope = (kFolderY[i + 1] - kFolderY[i]) / dx;
    c.slope[i] = float(slope);
    const double v_left = slope * dx * dx / 2.0 + kFolderY[i] * kFolderX[i + 1] + intercept;
    const double v_right = kFolderY[i + 1] * kFolderX[i + 1];
    intercept = -v_right + v_left;
    c.intercept[i + 1] = float(intercept);
  }
  return c;
}

inline constexpr FolderCoeffs kFolderCoeffs = make_folder_coeffs();

using pmo::dsp::all_mask;
using pmo::dsp::mask_and;
using pmo::dsp::mask_any;
using pmo::dsp::mask_not;
using pmo::dsp::mask_or;
using pmo::dsp::none_mask;

template <class T> inline T clamp_t(T x, T lo, T hi) { return math::min(math::max(x, lo), hi); }

template <class T> inline T log_cosh(T x) {
  const T a = math::abs(x);
  const T e = math::exp2(a * T(-2.88539008f));
  return (a - T(kLn2)) + T(kLn2) * math::log2(T(1.0f) + e);
}

template <class T> inline T clip_ad(T x) {
  const T a = math::abs(x);
  return math::select(a <= T(1.0f), x * x * T(0.5f), a - T(0.5f));
}

template <class T> void folder_eval(T u, T& f, T& ad) {
  f = T(0.0f);
  ad = T(0.0f);
  for (int i = 0; i < 13; ++i) {
    const T x0 = T(float(kFolderX[i]));
    const T x1 = T(float(kFolderX[i + 1]));
    const pmo::dsp::LaneMask<T> in_seg = (u >= x0) & (u < x1);
    if (!mask_any(in_seg)) continue;
    const T ox = u - x0;
    const T slope = T(kFolderCoeffs.slope[i]);
    const T fi = T(float(kFolderY[i])) + slope * ox;
    const T adi = slope * ox * ox * T(0.5f) + T(float(kFolderY[i])) * u + T(kFolderCoeffs.intercept[i]);
    f = math::select(in_seg, fi, f);
    ad = math::select(in_seg, adi, ad);
  }
}

template <class T> inline T shape_limit(int model) {
  if (model == 3) return T(kFolderLimit);
  return T(16.0f);
}

template <class T> inline T shape_f(int model, T u) {
  switch (model) {
    case 0: return math::tanh(u);
    case 1: return clamp_t(u, T(-1.0f), T(1.0f));
    case 2: return math::tanh(math::select(u >= T(0.0f), u, u * T(1.8f)));
    case 3: {
      T f = T(), ad = T();
      folder_eval(u, f, ad);
      return f;
    }
    case 4: return math::sin(u * T(kPi * 0.5f));
    case 5: return math::abs(clamp_t(u, T(-1.0f), T(1.0f)));
    default: return T();
  }
}

template <class T> inline T shape_ad(int model, T u) {
  switch (model) {
    case 0: return log_cosh(u);
    case 1: return clip_ad(u);
    case 2: {
      const T scaled = math::select(u >= T(0.0f), u, u * T(1.8f));
      const T scale = math::select(u >= T(0.0f), T(1.0f), T(1.0f / 1.8f));
      return log_cosh(scaled) * scale;
    }
    case 3: {
      T f = T(), ad = T();
      folder_eval(u, f, ad);
      return ad;
    }
    case 4: return math::cos(u * T(kPi * 0.5f)) * T(-2.0f / kPi);
    case 5: {
      const T c = clamp_t(u, T(-1.0f), T(1.0f));
      const T inner = math::select(c >= T(0.0f), c * c * T(0.5f), c * c * T(-0.5f));
      const T outer = math::select(u >= T(0.0f), u - T(0.5f), u + T(0.5f));
      return math::select(math::abs(u) <= T(1.0f), inner, outer);
    }
    default: return T();
  }
}

template <class T> struct DriveState {
  using Cond = pmo::dsp::LaneMask<T>;
  pmo::dsp::HalfbandUp<T> up;
  pmo::dsp::HalfbandDown<T> down[6];
  pmo::dsp::DcBlocker<T> blocker;
  T adaa_prev_x[6] = {};
  T adaa_prev_f[6] = {};
  T held{};
  T counter{};
  T last_model{};
  T lim_gain = T(1.0f);
  T lim2_gain = T(1.0f);
  T release_coef{};
  T release2_coef{};
  Cond fresh = all_mask<T>();

  void reset_all() {
    up.reset();
    for (int s = 0; s < 6; ++s) {
      down[s].reset();
      adaa_prev_x[s] = T();
      adaa_prev_f[s] = T();
    }
    blocker.reset();
    held = T();
    counter = T();
    lim_gain = T(1.0f);
    lim2_gain = T(1.0f);
    fresh = all_mask<T>();
  }
  void reset_mask(Cond lanes) {
    if constexpr (std::is_same_v<T, f4>) {
      up.reset(lanes);
      for (int s = 0; s < 6; ++s) {
        down[s].reset(lanes);
        adaa_prev_x[s] = math::select(lanes, T(), adaa_prev_x[s]);
        adaa_prev_f[s] = math::select(lanes, T(), adaa_prev_f[s]);
      }
      blocker.reset(lanes);
      held = math::select(lanes, T(), held);
      counter = math::select(lanes, T(), counter);
      lim_gain = math::select(lanes, T(1.0f), lim_gain);
      lim2_gain = math::select(lanes, T(1.0f), lim2_gain);
      fresh = mask_or(fresh, lanes);
    } else if (mask_any(lanes)) {
      reset_all();
    }
  }
};

template <class T> inline T adaa_step(DriveState<T>& st, int slot, T u_raw) {
  using Cond = pmo::dsp::LaneMask<T>;
  const T lim = shape_limit<T>(slot);
  const T u = clamp_t(u_raw, -lim, lim);
  const T ad = shape_ad<T>(slot, u);
  const T dx = u - st.adaa_prev_x[slot];
  const Cond small = math::abs(dx) < T(0.01f);
  const T safe_dx = math::select(small, T(1.0f), dx);
  const T quot = (ad - st.adaa_prev_f[slot]) / safe_dx;
  st.adaa_prev_x[slot] = u;
  st.adaa_prev_f[slot] = ad;
  T result = quot;
  if (mask_any(small)) {
    const T mid = (u + (st.adaa_prev_x[slot] - dx)) * T(0.5f);
    const T fmid = shape_f<T>(slot, mid);
    result = math::select(small, fmid, quot);
  }
  return result;
}

template <class T> inline T steady_limited(T y, T lim) {
  const T a = math::abs(y);
  const pmo::dsp::LaneMask<T> over = a > lim;
  const T attacked = lim * T(0.999f) / math::max(a, T(1e-30f));
  return math::select(over, y * attacked, y);
}

template <class T> inline void reset_aa_mask(DriveState<T>& st, pmo::dsp::LaneMask<T> m) {
  if (!mask_any(m)) return;
  st.reset_mask(m);
}

template <class T> inline T limit_apply(T& gain, T coef, T y, T lim) {
  const T a = math::abs(y);
  const pmo::dsp::LaneMask<T> over = a * gain > lim;
  const T attacked = lim * T(0.999f) / math::max(a, T(1e-30f));
  const T released = gain + (T(1.0f) - gain) * coef;
  gain = math::select(over, attacked, released);
  return y * gain;
}

template <class T> inline T limit_step(DriveState<T>& st, T y, T lim) {
  return limit_apply(st.lim_gain, st.release_coef, y, lim);
}

template <class T> inline T limit2_step(DriveState<T>& st, T y, T lim) {
  return limit_apply(st.lim2_gain, st.release2_coef, y, lim);
}

template <class T> inline T round_half_away(T v) {
  return math::select(v < T(0.0f), -math::floor(T(0.0f) - v + T(0.5f)), math::floor(v + T(0.5f)));
}

struct DriveInfo {
  enum In { kIn };
  enum Param { kModel, kDrive, kBias, kCrush, kLevel };
  enum Out { kOut };
  static constexpr PortInfo inlets[] = {{"in", "In"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}};
  static constexpr const char* model_options[] = {"Soft", "Hard", "Asymmetric", "West-coast Fold",
                                                  "Sine Fold", "Rectifier", "Bit Crush", "Rate Crush"};
  static constexpr ParamInfo params[] = {
      {"model", "Model", 0.0f, 7.0f, 0.0f, Unit::Choice, model_options},
      {"drive", "Drive", -30.0f, 30.0f, 0.0f, Unit::Decibels},
      {"bias", "Bias", -1.0f, 1.0f, 0.0f, Unit::Plain},
      {"crush", "Crush", 1.0f, 24.0f, 8.0f, Unit::Plain, {}, Taper::Fine},
      {"level", "Level", 0.0f, 2.0f, 1.0f, Unit::Plain}};
};

template <class Io>
inline void process_drive(const Io& io, DriveState<std::remove_pointer_t<decltype(io.out(0))>>& st) {
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  using Cond = pmo::dsp::LaneMask<T>;
  const T* in = io.in(DriveInfo::kIn);
  const T* model_p = io.param(DriveInfo::kModel);
  const T* drive_p = io.param(DriveInfo::kDrive);
  const T* bias_p = io.param(DriveInfo::kBias);
  const T* crush_p = io.param(DriveInfo::kCrush);
  const T* level_p = io.param(DriveInfo::kLevel);
  T* out = io.out(DriveInfo::kOut);

  const T model_now = io.value(DriveInfo::kModel);
  const Cond changed = model_now != st.last_model;
  if (mask_any(changed)) {
    reset_aa_mask(st, changed);
    st.fresh = mask_or(st.fresh, changed);
  }
  st.last_model = model_now;

  bool uniform = true;
  int model_int = 0;
  if constexpr (std::is_same_v<T, f4>) {
    uniform = model_now[0] == model_now[1] && model_now[0] == model_now[2] && model_now[0] == model_now[3];
    model_int = int(model_now[0] + 0.5f);
  } else {
    model_int = int(model_now + T(0.5f));
  }
  if (model_int < 0) model_int = 0;
  if (model_int > 7) model_int = 7;

  const bool steady_gain = io.steady(DriveInfo::kDrive) && io.steady(DriveInfo::kBias);
  const T gain_block = math::db_to_gain(io.value(DriveInfo::kDrive));
  const T bias_block = io.value(DriveInfo::kBias);
  const bool steady_crush = io.steady(DriveInfo::kCrush);
  const T crush_block = io.value(DriveInfo::kCrush);

  auto driven_at = [&](int i, T& bias_out) {
    if (steady_gain) {
      bias_out = bias_block;
      return (in[i] + bias_block) * gain_block;
    }
    bias_out = bias_p[i];
    return (in[i] + bias_p[i]) * math::db_to_gain(drive_p[i]);
  };

  if (uniform && model_int <= 5) {
    const Cond block_active_base = (model_int == 2 || model_int == 5) ? all_mask<T>() : none_mask<T>();
    const T lim = T(model_int == 3 || model_int == 4 || model_int == 5 ? 2.0f : 1.0f);
    if (io.frames > 0 && mask_any(st.fresh)) {
      const T bias0 = steady_gain ? bias_block : bias_p[0];
      const T gain0 = steady_gain ? gain_block : math::db_to_gain(drive_p[0]);
      const T u0 = bias0 * gain0;
      const T slim = shape_limit<T>(model_int);
      const T uc = clamp_t(u0, -slim, slim);
      const T y0 = shape_f<T>(model_int, uc);
      st.up.prime(u0, st.fresh);
      st.adaa_prev_x[model_int] = math::select(st.fresh, uc, st.adaa_prev_x[model_int]);
      st.adaa_prev_f[model_int] = math::select(st.fresh, shape_ad<T>(model_int, uc), st.adaa_prev_f[model_int]);
      st.down[model_int].prime(y0, st.fresh);
      st.blocker.prime(steady_limited(y0, lim), st.fresh);
      st.fresh = none_mask<T>();
    }
    for (int i = 0; i < io.frames; ++i) {
      T bias{};
      const T driven = driven_at(i, bias);
      T u1{}, u2{};
      st.up.process(driven, u1, u2);
      const T y1 = adaa_step(st, model_int, u1);
      const T y2 = adaa_step(st, model_int, u2);
      const T y = st.down[model_int].process(y1, y2);
      const T limited = limit_step(st, y, lim);
      const T blocked = st.blocker.process(limited);
      const Cond active = mask_or(block_active_base, bias != T(0.0f));
      const T selected = math::select(active, blocked, limited);
      out[i] = limit2_step(st, selected, lim) * level_p[i];
    }
    return;
  }

  if (uniform && model_int == 6) {
    const T steps_block =
        math::exp2(clamp_t(math::floor(crush_block + T(0.5f)), T(1.0f), T(24.0f)) - T(1.0f));
    if (io.frames > 0 && mask_any(st.fresh)) {
      const T bias0 = steady_gain ? bias_block : bias_p[0];
      const T gain0 = steady_gain ? gain_block : math::db_to_gain(drive_p[0]);
      const T u0 = bias0 * gain0;
      const T steps0 = steady_crush
                           ? steps_block
                           : math::exp2(clamp_t(math::floor(crush_p[0] + T(0.5f)), T(1.0f), T(24.0f)) - T(1.0f));
      const T y0 = clamp_t(round_half_away(u0 * steps0) / steps0, T(-1.0f), T(1.0f));
      st.blocker.prime(steady_limited(y0, T(1.0f)), st.fresh);
      st.fresh = none_mask<T>();
    }
    for (int i = 0; i < io.frames; ++i) {
      const T bias = steady_gain ? bias_block : bias_p[i];
      const T gain = steady_gain ? gain_block : math::db_to_gain(drive_p[i]);
      const T v = (in[i] + bias) * gain;
      const T steps = steady_crush
                          ? steps_block
                          : math::exp2(clamp_t(math::floor(crush_p[i] + T(0.5f)), T(1.0f), T(24.0f)) - T(1.0f));
      const T y = clamp_t(round_half_away(v * steps) / steps, T(-1.0f), T(1.0f));
      const T limited = limit_step(st, y, T(1.0f));
      const T blocked = st.blocker.process(limited);
      const T selected2 = math::select(bias != T(0.0f), blocked, limited);
      out[i] = limit2_step(st, selected2, T(1.0f)) * level_p[i];
    }
    return;
  }

  if (uniform && model_int == 7) {
    if (io.frames > 0 && mask_any(st.fresh)) {
      const T bias0 = steady_gain ? bias_block : bias_p[0];
      const T gain0 = steady_gain ? gain_block : math::db_to_gain(drive_p[0]);
      const T u0 = bias0 * gain0;
      st.held = math::select(st.fresh, u0, st.held);
      st.blocker.prime(steady_limited(u0, T(1.0f)), st.fresh);
      st.fresh = none_mask<T>();
    }
    for (int i = 0; i < io.frames; ++i) {
      const T bias = steady_gain ? bias_block : bias_p[i];
      const T gain = steady_gain ? gain_block : math::db_to_gain(drive_p[i]);
      const T crush = steady_crush ? crush_block : crush_p[i];
      const T period = math::floor(crush + T(0.5f));
      st.counter = st.counter + T(1.0f);
      const Cond hit = st.counter >= period;
      st.held = math::select(hit, (in[i] + bias) * gain, st.held);
      st.counter = math::select(hit, st.counter - period, st.counter);
      const T y = st.held;
      const T limited = limit_step(st, y, T(1.0f));
      const T blocked = st.blocker.process(limited);
      const T selected3 = math::select(bias != T(0.0f), blocked, limited);
      out[i] = limit2_step(st, selected3, T(1.0f)) * level_p[i];
    }
    return;
  }

  if (io.frames > 0 && mask_any(st.fresh)) {
    const T m0 = model_p[0];
    const T bias0 = steady_gain ? bias_block : bias_p[0];
    const T gain0 = steady_gain ? gain_block : math::db_to_gain(drive_p[0]);
    const T u0 = bias0 * gain0;
    st.up.prime(u0, st.fresh);
    T y0 = T(0.0f);
    for (int slot = 0; slot < 6; ++slot) {
      const Cond m = mask_and(st.fresh, m0 == T(float(slot)));
      if (!mask_any(m)) continue;
      const T slim = shape_limit<T>(slot);
      const T uc = clamp_t(u0, -slim, slim);
      st.adaa_prev_x[slot] = math::select(m, uc, st.adaa_prev_x[slot]);
      st.adaa_prev_f[slot] = math::select(m, shape_ad<T>(slot, uc), st.adaa_prev_f[slot]);
      const T ys = shape_f<T>(slot, uc);
      st.down[slot].prime(ys, m);
      y0 = math::select(m, ys, y0);
    }
    const Cond m6 = mask_and(st.fresh, m0 == T(6.0f));
    if (mask_any(m6)) {
      const T crush0 = steady_crush ? crush_block : crush_p[0];
      const T steps0 = math::exp2(clamp_t(math::floor(crush0 + T(0.5f)), T(1.0f), T(24.0f)) - T(1.0f));
      const T y6 = clamp_t(round_half_away(u0 * steps0) / steps0, T(-1.0f), T(1.0f));
      y0 = math::select(m6, y6, y0);
    }
    const Cond m7 = mask_and(st.fresh, m0 == T(7.0f));
    if (mask_any(m7)) {
      st.held = math::select(m7, u0, st.held);
      y0 = math::select(m7, u0, y0);
    }
    const Cond two0 = mask_or(mask_or(m0 == T(3.0f), m0 == T(4.0f)), m0 == T(5.0f));
    const T lim0 = math::select(two0, T(2.0f), T(1.0f));
    st.blocker.prime(steady_limited(y0, lim0), st.fresh);
    st.fresh = none_mask<T>();
  }

  for (int i = 0; i < io.frames; ++i) {
    const T model_i = model_p[i];
    T bias{};
    const T driven = driven_at(i, bias);
    T u1{}, u2{};
    st.up.process(driven, u1, u2);
    T shaped = T(0.0f);
    for (int slot = 0; slot < 6; ++slot) {
      const Cond m = model_i == T(float(slot));
      if (!mask_any(m)) continue;
      const T y1 = adaa_step(st, slot, u1);
      const T y2 = adaa_step(st, slot, u2);
      const T ys = st.down[slot].process(y1, y2);
      shaped = math::select(m, ys, shaped);
    }
    const T crush = steady_crush ? crush_block : crush_p[i];
    const T steps = math::exp2(clamp_t(math::floor(crush + T(0.5f)), T(1.0f), T(24.0f)) - T(1.0f));
    const T v = driven;
    const T ybit = clamp_t(round_half_away(v * steps) / steps, T(-1.0f), T(1.0f));
    shaped = math::select(model_i == T(6.0f), ybit, shaped);
    const T period = math::floor(crush + T(0.5f));
    st.counter = st.counter + T(1.0f);
    const Cond hit = st.counter >= period;
    st.held = math::select(hit, v, st.held);
    st.counter = math::select(hit, st.counter - period, st.counter);
    shaped = math::select(model_i == T(7.0f), st.held, shaped);
    const Cond two = mask_or(mask_or(model_i == T(3.0f), model_i == T(4.0f)), model_i == T(5.0f));
    const T lim = math::select(two, T(2.0f), T(1.0f));
    const T limited = limit_step(st, shaped, lim);
    const T blocked = st.blocker.process(limited);
    const Cond asym = mask_or(model_i == T(2.0f), model_i == T(5.0f));
    const Cond active = mask_or(asym, bias != T(0.0f));
    const T selected4 = math::select(active, blocked, limited);
    out[i] = limit2_step(st, selected4, lim) * level_p[i];
  }
}

inline float release2_coef_for(float sr) {
  return 1.0f - math::exp2(-1.4426950408889634f / (2.0f * sr));
}

inline float release_coef_for(float sr) {
  return 1.0f - math::exp2(-1.4426950408889634f / (0.1f * sr));
}

template <class T> inline float blocker_pole(float sr) {
  return math::exp2(math::log2(0.995f) * (48000.0f / sr));
}

struct DriveScalar : DriveInfo {
  static constexpr ModuleInfo info = {"drive", "Drive", inlets, outlets, params, "Effects", "Saturation shapes, folding, bit and rate crush."};
  void prepare(const pmo::Setup& setup) {
    st_.blocker.set_pole(blocker_pole<float>(setup.sample_rate));
    st_.reset_all();
    st_.blocker.set_pole(blocker_pole<float>(setup.sample_rate));
    st_.release_coef = release_coef_for(setup.sample_rate);
    st_.release2_coef = release2_coef_for(setup.sample_rate);
  }
  void reset() { st_.reset_all(); }
  void process(const pmo::LaneIo& io) { process_drive(io, st_); }

 private:
  DriveState<float> st_;
};

struct Drive : DriveInfo {
  static constexpr ModuleInfo info = {"drive", "Drive", inlets, outlets, params, "Effects", "Saturation shapes, folding, bit and rate crush."};
  void prepare(const pmo::Setup& setup) {
    st_.blocker.set_pole(f4(blocker_pole<float>(setup.sample_rate)));
    st_.reset_all();
    st_.blocker.set_pole(f4(blocker_pole<float>(setup.sample_rate)));
    st_.release_coef = f4(release_coef_for(setup.sample_rate));
    st_.release2_coef = f4(release2_coef_for(setup.sample_rate));
  }
  void reset(m4 lanes) { st_.reset_mask(lanes); }
  void process(const pmo::GroupIo& io) { process_drive(io, st_); }

 private:
  DriveState<f4> st_;
};

}
