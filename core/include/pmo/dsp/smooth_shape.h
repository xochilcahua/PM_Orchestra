// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/math.h>

namespace pmo::dsp {

inline constexpr float kSmoothShapePi = 3.141592653589793f;

template <class T>
inline T smooth_shape(T t) {
  return T(0.5f) - T(0.5f) * math::cos(T(kSmoothShapePi) * t);
}

template <class T>
inline T smooth_lerp(T from, T to, T t) {
  return from + (to - from) * smooth_shape(t);
}

}
