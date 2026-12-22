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

template <class T>
inline LaneMask<T> none_mask() {
  return LaneMask<T>{};
}

inline bool mask_and(bool a, bool b) { return a && b; }
inline m4 mask_and(m4 a, m4 b) { return a & b; }
inline bool mask_or(bool a, bool b) { return a || b; }
inline m4 mask_or(m4 a, m4 b) { return a | b; }
inline bool mask_not(bool a) { return !a; }
inline m4 mask_not(m4 a) { return ~a; }
inline bool mask_any(bool a) { return a; }
inline bool mask_any(m4 a) { return any(a); }

}
