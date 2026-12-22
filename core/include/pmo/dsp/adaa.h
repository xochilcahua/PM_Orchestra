// SPDX-License-Identifier: GPL-3.0-or-later
// First-order antiderivative anti-aliasing (ADAA) for hard clip and tanh (Parker, Zavalishin and
// Le Bivic, "Reducing the aliasing of nonlinear waveshaping using continuous-time convolution",
// DAFx 2016). The antiderivative pairs and the near-equal-input fallback follow the reference
// sst-waveshapers include/sst/waveshapers/ADAA.h (GPL-3.0-or-later, Surge Synth Team).
#pragma once
#include <pmo/lanes.h>
#include <pmo/math.h>

#include <type_traits>

namespace pmo::dsp {

namespace adaa_detail {
using math::abs;
using math::max;
using math::min;
using math::select;

constexpr float kLimit = 16.0f;
constexpr float kEps = 1e-2f;
constexpr float kLn2f = 0.693147180559945f;

template <class T> inline T clip(T x) { return min(max(x, T(-1.0f)), T(1.0f)); }

template <class T> inline T clip_ad(T x) {
  const T a = abs(x);
  return select(a <= T(1.0f), x * x * T(0.5f), a - T(0.5f));
}

template <class T> inline T tanh_ad(T x) {
  const T a = abs(x);
  const T e = math::exp2(a * T(-2.88539008f));
  return (a - T(kLn2f)) + T(kLn2f) * math::log2(T(1.0f) + e);
}
}

template <class T>
inline T hard_clip(T x) {
  return adaa_detail::clip(x);
}

template <class T>
struct AdaaHardClip {
  void reset() { prev_ = T(); }
  void reset(m4 lanes) requires std::is_same_v<T, f4> { prev_ = select(lanes, T(), prev_); }
  T process(T x) {
    using namespace adaa_detail;
    x = min(max(x, T(-kLimit)), T(kLimit));
    const T dx = x - prev_;
    const T quot = (clip_ad(x) - clip_ad(prev_)) / dx;
    const T mid = clip((x + prev_) * T(0.5f));
    prev_ = x;
    return select(abs(dx) < T(kEps), mid, quot);
  }
  T prev_ = T();
};

template <class T>
struct AdaaTanh {
  void reset() { prev_ = T(); }
  void reset(m4 lanes) requires std::is_same_v<T, f4> { prev_ = select(lanes, T(), prev_); }
  T process(T x) {
    using namespace adaa_detail;
    x = min(max(x, T(-kLimit)), T(kLimit));
    const T dx = x - prev_;
    const T quot = (tanh_ad(x) - tanh_ad(prev_)) / dx;
    const T mid = math::tanh((x + prev_) * T(0.5f));
    prev_ = x;
    return select(abs(dx) < T(kEps), mid, quot);
  }
  T prev_ = T();
};

}
