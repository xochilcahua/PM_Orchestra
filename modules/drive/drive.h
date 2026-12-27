// SPDX-License-Identifier: GPL-3.0-or-later
// Ported from sst-waveshapers include/sst/waveshapers/ADAA.h, Wavefolders.h, Rectifiers.h, Saturators.h and DCBlocker.h at dd12f31a5a9016c9895e52d1a00eee0e1eebe6ce and from vital src/synthesis/effects/distortion.h and .cpp at 636ca0ef517a4db087a6a08a6a8a5e704e21f836; the original headers follow.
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
inline constexpr float kBiasBlockerHz = 3.0f;
inline constexpr float kBiasBlockSeconds = 0.02f;
inline constexpr float kSagMargin = 0.1f;
inline constexpr float kSagFade = 10.0f;
inline constexpr float kBiasSquash = 3.0f;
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
  pmo::dsp::HalfbandUp<T> rest_up;
  pmo::dsp::HalfbandDown<T> rest_down[6];
  pmo::dsp::DcBlocker<T> blocker;
  T adaa_prev_x[6] = {};
  T adaa_prev_f[6] = {};
  T rest_adaa_prev_x[6] = {};
  T rest_adaa_prev_f[6] = {};
  T rest_bias{};
  T latest_bias{};
  T still_frames{};
  T held{};
  T counter{};
  T last_model{};
  T lim_gain = T(1.0f);
  T lim2_gain = T(1.0f);
  T release_coef{};
  T release2_coef{};
  T shape_pole{};
  T bias_pole{};
  T blocking{};
  float block_step = 1.0f;
  Cond fresh = all_mask<T>();
  Cond rest_moved = none_mask<T>();
  Cond asymmetric = none_mask<T>();
  Cond crusher = none_mask<T>();

  static constexpr float kFramesUntilSettled = 2048.0f;

  void follow_bias(T bias) {
    still_frames = math::select(bias == latest_bias, still_frames + T(1.0f), T(0.0f));
    latest_bias = bias;
  }

  void end_settled_rest() {
    const Cond settled = mask_and(rest_moved, still_frames >= T(kFramesUntilSettled));
    if (!mask_any(settled)) return;
    rest_moved = mask_and(rest_moved, mask_not(settled));
    rest_bias = math::select(settled, latest_bias, rest_bias);
    still_frames = math::select(settled, T(0.0f), still_frames);
  }

  void reset_all() {
    up.reset();
    rest_up.reset();
    for (int s = 0; s < 6; ++s) {
      down[s].reset();
      rest_down[s].reset();
      adaa_prev_x[s] = T();
      adaa_prev_f[s] = T();
      rest_adaa_prev_x[s] = T();
      rest_adaa_prev_f[s] = T();
    }
    blocker.reset();
    rest_bias = T();
    held = T();
    counter = T();
    lim_gain = T(1.0f);
    lim2_gain = T(1.0f);
    blocking = T();
    fresh = all_mask<T>();
    rest_moved = none_mask<T>();
    latest_bias = T();
    still_frames = T();
  }
  void reset_mask(Cond lanes) {
    if constexpr (std::is_same_v<T, f4>) {
      up.reset(lanes);
      rest_up.reset(lanes);
      for (int s = 0; s < 6; ++s) {
        down[s].reset(lanes);
        rest_down[s].reset(lanes);
        adaa_prev_x[s] = math::select(lanes, T(), adaa_prev_x[s]);
        adaa_prev_f[s] = math::select(lanes, T(), adaa_prev_f[s]);
        rest_adaa_prev_x[s] = math::select(lanes, T(), rest_adaa_prev_x[s]);
        rest_adaa_prev_f[s] = math::select(lanes, T(), rest_adaa_prev_f[s]);
      }
      blocker.reset(lanes);
      rest_bias = math::select(lanes, T(), rest_bias);
      held = math::select(lanes, T(), held);
      counter = math::select(lanes, T(), counter);
      lim_gain = math::select(lanes, T(1.0f), lim_gain);
      lim2_gain = math::select(lanes, T(1.0f), lim2_gain);
      blocking = math::select(lanes, T(), blocking);
      fresh = mask_or(fresh, lanes);
      rest_moved = mask_and(rest_moved, mask_not(lanes));
      latest_bias = math::select(lanes, T(), latest_bias);
      still_frames = math::select(lanes, T(), still_frames);
    } else if (mask_any(lanes)) {
      reset_all();
    }
  }
};

template <class T> inline T adaa_step(T* prev_x, T* prev_f, int slot, T u_raw) {
  using Cond = pmo::dsp::LaneMask<T>;
  const T lim = shape_limit<T>(slot);
  const T u = clamp_t(u_raw, -lim, lim);
  const T ad = shape_ad<T>(slot, u);
  const T dx = u - prev_x[slot];
  const Cond small = math::abs(dx) < T(0.01f);
  const T safe_dx = math::select(small, T(1.0f), dx);
  const T quot = (ad - prev_f[slot]) / safe_dx;
  prev_x[slot] = u;
  prev_f[slot] = ad;
  T result = quot;
  if (mask_any(small)) {
    const T mid = (u + (prev_x[slot] - dx)) * T(0.5f);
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

template <class T> inline T crush_steps(T crush) {
  return math::exp2(clamp_t(math::floor(crush + T(0.5f)), T(1.0f), T(24.0f)) - T(1.0f));
}

template <class T> inline T crush_bits(T v, T steps) {
  return clamp_t(round_half_away(v * steps) / steps, T(-1.0f), T(1.0f));
}

template <class T> inline T bias_squash(T y, T bias) {
  const T pushed = math::select(bias > T(0.0f), y, -y);
  const T room = T(1.0f) - math::abs(bias);
  const T squashed = y * room / (room + math::abs(bias * y) * T(kBiasSquash) + T(1e-20f));
  return math::select(mask_and(bias != T(0.0f), pushed > T(0.0f)), squashed, y);
}

template <class T> inline T settle(DriveState<T>& st, T shaped, T bias, T rest, T lim) {
  using Cond = pmo::dsp::LaneMask<T>;
  const Cond biased = bias != T(0.0f);
  const Cond remove_rest = mask_or(biased, st.rest_moved);
  T limited = limit_step(st, shaped, lim);
  limited = math::select(remove_rest, limited - rest * st.lim_gain, limited);
  if (mask_any(st.crusher)) limited = math::select(st.crusher, bias_squash(limited, bias), limited);
  const T blocked = st.blocker.process(limited);
  const T step = T(st.block_step);
  st.blocking = clamp_t(st.blocking + math::select(biased, step, -step), T(0.0f), T(1.0f));
  const T centred = math::select(st.blocking > T(0.0f), limited + (blocked - limited) * st.blocking, limited);
  const T sag = T(kSagMargin) * math::max(T(1.0f) - T(kSagFade) * math::abs(bias), T(0.0f));
  const T held = math::select(mask_and(biased, mask_not(st.asymmetric)), lim + lim * sag, lim);
  return clamp_t(limit2_step(st, math::select(st.asymmetric, blocked, centred), held), -lim, lim);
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
      {"crush", "Crush", 1.0f, 24.0f, 8.0f, Unit::Plain, {}, Curve::logarithmic()},
      {"level", "Level", 0.0f, 2.0f, 1.0f, Unit::Plain, {}, Curve::middle(0.5f)}};
};

template <class Io>
inline void process_drive(const Io& io, DriveState<std::remove_pointer_t<decltype(io.out(0))>>& st) {
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  using Cond = pmo::dsp::LaneMask<T>;
  const T* in = io.in(DriveInfo::kIn);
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

  st.asymmetric = mask_or(model_now == T(2.0f), model_now == T(5.0f));
  const Cond rate = model_now == T(7.0f);
  st.crusher = mask_or(model_now == T(6.0f), rate);
  st.blocker.set_pole(math::select(st.asymmetric, st.shape_pole, st.bias_pole));

  const bool steady_gain = io.steady(DriveInfo::kDrive) && io.steady(DriveInfo::kBias);
  const T gain_block = math::db_to_gain(io.value(DriveInfo::kDrive));
  const T bias_block = io.value(DriveInfo::kBias);
  const bool steady_crush = io.steady(DriveInfo::kCrush);
  const T crush_block = io.value(DriveInfo::kCrush);

  auto bias_at = [&](int i) { return steady_gain ? bias_block : bias_p[i]; };
  auto crush_at = [&](int i) { return steady_crush ? crush_block : crush_p[i]; };
  auto driven_at = [&](int i) { return in[i] * (steady_gain ? gain_block : math::db_to_gain(drive_p[i])); };

  if (uniform && model_int <= 5) {
    const T lim = T(model_int == 3 || model_int == 4 || model_int == 5 ? 2.0f : 1.0f);
    if (io.frames > 0 && mask_any(st.fresh)) {
      const T bias = bias_at(0);
      const T rest = shape_f<T>(model_int, bias);
      const T ad = shape_ad<T>(model_int, bias);
      st.up.prime(bias, st.fresh);
      st.adaa_prev_x[model_int] = math::select(st.fresh, bias, st.adaa_prev_x[model_int]);
      st.adaa_prev_f[model_int] = math::select(st.fresh, ad, st.adaa_prev_f[model_int]);
      st.down[model_int].prime(rest, st.fresh);
      st.rest_up.prime(bias, st.fresh);
      st.rest_adaa_prev_x[model_int] = math::select(st.fresh, bias, st.rest_adaa_prev_x[model_int]);
      st.rest_adaa_prev_f[model_int] = math::select(st.fresh, ad, st.rest_adaa_prev_f[model_int]);
      st.rest_down[model_int].prime(rest, st.fresh);
      st.rest_bias = math::select(st.fresh, bias, st.rest_bias);
      st.rest_moved = mask_and(st.rest_moved, mask_not(st.fresh));
      st.fresh = none_mask<T>();
    }
    if (steady_gain) st.rest_moved = mask_or(st.rest_moved, bias_block != st.rest_bias);
    const T rest_block = shape_f<T>(model_int, bias_block);
    T rest = rest_block;
    for (int i = 0; i < io.frames; ++i) {
      const T bias = bias_at(i);
      if (!steady_gain) st.rest_moved = mask_or(st.rest_moved, bias != st.rest_bias);
      if (mask_any(st.rest_moved)) {
        st.follow_bias(bias);
        T ru1{}, ru2{};
        st.rest_up.process(bias, ru1, ru2);
        const T ry1 = adaa_step(st.rest_adaa_prev_x, st.rest_adaa_prev_f, model_int, ru1);
        const T ry2 = adaa_step(st.rest_adaa_prev_x, st.rest_adaa_prev_f, model_int, ru2);
        const T filtered = st.rest_down[model_int].process(ry1, ry2);
        rest = math::select(st.rest_moved, filtered, steady_gain ? rest_block : shape_f<T>(model_int, bias));
      } else if (!steady_gain) {
        rest = shape_f<T>(model_int, bias);
      }
      T u1{}, u2{};
      st.up.process(driven_at(i) + bias, u1, u2);
      const T y1 = adaa_step(st.adaa_prev_x, st.adaa_prev_f, model_int, u1);
      const T y2 = adaa_step(st.adaa_prev_x, st.adaa_prev_f, model_int, u2);
      const T y = st.down[model_int].process(y1, y2);
      out[i] = settle(st, y, bias, rest, lim) * level_p[i];
    }
    st.end_settled_rest();
    return;
  }

  if (uniform && model_int == 6) {
    st.fresh = none_mask<T>();
    const T steps_block = crush_steps(crush_block);
    for (int i = 0; i < io.frames; ++i) {
      const T bias = bias_at(i);
      const T y = crush_bits(driven_at(i), steady_crush ? steps_block : crush_steps(crush_p[i]));
      out[i] = settle(st, y, bias, T(0.0f), T(1.0f)) * level_p[i];
    }
    return;
  }

  if (uniform && model_int == 7) {
    st.fresh = none_mask<T>();
    for (int i = 0; i < io.frames; ++i) {
      const T bias = bias_at(i);
      const T period = math::floor(crush_at(i) + T(0.5f));
      st.counter = st.counter + T(1.0f);
      const Cond hit = st.counter >= period;
      st.held = math::select(hit, driven_at(i), st.held);
      st.counter = math::select(hit, st.counter - period, st.counter);
      out[i] = settle(st, st.held, bias, T(0.0f), T(1.0f)) * level_p[i];
    }
    return;
  }

  if (io.frames > 0 && mask_any(st.fresh)) {
    const T bias = bias_at(0);
    st.up.prime(bias, st.fresh);
    st.rest_up.prime(bias, st.fresh);
    for (int slot = 0; slot < 6; ++slot) {
      const Cond m = mask_and(st.fresh, model_now == T(float(slot)));
      if (!mask_any(m)) continue;
      const T ad = shape_ad<T>(slot, bias);
      const T r = shape_f<T>(slot, bias);
      st.adaa_prev_x[slot] = math::select(m, bias, st.adaa_prev_x[slot]);
      st.adaa_prev_f[slot] = math::select(m, ad, st.adaa_prev_f[slot]);
      st.down[slot].prime(r, m);
      st.rest_adaa_prev_x[slot] = math::select(m, bias, st.rest_adaa_prev_x[slot]);
      st.rest_adaa_prev_f[slot] = math::select(m, ad, st.rest_adaa_prev_f[slot]);
      st.rest_down[slot].prime(r, m);
    }
    st.rest_bias = math::select(st.fresh, bias, st.rest_bias);
    st.rest_moved = mask_and(st.rest_moved, mask_not(st.fresh));
    st.fresh = none_mask<T>();
  }

  if (steady_gain) st.rest_moved = mask_or(st.rest_moved, bias_block != st.rest_bias);
  const Cond two = mask_or(mask_or(model_now == T(3.0f), model_now == T(4.0f)), model_now == T(5.0f));
  const T lim = math::select(two, T(2.0f), T(1.0f));
  const Cond bits = model_now == T(6.0f);
  for (int i = 0; i < io.frames; ++i) {
    const T bias = bias_at(i);
    const T crush = crush_at(i);
    const T driven = driven_at(i);
    if (!steady_gain) st.rest_moved = mask_or(st.rest_moved, bias != st.rest_bias);
    const bool filter_rest = mask_any(st.rest_moved);
    T u1{}, u2{};
    st.up.process(driven + bias, u1, u2);
    T ru1{}, ru2{};
    if (filter_rest) {
      st.follow_bias(bias);
      st.rest_up.process(bias, ru1, ru2);
    }
    T shaped = T(0.0f);
    T rest = T(0.0f);
    for (int slot = 0; slot < 6; ++slot) {
      const Cond m = model_now == T(float(slot));
      if (!mask_any(m)) continue;
      const T y1 = adaa_step(st.adaa_prev_x, st.adaa_prev_f, slot, u1);
      const T y2 = adaa_step(st.adaa_prev_x, st.adaa_prev_f, slot, u2);
      const T ys = st.down[slot].process(y1, y2);
      shaped = math::select(m, ys, shaped);
      if (filter_rest) {
        const T ry1 = adaa_step(st.rest_adaa_prev_x, st.rest_adaa_prev_f, slot, ru1);
        const T ry2 = adaa_step(st.rest_adaa_prev_x, st.rest_adaa_prev_f, slot, ru2);
        const T rs = st.rest_down[slot].process(ry1, ry2);
        rest = math::select(m, math::select(st.rest_moved, rs, shape_f<T>(slot, bias)), rest);
      } else {
        rest = math::select(m, shape_f<T>(slot, bias), rest);
      }
    }
    shaped = math::select(bits, crush_bits(driven, crush_steps(crush)), shaped);
    const T period = math::floor(crush + T(0.5f));
    st.counter = st.counter + T(1.0f);
    const Cond hit = st.counter >= period;
    st.held = math::select(hit, driven, st.held);
    st.counter = math::select(hit, st.counter - period, st.counter);
    shaped = math::select(rate, st.held, shaped);
    out[i] = settle(st, shaped, bias, rest, lim) * level_p[i];
  }
  st.end_settled_rest();
}

inline float release2_coef_for(float sr) {
  return 1.0f - math::exp2(-1.4426950408889634f / (2.0f * sr));
}

inline float release_coef_for(float sr) {
  return 1.0f - math::exp2(-1.4426950408889634f / (0.1f * sr));
}

inline float shape_pole_for(float sr) {
  return math::exp2(math::log2(0.995f) * (48000.0f / sr));
}

inline float bias_pole_for(float sr) {
  return math::exp2(-1.4426950408889634f * 2.0f * kPi * kBiasBlockerHz / sr);
}

struct DriveScalar : DriveInfo {
  static constexpr ModuleInfo info = {"drive", "Drive", inlets, outlets, params, "Effects", "Saturation shapes, folding, bit and rate crush."};
  void prepare(const pmo::Setup& setup) {
    st_.reset_all();
    st_.shape_pole = shape_pole_for(setup.sample_rate);
    st_.bias_pole = bias_pole_for(setup.sample_rate);
    st_.block_step = 1.0f / (kBiasBlockSeconds * setup.sample_rate);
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
    st_.reset_all();
    st_.shape_pole = shape_pole_for(setup.sample_rate);
    st_.bias_pole = bias_pole_for(setup.sample_rate);
    st_.block_step = 1.0f / (kBiasBlockSeconds * setup.sample_rate);
    st_.release_coef = f4(release_coef_for(setup.sample_rate));
    st_.release2_coef = f4(release2_coef_for(setup.sample_rate));
  }
  void reset(m4 lanes) { st_.reset_mask(lanes); }
  void process(const pmo::GroupIo& io) { process_drive(io, st_); }

 private:
  DriveState<f4> st_;
};

}
