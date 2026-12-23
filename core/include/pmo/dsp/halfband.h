// SPDX-License-Identifier: GPL-3.0-or-later
// Ported from sst-filters include/sst/filters/HalfRateFilter.h (commit 67fcbae3, Surge Synth
// Team). The original header follows.
/*
 * sst-filters - A header-only collection of SIMD filter
 * implementations by the Surge Synth Team
 *
 * Copyright 2019-2025, various authors, as described in the GitHub
 * transaction log.
 *
 * sst-filters is released under the Gnu General Public Licens
 * version 3 or later. Some of the filters in this package
 * originated in the version of Surge open sourced in 2018.
 *
 * All source in sst-filters available at
 * https://github.com/surge-synthesizer/sst-filters
 */
#pragma once
#include <pmo/lanes.h>
#include <pmo/dsp/lane_mask.h>

#include <type_traits>

namespace pmo::dsp {

namespace halfband_detail {
constexpr int kStages = 6;
constexpr float kA[kStages] = {0.036681502163648017f, 0.2746317593794541f, 0.56109896978791948f,
                               0.769741833862266f,    0.8922608180038789f, 0.962094548378084f};
constexpr float kB[kStages] = {0.13654762463195771f, 0.42313861743656667f, 0.6775400499741616f,
                               0.839889624849638f,   0.9315419599631839f,  0.9878163707328971f};

template <class T>
struct AllpassCascade {
  T x1[kStages] = {};
  T y1[kStages] = {};
  void reset() {
    for (int i = 0; i < kStages; ++i) { x1[i] = T(); y1[i] = T(); }
  }
  void reset(m4 lanes) requires std::is_same_v<T, f4> {
    for (int i = 0; i < kStages; ++i) {
      x1[i] = select(lanes, T(), x1[i]);
      y1[i] = select(lanes, T(), y1[i]);
    }
  }
  void prime(T value, LaneMask<T> lanes) {
    if constexpr (std::is_same_v<T, f4>) {
      for (int i = 0; i < kStages; ++i) {
        x1[i] = select(lanes, value, x1[i]);
        y1[i] = select(lanes, value, y1[i]);
      }
    } else if (mask_any(lanes)) {
      for (int i = 0; i < kStages; ++i) {
        x1[i] = value;
        y1[i] = value;
      }
    }
  }
  T process(T x, const float* coef) {
    for (int i = 0; i < kStages; ++i) {
      const T y = x1[i] + (x - y1[i]) * T(coef[i]);
      x1[i] = x;
      y1[i] = y;
      x = y;
    }
    return x;
  }
};
}

template <class T>
class HalfbandUp {
 public:
  void reset() { a_.reset(); b_.reset(); }
  void reset(m4 lanes) requires std::is_same_v<T, f4> {
    a_.reset(lanes);
    b_.reset(lanes);
  }
  void prime(T value, LaneMask<T> lanes) {
    a_.prime(value, lanes);
    b_.prime(value, lanes);
  }
  void process(T in, T& out_first, T& out_second) {
    out_first = a_.process(in, halfband_detail::kA);
    out_second = b_.process(in, halfband_detail::kB);
  }

 private:
  halfband_detail::AllpassCascade<T> a_, b_;
};

template <class T>
class HalfbandDown {
 public:
  void reset() { a_.reset(); b_.reset(); prev_b_ = T(); }
  void reset(m4 lanes) requires std::is_same_v<T, f4> {
    a_.reset(lanes);
    b_.reset(lanes);
    prev_b_ = select(lanes, T(), prev_b_);
  }
  void prime(T value, LaneMask<T> lanes) {
    a_.prime(value, lanes);
    b_.prime(value, lanes);
    if constexpr (std::is_same_v<T, f4>) {
      prev_b_ = select(lanes, value, prev_b_);
    } else if (mask_any(lanes)) {
      prev_b_ = value;
    }
  }
  T process(T first, T second) {
    const T ya = a_.process(first, halfband_detail::kA);
    const T yb = prev_b_;
    prev_b_ = b_.process(second, halfband_detail::kB);
    return (ya + yb) * T(0.5f);
  }

 private:
  halfband_detail::AllpassCascade<T> a_, b_;
  T prev_b_ = T();
};

}
