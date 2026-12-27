// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/lanes.h>

#include <cstddef>
#include <type_traits>

namespace pmo::dsp {

inline constexpr double kDivisionBeats[] = {
    1.0 / 12.0, 0.125,     1.0 / 6.0, 0.1875, 0.25, 1.0 / 3.0, 0.375, 0.5, 2.0 / 3.0, 0.75,
    1.0,        4.0 / 3.0, 1.5,       2.0,    8.0 / 3.0, 3.0,  4.0,   6.0, 8.0,       16.0};

inline constexpr const char* kDivisionOptions[] = {
    "1/32t", "1/32", "1/16t", "1/32.", "1/16", "1/8t", "1/16.", "1/8", "1/4t",  "1/8.",
    "1/4",   "1/2t", "1/4.",  "1/2",   "1t",   "1/2.", "1",     "1.",  "2 bars", "4 bars"};

inline double division_beats_d(double idx) {
  if (!(idx >= 0.0 && idx <= 19.0)) return kDivisionBeats[19];
  const int i = int(idx);
  if (double(i) != idx) return kDivisionBeats[19];
  return kDivisionBeats[size_t(i)];
}

template <class T>
inline T division_beats(T idx) {
  if constexpr (std::is_same_v<T, float>) {
    return T(float(division_beats_d(double(idx))));
  } else {
    alignas(16) float v[4];
    idx.store(v);
    alignas(16) float out[4];
    for (int l = 0; l < 4; ++l) out[l] = float(division_beats_d(double(v[l])));
    return T::load(out);
  }
}

}
