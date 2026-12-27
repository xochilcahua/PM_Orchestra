// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <type_traits>

#include <pmo/lanes.h>

namespace pmo::dsp {

template <class T>
using LaneMask = std::conditional_t<std::is_same_v<T, f4>, m4, bool>;

template <class T>
inline LaneMask<T> all_mask() {
  if constexpr (std::is_same_v<T, f4>) {
    return LaneMask<T>(m4::all());
  } else {
    return LaneMask<T>(true);
  }
}

inline bool lane_of(bool mask, int) { return mask; }
inline bool lane_of(const m4& mask, int lane) { return mask[lane]; }

template <class T>
inline LaneMask<T> none_mask() {
  return LaneMask<T>{};
}

inline bool mask_and(bool a, bool b) { return a && b; }
inline m4 mask_and(m4 a, m4 b) { return a & b; }
inline bool mask_or(bool a, bool b) { return a || b; }
inline m4 mask_or(m4 a, m4 b) { return a | b; }
inline bool mask_xor(bool a, bool b) { return a != b; }
inline m4 mask_xor(m4 a, m4 b) { return m4(simde_mm_xor_ps(a.v, b.v)); }
inline bool mask_not(bool a) { return !a; }
inline m4 mask_not(m4 a) { return ~a; }
inline bool mask_select(bool m, bool a, bool b) { return m ? a : b; }
inline m4 mask_select(m4 m, m4 a, m4 b) {
  return m4(simde_mm_or_ps(simde_mm_and_ps(m.v, a.v), simde_mm_andnot_ps(m.v, b.v)));
}
inline bool mask_any(bool a) { return a; }
inline bool mask_any(m4 a) { return any(a); }

}
