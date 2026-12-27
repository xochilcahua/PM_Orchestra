// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <cstring>
#include <type_traits>

#include <pmo/lanes.h>
#include <pmo/math.h>

namespace pmo::dsp {

inline constexpr float kFiniteLimit = 1e6f;

template <class T>
inline T finite(T x) {
  if constexpr (std::is_same_v<T, float>) {
    uint32_t bits = 0;
    std::memcpy(&bits, &x, sizeof(bits));
    const float clean = (bits & 0x7F800000u) == 0x7F800000u ? 0.0f : x;
    return math::min(math::max(clean, -kFiniteLimit), kFiniteLimit);
  } else {
    const simde__m128i bits = simde_mm_castps_si128(x.v);
    const simde__m128i exp_mask = simde_mm_set1_epi32(0x7F800000);
    const m4 bad(simde_mm_castsi128_ps(
        simde_mm_cmpeq_epi32(simde_mm_and_si128(bits, exp_mask), exp_mask)));
    const f4 clean = math::select(bad, f4(0.0f), x);
    return math::min(math::max(clean, f4(-kFiniteLimit)), f4(kFiniteLimit));
  }
}

}
