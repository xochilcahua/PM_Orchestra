// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/math.h>

namespace pmo::dsp {

template <class T>
inline void equal_power_pan(T pan, T& left, T& right) {
  const T angle = (pan + T(1.0f)) * T(0.785398185f);
  T l = math::cos(angle);
  T r = math::sin(angle);
  l = math::select(pan <= T(-1.0f), T(1.0f), l);
  r = math::select(pan <= T(-1.0f), T(0.0f), r);
  l = math::select(pan >= T(1.0f), T(0.0f), l);
  r = math::select(pan >= T(1.0f), T(1.0f), r);
  left = l;
  right = r;
}

}
