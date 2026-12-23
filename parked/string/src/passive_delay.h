// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <pmo/lanes.h>
#include <pmo/math.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace pmo::string {

class PassiveDelay {
 public:
  static constexpr float kMaxSlew = 0.5f;
  static constexpr float kMaxSlewChange = 1.0f / 96.0f;
  static constexpr float kTrackDistance = 1.0f / 50.0f;

  void prepare(int max_delay) {
    size_t n = 16;
    while (n < size_t(max_delay) + kTaps + 1) n <<= 1;
    samples_.assign(n + kMirror, 0.0f);
    size_ = n;
    written_ = n;
    reset();
  }

  void reset() {
    const size_t used = size_t(std::min<uint64_t>(written_ - size_, size_));
    std::fill_n(samples_.begin(), used, 0.0f);
    std::fill_n(samples_.begin() + std::ptrdiff_t(size_), kMirror, 0.0f);
    written_ = size_;
    entered_ = 0;
    reserve_ = 0.0f;
    delay_ = -1.0f;
    slew_ = 0.0f;
  }

  size_t bytes() const { return size_ * sizeof(float); }
  float delay() const { return delay_; }

  double stored_energy() const {
    double energy = double(reserve_);
    for (uint64_t i = std::max<uint64_t>(entered_, size_); i < written_; ++i) {
      const double x = double(samples_[size_t(i) & (size_ - 1)]);
      energy += x * x;
    }
    return energy;
  }

  void push(float x) {
    const size_t i = size_t(written_++) & (size_ - 1);
    samples_[i] = x;
    if (i < kMirror) samples_[i + size_] = x;
  }

  float read(double target) {
    float gain = 1.0f;
    if (target != delay_ || slew_ != 0.0f) {
      const bool moving = target != last_target_;
      last_target_ = target;
      if (delay_ < 0.0f) {
        delay_ = target;
      } else {
        gain = std::sqrt(1.0f - advance(target, moving));
      }
      set_weights();
    }
    const uint64_t oldest = written_ - uint64_t(first_ + kTaps);
    const float* taps = samples_.data() + (size_t(oldest) & (size_ - 1));
    const f4 x0 = f4::load(taps), x1 = f4::load(taps + 4) * f4(1.0f, 1.0f, 0.0f, 0.0f);
    const f4 products = x0 * weights0_ + x1 * weights1_;
    const f4 squares = x0 * x0 + x1 * x1;
    const float window = sum(squares);
    const float y = gain * sum(products);

    float entering = 0.0f;
    const uint64_t newest = oldest + uint64_t(kTaps);
    if (newest > entered_) {
      const int count = int(std::min<uint64_t>(newest - entered_, uint64_t(kTaps)));
      for (int k = kTaps - count; k < kTaps; ++k) entering += taps[k] * taps[k];
      entered_ = newest;
    }
    const float available = std::min((reserve_ + entering) * kRounding, window);
    const float power = y * y;
    if (power > available) {
      reserve_ = 0.0f;
      return std::copysign(std::sqrt(available), y);
    }
    reserve_ = available - power;
    return y;
  }

 private:
  static constexpr int kTaps = 6;
  static constexpr size_t kMirror = 8;
  static constexpr float kRounding = 1.0f + 0x1p-22f;

  static float sum(f4 v) {
    const simde__m128 pairs = simde_mm_add_ps(v.v, simde_mm_movehl_ps(v.v, v.v));
    return simde_mm_cvtss_f32(simde_mm_add_ss(pairs, simde_mm_shuffle_ps(pairs, pairs, 1)));
  }

  double advance(double target, bool moving) {
    const double distance = target - delay_;
    const double change = double(kMaxSlewChange);
    const double reach = moving ? double(kTrackDistance) : change;
    const double size = std::fabs(distance);
    const double step = distance - slew_;
    if (size <= reach && step <= change && step >= -change) {
      slew_ = distance;
      delay_ = target;
      return slew_;
    }
    double wanted = distance;
    if (size > reach) {
      const double half = 0.5 * change;
      const double speed = std::min(std::sqrt(2.0 * change * size + half * half) - half, double(kMaxSlew));
      wanted = std::copysign(speed, distance);
    }
    slew_ = std::clamp(wanted, slew_ - change, slew_ + change);
    delay_ = slew_ == distance ? target : std::max(delay_ + slew_, 1.0);
    return slew_;
  }

  void set_weights() {
    const int whole = int(delay_);
    const float f = float(delay_ - double(whole));
    if (whole >= 2) {
      first_ = whole - 2;
      const f4 x(f);
      const f4 late =
          (((x * f4(1.0f / 120.0f, -1.0f / 24.0f, 1.0f / 12.0f, -1.0f / 12.0f) +
             f4(0.0f, 1.0f / 24.0f, -1.0f / 6.0f, 0.25f)) * x +
            f4(-1.0f / 24.0f, 7.0f / 24.0f, -7.0f / 12.0f, 5.0f / 12.0f)) * x +
           f4(0.0f, -1.0f / 24.0f, 2.0f / 3.0f, -1.25f)) * x +
          f4(1.0f / 30.0f, -0.25f, 1.0f, -1.0f / 3.0f);
      const f4 early =
          (((x * f4(1.0f / 24.0f, -1.0f / 120.0f, 0.0f, 0.0f) +
             f4(-1.0f / 6.0f, 1.0f / 24.0f, 0.0f, 0.0f)) * x +
            f4(-1.0f / 24.0f, -1.0f / 24.0f, 0.0f, 0.0f)) * x +
           f4(2.0f / 3.0f, -1.0f / 24.0f, 0.0f, 0.0f)) * x +
          f4(-0.5f, 1.0f / 20.0f, 0.0f, 0.0f);
      weights0_ = late * x + f4(0.0f, 0.0f, 0.0f, 1.0f);
      weights1_ = early * x;
    } else {
      first_ = 0;
      const float before = f - 1.0f, after = f - 2.0f, next = f + 1.0f;
      weights0_ = f4(0.0f, 0.0f, next * f * before * (1.0f / 6.0f), -next * f * after * 0.5f);
      weights1_ = f4(next * before * after * 0.5f, -f * before * after * (1.0f / 6.0f), 0.0f, 0.0f);
    }
  }

  f4 weights0_ = f4(0.0f);
  f4 weights1_ = f4(0.0f);
  std::vector<float> samples_;
  size_t size_ = 0;
  uint64_t written_ = 0;
  uint64_t entered_ = 0;
  float reserve_ = 0.0f;
  double delay_ = -1.0;
  double last_target_ = -1.0;
  double slew_ = 0.0;
  int first_ = 0;
};

}
