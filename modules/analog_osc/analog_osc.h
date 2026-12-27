// SPDX-License-Identifier: GPL-3.0-or-later
// Ported from eurorack plaits/dsp/oscillator/variable_shape_oscillator.h and plaits/dsp/oscillator/oscillator.h at f4cfa7697095a28d292bff758beb51deb49b5a86 and stmlib dsp/polyblep.h at e3bd7c9cc00e4364166f9905c0509b6ffd0535ec (MIT), with per-sample buffers instead of ParameterInterpolator and an external Phase cable instead of an internal master; the original headers follow.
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
 * Copyright 2017 Emilie Gillet.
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
#include <pmo/dsp/blep.h>
#include <pmo/dsp/lane_mask.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <type_traits>

namespace pmo::analog_osc {

inline constexpr float kMaxFrequency = 0.25f;
inline constexpr float kInvTwoPi = 0.15915494309189535f;

using pmo::dsp::LaneMask;
using pmo::dsp::all_mask;
using pmo::dsp::mask_and;
using pmo::dsp::mask_any;
using pmo::dsp::mask_not;
using pmo::dsp::mask_or;
using pmo::dsp::none_mask;

inline float pick(bool m, float a, float b) { return m ? a : b; }
inline f4 pick(m4 m, f4 a, f4 b) { return pmo::select(m, a, b); }
inline bool gate_rise(GateReader& g, float x) { return g.step(x) == Edge::Rise; }
inline m4 gate_rise(GateReader4& g, f4 x) { return g.step(x).rise; }

template <class T>
inline T wrap01(T x) {
  return x - math::floor(x);
}

template <class T>
inline T ceil_t(T x) {
  return -math::floor(-x);
}

template <class T>
inline T blep_sample(T x, bool pre) {
  const T v = dsp::cubic_blep(x);
  return pre ? pick(x == T(0.0f), T(0.5f), v) : v;
}

template <class T>
inline void add_step_kernel(T u, int base, int j_lo, int j_hi, T delta, T* acc) {
  for (int j = j_lo; j <= j_hi; ++j) {
    const T x = T(float(j - base)) + u;
    acc[j] += delta * blep_sample(x, j == base - 1);
  }
}

template <class T>
inline T clamp_pw(T pw_raw, T f) {
  const T low = T(2.0f) * math::abs(f);
  T pw = math::min(math::max(pw_raw, low), T(1.0f) - low);
  pw = math::min(math::max(pw, T(0.0001f)), T(0.9999f));
  return pw;
}

template <class T>
inline T naive_value(T p, T pw, T beta, T gamma) {
  const T alpha = T(1.0f) - beta - gamma;
  T v = alpha * p;
  if (mask_any(beta != T(0.0f))) {
    const T su = T(1.0f) / pw;
    const T sd = T(1.0f) / (T(1.0f) - pw);
    const T tri = pick(p < pw, p * su, T(1.0f) - (p - pw) * sd);
    v += beta * tri;
  }
  if (mask_any(gamma != T(0.0f))) {
    const T sq = pick(p < pw, T(1.0f), T(0.0f));
    v += gamma * sq;
  }
  return v;
}

template <class T>
inline void add_segment(T a, T b, T seg_f, T seg_pw, T seg_beta, T seg_gamma, int mode, T u_sync,
                        T dpw_rate, int base, int j_lo, int j_hi, T* acc) {
  using Mask = LaneMask<T>;
  const Mask fwd = seg_f > T(0.0f);
  const Mask bwd = seg_f < T(0.0f);
  if (!mask_any(mask_or(fwd, bwd))) return;
  const bool need_slope = mask_any(seg_beta != T(0.0f));
  T su = T(0.0f);
  T sd = T(0.0f);
  if (need_slope) {
    su = T(1.0f) / seg_pw;
    sd = T(1.0f) / (T(1.0f) - seg_pw);
  }
  const T sep = math::min(seg_pw, T(1.0f) - seg_pw);
  const T slope_fade =
      math::min(T(1.0f), sep / math::max(T(2.0f) * math::abs(seg_f), sep));
  const T sign_f = pick(bwd, T(-1.0f), T(1.0f));
  for (int kind = 0; kind < 2; ++kind) {
    T delta_time;
    T slope_p;
    Mask cross;
    T u;
    if (kind == 0) {
      const T bnd = pick(fwd, math::floor(a) + T(1.0f), ceil_t(a) - T(1.0f));
      delta_time = sign_f * (T(2.0f) * seg_gamma + seg_beta - T(1.0f));
      slope_p = sign_f * seg_beta * (su + sd);
      cross = mask_or(mask_and(fwd, b >= bnd), mask_and(bwd, b < bnd));
      if (!mask_any(cross)) continue;
      const T elapsed = (bnd - a) / seg_f;
      if (mode == 0)
        u = (b - bnd) / seg_f;
      else if (mode == 1)
        u = T(1.0f) - elapsed;
      else
        u = u_sync - elapsed;
    } else {
      const T denom = seg_f - dpw_rate;
      const Mask rel_fwd = denom > T(0.0f);
      const Mask rel_bwd = denom < T(0.0f);
      const T k = pick(rel_fwd, math::floor(a - seg_pw) + T(1.0f), ceil_t(a - seg_pw) - T(1.0f));
      const T bnd = seg_pw + k;
      const T sign_rel = pick(rel_bwd, T(-1.0f), T(1.0f));
      delta_time = -sign_rel * seg_gamma;
      slope_p = -sign_rel * seg_beta * (su + sd);
      const T denom_safe = pick(denom == T(0.0f), T(1.0f), denom);
      const T t_cross = (bnd - a) / denom_safe;
      const T t_max = mode == 0 ? T(1.0f) : (mode == 1 ? T(1.0f) - u_sync : u_sync);
      u = mode == 0 ? T(1.0f) - t_cross : (mode == 1 ? T(1.0f) - t_cross : u_sync - t_cross);
      cross = mask_and(mask_or(rel_fwd, rel_bwd),
                       mask_and(t_cross >= T(0.0f),
                                mask_and(t_cross <= t_max,
                                         mask_not(mask_and(rel_bwd, u <= T(1e-6f))))));
      if (!mask_any(cross)) continue;
    }
    u = math::min(math::max(u, T(0.0f)), T(1.0f));
    for (int j = j_lo; j <= j_hi; ++j) {
      const T x = T(float(j - base)) + u;
      T corr = delta_time * blep_sample(x, j == base - 1);
      if (need_slope) corr += ((seg_f * slope_p) * dsp::cubic_blamp(x)) * slope_fade;
      acc[j] += pick(cross, corr, T(0.0f));
    }
  }
}

template <class T>
inline void detune_factors(T count, T detune, T out[7]) {
  const T denom = math::max(count - T(1.0f), T(1.0f));
  const T step = pick(count > T(1.0f), (T(2.0f) * detune / denom) * T(1.0f / 1200.0f), T(0.0f));
  const T half = (count - T(1.0f)) * T(0.5f);
  for (int c = 0; c < 7; ++c) out[c] = math::exp2((T(float(c)) - half) * step);
}

template <class T>
struct OscState {
  using Mask = LaneMask<T>;
  using Gate = std::conditional_t<std::is_same_v<T, f4>, GateReader4, GateReader>;
  T phase[7]{};
  T comp[7]{};
  T carry[7]{};
  T prev_phase[7]{};
  T prev_f[7]{};
  T prev_pw[7]{};
  T prev_beta{};
  T prev_gamma{};
  T prev_pm_off{};
  T prev_sync{};
  T inc_est{};
  Mask fresh = all_mask<T>();
  Mask prev_valid{};
  Mask has_prev_sync{};
  Mask phase_mode{};
  Mask pred_applied{};
  Gate reset_gate;
  Gate sync_gate;
  float inv_sr = 0.0f;

  void prepare_state(float sr) {
    const float rate = sr > 0.0f ? sr : 48000.0f;
    inv_sr = 1.0f / rate;
    reset_lanes(all_mask<T>());
  }

  void reset_lanes(Mask lanes) {
    for (int c = 0; c < 7; ++c) {
      phase[c] = pick(lanes, T(0.0f), phase[c]);
      comp[c] = pick(lanes, T(0.0f), comp[c]);
      carry[c] = pick(lanes, T(0.0f), carry[c]);
      prev_f[c] = pick(lanes, T(0.0f), prev_f[c]);
    }
    prev_gamma = pick(lanes, T(0.0f), prev_gamma);
    prev_pm_off = pick(lanes, T(0.0f), prev_pm_off);
    prev_sync = pick(lanes, T(0.0f), prev_sync);
    inc_est = pick(lanes, T(0.0f), inc_est);
    fresh = mask_or(fresh, lanes);
    prev_valid = mask_and(prev_valid, mask_not(lanes));
    has_prev_sync = mask_and(has_prev_sync, mask_not(lanes));
    phase_mode = mask_and(phase_mode, mask_not(lanes));
    pred_applied = mask_and(pred_applied, mask_not(lanes));
    if constexpr (std::is_same_v<T, f4>) {
      reset_gate.reset(lanes);
      sync_gate.reset(lanes);
    } else if (lanes) {
      reset_gate.reset();
      sync_gate.reset();
    }
  }
};

struct AnalogOscInfo {
  enum In { kPitch, kFm, kPm, kSync, kReset };
  enum Param { kCoarse, kFine, kShape, kPulseWidth, kFmAmount, kUnison, kDetune };
  enum Out { kOut, kPhase };
  static constexpr PortInfo inlets[] = {{"pitch", "Pitch"},
                                        {"fm", "FM"},
                                        {"pm", "PM"},
                                        {"sync", "Sync"},
                                        {"reset", "Reset"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}, {"phase", "Phase"}};
  static constexpr const char* unison_options[] = {"1", "2", "3", "4", "5", "6", "7"};
  static constexpr ParamInfo params[] = {
      {"coarse", "Coarse", -48.0f, 127.0f, 0.0f, Unit::Semitones, {}, Curve::core(-48.0f, 43.2f)},
      {"fine", "Fine", -100.0f, 100.0f, 0.0f, Unit::Plain, {}, Curve::two_sided(20.0f)},
      {"shape", "Shape", 0.0f, 1.0f, 0.0f, Unit::Plain},
      {"pulse_width", "Pulse Width", 0.0f, 1.0f, 0.5f, Unit::Plain},
      {"fm_amount", "FM Amount", 0.0f, 4.0f, 1.0f, Unit::Plain},
      {"unison", "Unison", 0.0f, 6.0f, 0.0f, Unit::Choice, unison_options},
      {"detune", "Detune", 0.0f, 100.0f, 10.0f, Unit::Plain, {}, Curve::middle(15.0f)}};
};

template <class Io>
inline void process_osc(const Io& io, OscState<std::remove_pointer_t<decltype(io.out(0))>>& state) {
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  using Mask = LaneMask<T>;
  const T* pitch_in = io.in(AnalogOscInfo::kPitch);
  const T* fm_in = io.in(AnalogOscInfo::kFm);
  const T* pm_in = io.in(AnalogOscInfo::kPm);
  const T* sync_in = io.in(AnalogOscInfo::kSync);
  const T* reset_in = io.in(AnalogOscInfo::kReset);
  const T* coarse_p = io.param(AnalogOscInfo::kCoarse);
  const T* fine_p = io.param(AnalogOscInfo::kFine);
  const T* shape_p = io.param(AnalogOscInfo::kShape);
  const T* pw_p = io.param(AnalogOscInfo::kPulseWidth);
  const T* fm_amount_p = io.param(AnalogOscInfo::kFmAmount);
  const T* unison_p = io.param(AnalogOscInfo::kUnison);
  const T* detune_p = io.param(AnalogOscInfo::kDetune);
  T* out_ptr = io.out(AnalogOscInfo::kOut);
  T* phase_ptr = io.out(AnalogOscInfo::kPhase);
  const bool pitch_connected = io.connected(AnalogOscInfo::kPitch);
  const bool sync_connected = io.connected(AnalogOscInfo::kSync);
  const T scale_block =
      math::exp2(math::log2(io.value(AnalogOscInfo::kUnison) + T(1.0f)) * T(-0.5f));
  const bool fm_amount_cached = io.steady(AnalogOscInfo::kFmAmount);
  const T fm_amount_block = io.value(AnalogOscInfo::kFmAmount);
  const bool note_cached = !pitch_connected && io.steady(AnalogOscInfo::kCoarse) &&
                           io.steady(AnalogOscInfo::kFine);
  T base_cached = T(0.0f);
  if (note_cached)
    base_cached = math::note_to_freq(io.value(AnalogOscInfo::kCoarse) +
                                     io.value(AnalogOscInfo::kFine) * T(0.01f)) *
                  T(state.inv_sr);
  const bool detune_cached = io.steady(AnalogOscInfo::kDetune);
  T detune_block[7]{};
  if (detune_cached)
    detune_factors(io.value(AnalogOscInfo::kUnison) + T(1.0f), io.value(AnalogOscInfo::kDetune),
                   detune_block);
  for (int i = 0; i < io.frames; ++i) {
    if (i == 0) {
      if (mask_any(state.fresh)) {
        for (int c = 0; c < 7; ++c) {
          const T drawn = io.rng().uniform();
          state.phase[c] = pick(state.fresh, drawn, state.phase[c]);
        }
        state.fresh = none_mask<T>();
      }
    }
    const T sync_now = sync_in[i];
    const Mask reset_rise = gate_rise(state.reset_gate, reset_in[i]);
    const Mask sync_gate_rise = gate_rise(state.sync_gate, sync_now);
    Mask actual_wrap = none_mask<T>();
    T u_actual = T(0.0f);
    if (sync_connected) {
      const T inc_raw = sync_now - state.prev_sync;
      const T inc_obs = pick(inc_raw < T(0.0f), inc_raw + T(1.0f), inc_raw);
      const Mask in_now = mask_and(sync_now >= T(0.0f), sync_now < T(1.0f));
      const Mask in_prev = mask_and(state.prev_sync >= T(0.0f), state.prev_sync < T(1.0f));
      const Mask inc_ok = mask_and(inc_obs > T(0.0f), inc_obs <= T(0.25001f));
      const Mask wrapped = mask_and(state.has_prev_sync,
                                    mask_and(in_now, mask_and(in_prev, mask_and(sync_now < state.prev_sync, inc_ok))));
      actual_wrap = wrapped;
      const T inc_safe = math::max(inc_obs, T(1e-12f));
      u_actual = pick(wrapped, math::min(math::max(sync_now / inc_safe, T(0.0f)), T(1.0f)), T(0.0f));
      const Mask inc_valid = mask_and(state.has_prev_sync, mask_and(in_now, mask_and(in_prev, inc_ok)));
      state.inc_est = pick(inc_valid, inc_obs, state.inc_est);
    }
    const Mask phase_mode_old = state.phase_mode;
    state.phase_mode = mask_or(state.phase_mode, actual_wrap);
    const Mask pred_ok = mask_and(state.pred_applied, actual_wrap);
    const Mask pred_mismatch =
        sync_connected ? mask_and(state.pred_applied, mask_not(actual_wrap)) : none_mask<T>();
    const Mask causal_sync = mask_and(actual_wrap, mask_not(state.pred_applied));
    Mask pred_wrap = none_mask<T>();
    T u_pred = T(0.0f);
    if (sync_connected && mask_any(state.phase_mode) && mask_any(state.has_prev_sync)) {
      const T pred = sync_now + state.inc_est;
      const Mask pw_mask =
          mask_and(state.phase_mode,
                   mask_and(state.has_prev_sync,
                            mask_and(state.inc_est > T(0.0f),
                                     mask_and(state.inc_est <= T(0.25001f), pred >= T(1.0f)))));
      pred_wrap = pw_mask;
      const T inc_safe = math::max(state.inc_est, T(1e-12f));
      u_pred = pick(pred_wrap, math::min(math::max((pred - T(1.0f)) / inc_safe, T(0.0f)), T(1.0f)),
                    T(0.0f));
    }
    const Mask sync_gate_use = mask_and(sync_gate_rise, mask_not(phase_mode_old));
    const Mask ev_reset = mask_or(reset_rise, sync_gate_use);
    T base_cycles;
    if (note_cached)
      base_cycles = base_cached;
    else
      base_cycles = math::note_to_freq(coarse_p[i] + fine_p[i] * T(0.01f) + pitch_in[i]) *
                    T(state.inv_sr);
    const T fm_factor =
        T(1.0f) + fm_in[i] * (fm_amount_cached ? fm_amount_block : fm_amount_p[i]);
    const T pm_off = pm_in[i] * T(kInvTwoPi);
    const T dpm = pm_off - state.prev_pm_off;
    const T shape_i = math::min(math::max(shape_p[i], T(0.0f)), T(1.0f));
    const T beta = pick(shape_i <= T(0.5f), T(2.0f) * shape_i, T(2.0f) - T(2.0f) * shape_i);
    const T gamma = pick(shape_i <= T(0.5f), T(0.0f), T(2.0f) * shape_i - T(1.0f));
    const T count_now = unison_p[i] + T(1.0f);
    T factors_frame[7]{};
    const T* factors = detune_block;
    if (!detune_cached) {
      detune_factors(count_now, detune_p[i], factors_frame);
      factors = factors_frame;
    }
    T sum = T(0.0f);
    T main_phase = T(0.0f);
    for (int c = 0; c < 7; ++c) {
      const Mask active = T(float(c)) < count_now;
      if (!mask_any(active)) continue;
      const T f_c = math::min(math::max(base_cycles * fm_factor * factors[c], T(-kMaxFrequency)),
                              T(kMaxFrequency));
      const T pw_eff = clamp_pw(pw_p[i], f_c);
      T phase_i = state.phase[c];
      T comp_i = state.comp[c];
      T acc[3] = {state.carry[c], T(0.0f), T(0.0f)};
      const Mask sync_reset = mask_or(causal_sync, pred_ok);
      if (mask_any(sync_reset)) {
        const T pf = state.prev_f[c];
        const T eff_inc = pf + dpm;
        const T dpw_i = pw_eff - state.prev_pw[c];
        const T pm_reset = state.prev_pm_off + dpm * (T(1.0f) - u_actual);
        const T pw_reset = state.prev_pw[c] + dpw_i * (T(1.0f) - u_actual);
        T tmp[3] = {T(0.0f), T(0.0f), T(0.0f)};
        const T s0 = state.prev_phase[c] + state.prev_pm_off;
        const T sreset = s0 + eff_inc * (T(1.0f) - u_actual);
        add_segment(s0, sreset, eff_inc, state.prev_pw[c], state.prev_beta, state.prev_gamma, 1,
                    u_actual, dpw_i, 0, 0, 1, tmp);
        const T s1p = pm_reset + eff_inc * u_actual;
        add_segment(pm_reset, s1p, eff_inc, pw_reset, state.prev_beta, state.prev_gamma, 2,
                    u_actual, dpw_i, 0, 0, 1, tmp);
        const T before = naive_value(wrap01(sreset), pw_reset, state.prev_beta,
                                     state.prev_gamma);
        const T after =
            naive_value(wrap01(pm_reset), pw_reset, state.prev_beta, state.prev_gamma);
        add_step_kernel(u_actual, 0, 0, 1, after - before, tmp);
        acc[0] += pick(sync_reset, tmp[0], T(0.0f));
        acc[1] += pick(sync_reset, tmp[1], T(0.0f));
        phase_i = pick(sync_reset, math::min(wrap01(pf * u_actual), T(0.99999994f)), phase_i);
        comp_i = pick(sync_reset, T(0.0f), comp_i);
      }
      if (mask_any(pred_mismatch)) {
        const T pf = state.prev_f[c];
        const T eff_inc = pf + dpm;
        const T dpw_i = pw_eff - state.prev_pw[c];
        T tmp[3] = {T(0.0f), T(0.0f), T(0.0f)};
        const T s0 = state.prev_phase[c] + state.prev_pm_off;
        add_segment(s0, s0 + eff_inc, eff_inc, state.prev_pw[c], state.prev_beta,
                    state.prev_gamma, 0, u_actual, dpw_i, 0, 0, 1, tmp);
        acc[0] += pick(pred_mismatch, tmp[0], T(0.0f));
        acc[1] += pick(pred_mismatch, tmp[1], T(0.0f));
        phase_i = pick(pred_mismatch,
                       math::min(wrap01(state.prev_phase[c] + pf), T(0.99999994f)), phase_i);
        comp_i = pick(pred_mismatch, T(0.0f), comp_i);
      }
      if (mask_any(state.prev_valid)) {
        const T eff_inc = state.prev_f[c] + dpm;
        const T dpw_i = pw_eff - state.prev_pw[c];
        T tmp[3] = {T(0.0f), T(0.0f), T(0.0f)};
        const T s0 = state.prev_phase[c] + state.prev_pm_off;
        add_segment(s0, s0 + eff_inc, eff_inc, state.prev_pw[c], state.prev_beta,
                    state.prev_gamma, 0, T(0.0f), dpw_i, 0, 0, 1, tmp);
        const Mask apply_recompute =
            mask_and(state.prev_valid,
                     mask_not(mask_or(pred_ok, mask_or(causal_sync, pred_mismatch))));
        acc[0] += pick(apply_recompute, tmp[0], T(0.0f));
        acc[1] += pick(apply_recompute, tmp[1], T(0.0f));
      }
      if (mask_any(ev_reset)) {
        phase_i = pick(ev_reset, T(0.0f), phase_i);
        acc[0] = pick(ev_reset, T(0.0f), acc[0]);
        acc[1] = pick(ev_reset, T(0.0f), acc[1]);
        comp_i = pick(ev_reset, T(0.0f), comp_i);
      }
      if (c == 0) main_phase = phase_i;
      const T eff = phase_i + pm_off;
      const T s = eff;
      const T e = s + f_c;
      T norm[3] = {T(0.0f), T(0.0f), T(0.0f)};
      add_segment(s, e, f_c, pw_eff, beta, gamma, 0, T(0.0f), T(0.0f), 1, 0, 0, norm);
      T seg[1] = {T(0.0f)};
      if (mask_any(pred_wrap)) {
        const T sreset = s + f_c * (T(1.0f) - u_pred);
        add_segment(s, sreset, f_c, pw_eff, beta, gamma, 1, u_pred, T(0.0f), 1, 0, 0, seg);
        const T s0p = pm_off;
        const T s1p = pm_off + f_c * u_pred;
        add_segment(s0p, s1p, f_c, pw_eff, beta, gamma, 2, u_pred, T(0.0f), 1, 0, 0, seg);
        const T before = naive_value(wrap01(sreset), pw_eff, beta, gamma);
        const T after = naive_value(wrap01(pm_off), pw_eff, beta, gamma);
        add_step_kernel(u_pred, 1, 0, 0, after - before, seg);
      }
      acc[0] += pick(pred_wrap, seg[0], norm[0]);
      const T yv = f_c - comp_i;
      const T t = phase_i + yv;
      T comp_next = (t - phase_i) - yv;
      T phase_next = t;
      phase_next = pick(t >= T(1.0f), t - T(1.0f), phase_next);
      phase_next = pick(t < T(0.0f), math::min(t + T(1.0f), T(0.99999994f)), phase_next);
      phase_next = pick(pred_wrap, math::min(wrap01(f_c * u_pred), T(0.99999994f)), phase_next);
      comp_next = pick(pred_wrap, T(0.0f), comp_next);
      T pred[3] = {T(0.0f), T(0.0f), T(0.0f)};
      const T sp = phase_next + pm_off;
      add_segment(sp, sp + f_c, f_c, pw_eff, beta, gamma, 0, T(0.0f), T(0.0f), 2, 0, 0, pred);
      acc[0] += pick(active, pred[0], T(0.0f));
      const T val = naive_value(wrap01(eff), pw_eff, beta, gamma) + acc[0];
      const T audio_c = (T(2.0f) * val - T(1.0f)) * scale_block;
      sum += pick(active, audio_c, T(0.0f));
      state.phase[c] = pick(active, phase_next, state.phase[c]);
      state.comp[c] = pick(active, comp_next, state.comp[c]);
      state.carry[c] = pick(active, acc[1], state.carry[c]);
      state.prev_phase[c] = pick(active, phase_i, state.prev_phase[c]);
      state.prev_f[c] = pick(active, f_c, state.prev_f[c]);
      state.prev_pw[c] = pick(active, pw_eff, state.prev_pw[c]);
    }
    out_ptr[i] = sum;
    phase_ptr[i] = main_phase;
    state.prev_beta = beta;
    state.prev_gamma = gamma;
    state.prev_pm_off = pm_off;
    state.prev_valid = all_mask<T>();
    state.pred_applied = pred_wrap;
    if (sync_connected) {
      state.prev_sync = sync_now;
      state.has_prev_sync = all_mask<T>();
    } else {
      state.has_prev_sync = none_mask<T>();
    }
  }
}

struct AnalogOscScalar : AnalogOscInfo {
  static constexpr ModuleInfo info = {"analog_osc", "Analog Osc", inlets, outlets, params, "Oscillators", "Saw, triangle and pulse; sync; FM and PM; Unison 1-7.", true};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset() { state_.reset_lanes(true); }
  void process(const pmo::LaneIo& io) { process_osc(io, state_); }

 private:
  OscState<float> state_;
};

struct AnalogOsc : AnalogOscInfo {
  static constexpr ModuleInfo info = {"analog_osc", "Analog Osc", inlets, outlets, params, "Oscillators", "Saw, triangle and pulse; sync; FM and PM; Unison 1-7.", true};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset(m4 lanes) { state_.reset_lanes(lanes); }
  void process(const pmo::GroupIo& io) { process_osc(io, state_); }

 private:
  OscState<f4> state_;
};

}
