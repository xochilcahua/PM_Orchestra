// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <vector>

namespace pmot {

inline uint32_t bits(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }
inline float from_bits(uint32_t u) { float f; std::memcpy(&f, &u, 4); return f; }

inline bool same(float a, float b) {
  if (std::isnan(a) && std::isnan(b)) return true;
  return bits(a) == bits(b);
}

struct XorShift {
  uint64_t s;
  explicit XorShift(uint64_t seed) : s(seed ? seed : 0x9E3779B97F4A7C15ull) {}
  uint32_t next() {
    s ^= s << 13; s ^= s >> 7; s ^= s << 17;
    return uint32_t(s >> 32);
  }
  float signed_unit() { return float(int32_t(next())) * (1.0f / 2147483648.0f); }
};

inline std::vector<float> special_values() {
  std::vector<float> v = {
      0.0f, -0.0f, from_bits(1u), from_bits(0x80000001u), from_bits(0x007FFFFFu),
      from_bits(0x807FFFFFu), from_bits(0x00400000u), FLT_MIN, -FLT_MIN, 1.0f, -1.0f,
      0.5f, -0.5f, 1.5f, -1.5f, 2.5f, -2.5f, 3.0f, -3.0f, 0.1f, -0.1f, 0.999999940f,
      1.00000012f, 8388607.5f, -8388607.5f, 8388608.0f, 16777216.0f, 1e-20f, -1e-20f,
      1e20f, -1e20f, 1e30f, -1e30f, 1e38f, FLT_MAX, -FLT_MAX, FLT_EPSILON,
      std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity(),
      from_bits(0x7FC00000u), from_bits(0xFFC00000u), 1e-38f, 1e-39f, -1e-39f};
  return v;
}

inline std::vector<float> random_values(size_t n, uint64_t seed) {
  XorShift r(seed);
  std::vector<float> v;
  v.reserve(n);
  for (size_t i = 0; i < n; ++i) {
    switch (i % 4) {
      case 0: v.push_back(from_bits(r.next())); break;
      case 1: v.push_back(r.signed_unit() * 1000.0f); break;
      case 2: v.push_back(from_bits(r.next() & 0x807FFFFFu)); break;
      default: v.push_back(from_bits(r.next() & 0xFF7FFFFFu)); break;
    }
  }
  return v;
}

struct Pairs { std::vector<float> a, b; };
inline Pairs make_pairs(size_t n_random = 20000, uint64_t seed = 1234) {
  Pairs p;
  const auto sp = special_values();
  for (float x : sp) for (float y : sp) { p.a.push_back(x); p.b.push_back(y); }
  p.a.reserve(p.a.size() + n_random);
  const auto ra = random_values(n_random, seed), rb = random_values(n_random, seed ^ 0xABCDEFu);
  p.a.insert(p.a.end(), ra.begin(), ra.end());
  p.b.insert(p.b.end(), rb.begin(), rb.end());
  while (p.a.size() % 4) { p.a.push_back(1.0f); p.b.push_back(2.0f); }
  return p;
}

}
