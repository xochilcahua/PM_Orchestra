// SPDX-License-Identifier: GPL-3.0-or-later
// Hermite read adapted from eurorack plaits/dsp/oscillator/wavetable_oscillator.h at f4cfa7697095a28d292bff758beb51deb49b5a86 (MIT); the original header follows.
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
#include "mip_tables.h"

namespace pmo::wavetable {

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

PMO_WT_HOT f4 hermite_read4(const float* table, int size, f4 phase);

PMO_WT_HOT f4 hermite_gather_row(const float* table, int size, int i) {
  alignas(16) float tmp[4];
  const int mask = size - 1;
  tmp[0] = table[size_t((i - 1) & mask)];
  tmp[1] = table[size_t(i & mask)];
  tmp[2] = table[size_t((i + 1) & mask)];
  tmp[3] = table[size_t((i + 2) & mask)];
  return f4::load(tmp);
}

PMO_WT_HOT bool hermite_interior(int i, int size) { return i >= 1 && i + 2 < size; }

PMO_WT_HOT f4 hermite_eval(f4 x, f4 fl, f4 xm1, f4 x0, f4 x1, f4 x2) {
  const f4 f = x - fl;
  const f4 c = (x1 - xm1) * f4(0.5f);
  const f4 v = x0 - x1;
  const f4 w = c + v;
  const f4 a_ = w + v + (x2 - x0) * f4(0.5f);
  const f4 b_neg = w + a_;
  return (((a_ * f) - b_neg) * f + c) * f + x0;
}

PMO_WT_HOT f4 hermite_read_tables4(const float* const* tables, const int* sizes, f4 phase) {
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

PMO_WT_HOT f4 hermite_read_lanes4(const float* const* tables, const int* sizes, f4 phase) {
  if (tables[0] == tables[1] && tables[1] == tables[2] && tables[2] == tables[3] &&
      sizes[0] == sizes[1] && sizes[1] == sizes[2] && sizes[2] == sizes[3])
    return hermite_read4(tables[0], sizes[0], phase);
  return hermite_read_tables4(tables, sizes, phase);
}

PMO_WT_HOT f4 read_frame_clean_lanes4(const WavetableData& data, int frame, const int* lvl_lo,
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

struct CubicRows {
  f4 c0, c1, c2, c3;
};

PMO_WT_FORCE CubicRows cubic_transpose(f4 r0, f4 r1, f4 r2, f4 r3) {
  const f4 t0(simde_mm_unpacklo_ps(r0.v, r1.v));
  const f4 t2(simde_mm_unpackhi_ps(r0.v, r1.v));
  const f4 t1(simde_mm_unpacklo_ps(r2.v, r3.v));
  const f4 t3(simde_mm_unpackhi_ps(r2.v, r3.v));
  return {f4(simde_mm_movelh_ps(t0.v, t1.v)), f4(simde_mm_movehl_ps(t1.v, t0.v)),
          f4(simde_mm_movelh_ps(t2.v, t3.v)), f4(simde_mm_movehl_ps(t3.v, t2.v))};
}

inline constexpr float kRoundToIndex = 12582912.0f;
inline constexpr uint32_t kIndexMask = uint32_t(kFrameSize - 1);
#if defined(__aarch64__)
inline constexpr int kReadsTogether = 4;
#else
inline constexpr int kReadsTogether = 1;
#endif

template <bool SameTable, class Emit>
PMO_WT_FORCE void cubic_read16(const f4* const* cubics, const f4* xs, Emit&& emit) {
  constexpr int n = kReadsTogether;
  alignas(16) uint32_t index[16][4];
  f4 g[16];
  for (int j = 0; j < 16; ++j) {
    const f4 rounded = xs[j] + f4(kRoundToIndex);
    rounded.store(reinterpret_cast<float*>(index[j]));
    g[j] = xs[j] - (rounded - f4(kRoundToIndex));
  }
  const f4* t0 = cubics[0];
  const f4* t1 = SameTable ? t0 : cubics[1];
  const f4* t2 = SameTable ? t0 : cubics[2];
  const f4* t3 = SameTable ? t0 : cubics[3];
  for (int j = 0; j < 16; j += n) {
    CubicRows rows[n];
    f4 y[n];
    for (int q = 0; q < n; ++q) {
      const uint32_t* at = index[j + q];
      rows[q] = cubic_transpose(t0[at[0] & kIndexMask], t1[at[1] & kIndexMask],
                                t2[at[2] & kIndexMask], t3[at[3] & kIndexMask]);
    }
    for (int q = 0; q < n; ++q) y[q] = rows[q].c3 * g[j + q];
    for (int q = 0; q < n; ++q) y[q] = y[q] + rows[q].c2;
    for (int q = 0; q < n; ++q) y[q] = y[q] * g[j + q];
    for (int q = 0; q < n; ++q) y[q] = y[q] + rows[q].c1;
    for (int q = 0; q < n; ++q) y[q] = y[q] * g[j + q];
    for (int q = 0; q < n; ++q) y[q] = y[q] + rows[q].c0;
    for (int q = 0; q < n; ++q) emit(j + q, y[q]);
  }
}

PMO_WT_APART void cubic_read_lanes16(const f4* const* cubics, bool same_table, const f4* xs,
                                     f4* out) {
  if (same_table) cubic_read16<true>(cubics, xs, [&](int j, f4 y) { out[j] = y; });
  else cubic_read16<false>(cubics, xs, [&](int j, f4 y) { out[j] = y; });
}

PMO_WT_APART void cubic_read_frames16(const f4* const* lo, bool same_lo, const f4* const* hi,
                                      bool same_hi, bool blend, f4 frac, const f4* xs, f4* out) {
  cubic_read_lanes16(lo, same_lo, xs, out);
  if (!blend) return;
  f4 upper[16];
  cubic_read_lanes16(hi, same_hi, xs, upper);
  for (int j = 0; j < 16; ++j) out[j] = out[j] + (upper[j] - out[j]) * frac;
}

PMO_WT_HOT f4 hermite_read4(const float* table, int size, f4 phase) {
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

#if defined(PMO_WT_HAS_AVX2)
template <bool SameTable>
PMO_WT_AVX2 __m256 f8_cubic_eval_offsets(const char* b0, const char* b1, const char* b2,
                                         const char* b3, const uint32_t* off, __m256 f) {
  const __m256 r0 = _mm256_insertf128_ps(
      _mm256_castps128_ps256(_mm_load_ps(reinterpret_cast<const float*>(b0 + off[0]))),
      _mm_load_ps(reinterpret_cast<const float*>(b0 + off[4])), 1);
  const __m256 r1 = _mm256_insertf128_ps(
      _mm256_castps128_ps256(_mm_load_ps(reinterpret_cast<const float*>(b1 + off[1]))),
      _mm_load_ps(reinterpret_cast<const float*>(b1 + off[5])), 1);
  const __m256 r2 = _mm256_insertf128_ps(
      _mm256_castps128_ps256(_mm_load_ps(reinterpret_cast<const float*>(b2 + off[2]))),
      _mm_load_ps(reinterpret_cast<const float*>(b2 + off[6])), 1);
  const __m256 r3 = _mm256_insertf128_ps(
      _mm256_castps128_ps256(_mm_load_ps(reinterpret_cast<const float*>(b3 + off[3]))),
      _mm_load_ps(reinterpret_cast<const float*>(b3 + off[7])), 1);
  const __m256 u0 = _mm256_unpacklo_ps(r0, r1);
  const __m256 u2 = _mm256_unpackhi_ps(r0, r1);
  const __m256 u1 = _mm256_unpacklo_ps(r2, r3);
  const __m256 u3 = _mm256_unpackhi_ps(r2, r3);
  const __m256 c3 = _mm256_shuffle_ps(u2, u3, _MM_SHUFFLE(3, 2, 3, 2));
  const __m256 c2 = _mm256_shuffle_ps(u2, u3, _MM_SHUFFLE(1, 0, 1, 0));
  __m256 y = _mm256_add_ps(_mm256_mul_ps(c3, f), c2);
  const __m256 c1 = _mm256_shuffle_ps(u0, u1, _MM_SHUFFLE(3, 2, 3, 2));
  const __m256 c0 = _mm256_shuffle_ps(u0, u1, _MM_SHUFFLE(1, 0, 1, 0));
  y = _mm256_add_ps(_mm256_mul_ps(y, f), c1);
  return _mm256_add_ps(_mm256_mul_ps(y, f), c0);
}

template <bool SameTable>
PMO_WT_AVX2 __m256 f8_cubic_read(const f4* const* cubics, __m256 x) {
  static_assert(sizeof(f4) == 16);
  const __m256 round_c = _mm256_set1_ps(kRoundToIndex);
  const __m256 rounded = _mm256_add_ps(x, round_c);
  const __m256 f = _mm256_sub_ps(x, _mm256_sub_ps(rounded, round_c));
  const __m256i idx = _mm256_and_si256(_mm256_slli_epi32(_mm256_castps_si256(rounded), 4),
                                       _mm256_set1_epi32((kFrameSize - 1) << 4));
  alignas(32) uint32_t off[8];
  _mm256_store_si256(reinterpret_cast<__m256i*>(off), idx);
  const char* b0 = reinterpret_cast<const char*>(cubics[0]);
  const char* b1 = SameTable ? b0 : reinterpret_cast<const char*>(cubics[1]);
  const char* b2 = SameTable ? b0 : reinterpret_cast<const char*>(cubics[2]);
  const char* b3 = SameTable ? b0 : reinterpret_cast<const char*>(cubics[3]);
  return f8_cubic_eval_offsets<SameTable>(b0, b1, b2, b3, off, f);
}

PMO_WT_AVX2 __m256 f8_hermite_eval(__m256 x, __m256 fl, __m256 xm1, __m256 x0, __m256 x1,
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

PMO_WT_AVX2 __m256 f8_hermite_padded(const float* table, int size, __m256 phase) {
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

PMO_WT_AVX2 __m256 f8_hermite_same(const float* table, int size, __m256 phase) {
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

PMO_WT_AVX2 __m256 f8_hermite_tables(const float* const* tables, const int* sizes, __m256 phase) {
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

PMO_WT_AVX2 __m256 f8_read_frame_clean(const WavetableData& data, int frame, const int* lvl_lo,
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

}
