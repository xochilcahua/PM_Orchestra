// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/lanes.h>
#include <pmo/math.h>

#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "support/bits.h"

namespace pmot {

constexpr double kPi = 3.14159265358979323846264338327950288;

template <class T> struct LaneTraits;
template <> struct LaneTraits<float> {
  static constexpr int kN = 1;
  static float get(float x, int) { return x; }
};
template <> struct LaneTraits<pmo::f4> {
  static constexpr int kN = 4;
  static float get(pmo::f4 x, int l) { return x[l]; }
};
template <class T> inline constexpr int kLanesOf = LaneTraits<T>::kN;
template <class T> inline float lane(T x, int l) { return LaneTraits<T>::get(x, l); }

template <class T, class Fn> inline T build_impl(Fn&& fn, float*) { return fn(0); }
template <class T, class Fn> inline T build_impl(Fn&& fn, pmo::f4*) {
  return pmo::f4(fn(0), fn(1), fn(2), fn(3));
}
template <class T, class Fn> inline T build(Fn&& fn) { return build_impl<T>(fn, static_cast<T*>(nullptr)); }

inline float tabs(float x) { return std::fabs(x); }
inline pmo::f4 tabs(pmo::f4 x) { return pmo::abs(x); }

inline std::complex<double> dft_at(const std::vector<float>& x, size_t start, size_t n, double f,
                                   double fs) {
  const double w = 2.0 * kPi * f / fs;
  double re = 0, im = 0;
  for (size_t i = 0; i < n; ++i) {
    const double ph = w * double(i);
    re += double(x[start + i]) * std::cos(ph);
    im -= double(x[start + i]) * std::sin(ph);
  }
  return {re / double(n), im / double(n)};
}

inline double to_db(double lin) { return 20.0 * std::log10(lin); }

inline std::vector<float> make_noise(size_t n, uint64_t seed, float amp = 1.0f) {
  XorShift r(seed);
  std::vector<float> v(n);
  for (auto& s : v) s = r.signed_unit() * amp;
  return v;
}

inline std::vector<float> make_sweep(size_t n, double fs, double f0, double f1, float amp = 0.9f) {
  std::vector<float> v(n);
  double phase = 0.0;
  const double ratio = std::log(f1 / f0);
  for (size_t i = 0; i < n; ++i) {
    const double f = f0 * std::exp(ratio * double(i) / double(n));
    phase += 2.0 * kPi * f / fs;
    if (phase > kPi) phase -= 2.0 * kPi;
    v[i] = amp * pmo::math::sin(float(phase));
  }
  return v;
}

inline uint64_t hash_floats(const std::vector<float>& v, uint64_t h = 0xcbf29ce484222325ull) {
  for (float f : v) {
    uint32_t b = bits(f);
    for (int i = 0; i < 4; ++i) {
      h ^= (b >> (8 * i)) & 0xFFu;
      h *= 0x100000001b3ull;
    }
  }
  return h;
}

inline std::string hex64(uint64_t h) {
  char buf[32];
  std::snprintf(buf, sizeof buf, "0x%016llxULL", static_cast<unsigned long long>(h));
  return buf;
}

inline std::string evidence_dir() {
  const char* d = std::getenv("PMO_EVIDENCE_DIR");
  return d ? std::string(d) : std::string();
}

}
