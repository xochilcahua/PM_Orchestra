// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

#include <simde/x86/sse4.2.h>

namespace pmo {

constexpr int kLanes = 4;
constexpr int kMaxFrames = 64;

struct m4 {
  simde__m128 v;

  m4() : v(simde_mm_setzero_ps()) {}
  explicit m4(simde__m128 raw) : v(raw) {}
  explicit m4(bool all_lanes) : v(all_lanes ? all().v : simde_mm_setzero_ps()) {}
  m4(bool b0, bool b1, bool b2, bool b3) {
    v = simde_mm_castsi128_ps(
        simde_mm_set_epi32(b3 ? -1 : 0, b2 ? -1 : 0, b1 ? -1 : 0, b0 ? -1 : 0));
  }
  static m4 all() { return m4(simde_mm_castsi128_ps(simde_mm_set1_epi32(-1))); }

  bool operator[](int lane) const {
    alignas(16) int32_t w[4];
    simde_mm_store_si128(reinterpret_cast<simde__m128i*>(w), simde_mm_castps_si128(v));
    return w[lane] != 0;
  }
};

inline bool any(m4 m) { return simde_mm_movemask_ps(m.v) != 0; }
inline bool none(m4 m) { return simde_mm_movemask_ps(m.v) == 0; }
inline m4 operator&(m4 a, m4 b) { return m4(simde_mm_and_ps(a.v, b.v)); }
inline m4 operator|(m4 a, m4 b) { return m4(simde_mm_or_ps(a.v, b.v)); }
inline m4 operator~(m4 a) { return m4(simde_mm_andnot_ps(a.v, m4::all().v)); }

struct f4 {
  simde__m128 v;

  f4() : v(simde_mm_setzero_ps()) {}
  f4(float x) : v(simde_mm_set1_ps(x)) {}
  f4(float a, float b, float c, float d) : v(simde_mm_set_ps(d, c, b, a)) {}
  explicit f4(simde__m128 raw) : v(raw) {}

  static f4 load(const float* p) { return f4(simde_mm_loadu_ps(p)); }
  void store(float* p) const { simde_mm_storeu_ps(p, v); }

  float operator[](int lane) const {
    alignas(16) float t[4];
    simde_mm_store_ps(t, v);
    return t[lane];
  }

  f4& operator+=(f4 b) { v = simde_mm_add_ps(v, b.v); return *this; }
  f4& operator-=(f4 b) { v = simde_mm_sub_ps(v, b.v); return *this; }
  f4& operator*=(f4 b) { v = simde_mm_mul_ps(v, b.v); return *this; }
  f4& operator/=(f4 b) { v = simde_mm_div_ps(v, b.v); return *this; }
};

inline f4 operator+(f4 a, f4 b) { return f4(simde_mm_add_ps(a.v, b.v)); }
inline f4 operator-(f4 a, f4 b) { return f4(simde_mm_sub_ps(a.v, b.v)); }
inline f4 operator*(f4 a, f4 b) { return f4(simde_mm_mul_ps(a.v, b.v)); }
inline f4 operator/(f4 a, f4 b) { return f4(simde_mm_div_ps(a.v, b.v)); }
inline f4 operator-(f4 a) { return f4(simde_mm_xor_ps(a.v, simde_mm_set1_ps(-0.0f))); }

inline m4 operator<(f4 a, f4 b) { return m4(simde_mm_cmplt_ps(a.v, b.v)); }
inline m4 operator<=(f4 a, f4 b) { return m4(simde_mm_cmple_ps(a.v, b.v)); }
inline m4 operator>(f4 a, f4 b) { return m4(simde_mm_cmpgt_ps(a.v, b.v)); }
inline m4 operator>=(f4 a, f4 b) { return m4(simde_mm_cmpge_ps(a.v, b.v)); }
inline m4 operator==(f4 a, f4 b) { return m4(simde_mm_cmpeq_ps(a.v, b.v)); }
inline m4 operator!=(f4 a, f4 b) { return m4(simde_mm_cmpneq_ps(a.v, b.v)); }

inline f4 select(m4 m, f4 if_true, f4 if_false) {
  return f4(simde_mm_or_ps(simde_mm_and_ps(m.v, if_true.v), simde_mm_andnot_ps(m.v, if_false.v)));
}

inline f4 min(f4 a, f4 b) { return select(a < b, a, b); }
inline f4 max(f4 a, f4 b) { return select(a > b, a, b); }
inline f4 abs(f4 a) { return f4(simde_mm_andnot_ps(simde_mm_set1_ps(-0.0f), a.v)); }
inline f4 floor(f4 a) {
#if defined(__SSE4_1__)
  return f4(simde_mm_floor_ps(a.v));
#elif defined(__x86_64__) || defined(_M_X64)
  const f4 zero(0.0f);
  const f4 one(1.0f);
  f4 t(simde_mm_cvtepi32_ps(simde_mm_cvttps_epi32(a.v)));
  t = select(t > a, t - one, t);
  const m4 trivial = ~(abs(a) < f4(8388608.0f)) | (a == zero);
  return select(trivial, a, t);
#else
  return f4(simde_mm_floor_ps(a.v));
#endif
}

}
