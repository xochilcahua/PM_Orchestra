// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/math.h>

#include <type_traits>

namespace pmo::dsp {

template <class T>
inline T cubic_blep(T x) {
  using math::abs;
  using math::select;
  const T ax = abs(x);
  const T a2 = ax * ax;
  const T a3 = a2 * ax;
  const T a4 = a2 * a2;
  const T inner = T(-0.5f) + T(2.0f / 3.0f) * ax - T(1.0f / 3.0f) * a3 + T(0.125f) * a4;
  const T t = T(2.0f) - ax;
  const T t2 = t * t;
  const T outer = -(t2 * t2) * T(1.0f / 24.0f);
  const T pos = select(ax < T(1.0f), inner, outer);
  const T res = select(x < T(0.0f), -pos, pos);
  return select(ax < T(2.0f), res, T(0.0f));
}

template <class T>
inline T cubic_blamp(T x) {
  using math::abs;
  using math::select;
  const T ax = abs(x);
  const T a2 = ax * ax;
  const T a4 = a2 * a2;
  const T a5 = a4 * ax;
  const T inner = T(7.0f / 30.0f) - T(0.5f) * ax + T(1.0f / 3.0f) * a2 - T(1.0f / 12.0f) * a4 +
                  T(1.0f / 40.0f) * a5;
  const T t = T(2.0f) - ax;
  const T t2 = t * t;
  const T outer = t2 * t2 * t * T(1.0f / 120.0f);
  return select(ax < T(1.0f), inner, select(ax < T(2.0f), outer, T(0.0f)));
}

}
