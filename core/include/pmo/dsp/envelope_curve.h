// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/dsp/lane_mask.h>
#include <pmo/math.h>

namespace pmo::dsp {

template <class T>
inline T curve_series(T z) {
  T p = T(1.0f / 5040.0f);
  p = p * z + T(1.0f / 720.0f);
  p = p * z + T(1.0f / 120.0f);
  p = p * z + T(1.0f / 24.0f);
  p = p * z + T(1.0f / 6.0f);
  p = p * z + T(0.5f);
  return p * z + T(1.0f);
}

template <class T>
inline T curve_shape(T frac, T curve) {
  const T b = curve * T(-3.0f);
  const T u = b * T(0.6931471805599453f);
  const T direct = (math::exp2(b * frac) - T(1.0f)) / (math::exp2(b) - T(1.0f));
  const T small = frac * curve_series(u * frac) / curve_series(u);
  const T shaped = math::select(math::abs(b) < T(0.25f), small, direct);
  return math::min(math::max(shaped, T(0.0f)), T(1.0f));
}

template <class T>
struct SteadyCurve {
  T b;
  T u;
  T direct_den;
  T small_den;
  LaneMask<T> use_small;
  void prepare(T curve) {
    b = curve * T(-3.0f);
    u = b * T(0.6931471805599453f);
    direct_den = math::exp2(b) - T(1.0f);
    small_den = curve_series(u);
    use_small = math::abs(b) < T(0.25f);
  }
  T eval(T frac) const {
    if (!mask_any(use_small)) {
      const T direct = (math::exp2(b * frac) - T(1.0f)) / direct_den;
      return math::min(math::max(direct, T(0.0f)), T(1.0f));
    }
    if (!mask_any(mask_not(use_small))) {
      const T small_val = frac * curve_series(u * frac) / small_den;
      return math::min(math::max(small_val, T(0.0f)), T(1.0f));
    }
    const T small_val = frac * curve_series(u * frac) / small_den;
    const T direct = (math::exp2(b * frac) - T(1.0f)) / direct_den;
    const T shaped = math::select(use_small, small_val, direct);
    return math::min(math::max(shaped, T(0.0f)), T(1.0f));
  }
};

}
