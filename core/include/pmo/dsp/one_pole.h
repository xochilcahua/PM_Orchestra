// SPDX-License-Identifier: GPL-3.0-or-later
// The structure is the standard zero-delay one-pole (Zavalishin); stmlib's dsp/filter.h is a
// reference only (Copyright 2014 Emilie Gillet, MIT).
#pragma once
#include <pmo/lanes.h>
#include <pmo/math.h>

#include <type_traits>

namespace pmo::dsp {

enum class OnePoleMode { Lowpass, Highpass };

template <class T>
class OnePole {
 public:
  void prepare(float sample_rate) {
    inv_fs_ = 1.0f / sample_rate;
    reset();
  }
  void reset() { s_ = T(); }
  void reset(m4 lanes) requires std::is_same_v<T, f4> { s_ = select(lanes, T(), s_); }
  void set(OnePoleMode mode, T cutoff_hz) {
    mode_ = mode;
    const T g = math::tan_pi(math::min(math::max(cutoff_hz * T(inv_fs_), T(0.0f)), T(0.499f)));
    big_g_ = g / (T(1.0f) + g);
  }
  T process(T x) {
    const T v = (x - s_) * big_g_;
    const T lp = v + s_;
    s_ = lp + v;
    return mode_ == OnePoleMode::Lowpass ? lp : x - lp;
  }

 private:
  float inv_fs_ = 1.0f / 48000.0f;
  OnePoleMode mode_ = OnePoleMode::Lowpass;
  T big_g_ = T(0.0f);
  T s_ = T();
};

}
