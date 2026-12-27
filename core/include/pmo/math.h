// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>

#include <pmo/lanes.h>

namespace pmo::math {

#if defined(__GNUC__) && !defined(__clang__)
#define PMO_MATH_HOT __attribute__((always_inline)) inline
#else
#define PMO_MATH_HOT inline
#endif

inline float select(bool m, float a, float b) { return m ? a : b; }
inline float min(float a, float b) { return a < b ? a : b; }
inline float max(float a, float b) { return a > b ? a : b; }
inline float abs(float a) { return std::fabs(a); }
inline float sqrt(float a) { return std::sqrt(a); }
inline f4 sqrt(f4 a) { return f4(simde_mm_sqrt_ps(a.v)); }
inline float floor(float a) {
#if defined(__SSE4_1__)
  return simde_mm_cvtss_f32(simde_mm_floor_ss(simde_mm_setzero_ps(), simde_mm_set_ss(a)));
#elif defined(__x86_64__) || defined(_M_X64)
  if (!(a >= -8388608.0f && a < 8388608.0f)) return std::floor(a);
  const float t = static_cast<float>(static_cast<int32_t>(a));
  return a == 0.0f ? a : (t > a ? t - 1.0f : t);
#else
  return std::floor(a);
#endif
}
using pmo::select;
using pmo::min;
using pmo::max;
using pmo::abs;
using pmo::floor;

namespace detail {

constexpr double kLn2 = 0.693147180559945309417232121458;
constexpr double kPi = 3.14159265358979323846264338327950288;

inline uint32_t bits_of(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }
inline float float_of(uint32_t u) { float f; std::memcpy(&f, &u, 4); return f; }

inline float pow2i(float n) { return float_of(uint32_t(int32_t(n) + 127) << 23); }
inline f4 pow2i(f4 n) {
  const simde__m128i i = simde_mm_add_epi32(simde_mm_cvttps_epi32(n.v), simde_mm_set1_epi32(127));
  return f4(simde_mm_castsi128_ps(simde_mm_slli_epi32(i, 23)));
}

inline float split_exponent(float x, float& m) {
  const uint32_t b = bits_of(x);
  m = float_of((b & 0x007FFFFFu) | 0x3F800000u);
  return float(int32_t(b >> 23) - 127);
}
inline f4 split_exponent(f4 x, f4& m) {
  const simde__m128i b = simde_mm_castps_si128(x.v);
  m = f4(simde_mm_castsi128_ps(simde_mm_or_si128(simde_mm_and_si128(b, simde_mm_set1_epi32(0x007FFFFF)),
                                                 simde_mm_set1_epi32(0x3F800000))));
  return f4(simde_mm_cvtepi32_ps(simde_mm_sub_epi32(simde_mm_srli_epi32(b, 23), simde_mm_set1_epi32(127))));
}

template <class T> PMO_MATH_HOT T exp2_t(T x) {
  x = min(max(x, T(-126.0f)), T(127.0f));
  const T n = floor(x + T(0.5f));
  const T f = x - n;
  constexpr float c1 = float(kLn2);
  constexpr float c2 = float(kLn2 * kLn2 / 2.0);
  constexpr float c3 = float(kLn2 * kLn2 * kLn2 / 6.0);
  constexpr float c4 = float(kLn2 * kLn2 * kLn2 * kLn2 / 24.0);
  constexpr float c5 = float(kLn2 * kLn2 * kLn2 * kLn2 * kLn2 / 120.0);
  constexpr float c6 = float(kLn2 * kLn2 * kLn2 * kLn2 * kLn2 * kLn2 / 720.0);
  constexpr float c7 = float(kLn2 * kLn2 * kLn2 * kLn2 * kLn2 * kLn2 * kLn2 / 5040.0);
  T p = T(c7);
  p = p * f + T(c6);
  p = p * f + T(c5);
  p = p * f + T(c4);
  p = p * f + T(c3);
  p = p * f + T(c2);
  p = p * f + T(c1);
  p = p * f + T(1.0f);
  return p * pow2i(n);
}

template <class T> inline void split12(T a, T& hi, T& lo) {
  const T c = a * T(4097.0f);
  hi = c - (c - a);
  lo = a - hi;
}

template <class T> PMO_MATH_HOT T log2_t(T x) {
  x = max(x, T(1.17549435e-38f));
  T m;
  T e = split_exponent(x, m);
  const auto big = m > T(1.41421356f);
  m = select(big, m * T(0.5f), m);
  e = select(big, e + T(1.0f), e);

  const T r = m - T(1.0f);
  const T d = m + T(1.0f);
  const T d_lo = m - (d - T(1.0f));
  const T z = r / d;
  T zh, zl, dh, dl;
  split12(z, zh, zl);
  split12(d, dh, dl);
  const T rem = ((((r - zh * dh) - zh * dl) - zl * dh) - zl * dl) - z * d_lo;
  const T z_lo = rem / d;

  constexpr double k = 2.0 / kLn2;
  constexpr float kh = float(double(long(k * 1024.0)) / 1024.0);
  constexpr float kl = float(k - double(kh));
  const T z2 = z * z;
  T q = T(float(k / 9.0));
  q = q * z2 + T(float(k / 7.0));
  q = q * z2 + T(float(k / 5.0));
  q = q * z2 + T(float(k / 3.0));
  const T tail = q * z2 * z;

  const T t1 = T(kh) * zh;
  const T s = e + t1;
  const T bb = s - e;
  const T err = (e - (s - bb)) + (t1 - bb);
  const T small = ((((err + T(kh) * zl) + T(kl) * z) + T(float(k)) * z_lo) + tail);
  return s + small;
}

template <class T> PMO_MATH_HOT T sin_poly(T y) {
  const T y2 = y * y;
  T p = T(float(1.0 / 6227020800.0));
  p = p * y2 + T(float(-1.0 / 39916800.0));
  p = p * y2 + T(float(1.0 / 362880.0));
  p = p * y2 + T(float(-1.0 / 5040.0));
  p = p * y2 + T(float(1.0 / 120.0));
  p = p * y2 + T(float(-1.0 / 6.0));
  p = p * y2 + T(1.0f);
  return p * y;
}

template <class T> PMO_MATH_HOT T cos_poly(T y) {
  const T y2 = y * y;
  T p = T(float(1.0 / 479001600.0));
  p = p * y2 + T(float(-1.0 / 3628800.0));
  p = p * y2 + T(float(1.0 / 40320.0));
  p = p * y2 + T(float(-1.0 / 720.0));
  p = p * y2 + T(float(1.0 / 24.0));
  p = p * y2 + T(float(-0.5));
  return p * y2 + T(1.0f);
}

constexpr float kTwoPiHi = 6.28125f;
constexpr float kTwoPiMid = float(2.0 * kPi - 6.28125);
constexpr float kTwoPiLo = float(2.0 * kPi - 6.28125 - double(kTwoPiMid));
constexpr float kPiHi = 3.140625f;
constexpr float kPiMid = float(kPi - 3.140625);
constexpr float kPiLo = float(kPi - 3.140625 - double(kPiMid));
constexpr float kHalfPiHi = 1.5703125f;
constexpr float kHalfPiMid = float(kPi / 2.0 - 1.5703125);
constexpr float kHalfPiLo = float(kPi / 2.0 - 1.5703125 - double(kHalfPiMid));

template <class T> PMO_MATH_HOT T reduce_pi(T x) {
  const T n = floor(x * T(float(1.0 / (2.0 * kPi))) + T(0.5f));
  return ((x - n * T(kTwoPiHi)) - n * T(kTwoPiMid)) - n * T(kTwoPiLo);
}

template <class T> PMO_MATH_HOT T sin_t(T x) {
  const T r = reduce_pi(x);
  const T a = abs(r);
  T t = ((T(kPiHi) - a) + T(kPiMid)) + T(kPiLo);
  t = select(r < T(0.0f), -t, t);
  return sin_poly(select(a > T(1.57079637f), t, r));
}

template <class T> PMO_MATH_HOT T cos_t(T x) {
  const T a = abs(reduce_pi(x));
  return sin_poly(((T(kHalfPiHi) - a) + T(kHalfPiMid)) + T(kHalfPiLo));
}

template <class T> PMO_MATH_HOT T tan_pi_t(T x) {
  const T a = min(abs(x), T(0.4999f));
  const auto big = a > T(0.25f);
  const T u = select(big, T(0.5f) - a, a);
  const T y = u * T(float(kPi));
  const T s = sin_poly(y), c = cos_poly(y);
  const T t = select(big, c, s) / select(big, s, c);
  return select(x < T(0.0f), -t, t);
}

template <class T> PMO_MATH_HOT T tanh_t(T x) {
  const T a = min(abs(x), T(16.0f));
  const T e = exp2_t(a * T(float(2.0 / kLn2)));
  const T t = T(1.0f) - T(2.0f) / (e + T(1.0f));
  return select(x < T(0.0f), -t, t);
}

template <class T> PMO_MATH_HOT T atan_t(T x) {
  const T a = abs(x);
  const auto r2 = a > T(2.414213562373095f);
  const auto r1 = a > T(0.414213562373095f);
  const T z1 = (a - T(1.0f)) / (a + T(1.0f));
  const T z2 = T(-1.0f) / max(a, T(1.0f));
  const T z = select(r2, z2, select(r1, z1, a));
  const T offset = select(r2, T(float(kPi * 0.5)), select(r1, T(float(kPi * 0.25)), T(0.0f)));
  const T z2_sq = z * z;
  T p = T(float(-1.0 / 15.0));
  p = p * z2_sq + T(float(1.0 / 13.0));
  p = p * z2_sq + T(float(-1.0 / 11.0));
  p = p * z2_sq + T(float(1.0 / 9.0));
  p = p * z2_sq + T(float(-1.0 / 7.0));
  p = p * z2_sq + T(float(1.0 / 5.0));
  p = p * z2_sq + T(float(-1.0 / 3.0));
  p = p * z2_sq + T(1.0f);
  const T res = offset + p * z;
  return select(x < T(0.0f), -res, res);
}

}

PMO_MATH_HOT float exp2(float x) { return detail::exp2_t(x); }
PMO_MATH_HOT f4 exp2(f4 x) { return detail::exp2_t(x); }
PMO_MATH_HOT float log2(float x) { return detail::log2_t(x); }
PMO_MATH_HOT f4 log2(f4 x) { return detail::log2_t(x); }
PMO_MATH_HOT float sin(float x) { return detail::sin_t(x); }
PMO_MATH_HOT f4 sin(f4 x) { return detail::sin_t(x); }
PMO_MATH_HOT float cos(float x) { return detail::cos_t(x); }
PMO_MATH_HOT f4 cos(f4 x) { return detail::cos_t(x); }
PMO_MATH_HOT float tan_pi(float x) { return detail::tan_pi_t(x); }
PMO_MATH_HOT f4 tan_pi(f4 x) { return detail::tan_pi_t(x); }
PMO_MATH_HOT float tanh(float x) { return detail::tanh_t(x); }
PMO_MATH_HOT f4 tanh(f4 x) { return detail::tanh_t(x); }
PMO_MATH_HOT float atan(float x) { return detail::atan_t(x); }
PMO_MATH_HOT f4 atan(f4 x) { return detail::atan_t(x); }

template <class T> inline T note_to_freq(T note) {
  return detail::exp2_t((note - T(69.0f)) * T(float(1.0 / 12.0))) * T(440.0f);
}
template <class T> inline T db_to_gain(T db) {
  return detail::exp2_t(db * T(float(3.321928094887362347870319429489 / 20.0)));
}

}
