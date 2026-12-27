// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <pmo/math.h>

namespace pmo::dsp {

inline float round_half_up(float x) {
  const float f = pmo::math::floor(x);
  return x - f >= 0.5f ? f + 1.0f : f;
}

inline f4 round_half_up(f4 x) {
  const f4 f = pmo::math::floor(x);
  return pmo::math::select(x - f >= f4(0.5f), f + f4(1.0f), f);
}

}
