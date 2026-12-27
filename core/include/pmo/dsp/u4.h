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

inline float to_float(uint32_t x) { return static_cast<float>(x); }

inline f4 to_float(u4 a) {
#if defined(SIMDE_ARM_NEON_A64V8_NATIVE)
  return f4(vcvtq_f32_u32(vreinterpretq_u32_s64(a.v)));
#else
  const u4 hi = shift_right_logical<8>(a);
  const u4 lo = a & u4(0xFFu);
  return to_f4(hi) * f4(256.0f) + to_f4(lo);
#endif
}

inline f4 to_f4_unsigned(u4 a) { return to_float(a); }

inline m4 operator<(u4 a, u4 b) {
  const u4 sign(0x80000000u);
  return m4(simde_mm_castsi128_ps(simde_mm_cmplt_epi32((a ^ sign).v, (b ^ sign).v)));
}

inline m4 operator>(u4 a, u4 b) { return b < a; }
inline m4 operator<=(u4 a, u4 b) { return ~(b < a); }
inline m4 operator>=(u4 a, u4 b) { return ~(a < b); }
inline m4 operator==(u4 a, u4 b) {
  return m4(simde_mm_castsi128_ps(simde_mm_cmpeq_epi32(a.v, b.v)));
}
inline m4 operator!=(u4 a, u4 b) { return ~(a == b); }

inline uint32_t select(bool m, uint32_t a, uint32_t b) { return m ? a : b; }

inline u4 select(m4 m, u4 a, u4 b) {
  return u4(simde_mm_or_si128(simde_mm_and_si128(simde_mm_castps_si128(m.v), a.v),
                              simde_mm_andnot_si128(simde_mm_castps_si128(m.v), b.v)));
}

inline uint32_t add_one_saturating(uint32_t a) { return a == 0xFFFFFFFFu ? a : a + 1u; }

inline u4 add_one_saturating(u4 a) {
  return select(a == u4(0xFFFFFFFFu), a, a + u4(1u));
}

}
