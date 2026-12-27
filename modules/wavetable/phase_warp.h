// SPDX-License-Identifier: GPL-3.0-or-later
// Phase-warp functions adapted from vital src/synthesis/producers/synth_oscillator.cpp at 636ca0ef517a4db087a6a08a6a8a5e704e21f836 (GPL-3.0-or-later, Matt Tytel, 2013-2019); the original header follows.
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
#include "mip_tables.h"

namespace pmo::wavetable {

PMO_WT_HOT f4 frac4_pd(simde__m128d rd0, simde__m128d rd1, simde__m128d st0,
                       simde__m128d st1, int j) {
  const simde__m128d jv = simde_mm_set1_pd(double(j));
  const simde__m128d d0 = simde_mm_add_pd(rd0, simde_mm_mul_pd(jv, st0));
  const simde__m128d d1 = simde_mm_add_pd(rd1, simde_mm_mul_pd(jv, st1));
  const simde__m128d r0 = simde_mm_sub_pd(d0, floor_pd2(d0));
  const simde__m128d r1 = simde_mm_sub_pd(d1, floor_pd2(d1));
  const simde__m128d zero = simde_mm_setzero_pd();
  const simde__m128d one = simde_mm_set1_pd(1.0);
  const simde__m128d v0 =
      simde_mm_and_pd(r0, simde_mm_and_pd(simde_mm_cmpge_pd(r0, zero), simde_mm_cmplt_pd(r0, one)));
  const simde__m128d v1 =
      simde_mm_and_pd(r1, simde_mm_and_pd(simde_mm_cmpge_pd(r1, zero), simde_mm_cmplt_pd(r1, one)));
  return f4(simde_mm_movelh_ps(simde_mm_cvtpd_ps(v0), simde_mm_cvtpd_ps(v1)));
}

PMO_WT_HOT f4 sin_poly_y2(f4 arg, f4 y2) {
  f4 p = f4(float(1.0 / 6227020800.0));
  p = p * y2 + f4(float(-1.0 / 39916800.0));
  p = p * y2 + f4(float(1.0 / 362880.0));
  p = p * y2 + f4(float(-1.0 / 5040.0));
  p = p * y2 + f4(float(1.0 / 120.0));
  p = p * y2 + f4(float(-1.0 / 6.0));
  p = p * y2 + f4(1.0f);
  return p * arg;
}

PMO_WT_HOT f4 cos_poly_y2(f4 y2) {
  f4 p = f4(float(1.0 / 479001600.0));
  p = p * y2 + f4(float(-1.0 / 3628800.0));
  p = p * y2 + f4(float(1.0 / 40320.0));
  p = p * y2 + f4(float(-1.0 / 720.0));
  p = p * y2 + f4(float(1.0 / 24.0));
  p = p * y2 + f4(float(-0.5));
  return p * y2 + f4(1.0f);
}

PMO_WT_HOT f4 sin_two_pi_unit(f4 r) {
  const f4 x = f4(6.283185307179586f) * r;
  const m4 n1 = r >= f4(0.49999997f);
  const f4 n = f4(simde_mm_and_ps(n1.v, f4(1.0f).v));
  const f4 rr = ((x - n * f4(math::detail::kTwoPiHi)) - n * f4(math::detail::kTwoPiMid)) -
                n * f4(math::detail::kTwoPiLo);
  const f4 a = abs(rr);
  f4 t = ((f4(math::detail::kPiHi) - a) + f4(math::detail::kPiMid)) + f4(math::detail::kPiLo);
  t = f4(simde_mm_xor_ps(t.v, simde_mm_and_ps(rr.v, simde_mm_set1_ps(-0.0f))));
  const f4 arg = select(a > f4(1.57079637f), t, rr);
  return sin_poly_y2(arg, arg * arg);
}

PMO_WT_HOT void sincos_two_pi_signed(f4 r, f4& s_out, f4& c_out) {
  const f4 a_r = abs(r);
  const m4 gt = a_r > f4(0.25f);
  const f4 q = select(gt, f4(0.5f) - a_r, a_r);
  const f4 arg = q * f4(6.283185307179586f);
  const f4 y2 = arg * arg;
  const f4 s_abs = sin_poly_y2(arg, y2);
  s_out = f4(simde_mm_xor_ps(s_abs.v, simde_mm_and_ps(r.v, simde_mm_set1_ps(-0.0f))));
  const f4 c_abs = cos_poly_y2(y2);
  c_out = select(gt, -c_abs, c_abs);
}

PMO_WT_HOT f4 rd_to_signed_f4(const double* rd) {
  const simde__m128d zero = simde_mm_setzero_pd();
  const simde__m128d half = simde_mm_set1_pd(0.5);
  const simde__m128d one = simde_mm_set1_pd(1.0);
  const simde__m128d d0 = simde_mm_loadu_pd(rd);
  const simde__m128d d1 = simde_mm_loadu_pd(rd + 2);
  const simde__m128d r0 = simde_mm_sub_pd(d0, floor_pd2(d0));
  const simde__m128d r1 = simde_mm_sub_pd(d1, floor_pd2(d1));
  const simde__m128d v0 = simde_mm_and_pd(
      r0, simde_mm_and_pd(simde_mm_cmpge_pd(r0, zero), simde_mm_cmplt_pd(r0, one)));
  const simde__m128d v1 = simde_mm_and_pd(
      r1, simde_mm_and_pd(simde_mm_cmpge_pd(r1, zero), simde_mm_cmplt_pd(r1, one)));
  const simde__m128d s0 = simde_mm_sub_pd(v0, simde_mm_and_pd(simde_mm_cmpge_pd(v0, half), one));
  const simde__m128d s1 = simde_mm_sub_pd(v1, simde_mm_and_pd(simde_mm_cmpge_pd(v1, half), one));
  return f4(simde_mm_movelh_ps(simde_mm_cvtpd_ps(s0), simde_mm_cvtpd_ps(s1)));
}

PMO_WT_HOT void subphases_f4(const double* rd, const double* step, f4* out_r) {
  const simde__m128d zero = simde_mm_setzero_pd();
  const simde__m128d one = simde_mm_set1_pd(1.0);
  const simde__m128d d0_in = simde_mm_loadu_pd(rd);
  const simde__m128d d1_in = simde_mm_loadu_pd(rd + 2);
  const simde__m128d r0_in = simde_mm_sub_pd(d0_in, floor_pd2(d0_in));
  const simde__m128d r1_in = simde_mm_sub_pd(d1_in, floor_pd2(d1_in));
  simde__m128d d0 = simde_mm_and_pd(
      r0_in, simde_mm_and_pd(simde_mm_cmpge_pd(r0_in, zero), simde_mm_cmplt_pd(r0_in, one)));
  simde__m128d d1 = simde_mm_and_pd(
      r1_in, simde_mm_and_pd(simde_mm_cmpge_pd(r1_in, zero), simde_mm_cmplt_pd(r1_in, one)));
  bool fast_pos = true;
  bool fast_signed = true;
  for (int l = 0; l < 4; ++l) {
    const double st = step[l];
    if (!(st >= 0.0 && st < 0.0625)) fast_pos = false;
    if (!(st > -0.0625 && st < 0.0625)) fast_signed = false;
  }
  const simde__m128d st0 = simde_mm_loadu_pd(step);
  const simde__m128d st1 = simde_mm_loadu_pd(step + 2);
  if (fast_pos) {
    out_r[0] = f4(simde_mm_movelh_ps(simde_mm_cvtpd_ps(d0), simde_mm_cvtpd_ps(d1)));
    for (int j = 1; j < 16; ++j) {
      d0 = simde_mm_add_pd(d0, st0);
      d1 = simde_mm_add_pd(d1, st1);
      d0 = simde_mm_sub_pd(d0, simde_mm_and_pd(simde_mm_cmpge_pd(d0, one), one));
      d1 = simde_mm_sub_pd(d1, simde_mm_and_pd(simde_mm_cmpge_pd(d1, one), one));
      out_r[j] = f4(simde_mm_movelh_ps(simde_mm_cvtpd_ps(d0), simde_mm_cvtpd_ps(d1)));
    }
  } else if (fast_signed) {
    out_r[0] = f4(simde_mm_movelh_ps(simde_mm_cvtpd_ps(d0), simde_mm_cvtpd_ps(d1)));
    for (int j = 1; j < 16; ++j) {
      d0 = simde_mm_add_pd(d0, st0);
      d1 = simde_mm_add_pd(d1, st1);
      d0 = simde_mm_add_pd(d0, simde_mm_and_pd(simde_mm_cmplt_pd(d0, zero), one));
      d1 = simde_mm_add_pd(d1, simde_mm_and_pd(simde_mm_cmplt_pd(d1, zero), one));
      d0 = simde_mm_sub_pd(d0, simde_mm_and_pd(simde_mm_cmpge_pd(d0, one), one));
      d1 = simde_mm_sub_pd(d1, simde_mm_and_pd(simde_mm_cmpge_pd(d1, one), one));
      out_r[j] = f4(simde_mm_movelh_ps(simde_mm_cvtpd_ps(d0), simde_mm_cvtpd_ps(d1)));
    }
  } else {
    for (int j = 0; j < 16; ++j) out_r[j] = frac4_pd(d0_in, d1_in, st0, st1, j);
  }
}

inline float warp_phase(int model, float amount, float p) {
  if (model <= 0 || !(amount > 0.0f)) return p;
  const float a = amount < 1.0f ? amount : 1.0f;
  switch (model) {
    case 1: {
      const float full = p * p * p - 3.0f * p * p + 3.0f * p;
      return p + a * (full - p);
    }
    case 2: {
      return p - a * 0.07957747155f * math::sin(6.283185307179586f * p);
    }
    case 3: {
      float q = (math::floor(p * 8.0f) + 0.5f) * 0.125f;
      if (q >= 1.0f) q = 0.9375f;
      return p + a * (q - p);
    }
    case 4: {
      const float x = p * 3.0f;
      const float s = (x - math::floor(x)) * (1.0f / 3.0f);
      return p + a * (s - p);
    }
    case 5: {
      return p * (1.0f - 0.5f * a);
    }
    default:
      return p;
  }
}

inline float smootherstep(float t) { return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f); }

inline float warp_phase_clean(int model, float amount, float p, float inc) {
  if (!(amount > 0.0f)) return p;
  if (model != 1 && model != 3 && model != 4) return warp_phase(model, amount, p);
  const float a = amount < 1.0f ? amount : 1.0f;
  const float ai = math::abs(inc);
  if (model == 1) {
    const float w = math::min(ai * 0.5f, 0.03f);
    if (p > 1.0f - w || p < w) {
      const float x = p < w ? p + 1.0f : p;
      const float u = x - (1.0f - w);
      const float len = 2.0f * w;
      const float t = u / len;
      const float t2 = t * t;
      const float t3 = t2 * t;
      const float t4 = t3 * t;
      const float t5 = t4 * t;
      const float h00 = 1.0f - 10.0f * t3 + 15.0f * t4 - 6.0f * t5;
      const float h10 = t - 6.0f * t3 + 8.0f * t4 - 3.0f * t5;
      const float h01 = 10.0f * t3 - 15.0f * t4 + 6.0f * t5;
      const float h11 = -4.0f * t3 + 7.0f * t4 - 3.0f * t5;
      const float h20 = 0.5f * t2 - 1.5f * t3 + 1.5f * t4 - 0.5f * t5;
      const float h21 = 0.5f * t3 - t4 + 0.5f * t5;
      const float q0 = 1.0f - w;
      const float q1 = w;
      const float r0 = q0 + a * (q0 * q0 * q0 - 3.0f * q0 * q0 + 3.0f * q0 - q0);
      const float r1 = 1.0f + q1 + a * (q1 * q1 * q1 - 3.0f * q1 * q1 + 3.0f * q1 - q1);
      const float v0 = 1.0f + 2.0f * a - 6.0f * a * q0 + 3.0f * a * q0 * q0;
      const float v1 = 1.0f + 2.0f * a - 6.0f * a * q1 + 3.0f * a * q1 * q1;
      const float a0 = -6.0f * a * (1.0f - q0);
      const float a1 = -6.0f * a * (1.0f - q1);
      const float r = h00 * r0 + h01 * r1 + len * (h10 * v0 + h11 * v1) +
                      len * len * (h20 * a0 + h21 * a1);
      return r - math::floor(r);
    }
    const float full = p * p * p - 3.0f * p * p + 3.0f * p;
    const float r = p + a * (full - p);
    return r - math::floor(r);
  }
  if (model == 3) {
    const float w = math::min(ai * 2.0f, 0.035f);
    const float x = p * 8.0f;
    const float k = math::floor(x + 0.5f);
    const float wx = w * 8.0f;
    const float d = x - k;
    float q;
    if (d > -wx && d < wx) {
      const float s = smootherstep((d + wx) / (2.0f * wx));
      q = (k - 0.5f + s) * 0.125f;
    } else {
      q = (math::floor(x) + 0.5f) * 0.125f;
    }
    const float r = p + a * (q - p);
    return r - math::floor(r);
  }
  const float w = math::min(ai * 0.5f, 0.02f);
  const float x = p * 3.0f;
  const float k = math::floor(x + 0.5f);
  const float wx = w * 3.0f;
  const float d = x - k;
  float s;
  if (d > -wx && d < wx) {
    const float t = (d + wx) / (2.0f * wx);
    const float t2 = t * t;
    const float t3 = t2 * t;
    const float t4 = t3 * t;
    const float t5 = t4 * t;
    const float h00 = 1.0f - 10.0f * t3 + 15.0f * t4 - 6.0f * t5;
    const float h10 = t - 6.0f * t3 + 8.0f * t4 - 3.0f * t5;
    const float h01 = 10.0f * t3 - 15.0f * t4 + 6.0f * t5;
    const float h11 = -4.0f * t3 + 7.0f * t4 - 3.0f * t5;
    const float len = 2.0f * wx;
    const float y0 = (1.0f - wx) * (1.0f / 3.0f);
    const float y1 = wx * (1.0f / 3.0f);
    const float m = len * (1.0f / 3.0f);
    s = h00 * y0 + h01 * y1 + (h10 + h11) * m;
  } else {
    s = (x - math::floor(x)) * (1.0f / 3.0f);
  }
  const float r = p + a * (s - p);
  return r;
}

PMO_WT_HOT f4 smootherstep4(f4 t) {
  return t * t * t * (t * (t * f4(6.0f) - f4(15.0f)) + f4(10.0f));
}

PMO_WT_HOT f4 warp_phase4(int model, f4 amount, f4 p) {
  if (model <= 0) return p;
  const f4 one(1.0f);
  const f4 zero(0.0f);
  const f4 a = select(amount < one, amount, one);
  f4 result = p;
  switch (model) {
    case 1: {
      const f4 full = p * p * p - f4(3.0f) * p * p + f4(3.0f) * p;
      result = p + a * (full - p);
      break;
    }
    case 2: {
      result = p - a * f4(0.07957747155f) *
                       math::sin(f4(6.283185307179586f) * p);
      break;
    }
    case 3: {
      f4 q = (pmo::floor(p * f4(8.0f)) + f4(0.5f)) * f4(0.125f);
      q = select(q >= one, f4(0.9375f), q);
      result = p + a * (q - p);
      break;
    }
    case 4: {
      const f4 x = p * f4(3.0f);
      const f4 s = (x - pmo::floor(x)) * f4(1.0f / 3.0f);
      result = p + a * (s - p);
      break;
    }
    case 5: {
      result = p * (one - f4(0.5f) * a);
      break;
    }
    default:
      break;
  }
  return select(amount > zero, result, p);
}

PMO_WT_HOT f4 warp_phase_clean4(int model, f4 amount, f4 p, f4 inc) {
  if (model != 1 && model != 3 && model != 4) return warp_phase4(model, amount, p);
  const f4 one(1.0f);
  const f4 zero(0.0f);
  const f4 a = select(amount < one, amount, one);
  const f4 ai = pmo::abs(inc);
  f4 result;
  if (model == 1) {
    const f4 w = min(ai * f4(0.5f), f4(0.03f));
    const f4 full = p * p * p - f4(3.0f) * p * p + f4(3.0f) * p;
    const f4 r_full = p + a * (full - p);
    const m4 cond = (p > one - w) | (p < w);
    if (!simde_mm_movemask_ps(cond.v)) {
      result = r_full - pmo::floor(r_full);
    } else {
      const f4 x = select(p < w, p + one, p);
      const f4 u = x - (one - w);
      const f4 len = f4(2.0f) * w;
      const f4 t = u / len;
      const f4 t2 = t * t;
      const f4 t3 = t2 * t;
      const f4 t4 = t3 * t;
      const f4 t5 = t4 * t;
      const f4 h00 = one - f4(10.0f) * t3 + f4(15.0f) * t4 - f4(6.0f) * t5;
      const f4 h10 = t - f4(6.0f) * t3 + f4(8.0f) * t4 - f4(3.0f) * t5;
      const f4 h01 = f4(10.0f) * t3 - f4(15.0f) * t4 + f4(6.0f) * t5;
      const f4 h11 = -f4(4.0f) * t3 + f4(7.0f) * t4 - f4(3.0f) * t5;
      const f4 h20 = f4(0.5f) * t2 - f4(1.5f) * t3 + f4(1.5f) * t4 - f4(0.5f) * t5;
      const f4 h21 = f4(0.5f) * t3 - t4 + f4(0.5f) * t5;
      const f4 q0 = one - w;
      const f4 q1 = w;
      const f4 r0 = q0 + a * (q0 * q0 * q0 - f4(3.0f) * q0 * q0 + f4(3.0f) * q0 - q0);
      const f4 r1 = one + q1 + a * (q1 * q1 * q1 - f4(3.0f) * q1 * q1 + f4(3.0f) * q1 - q1);
      const f4 v0 = one + f4(2.0f) * a - f4(6.0f) * a * q0 + f4(3.0f) * a * q0 * q0;
      const f4 v1 = one + f4(2.0f) * a - f4(6.0f) * a * q1 + f4(3.0f) * a * q1 * q1;
      const f4 a0 = -f4(6.0f) * a * (one - q0);
      const f4 a1 = -f4(6.0f) * a * (one - q1);
      const f4 r_smooth = h00 * r0 + h01 * r1 + len * (h10 * v0 + h11 * v1) +
                          len * len * (h20 * a0 + h21 * a1);
      const f4 r = select(cond, r_smooth, r_full);
      result = r - pmo::floor(r);
    }
  } else if (model == 3) {
    const f4 w = min(ai * f4(2.0f), f4(0.035f));
    const f4 x = p * f4(8.0f);
    const f4 k = pmo::floor(x + f4(0.5f));
    const f4 wx = w * f4(8.0f);
    const f4 d = x - k;
    const f4 q_step = (pmo::floor(x) + f4(0.5f)) * f4(0.125f);
    const f4 r_step = p + a * (q_step - p);
    const m4 cond = (d > -wx) & (d < wx);
    if (!simde_mm_movemask_ps(cond.v)) {
      result = r_step - pmo::floor(r_step);
    } else {
      const f4 s = smootherstep4((d + wx) / (f4(2.0f) * wx));
      const f4 q_smooth = (k - f4(0.5f) + s) * f4(0.125f);
      const f4 q = select(cond, q_smooth, q_step);
      const f4 r = p + a * (q - p);
      result = r - pmo::floor(r);
    }
  } else {
    const f4 w = min(ai * f4(0.5f), f4(0.02f));
    const f4 x = p * f4(3.0f);
    const f4 k = pmo::floor(x + f4(0.5f));
    const f4 wx = w * f4(3.0f);
    const f4 d = x - k;
    const f4 s_step = (x - pmo::floor(x)) * f4(1.0f / 3.0f);
    const m4 cond = (d > -wx) & (d < wx);
    if (!simde_mm_movemask_ps(cond.v)) {
      result = p + a * (s_step - p);
    } else {
      const f4 t = (d + wx) / (f4(2.0f) * wx);
      const f4 t2 = t * t;
      const f4 t3 = t2 * t;
      const f4 t4 = t3 * t;
      const f4 t5 = t4 * t;
      const f4 h00 = one - f4(10.0f) * t3 + f4(15.0f) * t4 - f4(6.0f) * t5;
      const f4 h10 = t - f4(6.0f) * t3 + f4(8.0f) * t4 - f4(3.0f) * t5;
      const f4 h01 = f4(10.0f) * t3 - f4(15.0f) * t4 + f4(6.0f) * t5;
      const f4 h11 = -f4(4.0f) * t3 + f4(7.0f) * t4 - f4(3.0f) * t5;
      const f4 len = f4(2.0f) * wx;
      const f4 y0 = (one - wx) * f4(1.0f / 3.0f);
      const f4 y1 = wx * f4(1.0f / 3.0f);
      const f4 m = len * f4(1.0f / 3.0f);
      const f4 s_smooth = h00 * y0 + h01 * y1 + (h10 + h11) * m;
      const f4 s = select(cond, s_smooth, s_step);
      result = p + a * (s - p);
    }
  }
  return select(amount > zero, result, p);
}

PMO_WT_FORCE f4 table_position(f4 phase) {
  const f4 zero(0.0f);
  const f4 one(1.0f);
  f4 p = select(phase < zero, phase + one, phase);
  p = select(p >= one, p - one, p);
  return p * f4(float(kFrameSize)) - f4(0.5f);
}

inline constexpr float kSqueezeSamples = 0.07957747155f * float(kFrameSize);

struct SqueezeSteps {
  f4 sine[8];
  f4 cosine[8];
  f4 offset[8];
};

PMO_WT_FORCE void squeeze_steps(f4 step_f, SqueezeSteps& out) {
  const f4 h = step_f * f4(3.141592653589793f);
  const f4 h2 = h * h;
  const f4 sh = sin_poly_y2(h, h2);
  const f4 ch = cos_poly_y2(h2);
  const f4 two_sh = sh + sh;
  const f4 ss = two_sh * ch;
  const f4 dm = two_sh * sh;
  const f4 step_x = step_f * f4(float(kFrameSize));
  f4 s = sh;
  f4 c = ch;
  for (int k = 0; k < 8; ++k) {
    out.sine[k] = s;
    out.cosine[k] = c;
    out.offset[k] = f4(float(k) + 0.5f) * step_x;
    const f4 ns = s + (c * ss - s * dm);
    const f4 nc = c - (s * ss + c * dm);
    s = ns;
    c = nc;
  }
}

struct SqueezeCentre {
  f4 x;
  f4 sine;
  f4 cosine;
};

PMO_WT_FORCE SqueezeCentre squeeze_centre(f4 mid, f4 coef_x) {
  f4 s;
  f4 c;
  sincos_two_pi_signed(mid, s, c);
  return {mid * f4(float(kFrameSize)) - f4(0.5f), coef_x * s, coef_x * c};
}

PMO_WT_FORCE void squeeze_spread(const SqueezeCentre& centre, const SqueezeSteps& steps, f4* xs) {
  for (int k = 0; k < 8; ++k) {
    const f4 a = centre.x - centre.sine * steps.cosine[k];
    const f4 b = steps.offset[k] - centre.cosine * steps.sine[k];
    xs[8 + k] = a + b;
    xs[7 - k] = a - b;
  }
}

PMO_WT_HOT void squeeze_positions(const double* rd, const double* step, f4 coef_x, f4* xs) {
  alignas(16) float st_l[4];
  double mid_l[4];
  for (int l = 0; l < 4; ++l) {
    double st = step[l];
    if (!(st > -1e9 && st < 1e9)) st = 0.0;
    if (st >= 0.5 || st < -0.5) st -= floor_d(st + 0.5);
    st_l[l] = float(st);
    mid_l[l] = rd[l] + 7.5 * double(st_l[l]);
  }
  SqueezeSteps steps;
  squeeze_steps(f4::load(st_l), steps);
  squeeze_spread(squeeze_centre(rd_to_signed_f4(mid_l), coef_x), steps, xs);
}

PMO_WT_APART void warp_positions(int model, f4 amount, const double* rd, const double* step, f4 inc,
                                 f4* xs) {
  if (model == 2 && !any(amount <= f4(0.0f))) {
    squeeze_positions(rd, step, min(amount, f4(1.0f)) * f4(kSqueezeSamples), xs);
    return;
  }
  f4 r_sub[16];
  subphases_f4(rd, step, r_sub);
  for (int j = 0; j < 16; ++j)
    xs[j] = table_position(warp_phase_clean4(model, amount, r_sub[j], inc));
}

#if defined(PMO_WT_HAS_AVX2)
PMO_WT_AVX2 __m256 f8_sin_reduce(__m256 r) {
  const __m256 x = _mm256_mul_ps(_mm256_set1_ps(6.283185307179586f), r);
  const __m256 n1 = f8_ge(r, _mm256_set1_ps(0.49999997f));
  __m256 rr = _mm256_sub_ps(x, _mm256_set1_ps(math::detail::kTwoPiHi));
  rr = _mm256_sub_ps(rr, _mm256_set1_ps(math::detail::kTwoPiMid));
  rr = _mm256_sub_ps(rr, _mm256_set1_ps(math::detail::kTwoPiLo));
  rr = _mm256_blendv_ps(x, rr, n1);
  const __m256 a = f8_abs(rr);
  __m256 t = _mm256_sub_ps(_mm256_set1_ps(math::detail::kPiHi), a);
  t = _mm256_add_ps(t, _mm256_set1_ps(math::detail::kPiMid));
  t = _mm256_add_ps(t, _mm256_set1_ps(math::detail::kPiLo));
  t = _mm256_xor_ps(t, _mm256_and_ps(rr, _mm256_set1_ps(-0.0f)));
  const __m256 arg = f8_select(f8_gt(a, _mm256_set1_ps(1.57079637f)), t, rr);
  return arg;
}

PMO_WT_AVX2 __m256 f8_sin_poly_y2(__m256 arg, __m256 y2) {
  __m256 p = _mm256_set1_ps(float(1.0 / 6227020800.0));
  p = _mm256_add_ps(_mm256_mul_ps(p, y2), _mm256_set1_ps(float(-1.0 / 39916800.0)));
  p = _mm256_add_ps(_mm256_mul_ps(p, y2), _mm256_set1_ps(float(1.0 / 362880.0)));
  p = _mm256_add_ps(_mm256_mul_ps(p, y2), _mm256_set1_ps(float(-1.0 / 5040.0)));
  p = _mm256_add_ps(_mm256_mul_ps(p, y2), _mm256_set1_ps(float(1.0 / 120.0)));
  p = _mm256_add_ps(_mm256_mul_ps(p, y2), _mm256_set1_ps(float(-1.0 / 6.0)));
  p = _mm256_add_ps(_mm256_mul_ps(p, y2), _mm256_set1_ps(1.0f));
  return _mm256_mul_ps(p, arg);
}

PMO_WT_AVX2 __m256 f8_cos_poly_y2(__m256 y2) {
  __m256 p = _mm256_set1_ps(float(1.0 / 479001600.0));
  p = _mm256_add_ps(_mm256_mul_ps(p, y2), _mm256_set1_ps(float(-1.0 / 3628800.0)));
  p = _mm256_add_ps(_mm256_mul_ps(p, y2), _mm256_set1_ps(float(1.0 / 40320.0)));
  p = _mm256_add_ps(_mm256_mul_ps(p, y2), _mm256_set1_ps(float(-1.0 / 720.0)));
  p = _mm256_add_ps(_mm256_mul_ps(p, y2), _mm256_set1_ps(float(1.0 / 24.0)));
  p = _mm256_add_ps(_mm256_mul_ps(p, y2), _mm256_set1_ps(float(-0.5)));
  return _mm256_add_ps(_mm256_mul_ps(p, y2), _mm256_set1_ps(1.0f));
}

PMO_WT_AVX2 void f8_sincos_two_pi_signed(__m256 r, __m256& s_out, __m256& c_out) {
  const __m256 sign = _mm256_set1_ps(-0.0f);
  const __m256 a_r = _mm256_andnot_ps(sign, r);
  const __m256 gt = f8_gt(a_r, _mm256_set1_ps(0.25f));
  const __m256 q = f8_select(gt, _mm256_sub_ps(_mm256_set1_ps(0.5f), a_r), a_r);
  const __m256 arg = _mm256_mul_ps(q, _mm256_set1_ps(6.283185307179586f));
  const __m256 y2 = _mm256_mul_ps(arg, arg);
  const __m256 s_abs = f8_sin_poly_y2(arg, y2);
  s_out = _mm256_xor_ps(s_abs, _mm256_and_ps(r, sign));
  const __m256 c_abs = f8_cos_poly_y2(y2);
  c_out = f8_select(gt, _mm256_xor_ps(c_abs, sign), c_abs);
}

PMO_WT_AVX2 __m256 f8_sin_poly(__m256 arg) {
  return f8_sin_poly_y2(arg, _mm256_mul_ps(arg, arg));
}

PMO_WT_AVX2 __m256 f8_sin_unit(__m256 r) {
  return f8_sin_poly(f8_sin_reduce(r));
}

PMO_WT_AVX2 __m128 f8_mid_signed(__m256d p) {
  const __m256d one = _mm256_set1_pd(1.0);
  return _mm256_cvtpd_ps(_mm256_sub_pd(
      p, _mm256_and_pd(_mm256_cmp_pd(p, _mm256_set1_pd(0.5), _CMP_GE_OQ), one)));
}
#endif

}
