// SPDX-License-Identifier: GPL-3.0-or-later
// Hermite read adapted from eurorack plaits/dsp/oscillator/wavetable_oscillator.h at f4cfa7697095a28d292bff758beb51deb49b5a86 (MIT), and phase-warp functions adapted from vital src/synthesis/producers/synth_oscillator.cpp at 636ca0ef517a4db087a6a08a6a8a5e704e21f836 (GPL-3.0-or-later, Matt Tytel, 2013-2019); the original headers follow.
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
#include <pmo/dsp/halfband.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#if defined(__x86_64__) && (defined(__GNUC__) || defined(__clang__))
#include <immintrin.h>
#define PMO_WTREF_AVX2 __attribute__((target("avx2"), always_inline)) inline
#define PMO_WTREF_AVX2_FN __attribute__((target("avx2"), noinline))
#if defined(__clang__)
#define PMO_WTREF_AVX2_STREAM __attribute__((target("avx2"), noinline))
#else
#define PMO_WTREF_AVX2_STREAM __attribute__((optimize("no-unroll-loops"), target("avx2"), noinline))
#endif
#define PMO_WTREF_AVX2_NOINLINE __attribute__((target("avx2"), noinline))
#define PMO_WTREF_HAS_AVX2 1
#endif

namespace pmo::wavetable_reference {

#if defined(__GNUC__) && !defined(__clang__)
#define PMO_WTREF_HOT __attribute__((always_inline)) inline
#else
#define PMO_WTREF_HOT inline
#endif

#if defined(__SSE4_1__)
PMO_WTREF_HOT float floor_f(float x) {
  return simde_mm_cvtss_f32(simde_mm_floor_ss(simde_mm_setzero_ps(), simde_mm_set_ss(x)));
}

PMO_WTREF_HOT double floor_d(double x) {
  return simde_mm_cvtsd_f64(simde_mm_floor_sd(simde_mm_setzero_pd(), simde_mm_set_sd(x)));
}
#elif defined(__x86_64__) || defined(_M_X64)
PMO_WTREF_HOT float floor_f(float x) {
  if (!(x >= -8388608.0f && x < 8388608.0f)) return std::floor(x);
  const float t = static_cast<float>(static_cast<int32_t>(x));
  return x == 0.0f ? x : (t > x ? t - 1.0f : t);
}

PMO_WTREF_HOT double floor_d(double x) {
  if (!(x >= -4503599627370496.0 && x < 4503599627370496.0)) return std::floor(x);
  const double t = static_cast<double>(static_cast<int64_t>(x));
  return x == 0.0 ? x : (t > x ? t - 1.0 : t);
}
#else
PMO_WTREF_HOT float floor_f(float x) { return std::floor(x); }
PMO_WTREF_HOT double floor_d(double x) { return std::floor(x); }
#endif

PMO_WTREF_HOT simde__m128d floor_pd2(simde__m128d a) {
#if defined(__SSE4_1__)
  return simde_mm_floor_pd(a);
#elif defined(__x86_64__) || defined(_M_X64)
  const simde__m128d abs_a = simde_mm_andnot_pd(simde_mm_set1_pd(-0.0), a);
  const simde__m128d zero = simde_mm_setzero_pd();
  const simde__m128d small = simde_mm_cmplt_pd(abs_a, simde_mm_set1_pd(2147483000.0));
  if (simde_mm_movemask_pd(small) == 3 && simde_mm_movemask_pd(simde_mm_cmpeq_pd(a, zero)) == 0) {
    const simde__m128d t = simde_mm_cvtepi32_pd(simde_mm_cvttpd_epi32(a));
    const simde__m128d gt = simde_mm_cmpgt_pd(t, a);
    return simde_mm_sub_pd(t, simde_mm_and_pd(gt, simde_mm_set1_pd(1.0)));
  }
  alignas(16) double v[2];
  simde_mm_store_pd(v, a);
  v[0] = floor_d(v[0]);
  v[1] = floor_d(v[1]);
  return simde_mm_load_pd(v);
#else
  return simde_mm_floor_pd(a);
#endif
}

PMO_WTREF_HOT void update_phase_pair(double* read_ds, float* rfs, double* phase, int v,
                                  simde__m128d p, simde__m128d read, simde__m128d incv) {
  const simde__m128d zero = simde_mm_setzero_pd();
  const simde__m128d one = simde_mm_set1_pd(1.0);
  const simde__m128d rd = simde_mm_sub_pd(read, floor_pd2(read));
  const simde__m128d rvalid =
      simde_mm_and_pd(simde_mm_cmpge_pd(rd, zero), simde_mm_cmplt_pd(rd, one));
  simde_mm_storeu_pd(&read_ds[v], read);
  alignas(16) float rf_tmp[4];
  simde_mm_store_ps(rf_tmp, simde_mm_cvtpd_ps(simde_mm_and_pd(rd, rvalid)));
  rfs[v] = rf_tmp[0];
  rfs[v + 1] = rf_tmp[1];
  const simde__m128d raw = simde_mm_add_pd(p, incv);
  const simde__m128d np = simde_mm_sub_pd(raw, floor_pd2(raw));
  const simde__m128d nvalid =
      simde_mm_and_pd(simde_mm_cmpge_pd(np, zero), simde_mm_cmplt_pd(np, one));
  simde_mm_storeu_pd(&phase[v], simde_mm_and_pd(np, nvalid));
}

PMO_WTREF_HOT f4 frac4_pd(simde__m128d rd0, simde__m128d rd1, simde__m128d st0,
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

PMO_WTREF_HOT f4 sin_two_pi_unit(f4 r) {
  const f4 x = f4(6.283185307179586f) * r;
  const m4 n1 = r >= f4(0.49999997f);
  const f4 n = f4(simde_mm_and_ps(n1.v, f4(1.0f).v));
  const f4 rr = ((x - n * f4(math::detail::kTwoPiHi)) - n * f4(math::detail::kTwoPiMid)) -
                n * f4(math::detail::kTwoPiLo);
  const f4 a = abs(rr);
  f4 t = ((f4(math::detail::kPiHi) - a) + f4(math::detail::kPiMid)) + f4(math::detail::kPiLo);
  t = f4(simde_mm_xor_ps(t.v, simde_mm_and_ps(rr.v, simde_mm_set1_ps(-0.0f))));
  const f4 arg = select(a > f4(1.57079637f), t, rr);
  const f4 y2 = arg * arg;
  f4 p = f4(float(1.0 / 6227020800.0));
  p = p * y2 + f4(float(-1.0 / 39916800.0));
  p = p * y2 + f4(float(1.0 / 362880.0));
  p = p * y2 + f4(float(-1.0 / 5040.0));
  p = p * y2 + f4(float(1.0 / 120.0));
  p = p * y2 + f4(float(-1.0 / 6.0));
  p = p * y2 + f4(1.0f);
  return p * arg;
}

inline constexpr int kFrameSize = 2048;
inline constexpr int kMaxFrames = 512;
inline constexpr int kLevels = 11;
inline constexpr int kLevelSizes[kLevels] = {2048, 2048, 2048, 2048, 2048, 1024, 512, 256, 128, 64, 32};
inline constexpr int kLevelHarmonics[kLevels] = {1024, 512, 256, 128, 64, 32, 16, 8, 4, 2, 1};
inline constexpr int kLevelOffsets[kLevels] = {1,     2052,  4100,  6148,  8196,  10244,
                                               11268, 11780, 12036, 12164, 12229};
inline constexpr int kMipFloatsPerFrame = 12264;

struct WavetableData {
  int frames = 0;
  int source_size = 0;
  std::vector<float> mip;

  const float* level(int frame, int lvl) const {
    return mip.data() + size_t(frame) * size_t(kMipFloatsPerFrame) + size_t(kLevelOffsets[lvl]);
  }
  float level0(int frame, int i) const { return level(frame, 0)[size_t(i)]; }
  size_t mip_bytes() const { return mip.size() * sizeof(float); }
};

struct MipSelection {
  int lo = 0;
  int hi = 0;
  float mix_hi = 0.0f;
};

inline MipSelection mip_selection(float abs_inc) {
  if (!(abs_inc > 0.0f)) return MipSelection{};
  const float u = math::log2(abs_inc) + 11.0f;
  if (!(u > 0.0f)) return MipSelection{};
  const float m = math::floor(u);
  const float frac = u - m;
  int a = int(m) + 1;
  if (a >= 10) return MipSelection{10, 10, 0.0f};
  if (frac < 0.5f) return MipSelection{a, a, 0.0f};
  return MipSelection{a, a + 1, (frac - 0.5f) * 2.0f};
}

PMO_WTREF_HOT void mip_selection4(f4 abs_inc, int* lo, int* hi, float* mix) {
  const f4 zero(0.0f);
  const f4 ten(10.0f);
  if (none(~(abs_inc >= f4(0.251f)))) {
    for (int l = 0; l < 4; ++l) {
      lo[l] = 10;
      hi[l] = 10;
      mix[l] = 0.0f;
    }
    return;
  }
  const m4 positive = abs_inc > zero;
  const f4 safe = select(positive, abs_inc, f4(1.0f));
  const simde__m128i bits = simde_mm_castps_si128(safe.v);
  const simde__m128i exponent = simde_mm_and_si128(simde_mm_srli_epi32(bits, 23),
                                                    simde_mm_set1_epi32(0xff));
  const f4 a_f = f4(simde_mm_cvtepi32_ps(exponent)) - f4(115.0f);
  const f4 mantissa(simde_mm_castsi128_ps(simde_mm_or_si128(
      simde_mm_and_si128(bits, simde_mm_set1_epi32(0x007fffff)), simde_mm_set1_epi32(0x3f800000))));
  const f4 r = (mantissa - f4(1.0f)) / (mantissa + f4(1.0f));
  const f4 r2 = r * r;
  const f4 q = r + r * r2 * (f4(1.0f / 3.0f) + r2 * (f4(1.0f / 5.0f) + r2 * f4(1.0f / 7.0f)));
  const f4 frac = q * f4(2.8853900817779268f);
  const m4 cap = abs_inc >= f4(0.25f);
  const m4 active = positive & ~cap & (abs_inc > f4(0.00048828125f));
  const m4 high = frac >= f4(0.5f);
  const f4 lo_f = select(cap, ten, select(active, a_f, zero));
  const f4 hi_f = select(cap, ten,
                         select(active, select(high, a_f + f4(1.0f), a_f), zero));
  const f4 mix_f = select(active & high, (frac - f4(0.5f)) * f4(2.0f), zero);
  alignas(16) int32_t lo_i[4];
  alignas(16) int32_t hi_i[4];
  simde_mm_store_si128(reinterpret_cast<simde__m128i*>(lo_i), simde_mm_cvttps_epi32(lo_f.v));
  simde_mm_store_si128(reinterpret_cast<simde__m128i*>(hi_i), simde_mm_cvttps_epi32(hi_f.v));
  for (int l = 0; l < 4; ++l) {
    lo[l] = lo_i[l];
    hi[l] = hi_i[l];
  }
  mix_f.store(mix);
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

inline float hermite_read(const float* table, int size, float phase) {
  const float x = phase * float(size);
  int i = int(math::floor(x));
  const float f = x - float(i);
  const int mask = size - 1;
  const float xm1 = table[size_t((i - 1) & mask)];
  const float x0 = table[size_t(i & mask)];
  const float x1 = table[size_t((i + 1) & mask)];
  const float x2 = table[size_t((i + 2) & mask)];
  const float c = (x1 - xm1) * 0.5f;
  const float v = x0 - x1;
  const float w = c + v;
  const float a_ = w + v + (x2 - x0) * 0.5f;
  const float b_neg = w + a_;
  return (((a_ * f) - b_neg) * f + c) * f + x0;
}

PMO_WTREF_HOT f4 smootherstep4(f4 t) {
  return t * t * t * (t * (t * f4(6.0f) - f4(15.0f)) + f4(10.0f));
}

PMO_WTREF_HOT f4 warp_phase4(int model, f4 amount, f4 p) {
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

PMO_WTREF_HOT f4 warp_phase_clean4(int model, f4 amount, f4 p, f4 inc) {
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

PMO_WTREF_HOT f4 hermite_read4(const float* table, int size, f4 phase);

PMO_WTREF_HOT f4 hermite_gather_row(const float* table, int size, int i) {
  alignas(16) float tmp[4];
  const int mask = size - 1;
  tmp[0] = table[size_t((i - 1) & mask)];
  tmp[1] = table[size_t(i & mask)];
  tmp[2] = table[size_t((i + 1) & mask)];
  tmp[3] = table[size_t((i + 2) & mask)];
  return f4::load(tmp);
}

PMO_WTREF_HOT bool hermite_interior(int i, int size) { return i >= 1 && i + 2 < size; }

PMO_WTREF_HOT f4 hermite_eval(f4 x, f4 fl, f4 xm1, f4 x0, f4 x1, f4 x2) {
  const f4 f = x - fl;
  const f4 c = (x1 - xm1) * f4(0.5f);
  const f4 v = x0 - x1;
  const f4 w = c + v;
  const f4 a_ = w + v + (x2 - x0) * f4(0.5f);
  const f4 b_neg = w + a_;
  return (((a_ * f) - b_neg) * f + c) * f + x0;
}

PMO_WTREF_HOT f4 hermite_read_tables4(const float* const* tables, const int* sizes, f4 phase) {
  alignas(16) float sizes_f[4];
  for (int l = 0; l < 4; ++l) sizes_f[l] = float(sizes[l]);
  const f4 x = phase * f4::load(sizes_f);
  const f4 fl = pmo::floor(x);
  alignas(16) int32_t idx[4];
  simde_mm_store_si128(reinterpret_cast<simde__m128i*>(idx), simde_mm_cvttps_epi32(fl.v));
  const int i0 = idx[0], i1 = idx[1], i2 = idx[2], i3 = idx[3];
  f4 r0, r1, r2, r3;
  if (hermite_interior(i0, sizes[0]) && hermite_interior(i1, sizes[1]) &&
      hermite_interior(i2, sizes[2]) && hermite_interior(i3, sizes[3])) {
    r0 = f4::load(tables[0] + (i0 - 1));
    r1 = f4::load(tables[1] + (i1 - 1));
    r2 = f4::load(tables[2] + (i2 - 1));
    r3 = f4::load(tables[3] + (i3 - 1));
  } else {
    r0 = hermite_gather_row(tables[0], sizes[0], i0);
    r1 = hermite_gather_row(tables[1], sizes[1], i1);
    r2 = hermite_gather_row(tables[2], sizes[2], i2);
    r3 = hermite_gather_row(tables[3], sizes[3], i3);
  }
  const f4 t0(simde_mm_unpacklo_ps(r0.v, r1.v));
  const f4 t2(simde_mm_unpackhi_ps(r0.v, r1.v));
  const f4 t1(simde_mm_unpacklo_ps(r2.v, r3.v));
  const f4 t3(simde_mm_unpackhi_ps(r2.v, r3.v));
  const f4 xm1(simde_mm_movelh_ps(t0.v, t1.v));
  const f4 x0(simde_mm_movehl_ps(t1.v, t0.v));
  const f4 x1(simde_mm_movelh_ps(t2.v, t3.v));
  const f4 x2(simde_mm_movehl_ps(t3.v, t2.v));
  return hermite_eval(x, fl, xm1, x0, x1, x2);
}

PMO_WTREF_HOT f4 hermite_read_lanes4(const float* const* tables, const int* sizes, f4 phase) {
  if (tables[0] == tables[1] && tables[1] == tables[2] && tables[2] == tables[3] &&
      sizes[0] == sizes[1] && sizes[1] == sizes[2] && sizes[2] == sizes[3])
    return hermite_read4(tables[0], sizes[0], phase);
  return hermite_read_tables4(tables, sizes, phase);
}

PMO_WTREF_HOT f4 read_frame_clean_lanes4(const WavetableData& data, int frame, const int* lvl_lo,
                                  const int* lvl_hi, const float* mix, f4 warped) {
  const float* lo_tables[4];
  int lo_sizes[4];
  const float* hi_tables[4];
  int hi_sizes[4];
  float mix_l[4];
  bool need[4];
  bool any_hi = false;
  for (int l = 0; l < 4; ++l) {
    lo_tables[l] = data.level(frame, lvl_lo[l]);
    lo_sizes[l] = kLevelSizes[lvl_lo[l]];
    mix_l[l] = mix[l];
    need[l] = mix[l] > 0.0f && lvl_hi[l] != lvl_lo[l];
    any_hi = any_hi || need[l];
  }
  const f4 lo = hermite_read_lanes4(lo_tables, lo_sizes, warped);
  if (!any_hi) return lo;
  for (int l = 0; l < 4; ++l) {
    hi_tables[l] = data.level(frame, lvl_hi[l]);
    hi_sizes[l] = kLevelSizes[lvl_hi[l]];
  }
  const f4 hi = hermite_read_lanes4(hi_tables, hi_sizes, warped);
  const m4 mask(need[0], need[1], need[2], need[3]);
  return select(mask, lo + (hi - lo) * f4::load(mix_l), lo);
}

PMO_WTREF_HOT f4 hermite_read4(const float* table, int size, f4 phase) {
  const f4 x = phase * f4(float(size));
  const f4 fl = pmo::floor(x);
  alignas(16) int32_t idx[4];
  simde_mm_store_si128(reinterpret_cast<simde__m128i*>(idx), simde_mm_cvttps_epi32(fl.v));
  const int i0 = idx[0], i1 = idx[1], i2 = idx[2], i3 = idx[3];
  f4 r0, r1, r2, r3;
  if (hermite_interior(i0, size) && hermite_interior(i1, size) &&
      hermite_interior(i2, size) && hermite_interior(i3, size)) {
    r0 = f4::load(table + (i0 - 1));
    r1 = f4::load(table + (i1 - 1));
    r2 = f4::load(table + (i2 - 1));
    r3 = f4::load(table + (i3 - 1));
  } else {
    r0 = hermite_gather_row(table, size, i0);
    r1 = hermite_gather_row(table, size, i1);
    r2 = hermite_gather_row(table, size, i2);
    r3 = hermite_gather_row(table, size, i3);
  }
  const f4 t0(simde_mm_unpacklo_ps(r0.v, r1.v));
  const f4 t2(simde_mm_unpackhi_ps(r0.v, r1.v));
  const f4 t1(simde_mm_unpacklo_ps(r2.v, r3.v));
  const f4 t3(simde_mm_unpackhi_ps(r2.v, r3.v));
  const f4 xm1(simde_mm_movelh_ps(t0.v, t1.v));
  const f4 x0(simde_mm_movehl_ps(t1.v, t0.v));
  const f4 x1(simde_mm_movelh_ps(t2.v, t3.v));
  const f4 x2(simde_mm_movehl_ps(t3.v, t2.v));
  return hermite_eval(x, fl, xm1, x0, x1, x2);
}
inline float linear_read(const float* table, int size, float phase) {
  const float x = phase * float(size);
  int i = int(floor_f(x));
  const float f = x - float(i);
  const int mask = size - 1;
  const float a_ = table[size_t(i & mask)];
  const float b_ = table[size_t((i + 1) & mask)];
  return a_ + (b_ - a_) * f;
}

inline constexpr float kInvSqrtUnison[7] = {1.0f,
                                            0.7071067811865476f,
                                            0.5773502691896258f,
                                            0.5f,
                                            0.4472135954999579f,
                                            0.4082482904638631f,
                                            0.3779644730092272f};

#if defined(PMO_WTREF_HAS_AVX2)
inline constexpr std::array<float, 8> f8_splat(float v) {
  return {v, v, v, v, v, v, v, v};
}

inline constexpr std::array<std::array<float, 8>, 6> f8_kA = {
    f8_splat(pmo::dsp::halfband_detail::kA[0]), f8_splat(pmo::dsp::halfband_detail::kA[1]),
    f8_splat(pmo::dsp::halfband_detail::kA[2]), f8_splat(pmo::dsp::halfband_detail::kA[3]),
    f8_splat(pmo::dsp::halfband_detail::kA[4]), f8_splat(pmo::dsp::halfband_detail::kA[5])};
inline constexpr std::array<std::array<float, 8>, 6> f8_kB = {
    f8_splat(pmo::dsp::halfband_detail::kB[0]), f8_splat(pmo::dsp::halfband_detail::kB[1]),
    f8_splat(pmo::dsp::halfband_detail::kB[2]), f8_splat(pmo::dsp::halfband_detail::kB[3]),
    f8_splat(pmo::dsp::halfband_detail::kB[4]), f8_splat(pmo::dsp::halfband_detail::kB[5])};

struct alignas(32) Squeeze7AvxState {
  alignas(32) float ax[4][6][8] = {};
  alignas(32) float ay[4][6][8] = {};
  alignas(32) float bx[4][6][8] = {};
  alignas(32) float by[4][6][8] = {};
  alignas(32) float pb[4][8] = {};
  alignas(32) float lps1[4][8] = {};
  alignas(32) float lps2[4][8] = {};
  alignas(32) float prev_read[8] = {};
  alignas(32) float peak_slope[8] = {};
  alignas(32) float have_prev[8] = {};
  alignas(32) float hold_left[8] = {};
};

PMO_WTREF_AVX2 __m256 f8_select(__m256 m, __m256 t, __m256 f) { return _mm256_blendv_ps(f, t, m); }
PMO_WTREF_AVX2 __m256 f8_gt(__m256 a, __m256 b) {
  return _mm256_cmp_ps(a, b, _CMP_GT_OQ);
}
PMO_WTREF_AVX2 __m256 f8_ge(__m256 a, __m256 b) {
  return _mm256_cmp_ps(a, b, _CMP_GE_OQ);
}
PMO_WTREF_AVX2 __m256 f8_lt(__m256 a, __m256 b) {
  return _mm256_cmp_ps(a, b, _CMP_LT_OQ);
}
PMO_WTREF_AVX2 __m256 f8_abs(__m256 a) {
  return _mm256_andnot_ps(_mm256_set1_ps(-0.0f), a);
}

PMO_WTREF_AVX2 __m256 f8_sin_reduce(__m256 r) {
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

PMO_WTREF_AVX2 __m256 f8_sin_poly(__m256 arg) {
  const __m256 y2 = _mm256_mul_ps(arg, arg);
  __m256 p = _mm256_set1_ps(float(1.0 / 6227020800.0));
  p = _mm256_add_ps(_mm256_mul_ps(p, y2), _mm256_set1_ps(float(-1.0 / 39916800.0)));
  p = _mm256_add_ps(_mm256_mul_ps(p, y2), _mm256_set1_ps(float(1.0 / 362880.0)));
  p = _mm256_add_ps(_mm256_mul_ps(p, y2), _mm256_set1_ps(float(-1.0 / 5040.0)));
  p = _mm256_add_ps(_mm256_mul_ps(p, y2), _mm256_set1_ps(float(1.0 / 120.0)));
  p = _mm256_add_ps(_mm256_mul_ps(p, y2), _mm256_set1_ps(float(-1.0 / 6.0)));
  p = _mm256_add_ps(_mm256_mul_ps(p, y2), _mm256_set1_ps(1.0f));
  return _mm256_mul_ps(p, arg);
}

PMO_WTREF_AVX2 __m256 f8_sin_unit(__m256 r) {
  return f8_sin_poly(f8_sin_reduce(r));
}

PMO_WTREF_AVX2 __m256 f8_frac_off(__m256d rd0, __m256d rd1, __m256d o0, __m256d o1) {
  const __m256d d0 = _mm256_add_pd(rd0, o0);
  const __m256d d1 = _mm256_add_pd(rd1, o1);
  const __m256d r0 = _mm256_sub_pd(d0, _mm256_floor_pd(d0));
  const __m256d r1 = _mm256_sub_pd(d1, _mm256_floor_pd(d1));
  const __m128 f0 = _mm256_cvtpd_ps(r0);
  const __m128 f1 = _mm256_cvtpd_ps(r1);
  return _mm256_insertf128_ps(_mm256_castps128_ps256(f0), f1, 1);
}

PMO_WTREF_AVX2 __m256 f8_hermite_eval(__m256 x, __m256 fl, __m256 xm1, __m256 x0, __m256 x1,
                                   __m256 x2) {
  const __m256 f = _mm256_sub_ps(x, fl);
  const __m256 c = _mm256_mul_ps(_mm256_sub_ps(x1, xm1), _mm256_set1_ps(0.5f));
  const __m256 v = _mm256_sub_ps(x0, x1);
  const __m256 w = _mm256_add_ps(c, v);
  const __m256 a_ = _mm256_add_ps(
      _mm256_add_ps(w, v), _mm256_mul_ps(_mm256_sub_ps(x2, x0), _mm256_set1_ps(0.5f)));
  const __m256 b_neg = _mm256_add_ps(w, a_);
  __m256 r = _mm256_sub_ps(_mm256_mul_ps(a_, f), b_neg);
  r = _mm256_add_ps(_mm256_mul_ps(r, f), c);
  return _mm256_add_ps(_mm256_mul_ps(r, f), x0);
}

PMO_WTREF_AVX2 __m256 f8_hermite_padded(const float* table, int size, __m256 phase) {
  const __m256 x = _mm256_mul_ps(phase, _mm256_set1_ps(float(size)));
  const __m256i idxv = _mm256_cvttps_epi32(x);
  const __m256 fl = _mm256_cvtepi32_ps(idxv);
  const __m128i lo = _mm256_castsi256_si128(idxv);
  const __m128i hi = _mm256_extracti128_si256(idxv, 1);
  const uint64_t q0 = uint64_t(_mm_cvtsi128_si64(lo));
  const uint64_t q1 = uint64_t(_mm_extract_epi64(lo, 1));
  const uint64_t q2 = uint64_t(_mm_cvtsi128_si64(hi));
  const uint64_t q3 = uint64_t(_mm_extract_epi64(hi, 1));
  const uint32_t i0 = uint32_t(q0);
  const uint32_t i1 = uint32_t(q0 >> 32);
  const uint32_t i2 = uint32_t(q1);
  const uint32_t i3 = uint32_t(q1 >> 32);
  const uint32_t i4 = uint32_t(q2);
  const uint32_t i5 = uint32_t(q2 >> 32);
  const uint32_t i6 = uint32_t(q3);
  const uint32_t i7 = uint32_t(q3 >> 32);
  const float* base = table - 1;
  const __m128 r0 = _mm_loadu_ps(base + i0);
  const __m128 r1 = _mm_loadu_ps(base + i1);
  const __m128 r2 = _mm_loadu_ps(base + i2);
  const __m128 r3 = _mm_loadu_ps(base + i3);
  const __m128 r4 = _mm_loadu_ps(base + i4);
  const __m128 r5 = _mm_loadu_ps(base + i5);
  const __m128 r6 = _mm_loadu_ps(base + i6);
  const __m128 r7 = _mm_loadu_ps(base + i7);
  const __m256 p0 = _mm256_insertf128_ps(_mm256_castps128_ps256(r0), r4, 1);
  const __m256 p1 = _mm256_insertf128_ps(_mm256_castps128_ps256(r1), r5, 1);
  const __m256 p2 = _mm256_insertf128_ps(_mm256_castps128_ps256(r2), r6, 1);
  const __m256 p3 = _mm256_insertf128_ps(_mm256_castps128_ps256(r3), r7, 1);
  const __m256 t0 = _mm256_unpacklo_ps(p0, p1);
  const __m256 t2 = _mm256_unpackhi_ps(p0, p1);
  const __m256 t1 = _mm256_unpacklo_ps(p2, p3);
  const __m256 t3 = _mm256_unpackhi_ps(p2, p3);
  const __m256 xm1 = _mm256_shuffle_ps(t0, t1, _MM_SHUFFLE(1, 0, 1, 0));
  const __m256 x0 = _mm256_shuffle_ps(t0, t1, _MM_SHUFFLE(3, 2, 3, 2));
  const __m256 x1 = _mm256_shuffle_ps(t2, t3, _MM_SHUFFLE(1, 0, 1, 0));
  const __m256 x2 = _mm256_shuffle_ps(t2, t3, _MM_SHUFFLE(3, 2, 3, 2));
  return f8_hermite_eval(x, fl, xm1, x0, x1, x2);
}

PMO_WTREF_AVX2_NOINLINE inline void f8_hermite_16(const float* table, const __m256* warped, __m256* subs) {
  for (int j = 0; j < 16; ++j) subs[j] = f8_hermite_padded(table, kFrameSize, warped[j]);
}

PMO_WTREF_AVX2 __m256 f8_hermite_same(const float* table, int size, __m256 phase) {
  const __m256 x = _mm256_mul_ps(phase, _mm256_set1_ps(float(size)));
  const __m256 fl = _mm256_floor_ps(x);
  const __m256i idxv = _mm256_cvttps_epi32(fl);
  alignas(32) int32_t idx[8];
  _mm256_store_si256(reinterpret_cast<__m256i*>(idx), idxv);
  const __m256i ok = _mm256_and_si256(
      _mm256_cmpgt_epi32(idxv, _mm256_setzero_si256()),
      _mm256_cmpgt_epi32(_mm256_set1_epi32(size - 2), idxv));
  if (_mm256_movemask_ps(_mm256_castsi256_ps(ok)) == 0xFF) {
    const __m128 r0 = _mm_loadu_ps(table + (idx[0] - 1));
    const __m128 r1 = _mm_loadu_ps(table + (idx[1] - 1));
    const __m128 r2 = _mm_loadu_ps(table + (idx[2] - 1));
    const __m128 r3 = _mm_loadu_ps(table + (idx[3] - 1));
    const __m128 r4 = _mm_loadu_ps(table + (idx[4] - 1));
    const __m128 r5 = _mm_loadu_ps(table + (idx[5] - 1));
    const __m128 r6 = _mm_loadu_ps(table + (idx[6] - 1));
    const __m128 r7 = _mm_loadu_ps(table + (idx[7] - 1));
    const __m256 p0 = _mm256_insertf128_ps(_mm256_castps128_ps256(r0), r4, 1);
    const __m256 p1 = _mm256_insertf128_ps(_mm256_castps128_ps256(r1), r5, 1);
    const __m256 p2 = _mm256_insertf128_ps(_mm256_castps128_ps256(r2), r6, 1);
    const __m256 p3 = _mm256_insertf128_ps(_mm256_castps128_ps256(r3), r7, 1);
    const __m256 t0 = _mm256_unpacklo_ps(p0, p1);
    const __m256 t2 = _mm256_unpackhi_ps(p0, p1);
    const __m256 t1 = _mm256_unpacklo_ps(p2, p3);
    const __m256 t3 = _mm256_unpackhi_ps(p2, p3);
    const __m256 xm1 = _mm256_shuffle_ps(t0, t1, _MM_SHUFFLE(1, 0, 1, 0));
    const __m256 x0 = _mm256_shuffle_ps(t0, t1, _MM_SHUFFLE(3, 2, 3, 2));
    const __m256 x1 = _mm256_shuffle_ps(t2, t3, _MM_SHUFFLE(1, 0, 1, 0));
    const __m256 x2 = _mm256_shuffle_ps(t2, t3, _MM_SHUFFLE(3, 2, 3, 2));
    return f8_hermite_eval(x, fl, xm1, x0, x1, x2);
  }
  const __m128 lo = _mm256_castps256_ps128(phase);
  const __m128 hi = _mm256_extractf128_ps(phase, 1);
  const f4 a = hermite_read4(table, size, f4(lo));
  const f4 b = hermite_read4(table, size, f4(hi));
  return _mm256_insertf128_ps(_mm256_castps128_ps256(a.v), b.v, 1);
}

PMO_WTREF_AVX2 __m256 f8_hermite_tables(const float* const* tables, const int* sizes, __m256 phase) {
  alignas(32) float sizes_f[8];
  for (int l = 0; l < 8; ++l) sizes_f[l] = float(sizes[l]);
  const __m256 x = _mm256_mul_ps(phase, _mm256_load_ps(sizes_f));
  const __m256 fl = _mm256_floor_ps(x);
  alignas(32) int32_t idx[8];
  _mm256_store_si256(reinterpret_cast<__m256i*>(idx), _mm256_cvttps_epi32(fl));
  alignas(32) float m1[8], v0[8], v1[8], v2[8];
  for (int l = 0; l < 8; ++l) {
    const float* t = tables[l];
    const int mask = sizes[l] - 1;
    const int i = idx[l];
    m1[l] = t[(i - 1) & mask];
    v0[l] = t[i & mask];
    v1[l] = t[(i + 1) & mask];
    v2[l] = t[(i + 2) & mask];
  }
  return f8_hermite_eval(x, fl, _mm256_load_ps(m1), _mm256_load_ps(v0), _mm256_load_ps(v1),
                         _mm256_load_ps(v2));
}

PMO_WTREF_AVX2 __m256 f8_read_frame_clean(const WavetableData& data, int frame, const int* lvl_lo,
                                       const int* lvl_hi, const float* mix, __m256 warped) {
  const float* lo_tables[8];
  int lo_sizes[8];
  float mix_l[8];
  bool need[8];
  bool any_hi = false;
  bool same = true;
  for (int l = 0; l < 8; ++l) {
    lo_tables[l] = data.level(frame, lvl_lo[l]);
    lo_sizes[l] = kLevelSizes[lvl_lo[l]];
    mix_l[l] = mix[l];
    need[l] = mix[l] > 0.0f && lvl_hi[l] != lvl_lo[l];
    any_hi = any_hi || need[l];
    same = same && lo_tables[l] == lo_tables[0] && lo_sizes[l] == lo_sizes[0];
  }
  const __m256 lo = same ? f8_hermite_same(lo_tables[0], lo_sizes[0], warped)
                         : f8_hermite_tables(lo_tables, lo_sizes, warped);
  if (!any_hi) return lo;
  const float* hi_tables[8];
  int hi_sizes[8];
  alignas(32) float mask_f[8];
  for (int l = 0; l < 8; ++l) {
    hi_tables[l] = data.level(frame, lvl_hi[l]);
    hi_sizes[l] = kLevelSizes[lvl_hi[l]];
    mask_f[l] = need[l] ? -1.0f : 0.0f;
  }
  const __m256 hi = f8_hermite_tables(hi_tables, hi_sizes, warped);
  const __m256 mask = _mm256_load_ps(mask_f);
  const __m256 mixv = _mm256_loadu_ps(mix_l);
  return f8_select(mask, _mm256_add_ps(lo, _mm256_mul_ps(_mm256_sub_ps(hi, lo), mixv)), lo);
}

PMO_WTREF_AVX2 bool f8_mip_selection(__m256 abs_inc, int* lo, int* hi, float* mix) {
  const __m256 zero = _mm256_setzero_ps();
  const __m256 ten = _mm256_set1_ps(10.0f);
  if (_mm256_movemask_ps(_mm256_cmp_ps(abs_inc, _mm256_set1_ps(0.251f), _CMP_GE_OQ)) == 0xFF) {
    return true;
  }
  const __m256 positive = f8_gt(abs_inc, zero);
  const __m256 safe = f8_select(positive, abs_inc, _mm256_set1_ps(1.0f));
  const __m256i bits = _mm256_castps_si256(safe);
  const __m256i exponent = _mm256_and_si256(_mm256_srli_epi32(bits, 23), _mm256_set1_epi32(0xff));
  const __m256 a_f = _mm256_sub_ps(_mm256_cvtepi32_ps(exponent), _mm256_set1_ps(115.0f));
  const __m256i mant = _mm256_or_si256(_mm256_and_si256(bits, _mm256_set1_epi32(0x007fffff)),
                                      _mm256_set1_epi32(0x3f800000));
  const __m256 m = _mm256_castsi256_ps(mant);
  const __m256 r = _mm256_div_ps(_mm256_sub_ps(m, _mm256_set1_ps(1.0f)),
                                 _mm256_add_ps(m, _mm256_set1_ps(1.0f)));
  const __m256 r2 = _mm256_mul_ps(r, r);
  const __m256 inner = _mm256_add_ps(_mm256_set1_ps(1.0f / 5.0f),
                                     _mm256_mul_ps(r2, _mm256_set1_ps(1.0f / 7.0f)));
  const __m256 outer = _mm256_add_ps(_mm256_set1_ps(1.0f / 3.0f), _mm256_mul_ps(r2, inner));
  const __m256 q = _mm256_add_ps(r, _mm256_mul_ps(_mm256_mul_ps(r, r2), outer));
  const __m256 frac = _mm256_mul_ps(q, _mm256_set1_ps(2.8853900817779268f));
  const __m256 cap = f8_ge(abs_inc, _mm256_set1_ps(0.25f));
  const __m256 active =
      _mm256_and_ps(_mm256_andnot_ps(cap, positive), f8_gt(abs_inc, _mm256_set1_ps(0.00048828125f)));
  const __m256 high = f8_ge(frac, _mm256_set1_ps(0.5f));
  const __m256 lo_f = f8_select(cap, ten, f8_select(active, a_f, zero));
  const __m256 hi_f = f8_select(
      cap, ten,
      f8_select(active, f8_select(high, _mm256_add_ps(a_f, _mm256_set1_ps(1.0f)), a_f), zero));
  const __m256 mix_f = f8_select(
      _mm256_and_ps(active, high),
      _mm256_mul_ps(_mm256_sub_ps(frac, _mm256_set1_ps(0.5f)), _mm256_set1_ps(2.0f)), zero);
  alignas(32) int32_t lo_i[8], hi_i[8];
  _mm256_store_si256(reinterpret_cast<__m256i*>(lo_i), _mm256_cvttps_epi32(lo_f));
  _mm256_store_si256(reinterpret_cast<__m256i*>(hi_i), _mm256_cvttps_epi32(hi_f));
  for (int l = 0; l < 8; ++l) {
    lo[l] = lo_i[l];
    hi[l] = hi_i[l];
  }
  _mm256_storeu_ps(mix, mix_f);
  return false;
}

template <int Pairs>
PMO_WTREF_AVX2_STREAM void f8_down_stream(Squeeze7AvxState& st, int s, const __m256* in, __m256* out,
                                int samples) {
  __m256 syA0 = _mm256_load_ps(&st.ay[s][0][0]);
  __m256 syA1 = _mm256_load_ps(&st.ay[s][1][0]);
  __m256 syA2 = _mm256_load_ps(&st.ay[s][2][0]);
  __m256 syA3 = _mm256_load_ps(&st.ay[s][3][0]);
  __m256 syA4 = _mm256_load_ps(&st.ay[s][4][0]);
  __m256 syA5 = _mm256_load_ps(&st.ay[s][5][0]);
  __m256 syB0 = _mm256_load_ps(&st.by[s][0][0]);
  __m256 syB1 = _mm256_load_ps(&st.by[s][1][0]);
  __m256 syB2 = _mm256_load_ps(&st.by[s][2][0]);
  __m256 syB3 = _mm256_load_ps(&st.by[s][3][0]);
  __m256 syB4 = _mm256_load_ps(&st.by[s][4][0]);
  __m256 syB5 = _mm256_load_ps(&st.by[s][5][0]);
  const int total = samples * Pairs;
  const __m256 first_ax = _mm256_load_ps(&st.ax[s][0][0]);
  const __m256 first_bx = _mm256_load_ps(&st.bx[s][0][0]);
  const __m256* const first_in = in;
  __m256 prev_b = _mm256_load_ps(&st.pb[s][0]);
#pragma GCC unroll 1
  for (int g = 0; g < total; ++g) {
    {
      __m256 x = first_in[2 * g];
      __m256 old = g == 0 ? first_ax : first_in[2 * g - 2];
      {
        const __m256 t = syA0;
        x = _mm256_add_ps(_mm256_mul_ps(_mm256_sub_ps(x, t), _mm256_load_ps(f8_kA[0].data())), old);
        syA0 = x;
        old = t;
      }
      {
        const __m256 t = syA1;
        x = _mm256_add_ps(_mm256_mul_ps(_mm256_sub_ps(x, t), _mm256_load_ps(f8_kA[1].data())), old);
        syA1 = x;
        old = t;
      }
      {
        const __m256 t = syA2;
        x = _mm256_add_ps(_mm256_mul_ps(_mm256_sub_ps(x, t), _mm256_load_ps(f8_kA[2].data())), old);
        syA2 = x;
        old = t;
      }
      {
        const __m256 t = syA3;
        x = _mm256_add_ps(_mm256_mul_ps(_mm256_sub_ps(x, t), _mm256_load_ps(f8_kA[3].data())), old);
        syA3 = x;
        old = t;
      }
      {
        const __m256 t = syA4;
        x = _mm256_add_ps(_mm256_mul_ps(_mm256_sub_ps(x, t), _mm256_load_ps(f8_kA[4].data())), old);
        syA4 = x;
        old = t;
      }
      {
        const __m256 t = syA5;
        x = _mm256_add_ps(_mm256_mul_ps(_mm256_sub_ps(x, t), _mm256_load_ps(f8_kA[5].data())), old);
        syA5 = x;
        old = t;
      }
      out[g] = x;
    }
    {
      __m256 x = first_in[2 * g + 1];
      __m256 old = g == 0 ? first_bx : first_in[2 * g - 1];
      {
        const __m256 t = syB0;
        x = _mm256_add_ps(_mm256_mul_ps(_mm256_sub_ps(x, t), _mm256_load_ps(f8_kB[0].data())), old);
        syB0 = x;
        old = t;
      }
      {
        const __m256 t = syB1;
        x = _mm256_add_ps(_mm256_mul_ps(_mm256_sub_ps(x, t), _mm256_load_ps(f8_kB[1].data())), old);
        syB1 = x;
        old = t;
      }
      {
        const __m256 t = syB2;
        x = _mm256_add_ps(_mm256_mul_ps(_mm256_sub_ps(x, t), _mm256_load_ps(f8_kB[2].data())), old);
        syB2 = x;
        old = t;
      }
      {
        const __m256 t = syB3;
        x = _mm256_add_ps(_mm256_mul_ps(_mm256_sub_ps(x, t), _mm256_load_ps(f8_kB[3].data())), old);
        syB3 = x;
        old = t;
      }
      {
        const __m256 t = syB4;
        x = _mm256_add_ps(_mm256_mul_ps(_mm256_sub_ps(x, t), _mm256_load_ps(f8_kB[4].data())), old);
        syB4 = x;
        old = t;
      }
      {
        const __m256 t = syB5;
        x = _mm256_add_ps(_mm256_mul_ps(_mm256_sub_ps(x, t), _mm256_load_ps(f8_kB[5].data())), old);
        syB5 = x;
        old = t;
      }
      const __m256 aout = out[g];
      out[g] = _mm256_mul_ps(_mm256_add_ps(aout, prev_b), _mm256_set1_ps(0.5f));
      prev_b = x;
    }
  }
  _mm256_store_ps(&st.ay[s][0][0], syA0);
  _mm256_store_ps(&st.ay[s][1][0], syA1);
  _mm256_store_ps(&st.ay[s][2][0], syA2);
  _mm256_store_ps(&st.ay[s][3][0], syA3);
  _mm256_store_ps(&st.ay[s][4][0], syA4);
  _mm256_store_ps(&st.ay[s][5][0], syA5);
  _mm256_store_ps(&st.by[s][0][0], syB0);
  _mm256_store_ps(&st.by[s][1][0], syB1);
  _mm256_store_ps(&st.by[s][2][0], syB2);
  _mm256_store_ps(&st.by[s][3][0], syB3);
  _mm256_store_ps(&st.by[s][4][0], syB4);
  _mm256_store_ps(&st.by[s][5][0], syB5);
  _mm256_store_ps(&st.ax[s][0][0], first_in[2 * total - 2]);
  _mm256_store_ps(&st.bx[s][0][0], first_in[2 * total - 1]);
  _mm256_store_ps(&st.pb[s][0], prev_b);
}

PMO_WTREF_AVX2_NOINLINE inline void f8_lowpass_stream(Squeeze7AvxState& st, const __m256* lb0,
                                               const __m256* lb1, const __m256* lb2,
                                               const __m256* la1, const __m256* la2,
                                               const __m256* in, float* out, int ns) {
  __m256 p1[4];
  __m256 p2[4];
  for (int s = 0; s < 4; ++s) {
    p1[s] = _mm256_load_ps(&st.lps1[s][0]);
    p2[s] = _mm256_load_ps(&st.lps2[s][0]);
  }
  for (int i = 0; i < ns; ++i) {
    __m256 x = in[i];
    for (int s = 0; s < 4; ++s) {
      const __m256 y = _mm256_add_ps(_mm256_mul_ps(lb0[s], x), p1[s]);
      const __m256 s1 = _mm256_add_ps(
          _mm256_sub_ps(_mm256_mul_ps(lb1[s], x), _mm256_mul_ps(la1[s], y)), p2[s]);
      p2[s] = _mm256_sub_ps(_mm256_mul_ps(lb2[s], x), _mm256_mul_ps(la2[s], y));
      p1[s] = s1;
      x = y;
    }
    __m256 value = _mm256_min_ps(_mm256_set1_ps(1.5f), _mm256_max_ps(_mm256_set1_ps(-1.5f), x));
    alignas(32) float vals[8];
    _mm256_store_ps(vals, value);
    float sum = 0.0f;
    for (int v = 0; v < 7; ++v) sum += vals[v];
    out[i] = sum * kInvSqrtUnison[6];
  }
  for (int s = 0; s < 4; ++s) {
    _mm256_store_ps(&st.lps1[s][0], p1[s]);
    _mm256_store_ps(&st.lps2[s][0], p2[s]);
  }
}

#endif

inline float read_frame_clean(const WavetableData& data, int frame, int lvl_lo, int lvl_hi,
                              float mix_hi, float warped) {
  const float lo = hermite_read(data.level(frame, lvl_lo), kLevelSizes[lvl_lo], warped);
  if (!(mix_hi > 0.0f) || lvl_hi == lvl_lo) return lo;
  const float hi = hermite_read(data.level(frame, lvl_hi), kLevelSizes[lvl_hi], warped);
  return lo + (hi - lo) * mix_hi;
}

inline float read_frame_raw(const WavetableData& data, int frame, float warped) {
  return linear_read(data.level(frame, 0), kFrameSize, warped);
}

std::shared_ptr<const WavetableData> make_wavetable(const std::vector<std::vector<float>>& frames);
std::shared_ptr<const WavetableData> parse_wt(std::span<const uint8_t> bytes);
std::shared_ptr<const WavetableData> parse_wav(std::span<const uint8_t> bytes, int frame_length);

int16_t pcm16_from_float(float value);
float float_from_pcm16(int16_t value);
std::string base64_encode(std::span<const uint8_t> bytes);
std::vector<uint8_t> base64_decode(std::string_view text);
Json encode_pcm16(const WavetableData& data);

struct FactoryTable {
  const char* name;
  const char* category;
  const char* source;
  int frames;
  int frame_length;
  const int16_t* pcm;
  int generated_kind;
};
std::span<const FactoryTable> factory_tables();

enum GeneratedKind {
  kSineToSaw,
  kSineToSquare,
  kPwm,
  kHarmonicLadder,
  kFormants,
  kSteppedTriangle,
  kSyncSweep
};

inline constexpr int kGeneratedKindCount = kSyncSweep + 1;

std::vector<std::vector<float>> generated_frames(int kind);

inline const char* generated_name(int kind) {
  switch (kind) {
    case kSineToSaw:
      return "sine_to_saw";
    case kSineToSquare:
      return "sine_to_square";
    case kPwm:
      return "pwm";
    case kHarmonicLadder:
      return "harmonic_ladder";
    case kFormants:
      return "formants";
    case kSteppedTriangle:
      return "stepped_triangle";
    case kSyncSweep:
      return "sync_sweep";
    default:
      return "sine_to_saw";
  }
}

const char* generated_filename(int kind);
bool write_wt_file(const std::string& path, const std::vector<std::vector<float>>& frames);

__attribute__((noinline)) inline void warp_squeeze_phases(
    const double* rd, const double* step, f4 squeeze_coef, f4* phases) {
  const simde__m128d rd0 = simde_mm_loadu_pd(rd);
  const simde__m128d rd1 = simde_mm_loadu_pd(rd + 2);
  const simde__m128d st0 = simde_mm_loadu_pd(step);
  const simde__m128d st1 = simde_mm_loadu_pd(step + 2);
  for (int j = 0; j < 16; j += 4) {
    const f4 r0 = frac4_pd(rd0, rd1, st0, st1, j);
    const f4 r1 = frac4_pd(rd0, rd1, st0, st1, j + 1);
    const f4 r2 = frac4_pd(rd0, rd1, st0, st1, j + 2);
    const f4 r3 = frac4_pd(rd0, rd1, st0, st1, j + 3);
    const f4 s0 = sin_two_pi_unit(r0);
    const f4 s1 = sin_two_pi_unit(r1);
    const f4 s2 = sin_two_pi_unit(r2);
    const f4 s3 = sin_two_pi_unit(r3);
    phases[j] = r0 - squeeze_coef * s0;
    phases[j + 1] = r1 - squeeze_coef * s1;
    phases[j + 2] = r2 - squeeze_coef * s2;
    phases[j + 3] = r3 - squeeze_coef * s3;
  }
}

inline f4 f4_set_lane(f4 dst, int lane, float v) {
  alignas(16) float t[4];
  dst.store(t);
  t[lane] = v;
  return f4::load(t);
}

inline f4 f4_copy_lane(f4 dst, int to, f4 src, int from) {
  alignas(16) float s[4];
  src.store(s);
  return f4_set_lane(dst, to, s[from]);
}

struct HalfbandVec {
  f4 ax1[6];
  f4 ay1[6];
  f4 bx1[6];
  f4 by1[6];
  f4 prev_b;

  void reset() {
    for (int i = 0; i < 6; ++i) {
      ax1[i] = f4(0.0f);
      ay1[i] = f4(0.0f);
      bx1[i] = f4(0.0f);
      by1[i] = f4(0.0f);
    }
    prev_b = f4(0.0f);
  }
  f4 process(f4 first, f4 second) {
    const f4 yb = prev_b;
    f4 xa = first;
    f4 xb = second;
    f4 ya;
    f4 y;
    ya = ax1[0] + (xa - ay1[0]) * f4(pmo::dsp::halfband_detail::kA[0]);
    ax1[0] = xa;
    ay1[0] = ya;
    xa = ya;
    y = bx1[0] + (xb - by1[0]) * f4(pmo::dsp::halfband_detail::kB[0]);
    bx1[0] = xb;
    by1[0] = y;
    xb = y;
    ya = ax1[1] + (xa - ay1[1]) * f4(pmo::dsp::halfband_detail::kA[1]);
    ax1[1] = xa;
    ay1[1] = ya;
    xa = ya;
    y = bx1[1] + (xb - by1[1]) * f4(pmo::dsp::halfband_detail::kB[1]);
    bx1[1] = xb;
    by1[1] = y;
    xb = y;
    ya = ax1[2] + (xa - ay1[2]) * f4(pmo::dsp::halfband_detail::kA[2]);
    ax1[2] = xa;
    ay1[2] = ya;
    xa = ya;
    y = bx1[2] + (xb - by1[2]) * f4(pmo::dsp::halfband_detail::kB[2]);
    bx1[2] = xb;
    by1[2] = y;
    xb = y;
    ya = ax1[3] + (xa - ay1[3]) * f4(pmo::dsp::halfband_detail::kA[3]);
    ax1[3] = xa;
    ay1[3] = ya;
    xa = ya;
    y = bx1[3] + (xb - by1[3]) * f4(pmo::dsp::halfband_detail::kB[3]);
    bx1[3] = xb;
    by1[3] = y;
    xb = y;
    ya = ax1[4] + (xa - ay1[4]) * f4(pmo::dsp::halfband_detail::kA[4]);
    ax1[4] = xa;
    ay1[4] = ya;
    xa = ya;
    y = bx1[4] + (xb - by1[4]) * f4(pmo::dsp::halfband_detail::kB[4]);
    bx1[4] = xb;
    by1[4] = y;
    xb = y;
    ya = ax1[5] + (xa - ay1[5]) * f4(pmo::dsp::halfband_detail::kA[5]);
    ax1[5] = xa;
    ay1[5] = ya;
    xa = ya;
    y = bx1[5] + (xb - by1[5]) * f4(pmo::dsp::halfband_detail::kB[5]);
    bx1[5] = xb;
    by1[5] = y;
    prev_b = y;
    return (xa + yb) * f4(0.5f);
  }
  void copy_lane_from(const HalfbandVec& src, int from, int to) {
    for (int i = 0; i < 6; ++i) {
      ax1[i] = f4_copy_lane(ax1[i], to, src.ax1[i], from);
      ay1[i] = f4_copy_lane(ay1[i], to, src.ay1[i], from);
      bx1[i] = f4_copy_lane(bx1[i], to, src.bx1[i], from);
      by1[i] = f4_copy_lane(by1[i], to, src.by1[i], from);
    }
    prev_b = f4_copy_lane(prev_b, to, src.prev_b, from);
  }
};

struct WavetableState {
  static constexpr int kVoices = 7;
  double phase[8] = {};
  f4 prev_read[2];
  f4 peak_slope[2];
  f4 have_prev[2];
  f4 hold_left[2];
  GateReader gate;
  HalfbandVec down[4][2];
  f4 lp_s1[2][6];
  f4 lp_s2[2][6];
  float lp_b0[6] = {};
  float lp_b1[6] = {};
  float lp_b2[6] = {};
  float lp_a1[6] = {};
  float lp_a2[6] = {};
  bool path_warp = false;
  bool have_out = false;
  bool fade_old_warp = false;
  int fade_left = 0;
  float fade_old_amount = 0.0f;
  float last_warp_amount = 0.0f;
  bool clear_filters = false;
  bool fresh = true;
  int prev_unison = 0;
  int hold_frames = 0;
  float sample_rate = 0.0f;
  float release = 0.0f;
#if defined(PMO_WTREF_HAS_AVX2)
  Squeeze7AvxState avx;
  bool avx_active = false;

  void sync_f4_to_avx() {
    for (int s = 0; s < 4; ++s) {
      for (int g = 0; g < 2; ++g) {
        alignas(16) float t[4];
        down[s][g].ax1[0].store(t);
        for (int l = 0; l < 4; ++l) avx.ax[s][0][g * 4 + l] = t[l];
        for (int l = 0; l < 4; ++l) avx.ax[s][1][g * 4 + l] = t[l];
        for (int i = 0; i < 6; ++i) {
          down[s][g].ay1[i].store(t);
          for (int l = 0; l < 4; ++l) avx.ay[s][i][g * 4 + l] = t[l];
        }
        down[s][g].bx1[0].store(t);
        for (int l = 0; l < 4; ++l) avx.bx[s][0][g * 4 + l] = t[l];
        for (int l = 0; l < 4; ++l) avx.bx[s][1][g * 4 + l] = t[l];
        for (int i = 0; i < 6; ++i) {
          down[s][g].by1[i].store(t);
          for (int l = 0; l < 4; ++l) avx.by[s][i][g * 4 + l] = t[l];
        }
        down[s][g].prev_b.store(t);
        for (int l = 0; l < 4; ++l) avx.pb[s][g * 4 + l] = t[l];
      }
    }
    for (int g = 0; g < 2; ++g) {
      alignas(16) float t[4];
      for (int s = 0; s < 4; ++s) {
        lp_s1[g][s].store(t);
        for (int l = 0; l < 4; ++l) avx.lps1[s][g * 4 + l] = t[l];
        lp_s2[g][s].store(t);
        for (int l = 0; l < 4; ++l) avx.lps2[s][g * 4 + l] = t[l];
      }
      prev_read[g].store(t);
      for (int l = 0; l < 4; ++l) avx.prev_read[g * 4 + l] = t[l];
      peak_slope[g].store(t);
      for (int l = 0; l < 4; ++l) avx.peak_slope[g * 4 + l] = t[l];
      have_prev[g].store(t);
      for (int l = 0; l < 4; ++l) avx.have_prev[g * 4 + l] = t[l];
      hold_left[g].store(t);
      for (int l = 0; l < 4; ++l) avx.hold_left[g * 4 + l] = t[l];
    }
  }

  void sync_avx_to_f4() {
    for (int s = 0; s < 4; ++s) {
      for (int g = 0; g < 2; ++g) {
        alignas(16) float t[4];
        alignas(16) float prev[4];
        for (int l = 0; l < 4; ++l) t[l] = avx.ax[s][0][g * 4 + l];
        down[s][g].ax1[0] = f4::load(t);
        for (int i = 0; i < 6; ++i) {
          for (int l = 0; l < 4; ++l) t[l] = avx.ay[s][i][g * 4 + l];
          down[s][g].ay1[i] = f4::load(t);
          if (i > 0) {
            for (int l = 0; l < 4; ++l) prev[l] = avx.ay[s][i - 1][g * 4 + l];
            down[s][g].ax1[i] = f4::load(prev);
          }
        }
        for (int l = 0; l < 4; ++l) t[l] = avx.bx[s][0][g * 4 + l];
        down[s][g].bx1[0] = f4::load(t);
        for (int i = 0; i < 6; ++i) {
          for (int l = 0; l < 4; ++l) t[l] = avx.by[s][i][g * 4 + l];
          down[s][g].by1[i] = f4::load(t);
          if (i > 0) {
            for (int l = 0; l < 4; ++l) prev[l] = avx.by[s][i - 1][g * 4 + l];
            down[s][g].bx1[i] = f4::load(prev);
          }
        }
        for (int l = 0; l < 4; ++l) t[l] = avx.pb[s][g * 4 + l];
        down[s][g].prev_b = f4::load(t);
      }
    }
    for (int g = 0; g < 2; ++g) {
      alignas(16) float t[4];
      for (int s = 0; s < 4; ++s) {
        for (int l = 0; l < 4; ++l) t[l] = avx.lps1[s][g * 4 + l];
        lp_s1[g][s] = f4::load(t);
        for (int l = 0; l < 4; ++l) t[l] = avx.lps2[s][g * 4 + l];
        lp_s2[g][s] = f4::load(t);
      }
      for (int l = 0; l < 4; ++l) t[l] = avx.prev_read[g * 4 + l];
      prev_read[g] = f4::load(t);
      for (int l = 0; l < 4; ++l) t[l] = avx.peak_slope[g * 4 + l];
      peak_slope[g] = f4::load(t);
      for (int l = 0; l < 4; ++l) t[l] = avx.have_prev[g * 4 + l];
      have_prev[g] = f4::load(t);
      for (int l = 0; l < 4; ++l) t[l] = avx.hold_left[g * 4 + l];
      hold_left[g] = f4::load(t);
    }
  }
#endif

  f4 lowpass_vec(int g, f4 x) {
    for (int s = 0; s < 4; ++s) {
      const f4 y = f4(lp_b0[s]) * x + lp_s1[g][s];
      lp_s1[g][s] = f4(lp_b1[s]) * x - f4(lp_a1[s]) * y + lp_s2[g][s];
      lp_s2[g][s] = f4(lp_b2[s]) * x - f4(lp_a2[s]) * y;
      x = y;
    }
    return x;
  }
  void copy_voice(int from, int to) {
    const int g0 = from / 4;
    const int l0 = from % 4;
    const int g1 = to / 4;
    const int l1 = to % 4;
    phase[to] = phase[from];
    prev_read[g1] = f4_copy_lane(prev_read[g1], l1, prev_read[g0], l0);
    peak_slope[g1] = f4_copy_lane(peak_slope[g1], l1, peak_slope[g0], l0);
    have_prev[g1] = f4_copy_lane(have_prev[g1], l1, have_prev[g0], l0);
    hold_left[g1] = f4_copy_lane(hold_left[g1], l1, hold_left[g0], l0);
    for (int s = 0; s < 4; ++s) down[s][g1].copy_lane_from(down[s][g0], l0, l1);
    for (int s = 0; s < 6; ++s) {
      lp_s1[g1][s] = f4_copy_lane(lp_s1[g1][s], l1, lp_s1[g0][s], l0);
      lp_s2[g1][s] = f4_copy_lane(lp_s2[g1][s], l1, lp_s2[g0][s], l0);
    }
  }
  void prepare_state(float sr) {
    sample_rate = sr > 0.0f ? sr : 48000.0f;
    hold_frames = int(sample_rate * 0.002f);
    if (hold_frames < 1) hold_frames = 1;
    release = 1.0f - math::exp2(-1.0f / (0.00025f * 0.6931471805599453f * sample_rate));
    const float fc = math::min(20000.0f, 0.45f * sample_rate);
    const float k = math::tan_pi(fc / sample_rate);
    const float kk = k * k;
    const float qs[4] = {2.56291545f, 0.89997622f, 0.60134489f, 0.50979558f};
    for (int s = 0; s < 4; ++s) {
      const float norm = 1.0f / (1.0f + k / qs[s] + kk);
      lp_b0[s] = kk * norm;
      lp_b1[s] = 2.0f * lp_b0[s];
      lp_b2[s] = lp_b0[s];
      lp_a1[s] = 2.0f * (kk - 1.0f) * norm;
      lp_a2[s] = (1.0f - k / qs[s] + kk) * norm;
    }
    reset_all();
  }
  void reset_all() {
    for (int v = 0; v < 8; ++v) phase[v] = 0.0;
    for (int g = 0; g < 2; ++g) {
      prev_read[g] = f4(0.0f);
      peak_slope[g] = f4(0.0f);
      have_prev[g] = f4(0.0f);
      hold_left[g] = f4(0.0f);
      for (int s = 0; s < 4; ++s) down[s][g].reset();
      for (int s = 0; s < 6; ++s) {
        lp_s1[g][s] = f4(0.0f);
        lp_s2[g][s] = f4(0.0f);
      }
    }
    gate.reset();
    path_warp = false;
    have_out = false;
    fade_old_warp = false;
    fade_left = 0;
    fade_old_amount = 0.0f;
    last_warp_amount = 0.0f;
    clear_filters = false;
    fresh = true;
#if defined(PMO_WTREF_HAS_AVX2)
    avx = Squeeze7AvxState{};
    avx_active = false;
#endif
  }
};

inline constexpr int kPathFadeFrames = 256;

struct WavetableInfo {
  enum In { kPitch, kFm, kPm, kPhaseIn, kReset };
  enum Param {
    kFrame,
    kWarpModel,
    kWarpAmount,
    kQuality,
    kCoarse,
    kFine,
    kUnison,
    kDetune
  };
  enum Out { kOut, kPhase };
  static constexpr PortInfo inlets[] = {{"pitch", "Pitch"},
                                        {"fm", "FM"},
                                        {"pm", "PM"},
                                        {"phase", "Phase"},
                                        {"reset", "Reset"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}, {"phase", "Phase"}};
  static constexpr const char* warp_options[] = {"None", "Bend",      "Squeeze",
                                                 "Quantize", "Sync", "Pulse Width"};
  static constexpr const char* quality_options[] = {"Clean", "Raw"};
  static constexpr ParamInfo params[] = {
      {"frame", "Frame", 0.0f, 511.0f, 0.0f, Unit::Plain},
      {"warp_model", "Warp Model", 0.0f, 5.0f, 0.0f, Unit::Choice, warp_options},
      {"warp_amount", "Warp Amount", 0.0f, 1.0f, 0.0f, Unit::Plain},
      {"quality", "Quality", 0.0f, 1.0f, 0.0f, Unit::Choice, quality_options},
      {"coarse", "Coarse", -48.0f, 127.0f, 0.0f, Unit::Semitones},
      {"fine", "Fine", -1.0f, 1.0f, 0.0f, Unit::Semitones},
      {"unison", "Unison", 1.0f, 7.0f, 1.0f, Unit::Plain},
      {"detune", "Detune", 0.0f, 100.0f, 0.0f, Unit::Plain}};
};

struct WavetableScalar : WavetableInfo {
  static constexpr ModuleInfo info = {"wavetable", "Wavetable", inlets, outlets, params, "Oscillators", "Wavetables with Warp; factory tables and user .wav / .wt import."};

  static std::shared_ptr<const WavetableData> load(const pmo::Json& data, const pmo::Setup& setup);

  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset() { state_.reset_all(); }
  WavetableState& state() { return state_; }
  const WavetableState& state() const { return state_; }

  void process(const pmo::LaneIo& io) {
    const WavetableData* data = io.data<WavetableData>();
    const int n_frames = data ? data->frames : 0;
    const int model = int(io.value(kWarpModel) + 0.5f);
    const bool raw = io.value(kQuality) > 0.5f;
    const bool pitch_connected = io.connected(kPitch);
    const bool fm_connected = io.connected(kFm);
    const bool pm_connected = io.connected(kPm);
    const bool phase_connected = io.connected(kPhaseIn);
    const bool coarse_steady = io.frames > 0 && io.steady(kCoarse);
    const bool fine_steady = io.frames > 0 && io.steady(kFine);
    const bool detune_steady = io.frames > 0 && io.steady(kDetune);
    const float sr = state_.sample_rate;
    float block_inc = 0.0f;
    if (!pitch_connected && coarse_steady && fine_steady) {
      const float note = io.value(kCoarse) + io.value(kFine);
      block_inc = math::note_to_freq(note) / sr;
    }
    const bool block_pitch = !pitch_connected && coarse_steady && fine_steady;
    const float* pitch_in = io.in(kPitch);
    const float* fm_in = io.in(kFm);
    const float* pm_in = io.in(kPm);
    const float* phase_in = io.in(kPhaseIn);
    const float* reset_in = io.in(kReset);
    const float* frame_p = io.param(kFrame);
    const float* warp_p = io.param(kWarpAmount);
    const float* coarse_p = io.param(kCoarse);
    const float* fine_p = io.param(kFine);
    const float* unison_p = io.param(kUnison);
    const float* detune_p = io.param(kDetune);
    float* out = io.out(kOut);
    float* phase_out = io.out(kPhase);

    const bool pre_detune = io.frames > 0 && io.steady(kDetune) && io.steady(kUnison);
    int n_uni_block = 0;
    float det_cache[8] = {};
    f4 det_f4[2] = {f4(1.0f), f4(1.0f)};
    if (pre_detune) {
      float uni_f = floor_f(unison_p[0] + 0.5f);
      if (uni_f > 7.0f) uni_f = 7.0f;
      n_uni_block = int(uni_f);
      if (n_uni_block > 1) {
        const float scale = io.value(kDetune) / float(n_uni_block - 1);
        for (int g = 0; g * 4 < n_uni_block; ++g) {
          const int base = g * 4;
          const int ng = n_uni_block - base < 4 ? n_uni_block - base : 4;
          alignas(16) float cents_l[4];
          for (int l = 0; l < 4; ++l) {
            const int v = base + (l < ng ? l : 0);
            cents_l[l] = (float(v) - float(n_uni_block - 1) * 0.5f) * scale;
          }
          const f4 det_f = math::exp2(f4::load(cents_l) * f4(1.0f / 1200.0f));
          alignas(16) float det_l[4];
          det_f.store(det_l);
          for (int l = 0; l < 4; ++l) det_cache[base + l] = det_l[l];
          det_f4[g] = det_f;
        }
      }
    }

    const bool cache_inc =
        pre_detune && block_pitch && !fm_connected && n_uni_block >= 1 && n_uni_block <= 7;
    alignas(16) float inc_vs[12] = {};
    if (cache_inc) {
      if (n_uni_block <= 1) {
        inc_vs[0] = block_inc;
      } else {
        for (int g = 0; g * 4 < n_uni_block; ++g) {
          const int base = g * 4;
          const int ng = n_uni_block - base < 4 ? n_uni_block - base : 4;
          alignas(16) float det_l[4];
          for (int l = 0; l < 4; ++l) det_l[l] = det_cache[base + (l < ng ? l : 0)];
          const f4 inc_f = f4(block_inc) * f4::load(det_l);
          alignas(16) float inc_l[4];
          inc_f.store(inc_l);
          for (int l = 0; l < 4; ++l) inc_vs[base + l] = inc_l[l];
        }
      }
    }
    const float release_factor = 1.0f - state_.release;
    const f4 hold_frames_f(float(state_.hold_frames));
    const float frame_max = n_frames > 0 ? float(n_frames - 1) : 0.0f;
    const bool frame_steady = io.frames > 0 && io.steady(kFrame);
    int block_frame_lo = 0;
    float block_frame_frac = 0.0f;
    int block_frame_hi = 0;
    if (frame_steady) {
      float frame_now = frame_p[0];
      if (!(frame_now > 0.0f)) frame_now = 0.0f;
      if (frame_now > frame_max) frame_now = frame_max;
      block_frame_lo = int(floor_f(frame_now));
      block_frame_frac = frame_now - float(block_frame_lo);
      block_frame_hi = block_frame_lo + 1 < n_frames ? block_frame_lo + 1 : block_frame_lo;
    }
#if defined(PMO_WTREF_HAS_AVX2)
    const bool warp_steady = io.frames > 0 && io.steady(kWarpAmount);
    const float fast_warp_amount = warp_steady ? warp_p[0] : 0.0f;
    const bool fast_warp_now = block_inc < 0.06f;
    const bool fast_path =
        data != nullptr && n_frames > 0 && cache_inc && pre_detune && n_uni_block == 7 &&
        frame_steady && block_frame_frac == 0.0f && block_frame_hi == block_frame_lo && !raw &&
        model == 2 && warp_steady && fast_warp_amount > 0.0f && std::isfinite(block_inc) &&
        block_inc > 0.0f && std::isfinite(fast_warp_amount) && !pitch_connected && !fm_connected &&
        !pm_connected && !phase_connected && !io.connected(kReset) && state_.fade_left == 0 &&
        (!state_.have_out || state_.path_warp == fast_warp_now);
    if (fast_path && __builtin_cpu_supports("avx2")) {
      if (!state_.avx_active) {
        state_.sync_f4_to_avx();
        state_.avx_active = true;
      }
      process_squeeze7(io, *data, block_frame_lo, block_inc, fast_warp_amount, inc_vs);
      return;
    }
    if (state_.avx_active) {
      state_.sync_avx_to_f4();
      state_.avx_active = false;
    }
#endif

    for (int i = 0; i < io.frames; ++i) {
      const bool rise = state_.gate.step(reset_in[i]) == Edge::Rise;
      float uni_f = pre_detune && n_uni_block > 0 ? float(n_uni_block)
                                                   : floor_f(unison_p[i] + 0.5f);
      if (uni_f > 7.0f) uni_f = 7.0f;
      const int n_uni = int(uni_f);
      if (i == 0 && state_.fresh) {
        for (int v = 1; v < WavetableState::kVoices; ++v)
          state_.phase[v] = double(io.rng().uniform());
        state_.fresh = false;
        state_.prev_unison = n_uni;
      }
      if (rise) {
        for (int v = 0; v < WavetableState::kVoices; ++v) state_.phase[v] = 0.0;
        for (int g = 0; g < 2; ++g) {
          state_.prev_read[g] = f4(0.0f);
          state_.peak_slope[g] = f4(0.0f);
          state_.have_prev[g] = f4(0.0f);
          state_.hold_left[g] = f4(0.0f);
        }
        state_.prev_unison = n_uni;
        state_.path_warp = false;
        state_.have_out = false;
        state_.fade_old_warp = false;
        state_.fade_left = 0;
        state_.fade_old_amount = 0.0f;
        state_.last_warp_amount = 0.0f;
        state_.clear_filters = true;
      }
      if (n_uni > state_.prev_unison) {
        for (int v = state_.prev_unison; v != n_uni; ++v) state_.copy_voice(0, v);
      }
      state_.prev_unison = n_uni;
      const float inc_base = block_pitch ? block_inc
                                         : math::note_to_freq(coarse_p[i] + fine_p[i] + pitch_in[i]) / sr;
      const float fm_factor = fm_connected ? (1.0f + fm_in[i]) : 1.0f;
      const float inc_signed = inc_base * fm_factor;
      const float detune_now = detune_p[i];
      const float warp_amount = warp_p[i];
      const bool warp_now = !raw && model > 0 && warp_amount > 0.0f && inc_base < 0.06f;
      if (!state_.have_out) {
        state_.path_warp = warp_now;
        state_.have_out = true;
      } else if (warp_now != state_.path_warp) {
        state_.fade_old_warp = state_.path_warp;
        state_.fade_old_amount = state_.last_warp_amount;
        state_.path_warp = warp_now;
        state_.fade_left = kPathFadeFrames;
      }
      state_.last_warp_amount = warp_amount;
      const bool fade_active = state_.fade_left > 0;
      const bool need_warp = !raw && (warp_now || (fade_active && state_.fade_old_warp));
      const bool need_mip = !raw && (!warp_now || (fade_active && !state_.fade_old_warp));
      int frame_lo;
      float frame_frac;
      int frame_hi;
      if (frame_steady) {
        frame_lo = block_frame_lo;
        frame_frac = block_frame_frac;
        frame_hi = block_frame_hi;
      } else {
        float frame_now = frame_p[i];
        if (!(frame_now > 0.0f)) frame_now = 0.0f;
        if (frame_now > frame_max) frame_now = frame_max;
        frame_lo = int(floor_f(frame_now));
        frame_frac = frame_now - float(frame_lo);
        frame_hi = frame_lo + 1 < n_frames ? frame_lo + 1 : frame_lo;
      }
      phase_out[i] = float(state_.phase[0] - double(floor_f(float(state_.phase[0]))));
      const int padded_uni = (n_uni + 3) & ~3;
      double read_ds[8] = {};
      float rfs[8];
      float warped_hards[8];
      float slopes[8];
      if (!cache_inc) {
        if (n_uni <= 1) {
          inc_vs[0] = inc_signed * 1.0f;
        } else {
          const bool cached = pre_detune && n_uni == n_uni_block;
          if (cached) {
            for (int g = 0; g * 4 < n_uni; ++g) {
              const f4 inc_f = f4(inc_signed) * det_f4[g];
              inc_f.store(&inc_vs[g * 4]);
            }
          } else {
            const float detune_val = detune_steady ? io.value(kDetune) : detune_now;
            const float scale = detune_val / float(n_uni - 1);
            for (int g = 0; g * 4 < n_uni; ++g) {
              const int base = g * 4;
              const int ng = n_uni - base < 4 ? n_uni - base : 4;
              alignas(16) float cents_l[4];
              for (int l = 0; l < 4; ++l) {
                const int v = base + (l < ng ? l : 0);
                cents_l[l] = (float(v) - float(n_uni - 1) * 0.5f) * scale;
              }
              const f4 det_f = math::exp2(f4::load(cents_l) * f4(1.0f / 1200.0f));
              const f4 inc_f = f4(inc_signed) * det_f;
              inc_f.store(&inc_vs[base]);
            }
          }
        }
      }
      const double pm_d = double(pm_in[i]);
      if (!phase_connected) {
        const simde__m128d pmv = simde_mm_set1_pd(pm_d);
        int v = 0;
        for (; v + 1 < n_uni; v += 2) {
          const simde__m128d p = simde_mm_loadu_pd(&state_.phase[v]);
          const simde__m128d incv = simde_mm_cvtps_pd(simde_mm_loadu_ps(&inc_vs[v]));
          update_phase_pair(read_ds, rfs, state_.phase, v, p, simde_mm_add_pd(p, pmv), incv);
        }
        if (v < n_uni) {
          const double p0 = state_.phase[v];
          const double read0 = p0 + pm_d;
          const double rd0 = read0 - floor_d(read0);
          read_ds[v] = read0;
          rfs[v] = float(rd0 >= 0.0 && rd0 < 1.0 ? rd0 : 0.0);
          double np0 = p0 + double(inc_vs[v]);
          np0 -= floor_d(np0);
          state_.phase[v] = np0 >= 0.0 && np0 < 1.0 ? np0 : 0.0;
        }
      } else {
        const double phase_d = double(phase_in[i]);
        {
          const double p0 = state_.phase[0];
          const double read0 = (phase_d + (p0 - p0)) + pm_d;
          const double rd0 = read0 - floor_d(read0);
          read_ds[0] = read0;
          rfs[0] = float(rd0 >= 0.0 && rd0 < 1.0 ? rd0 : 0.0);
          double np0 = p0 + double(inc_vs[0]);
          np0 -= floor_d(np0);
          state_.phase[0] = np0 >= 0.0 && np0 < 1.0 ? np0 : 0.0;
        }
        const simde__m128d phasev = simde_mm_set1_pd(phase_d);
        const simde__m128d phase0v = simde_mm_set1_pd(state_.phase[0]);
        const simde__m128d pmv = simde_mm_set1_pd(pm_d);
        int v = 1;
        for (; v + 1 < n_uni; v += 2) {
          const simde__m128d p = simde_mm_loadu_pd(&state_.phase[v]);
          const simde__m128d incv = simde_mm_cvtps_pd(simde_mm_loadu_ps(&inc_vs[v]));
          const simde__m128d diff = simde_mm_sub_pd(p, phase0v);
          const simde__m128d read = simde_mm_add_pd(simde_mm_add_pd(phasev, diff), pmv);
          update_phase_pair(read_ds, rfs, state_.phase, v, p, read, incv);
        }
        if (v < n_uni) {
          const double p0 = state_.phase[v];
          const double read0 = (phase_d + (p0 - state_.phase[0])) + pm_d;
          const double rd0 = read0 - floor_d(read0);
          read_ds[v] = read0;
          rfs[v] = float(rd0 >= 0.0 && rd0 < 1.0 ? rd0 : 0.0);
          double np0 = p0 + double(inc_vs[v]);
          np0 -= floor_d(np0);
          state_.phase[v] = np0 >= 0.0 && np0 < 1.0 ? np0 : 0.0;
        }
      }
      for (int v = n_uni; v < padded_uni; ++v) {
        const int src = v & ~3;
        read_ds[v] = read_ds[src];
        rfs[v] = rfs[src];
      }
      if (need_mip || raw) {
        const bool fast_squeeze_pre = model == 2 && warp_amount > 0.0f;
        const float warp_a_pre = warp_amount < 1.0f ? warp_amount : 1.0f;
        const f4 squeeze_coef_pre = f4(warp_a_pre) * f4(0.07957747155f);
        const f4 amount_f_pre(warp_amount);
        for (int g = 0; g * 4 < n_uni; ++g) {
          const int base = g * 4;
          alignas(16) float rfl[4];
          alignas(16) float inc_l[4];
          for (int l = 0; l < 4; ++l) {
            rfl[l] = rfs[base + l];
            inc_l[l] = inc_vs[base + l];
          }
          const f4 rf_f = f4::load(rfl);
          const f4 inc_f = f4::load(inc_l);
          const f4 warped_hard_f =
              fast_squeeze_pre
                  ? rf_f - squeeze_coef_pre * sin_two_pi_unit(rf_f)
                  : warp_phase4(model, amount_f_pre, rf_f);
          alignas(16) float wh_l[4];
          warped_hard_f.store(wh_l);
          f4 slope = select(inc_f < f4(0.0f), -inc_f, inc_f);
          f4 d = warped_hard_f - state_.prev_read[g];
          d = select(d > f4(0.5f), d - f4(1.0f), d);
          d = select(d < f4(-0.5f), d + f4(1.0f), d);
          const f4 dabs = select(d < f4(0.0f), -d, d);
          slope = select(state_.have_prev[g] > f4(0.5f), dabs, slope);
          state_.prev_read[g] = warped_hard_f;
          state_.have_prev[g] = f4(1.0f);
          const f4 peak = state_.peak_slope[g];
          const f4 holdl = state_.hold_left[g];
          const m4 cond = slope >= peak * f4(0.95f);
          const f4 peak_max = select(slope > peak, slope, peak);
          const f4 held = peak * f4(release_factor);
          const f4 fallback = select(slope > held, slope, held);
          const m4 hold_pos = holdl > f4(0.0f);
          const f4 new_peak = select(cond, peak_max, select(hold_pos, peak, fallback));
          const f4 new_hold = select(cond, hold_frames_f,
                                     select(hold_pos, holdl - f4(1.0f), holdl));
          state_.peak_slope[g] = new_peak;
          state_.hold_left[g] = new_hold;
          alignas(16) float peak_l[4];
          new_peak.store(peak_l);
          for (int l = 0; l < 4; ++l) {
            warped_hards[base + l] = wh_l[l];
            slopes[base + l] = peak_l[l];
          }
        }
      }
      float warp_vals[8] = {};
      float mip_vals[8] = {};
      float raw_vals[8] = {};
      if (data != nullptr && n_frames > 0) {
        if (raw) {
          for (int v = 0; v < n_uni; ++v) {
            const float warped_hard = warped_hards[v];
            const float a_ = read_frame_raw(*data, frame_lo, warped_hard);
            raw_vals[v] = (frame_frac > 0.0f && frame_hi != frame_lo)
                              ? a_ + (read_frame_raw(*data, frame_hi, warped_hard) - a_) * frame_frac
                              : a_;
          }
        }
        if (need_warp) {
          if (state_.clear_filters) {
            for (int g = 0; g < 2; ++g) {
              for (int s = 0; s < 4; ++s) state_.down[s][g].reset();
              for (int s = 0; s < 6; ++s) {
                state_.lp_s1[g][s] = f4(0.0f);
                state_.lp_s2[g][s] = f4(0.0f);
              }
            }
            state_.clear_filters = false;
          }
          const float warp_render_amount = warp_now ? warp_amount : state_.fade_old_amount;
          const float warp_a = warp_render_amount < 1.0f ? warp_render_amount : 1.0f;
          const f4 squeeze_coef = f4(warp_a) * f4(0.07957747155f);
          const bool fast_squeeze = model == 2 && warp_render_amount > 0.0f;
          const f4 amount_f(warp_render_amount);
          const float* lo_table = data->level(frame_lo, 0);
          const bool frame_blend = frame_frac > 0.0f && frame_hi != frame_lo;
          const float* hi_table = frame_blend ? data->level(frame_hi, 0) : lo_table;
          const f4 frame_frac_f(frame_frac);
          for (int g = 0; g * 4 < n_uni; ++g) {
            const int base = g * 4;
            double rd_l[4];
            double steps_l[4];
            alignas(16) float inc_l[4];
            for (int l = 0; l < 4; ++l) {
              const int v = base + l;
              const float inc_here = inc_vs[v];
              const double step = double(inc_here) * 0.0625;
              inc_l[l] = inc_here;
              rd_l[l] = read_ds[v];
              steps_l[l] = step;
            }
            const f4 inc_f = f4::load(inc_l);
            f4 phases[16];
            if (fast_squeeze) {
              warp_squeeze_phases(rd_l, steps_l, squeeze_coef, phases);
            } else {
              const simde__m128d rd0 = simde_mm_loadu_pd(rd_l);
              const simde__m128d rd1 = simde_mm_loadu_pd(rd_l + 2);
              const simde__m128d st0 = simde_mm_loadu_pd(steps_l);
              const simde__m128d st1 = simde_mm_loadu_pd(steps_l + 2);
              for (int j = 0; j < 16; j += 4) {
                const f4 p0 = warp_phase_clean4(model, amount_f, frac4_pd(rd0, rd1, st0, st1, j), inc_f);
                const f4 p1 =
                    warp_phase_clean4(model, amount_f, frac4_pd(rd0, rd1, st0, st1, j + 1), inc_f);
                const f4 p2 =
                    warp_phase_clean4(model, amount_f, frac4_pd(rd0, rd1, st0, st1, j + 2), inc_f);
                const f4 p3 =
                    warp_phase_clean4(model, amount_f, frac4_pd(rd0, rd1, st0, st1, j + 3), inc_f);
                phases[j] = p0;
                phases[j + 1] = p1;
                phases[j + 2] = p2;
                phases[j + 3] = p3;
              }
            }
            f4 subs[16];
            if (frame_blend) {
              for (int j = 0; j < 16; j += 4) {
                for (int k = 0; k < 4; ++k) {
                  const f4 ph = phases[j + k];
                  const f4 a_ = hermite_read4(lo_table, kFrameSize, ph);
                  const f4 b_ = hermite_read4(hi_table, kFrameSize, ph);
                  subs[j + k] = a_ + (b_ - a_) * frame_frac_f;
                }
              }
            } else {
              for (int j = 0; j < 16; j += 4) {
                const f4 s0 = hermite_read4(lo_table, kFrameSize, phases[j]);
                const f4 s1 = hermite_read4(lo_table, kFrameSize, phases[j + 1]);
                const f4 s2 = hermite_read4(lo_table, kFrameSize, phases[j + 2]);
                const f4 s3 = hermite_read4(lo_table, kFrameSize, phases[j + 3]);
                subs[j] = s0;
                subs[j + 1] = s1;
                subs[j + 2] = s2;
                subs[j + 3] = s3;
              }
            }
            f4 stage[8];
            for (int j = 0; j < 8; ++j)
              stage[j] = state_.down[0][g].process(subs[2 * j], subs[2 * j + 1]);
            f4 st4[4];
            for (int j = 0; j < 4; ++j)
              st4[j] = state_.down[1][g].process(stage[2 * j], stage[2 * j + 1]);
            const f4 s0 = state_.down[2][g].process(st4[0], st4[1]);
            const f4 s1 = state_.down[2][g].process(st4[2], st4[3]);
            f4 value = state_.lowpass_vec(g, state_.down[3][g].process(s0, s1));
            value = min(f4(1.5f), max(f4(-1.5f), value));
            alignas(16) float vf[4];
            value.store(vf);
            for (int l = 0; l < 4; ++l) warp_vals[base + l] = vf[l];
          }
        }
        if (need_mip) {
          const float mip_render_amount = warp_now ? state_.fade_old_amount : warp_amount;
          const bool mip_amount_differs = mip_render_amount != warp_amount;
          const bool mip_fast_squeeze = model == 2 && mip_render_amount > 0.0f;
          const float mip_warp_a = mip_render_amount < 1.0f ? mip_render_amount : 1.0f;
          const f4 mip_squeeze_coef = f4(mip_warp_a) * f4(0.07957747155f);
          const f4 mip_amount_f(mip_render_amount);
          for (int g = 0; g * 4 < n_uni; ++g) {
            const int base = g * 4;
            int lvl_lo[4];
            int lvl_hi[4];
            float mix_l[4];
            float rf_l[4];
            float inc_l[4];
            float slope_l[4];
            for (int l = 0; l < 4; ++l) {
              slope_l[l] = slopes[base + l];
              rf_l[l] = rfs[base + l];
              inc_l[l] = inc_vs[base + l];
            }
            mip_selection4(f4::load(slope_l), lvl_lo, lvl_hi, mix_l);
            f4 warped_f;
            const f4 rf_f = f4::load(rf_l);
            const f4 inc_f = f4::load(inc_l);
            if (mip_amount_differs) {
              warped_f = mip_fast_squeeze
                             ? rf_f - mip_squeeze_coef * sin_two_pi_unit(rf_f)
                             : warp_phase_clean4(model, mip_amount_f, rf_f, inc_f);
            } else if (model == 1 || model == 3 || model == 4) {
              warped_f = warp_phase_clean4(model, f4(warp_amount), rf_f, inc_f);
            } else {
              alignas(16) float wl[4];
              for (int l = 0; l < 4; ++l) wl[l] = warped_hards[base + l];
              warped_f = f4::load(wl);
            }
            f4 a_ = read_frame_clean_lanes4(*data, frame_lo, lvl_lo, lvl_hi, mix_l, warped_f);
            if (frame_frac > 0.0f && frame_hi != frame_lo) {
              const f4 b_ =
                  read_frame_clean_lanes4(*data, frame_hi, lvl_lo, lvl_hi, mix_l, warped_f);
              a_ = a_ + (b_ - a_) * f4(frame_frac);
            }
            alignas(16) float vf[4];
            a_.store(vf);
            for (int l = 0; l < 4; ++l) mip_vals[base + l] = vf[l];
          }
        }
      }
      float outv = 0.0f;
      if (raw) {
        float sum = 0.0f;
        for (int v = 0; v < n_uni; ++v) sum += raw_vals[v];
        outv = sum * kInvSqrtUnison[n_uni - 1];
      } else if (fade_active) {
        float new_sum = 0.0f;
        float old_sum = 0.0f;
        for (int v = 0; v < n_uni; ++v) {
          new_sum += warp_now ? warp_vals[v] : mip_vals[v];
          old_sum += state_.fade_old_warp ? warp_vals[v] : mip_vals[v];
        }
        const float new_out = new_sum * kInvSqrtUnison[n_uni - 1];
        const float old_out = old_sum * kInvSqrtUnison[n_uni - 1];
        const float w = float(state_.fade_left) * (1.0f / float(kPathFadeFrames));
        outv = state_.fade_left >= kPathFadeFrames
                   ? old_out
                   : new_out + (old_out - new_out) * w;
        --state_.fade_left;
      } else {
        float sum = 0.0f;
        for (int v = 0; v < n_uni; ++v) sum += warp_now ? warp_vals[v] : mip_vals[v];
        outv = sum * kInvSqrtUnison[n_uni - 1];
      }
      out[i] = outv;
    }
  }

 private:
#if defined(PMO_WTREF_HAS_AVX2)
  PMO_WTREF_AVX2_FN void process_squeeze7(const pmo::LaneIo& io, const WavetableData& data,
                                       int frame_lo, float block_inc, float warp_amount,
                                       const float* inc_vs) {
    const bool warp_now = block_inc < 0.06f;
    if (state_.fresh) {
      for (int v = 1; v < WavetableState::kVoices; ++v)
        state_.phase[v] = double(io.rng().uniform());
      state_.fresh = false;
    }
    state_.gate.reset();
    state_.prev_unison = 7;
    if (!state_.have_out) {
      state_.path_warp = warp_now;
      state_.have_out = true;
    }
    state_.last_warp_amount = warp_amount;
    if (warp_now && state_.clear_filters) {
      for (int s = 0; s < 4; ++s) {
        for (int i = 0; i < 6; ++i) {
          for (int l = 0; l < 8; ++l) {
            state_.avx.ax[s][i][l] = 0.0f;
            state_.avx.ay[s][i][l] = 0.0f;
            state_.avx.bx[s][i][l] = 0.0f;
            state_.avx.by[s][i][l] = 0.0f;
          }
        }
        for (int l = 0; l < 8; ++l) state_.avx.pb[s][l] = 0.0f;
      }
      for (int s = 0; s < 4; ++s) {
        for (int l = 0; l < 8; ++l) {
          state_.avx.lps1[s][l] = 0.0f;
          state_.avx.lps2[s][l] = 0.0f;
        }
      }
      state_.clear_filters = false;
    }
    const float warp_a = warp_amount < 1.0f ? warp_amount : 1.0f;
    const __m256 coef =
        _mm256_mul_ps(_mm256_set1_ps(warp_a), _mm256_set1_ps(0.07957747155f));
    const __m256d inc0 = _mm256_cvtps_pd(_mm_loadu_ps(inc_vs));
    const __m256d inc1 = _mm256_cvtps_pd(_mm_loadu_ps(inc_vs + 4));
    const __m256d step0 = _mm256_mul_pd(inc0, _mm256_set1_pd(0.0625));
    const __m256d step1 = _mm256_mul_pd(inc1, _mm256_set1_pd(0.0625));
    alignas(32) __m256d off0[16];
    alignas(32) __m256d off1[16];
    for (int j = 0; j < 16; ++j) {
      const __m256d jv = _mm256_set1_pd(double(j));
      off0[j] = _mm256_mul_pd(jv, step0);
      off1[j] = _mm256_mul_pd(jv, step1);
    }
    const __m256 inc_f = _mm256_loadu_ps(inc_vs);
    const __m256 zero = _mm256_setzero_ps();
    const __m256 one = _mm256_set1_ps(1.0f);
    const __m256 half = _mm256_set1_ps(0.5f);
    const __m256 nhalf = _mm256_set1_ps(-0.5f);
    const __m256 sign = _mm256_set1_ps(-0.0f);
    const __m256 release_factor = _mm256_set1_ps(1.0f - state_.release);
    const __m256 hold_frames_f = _mm256_set1_ps(float(state_.hold_frames));
    const float* table = data.level(frame_lo, 0);
    alignas(32) __m256 lb0[4], lb1[4], lb2[4], la1[4], la2[4];
    if (warp_now) {
      for (int s = 0; s < 4; ++s) {
        lb0[s] = _mm256_set1_ps(state_.lp_b0[s]);
        lb1[s] = _mm256_set1_ps(state_.lp_b1[s]);
        lb2[s] = _mm256_set1_ps(state_.lp_b2[s]);
        la1[s] = _mm256_set1_ps(state_.lp_a1[s]);
        la2[s] = _mm256_set1_ps(state_.lp_a2[s]);
      }
    }
    __m256 prev_read = zero;
    __m256 peak_slope = zero;
    __m256 have_prev = zero;
    __m256 hold_left = zero;
    if (!warp_now) {
      prev_read = _mm256_load_ps(state_.avx.prev_read);
      peak_slope = _mm256_load_ps(state_.avx.peak_slope);
      have_prev = _mm256_load_ps(state_.avx.have_prev);
      hold_left = _mm256_load_ps(state_.avx.hold_left);
    }
    float* out = io.out(WavetableScalar::kOut);
    float* phase_out = io.out(WavetableScalar::kPhase);
    if (warp_now) {
      constexpr int kChunk = 16;
      alignas(32) __m256 subs_buf[kChunk * 16];
      alignas(32) __m256 stage_buf[kChunk * 8];
      alignas(32) __m256 st4_buf[kChunk * 4];
      alignas(32) __m256 st2_buf[kChunk * 2];
      alignas(32) __m256 st1_buf[kChunk];
      for (int base = 0; base < io.frames; base += kChunk) {
        const int ns = io.frames - base < kChunk ? io.frames - base : kChunk;
        for (int sidx = 0; sidx < ns; ++sidx) {
          const int i = base + sidx;
          phase_out[i] = float(state_.phase[0] - double(floor_f(float(state_.phase[0]))));
          const __m256d p0 = _mm256_loadu_pd(&state_.phase[0]);
          const __m256d p1 = _mm256_loadu_pd(&state_.phase[4]);
          alignas(32) __m256 rstore[16];
          alignas(32) __m256 argstore[16];
          alignas(32) __m256 warped[16];
          for (int j = 0; j < 16; j += 8) {
            const __m256 r0 = f8_frac_off(p0, p1, off0[j], off1[j]);
            const __m256 r1 = f8_frac_off(p0, p1, off0[j + 1], off1[j + 1]);
            const __m256 r2 = f8_frac_off(p0, p1, off0[j + 2], off1[j + 2]);
            const __m256 r3 = f8_frac_off(p0, p1, off0[j + 3], off1[j + 3]);
            const __m256 r4 = f8_frac_off(p0, p1, off0[j + 4], off1[j + 4]);
            const __m256 r5 = f8_frac_off(p0, p1, off0[j + 5], off1[j + 5]);
            const __m256 r6 = f8_frac_off(p0, p1, off0[j + 6], off1[j + 6]);
            const __m256 r7 = f8_frac_off(p0, p1, off0[j + 7], off1[j + 7]);
            rstore[j] = r0;
            rstore[j + 1] = r1;
            rstore[j + 2] = r2;
            rstore[j + 3] = r3;
            rstore[j + 4] = r4;
            rstore[j + 5] = r5;
            rstore[j + 6] = r6;
            rstore[j + 7] = r7;
            argstore[j] = f8_sin_reduce(r0);
            argstore[j + 1] = f8_sin_reduce(r1);
            argstore[j + 2] = f8_sin_reduce(r2);
            argstore[j + 3] = f8_sin_reduce(r3);
            argstore[j + 4] = f8_sin_reduce(r4);
            argstore[j + 5] = f8_sin_reduce(r5);
            argstore[j + 6] = f8_sin_reduce(r6);
            argstore[j + 7] = f8_sin_reduce(r7);
          }
          for (int j = 0; j < 16; ++j)
            warped[j] = _mm256_sub_ps(rstore[j], _mm256_mul_ps(coef, f8_sin_poly(argstore[j])));
          f8_hermite_16(table, warped, subs_buf + sidx * 16);
          const __m256d raw0 = _mm256_add_pd(p0, inc0);
          const __m256d np0 = _mm256_sub_pd(raw0, _mm256_floor_pd(raw0));
          _mm256_storeu_pd(&state_.phase[0], np0);
          const __m256d raw1 = _mm256_add_pd(p1, inc1);
          const __m256d np1 = _mm256_sub_pd(raw1, _mm256_floor_pd(raw1));
          _mm256_storeu_pd(&state_.phase[4], np1);
        }
        f8_down_stream<8>(state_.avx, 0, subs_buf, stage_buf, ns);
        f8_down_stream<4>(state_.avx, 1, stage_buf, st4_buf, ns);
        f8_down_stream<2>(state_.avx, 2, st4_buf, st2_buf, ns);
        f8_down_stream<1>(state_.avx, 3, st2_buf, st1_buf, ns);
        f8_lowpass_stream(state_.avx, lb0, lb1, lb2, la1, la2, st1_buf, out + base, ns);
      }
    } else {
      for (int i = 0; i < io.frames; ++i) {
        phase_out[i] = float(state_.phase[0] - double(floor_f(float(state_.phase[0]))));
        const __m256d p0 = _mm256_loadu_pd(&state_.phase[0]);
        const __m256d p1 = _mm256_loadu_pd(&state_.phase[4]);
        const __m256 rfs = _mm256_insertf128_ps(
            _mm256_castps128_ps256(_mm256_cvtpd_ps(p0)), _mm256_cvtpd_ps(p1), 1);
        const __m256 warped_hard = _mm256_sub_ps(rfs, _mm256_mul_ps(coef, f8_sin_unit(rfs)));
        __m256 d = _mm256_sub_ps(warped_hard, prev_read);
        d = f8_select(f8_gt(d, half), _mm256_sub_ps(d, one), d);
        d = f8_select(f8_lt(d, nhalf), _mm256_add_ps(d, one), d);
        const __m256 dabs = f8_select(f8_lt(d, zero), _mm256_xor_ps(d, sign), d);
        __m256 slope = f8_select(f8_lt(inc_f, zero), _mm256_xor_ps(inc_f, sign), inc_f);
        slope = f8_select(f8_gt(have_prev, half), dabs, slope);
        prev_read = warped_hard;
        have_prev = one;
        const __m256 cond = f8_ge(slope, _mm256_mul_ps(peak_slope, _mm256_set1_ps(0.95f)));
        const __m256 peak_max = f8_select(f8_gt(slope, peak_slope), slope, peak_slope);
        const __m256 held = _mm256_mul_ps(peak_slope, release_factor);
        const __m256 fallback = f8_select(f8_gt(slope, held), slope, held);
        const __m256 hold_pos = f8_gt(hold_left, zero);
        const __m256 new_peak =
            f8_select(cond, peak_max, f8_select(hold_pos, peak_slope, fallback));
        const __m256 new_hold = f8_select(
            cond, hold_frames_f,
            f8_select(hold_pos, _mm256_sub_ps(hold_left, one), hold_left));
        peak_slope = new_peak;
        hold_left = new_hold;
        int lvl_lo[8];
        int lvl_hi[8];
        float mix_l[8];
        const bool capped = f8_mip_selection(new_peak, lvl_lo, lvl_hi, mix_l);
        const __m256 value =
            capped ? f8_hermite_padded(data.level(frame_lo, 10), kLevelSizes[10], warped_hard)
                   : f8_read_frame_clean(data, frame_lo, lvl_lo, lvl_hi, mix_l, warped_hard);
        alignas(32) float vals[8];
        _mm256_store_ps(vals, value);
        float sum = 0.0f;
        for (int v = 0; v < 7; ++v) sum += vals[v];
        out[i] = sum * kInvSqrtUnison[6];
        const __m256d zero_d = _mm256_setzero_pd();
        const __m256d one_d = _mm256_set1_pd(1.0);
        const __m256d raw0 = _mm256_add_pd(p0, inc0);
        const __m256d np0 = _mm256_sub_pd(raw0, _mm256_floor_pd(raw0));
        const __m256d valid0 = _mm256_and_pd(
            _mm256_cmp_pd(np0, zero_d, _CMP_GE_OQ), _mm256_cmp_pd(np0, one_d, _CMP_LT_OQ));
        _mm256_storeu_pd(&state_.phase[0], _mm256_and_pd(np0, valid0));
        const __m256d raw1 = _mm256_add_pd(p1, inc1);
        const __m256d np1 = _mm256_sub_pd(raw1, _mm256_floor_pd(raw1));
        const __m256d valid1 = _mm256_and_pd(
            _mm256_cmp_pd(np1, zero_d, _CMP_GE_OQ), _mm256_cmp_pd(np1, one_d, _CMP_LT_OQ));
        _mm256_storeu_pd(&state_.phase[4], _mm256_and_pd(np1, valid1));
      }
    }
  }
#endif

  WavetableState state_;
};


struct Wavetable : WavetableInfo {
  static constexpr ModuleInfo info = {"wavetable", "Wavetable", inlets, outlets, params, "Oscillators", "Wavetables with Warp; factory tables and user .wav / .wt import."};

  static std::shared_ptr<const WavetableData> load(const pmo::Json& data, const pmo::Setup& setup) {
    return WavetableScalar::load(data, setup);
  }

  void prepare(const pmo::Setup& setup) {
    for (WavetableScalar& lane : lanes_) lane.prepare(setup);
  }

  void reset(m4 lanes) {
    for (int l = 0; l < 4; ++l)
      if (lanes[l]) lanes_[size_t(l)].reset();
  }

  void process(const GroupIo& io) {
    if (try_unison1_warp(io)) return;
    fallback(io);
  }

 private:
  static float lane0_of(const f4& v) {
    alignas(16) float t[4];
    v.store(t);
    return t[0];
  }

  static f4 set_lane0(f4 v, float x) {
    alignas(16) float t[4];
    v.store(t);
    t[0] = x;
    return f4::load(t);
  }

  bool try_unison1_warp(const GroupIo& io) {
    const WavetableData* data = io.data<WavetableData>();
    const int frames = io.frames;
    if (!data || data->frames < 1 || frames < 1 || frames > kMaxFrames) return false;
    const int model = int(io.value(kWarpModel)[0] + 0.5f);
    if (model < 1 || model > 5) return false;
    const f4 model_f = io.value(kWarpModel);
    alignas(16) float model_l[4];
    model_f.store(model_l);
    for (int l = 0; l < 4; ++l)
      if (int(model_l[l] + 0.5f) != model) return false;
    const f4 quality_f = io.value(kQuality);
    alignas(16) float quality_l[4];
    quality_f.store(quality_l);
    for (int l = 0; l < 4; ++l)
      if (quality_l[l] > 0.5f) return false;
    const f4* unison_p = io.param(kUnison);
    for (int i = 0; i < frames; ++i) {
      alignas(16) float unison_l[4];
      unison_p[i].store(unison_l);
      for (int l = 0; l < 4; ++l) {
        float uni_f = floor_f(unison_l[l] + 0.5f);
        if (uni_f > 7.0f) uni_f = 7.0f;
        if (uni_f != 1.0f) return false;
      }
    }
    const LaneBits fresh = io.fresh();
    for (int l = 0; l < 4; ++l) {
      WavetableState& st = lanes_[size_t(l)].state();
      if (st.fresh || !st.have_out || !st.path_warp || st.fade_left != 0 || st.clear_filters) return false;
      if (st.prev_unison != 1) return false;
    }
    const bool pitch_connected = io.connected(kPitch);
    const bool fm_connected = io.connected(kFm);
    const LaneBits coarse_steady = io.steady_lanes(kCoarse);
    const LaneBits fine_steady = io.steady_lanes(kFine);
    const f4* coarse_p = io.param(kCoarse);
    const f4* fine_p = io.param(kFine);
    const f4* pitch_p = io.in(kPitch);
    const f4* fm_p = io.in(kFm);
    const f4* frame_p = io.param(kFrame);
    const f4* warp_p = io.param(kWarpAmount);
    const float sr = lanes_[0].state().sample_rate;
    f4 block_inc(0.0f);
    m4 block_pitch_mask(false, false, false, false);
    {
      const f4 note = io.value(kCoarse) + io.value(kFine);
      block_inc = math::note_to_freq(note) / f4(sr);
      alignas(16) bool bp[4];
      for (int l = 0; l < 4; ++l) {
        const bool lane_fresh = ((fresh >> l) & 1u) != 0;
        const bool cs = !lane_fresh && ((coarse_steady >> l) & 1u) != 0;
        const bool fs = !lane_fresh && ((fine_steady >> l) & 1u) != 0;
        bp[l] = !pitch_connected && cs && fs;
      }
      block_pitch_mask = m4(bp[0], bp[1], bp[2], bp[3]);
    }
    for (int i = 0; i < frames; ++i) {
      f4 inc_base = math::note_to_freq(coarse_p[i] + fine_p[i] + pitch_p[i]) / f4(sr);
      inc_base = select(block_pitch_mask, block_inc, inc_base);
      const f4 warp = warp_p[i];
      alignas(16) float base_l[4], warp_l[4];
      inc_base.store(base_l);
      warp.store(warp_l);
      for (int l = 0; l < 4; ++l)
        if (!(warp_l[l] > 0.0f) || !(base_l[l] < 0.06f)) return false;
      f4 inc = inc_base;
      if (fm_connected) inc = inc * (f4(1.0f) + fm_p[i]);
      inc_buf_[i] = inc;
    }
    process_unison1_warp(io, *data, model, frame_p, warp_p, fm_connected);
    return true;
  }

  void process_unison1_warp(const GroupIo& io, const WavetableData& data, int model,
                            const f4* frame_p, const f4* warp_p, bool fm_connected) {
    (void)fm_connected;
    const int frames = io.frames;
    const float frame_max = float(data.frames - 1);
    WavetableState gs;
    for (int s = 0; s < 6; ++s) {
      gs.lp_b0[s] = lanes_[0].state().lp_b0[s];
      gs.lp_b1[s] = lanes_[0].state().lp_b1[s];
      gs.lp_b2[s] = lanes_[0].state().lp_b2[s];
      gs.lp_a1[s] = lanes_[0].state().lp_a1[s];
      gs.lp_a2[s] = lanes_[0].state().lp_a2[s];
    }
    {
      auto pack_down = [&](auto get) {
        alignas(16) float t[4];
        for (int l = 0; l < 4; ++l) t[l] = get(lanes_[size_t(l)].state());
        return f4::load(t);
      };
      for (int s = 0; s < 4; ++s) {
        for (int i = 0; i < 6; ++i) {
          gs.down[s][0].ax1[i] = pack_down([&](const WavetableState& st) { return lane0_of(st.down[s][0].ax1[i]); });
          gs.down[s][0].ay1[i] = pack_down([&](const WavetableState& st) { return lane0_of(st.down[s][0].ay1[i]); });
          gs.down[s][0].bx1[i] = pack_down([&](const WavetableState& st) { return lane0_of(st.down[s][0].bx1[i]); });
          gs.down[s][0].by1[i] = pack_down([&](const WavetableState& st) { return lane0_of(st.down[s][0].by1[i]); });
        }
        gs.down[s][0].prev_b = pack_down([&](const WavetableState& st) { return lane0_of(st.down[s][0].prev_b); });
      }
      for (int i = 0; i < 6; ++i) {
        gs.lp_s1[0][i] = pack_down([&](const WavetableState& st) { return lane0_of(st.lp_s1[0][i]); });
        gs.lp_s2[0][i] = pack_down([&](const WavetableState& st) { return lane0_of(st.lp_s2[0][i]); });
      }
    }
    double phase[4] = {lanes_[0].state().phase[0], lanes_[1].state().phase[0],
                       lanes_[2].state().phase[0], lanes_[3].state().phase[0]};
    alignas(16) float gate_l[4];
    for (int l = 0; l < 4; ++l) gate_l[l] = lanes_[size_t(l)].state().gate.high() ? 1.0f : 0.0f;
    m4 gate_high(gate_l[0] > 0.5f, gate_l[1] > 0.5f, gate_l[2] > 0.5f, gate_l[3] > 0.5f);
    const f4* reset_p = io.in(kReset);
    const f4* phase_p = io.in(kPhaseIn);
    const f4* pm_p = io.in(kPm);
    const bool phase_connected = io.connected(kPhaseIn);
    m4 any_rise(false, false, false, false);
    f4* out = io.out(kOut);
    f4* phase_out = io.out(kPhase);
    for (int i = 0; i < frames; ++i) {
      alignas(16) float reset_l[4];
      reset_p[i].store(reset_l);
      m4 gate_now(reset_l[0] > 0.5f, reset_l[1] > 0.5f, reset_l[2] > 0.5f, reset_l[3] > 0.5f);
      const m4 rise = (~gate_high) & gate_now;
      gate_high = gate_now;
      if (any(rise)) {
        for (int l = 0; l < 4; ++l)
          if (rise[l]) phase[l] = 0.0;
        any_rise = any_rise | rise;
        const f4 zero(0.0f);
        for (int s = 0; s < 4; ++s) {
          for (int t = 0; t < 6; ++t) {
            gs.down[s][0].ax1[t] = select(rise, zero, gs.down[s][0].ax1[t]);
            gs.down[s][0].ay1[t] = select(rise, zero, gs.down[s][0].ay1[t]);
            gs.down[s][0].bx1[t] = select(rise, zero, gs.down[s][0].bx1[t]);
            gs.down[s][0].by1[t] = select(rise, zero, gs.down[s][0].by1[t]);
          }
          gs.down[s][0].prev_b = select(rise, zero, gs.down[s][0].prev_b);
        }
        for (int s = 0; s < 6; ++s) {
          gs.lp_s1[0][s] = select(rise, zero, gs.lp_s1[0][s]);
          gs.lp_s2[0][s] = select(rise, zero, gs.lp_s2[0][s]);
        }
      }
      alignas(16) float pho[4];
      for (int l = 0; l < 4; ++l) pho[l] = float(phase[l] - double(floor_f(float(phase[l]))));
      phase_out[i] = f4::load(pho);
      alignas(16) float inc_l[4], phase_in_l[4], pm_in_l[4];
      inc_buf_[i].store(inc_l);
      phase_p[i].store(phase_in_l);
      pm_p[i].store(pm_in_l);
      double rd_l[4];
      double steps_l[4];
      for (int l = 0; l < 4; ++l) {
        const double p0 = phase[l];
        const double read0 = (phase_connected ? double(phase_in_l[l]) + (p0 - p0) : p0) +
                             double(pm_in_l[l]);
        rd_l[l] = read0;
        steps_l[l] = double(inc_l[l]) * 0.0625;
        double np0 = p0 + double(inc_l[l]);
        np0 -= floor_d(np0);
        phase[l] = np0 >= 0.0 && np0 < 1.0 ? np0 : 0.0;
      }
      const f4 warp_render_amount = warp_p[i];
      const f4 warp_a = min(warp_render_amount, f4(1.0f));
      const f4 squeeze_coef = warp_a * f4(0.07957747155f);
      const f4 inc_f = f4::load(inc_l);
      f4 phases[16];
      if (model == 2) {
        warp_squeeze_phases(rd_l, steps_l, squeeze_coef, phases);
      } else {
        const simde__m128d rd0 = simde_mm_loadu_pd(rd_l);
        const simde__m128d rd1 = simde_mm_loadu_pd(rd_l + 2);
        const simde__m128d st0 = simde_mm_loadu_pd(steps_l);
        const simde__m128d st1 = simde_mm_loadu_pd(steps_l + 2);
        for (int j = 0; j < 16; ++j)
          phases[j] = warp_phase_clean4(model, warp_render_amount, frac4_pd(rd0, rd1, st0, st1, j), inc_f);
      }
      alignas(16) float frame_l[4];
      frame_p[i].store(frame_l);
      int frame_lo[4];
      int frame_hi[4];
      float frame_frac_l[4];
      const float* lo_tables[4];
      const float* hi_tables[4];
      bool any_blend = false;
      bool same_lo = true;
      bool same_hi = true;
      for (int l = 0; l < 4; ++l) {
        float now = frame_l[l];
        if (!(now > 0.0f)) now = 0.0f;
        if (now > frame_max) now = frame_max;
        const int lo = int(floor_f(now));
        const float frac = now - float(lo);
        const int hi = lo + 1 < data.frames ? lo + 1 : lo;
        frame_lo[l] = lo;
        frame_hi[l] = hi;
        frame_frac_l[l] = frac;
        lo_tables[l] = data.level(lo, 0);
        const bool blend = frac > 0.0f && hi != lo;
        hi_tables[l] = blend ? data.level(hi, 0) : lo_tables[l];
        any_blend = any_blend || blend;
        if (lo_tables[l] != lo_tables[0]) same_lo = false;
        if (hi_tables[l] != hi_tables[0]) same_hi = false;
      }
      const f4 ff = f4::load(frame_frac_l);
      int sizes[4] = {kFrameSize, kFrameSize, kFrameSize, kFrameSize};
      f4 subs[16];
      if (!any_blend) {
        for (int j = 0; j < 16; ++j) {
          if (same_lo) subs[j] = hermite_read4(lo_tables[0], kFrameSize, phases[j]);
          else subs[j] = hermite_read_tables4(lo_tables, sizes, phases[j]);
        }
      } else {
        for (int j = 0; j < 16; ++j) {
          const f4 a_ = same_lo ? hermite_read4(lo_tables[0], kFrameSize, phases[j])
                                : hermite_read_tables4(lo_tables, sizes, phases[j]);
          const f4 b_ = same_hi ? hermite_read4(hi_tables[0], kFrameSize, phases[j])
                                : hermite_read_tables4(hi_tables, sizes, phases[j]);
          subs[j] = a_ + (b_ - a_) * ff;
        }
      }
      f4 stage[8];
      for (int j = 0; j < 8; ++j) stage[j] = gs.down[0][0].process(subs[2 * j], subs[2 * j + 1]);
      f4 st4[4];
      for (int j = 0; j < 4; ++j) st4[j] = gs.down[1][0].process(stage[2 * j], stage[2 * j + 1]);
      const f4 s0 = gs.down[2][0].process(st4[0], st4[1]);
      const f4 s1 = gs.down[2][0].process(st4[2], st4[3]);
      f4 value = gs.lowpass_vec(0, gs.down[3][0].process(s0, s1));
      value = min(f4(1.5f), max(f4(-1.5f), value));
      out[i] = value;
    }
    alignas(16) float gate_out[4];
    for (int l = 0; l < 4; ++l) gate_out[l] = gate_high[l] ? 1.0f : 0.0f;
    alignas(16) float rise_l[4];
    for (int l = 0; l < 4; ++l) rise_l[l] = any_rise[l] ? 1.0f : 0.0f;
    alignas(16) float warp_last[4];
    warp_p[frames - 1].store(warp_last);
    for (int l = 0; l < 4; ++l) {
      WavetableState& st = lanes_[size_t(l)].state();
      st.phase[0] = phase[l];
      st.prev_unison = 1;
      st.last_warp_amount = warp_last[l];
      st.gate.set_high(gate_out[l] > 0.5f);
      if (rise_l[l] != 0.0f) {
        for (int v = 1; v < WavetableState::kVoices; ++v) st.phase[v] = 0.0;
        for (int g = 0; g < 2; ++g) {
          st.prev_read[g] = f4(0.0f);
          st.peak_slope[g] = f4(0.0f);
          st.have_prev[g] = f4(0.0f);
          st.hold_left[g] = f4(0.0f);
        }
        st.fade_old_warp = false;
        st.fade_left = 0;
        st.fade_old_amount = 0.0f;
        st.clear_filters = false;
        st.have_out = true;
        st.path_warp = true;
      }
    }
    for (int s = 0; s < 4; ++s) {
      for (int i = 0; i < 6; ++i) {
        alignas(16) float t[4];
        gs.down[s][0].ax1[i].store(t);
        for (int l = 0; l < 4; ++l)
          lanes_[size_t(l)].state().down[s][0].ax1[i] =
              set_lane0(lanes_[size_t(l)].state().down[s][0].ax1[i], t[l]);
        gs.down[s][0].ay1[i].store(t);
        for (int l = 0; l < 4; ++l)
          lanes_[size_t(l)].state().down[s][0].ay1[i] =
              set_lane0(lanes_[size_t(l)].state().down[s][0].ay1[i], t[l]);
        gs.down[s][0].bx1[i].store(t);
        for (int l = 0; l < 4; ++l)
          lanes_[size_t(l)].state().down[s][0].bx1[i] =
              set_lane0(lanes_[size_t(l)].state().down[s][0].bx1[i], t[l]);
        gs.down[s][0].by1[i].store(t);
        for (int l = 0; l < 4; ++l)
          lanes_[size_t(l)].state().down[s][0].by1[i] =
              set_lane0(lanes_[size_t(l)].state().down[s][0].by1[i], t[l]);
      }
      alignas(16) float t[4];
      gs.down[s][0].prev_b.store(t);
      for (int l = 0; l < 4; ++l)
        lanes_[size_t(l)].state().down[s][0].prev_b =
            set_lane0(lanes_[size_t(l)].state().down[s][0].prev_b, t[l]);
    }
    for (int i = 0; i < 6; ++i) {
      alignas(16) float t1[4], t2[4];
      gs.lp_s1[0][i].store(t1);
      gs.lp_s2[0][i].store(t2);
      for (int l = 0; l < 4; ++l) {
        auto& st = lanes_[size_t(l)].state();
        st.lp_s1[0][i] = set_lane0(st.lp_s1[0][i], t1[l]);
        st.lp_s2[0][i] = set_lane0(st.lp_s2[0][i], t2[l]);
      }
    }
  }

  void fallback(const GroupIo& io) {
    const int frames = io.frames;
    for (int k = 0; k < int(info.inlets.size()); ++k) {
      const f4* src = io.in(k);
      for (int i = 0; i < frames; ++i) {
        alignas(16) float v[4];
        src[i].store(v);
        for (int l = 0; l < 4; ++l) in_buf_[size_t(k)][size_t(l)][size_t(i)] = v[l];
      }
    }
    for (int p = 0; p < int(info.params.size()); ++p) {
      const f4* src = io.param(p);
      for (int i = 0; i < frames; ++i) {
        alignas(16) float v[4];
        src[i].store(v);
        for (int l = 0; l < 4; ++l) param_buf_[size_t(p)][size_t(l)][size_t(i)] = v[l];
      }
    }
    const GroupSignals& src = io.signals();
    const LaneBits fresh = io.fresh();
    GroupSignals lane_signals = src;
    lane_signals.frames = frames;
    for (int l = 0; l < 4; ++l) {
      LaneIo lane_io(lane_signals, l, ((fresh >> l) & 1u) != 0,
                     &in_buf_[0][size_t(l)][0], &param_buf_[0][size_t(l)][0],
                     &out_buf_[0][size_t(l)][0], ptrdiff_t(4 * kMaxFrames));
      lanes_[size_t(l)].process(lane_io);
    }
    for (int o = 0; o < int(info.outlets.size()); ++o) {
      f4* dst = io.out(o);
      for (int i = 0; i < frames; ++i) {
        alignas(16) float v[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        for (int l = 0; l < 4; ++l) v[l] = out_buf_[size_t(o)][size_t(l)][size_t(i)];
        dst[i] = f4::load(v);
      }
    }
  }

  std::array<WavetableScalar, 4> lanes_;
  f4 inc_buf_[kMaxFrames];
  alignas(16) float in_buf_[5][4][kMaxFrames] = {};
  alignas(16) float param_buf_[9][4][kMaxFrames] = {};
  alignas(16) float out_buf_[2][4][kMaxFrames] = {};
};

}
