// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

#include <pmo/lanes.h>

namespace pmo::dsp {

struct u4 {
  simde__m128i v;

  u4() : v(simde_mm_setzero_si128()) {}
  u4(uint32_t x) : v(simde_mm_set1_epi32(int32_t(x))) {}
  u4(uint32_t a, uint32_t b, uint32_t c, uint32_t d)
      : v(simde_mm_set_epi32(int32_t(d), int32_t(c), int32_t(b), int32_t(a))) {}
  explicit u4(simde__m128i raw) : v(raw) {}

  static u4 load(const uint32_t* p) { return u4(simde_mm_loadu_si128(p)); }
  void store(uint32_t* p) const { simde_mm_storeu_si128(p, v); }

  uint32_t operator[](int lane) const {
    alignas(16) uint32_t t[4];
    simde_mm_store_si128(reinterpret_cast<simde__m128i*>(t), v);
    return t[lane];
  }
  void set_lane(int lane, uint32_t x) {
    alignas(16) uint32_t t[4];
    store(t);
    t[lane] = x;
    *this = load(t);
  }
};

inline u4 operator+(u4 a, u4 b) { return u4(simde_mm_add_epi32(a.v, b.v)); }
inline u4 operator-(u4 a, u4 b) { return u4(simde_mm_sub_epi32(a.v, b.v)); }
inline u4 operator^(u4 a, u4 b) { return u4(simde_mm_xor_si128(a.v, b.v)); }
inline u4 operator&(u4 a, u4 b) { return u4(simde_mm_and_si128(a.v, b.v)); }
inline u4 operator|(u4 a, u4 b) { return u4(simde_mm_or_si128(a.v, b.v)); }
inline u4 operator~(u4 a) { return u4(simde_mm_andnot_si128(a.v, simde_mm_set1_epi32(-1))); }
inline u4 and_not(u4 a, u4 b) { return u4(simde_mm_andnot_si128(a.v, b.v)); }

template <int N>
inline u4 shift_left(u4 a) {
  return u4(simde_mm_slli_epi32(a.v, N));
}
template <int N>
inline u4 shift_right_logical(u4 a) {
  return u4(simde_mm_srli_epi32(a.v, N));
}
template <int N>
inline u4 shift_right_arithmetic(u4 a) {
  return u4(simde_mm_srai_epi32(a.v, N));
}
template <int N>
inline u4 rotate_left(u4 a) {
  return shift_left<N>(a) | shift_right_logical<32 - N>(a);
}
inline u4 multiply_by_5(u4 a) { return shift_left<2>(a) + a; }
inline u4 multiply_by_9(u4 a) { return shift_left<3>(a) + a; }

inline u4 bits_of(f4 a) { return u4(simde_mm_castps_si128(a.v)); }
inline f4 float_of_bits(u4 a) { return f4(simde_mm_castsi128_ps(a.v)); }
inline f4 to_f4(u4 a) { return f4(simde_mm_cvtepi32_ps(a.v)); }

}
