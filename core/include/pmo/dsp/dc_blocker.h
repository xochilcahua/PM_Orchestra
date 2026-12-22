// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/lanes.h>

#include <type_traits>

namespace pmo::dsp {

template <class T>
class DcBlocker {
 public:
  void reset() { x1_ = T(); y1_ = T(); }
  void reset(m4 lanes) requires std::is_same_v<T, f4> {
    x1_ = select(lanes, T(), x1_);
    y1_ = select(lanes, T(), y1_);
  }
  void set_pole(T r) { r_ = r; }
  T process(T x) {
    const T y = (x - x1_) + r_ * y1_;
    x1_ = x;
    y1_ = y;
    return y;
  }

 private:
  T r_ = T(0.995f);
  T x1_ = T();
  T y1_ = T();
};

}
