// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <pmo/lanes.h>
#include <pmo/math.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#if defined(_MSC_VER)
#define PMO_STRING_NOINLINE __declspec(noinline)
#elif defined(__GNUC__) || defined(__clang__)
#define PMO_STRING_NOINLINE __attribute__((noinline))
#else
#define PMO_STRING_NOINLINE
#endif

namespace pmo::string {

class PassiveDelay {
 public:
  struct Pair {
    float a;
    float b;
  };

  static constexpr float kMaxSlew = 0.5f;
  static constexpr float kMaxSlewChange = 1.0f / 96.0f;
  static constexpr float kTrackDistance = 1.0f / 50.0f;

  void prepare(int max_delay) {
    size_t n = 16;
    while (n < size_t(max_delay) + kTaps + 1) n <<= 1;
    samples_.assign(n + kMirror, 0.0f);
    size_ = n;
    mask_ = n - 1;
    written_ = n;
    reset();
  }

  void reset() {
    const size_t used = size_t(std::min<uint64_t>(written_ - size_, size_));
    std::fill_n(samples_.begin(), used, 0.0f);
    std::fill_n(samples_.begin() + std::ptrdiff_t(size_), kMirror, 0.0f);
    written_ = size_;
    entered_ = 0;
    reserve_ = 0.0;
    held_ = 0.0;
    delay_ = -1.0;
    last_target_ = -1.0;
    slew_ = 0.0;
    trim_ = 1.0;
    last_ratio_ = 1.0;
    first_ = 0;
    calm_ = true;
  }

  size_t bytes() const { return size_ * sizeof(float); }
  float delay() const { return float(delay_); }
  double last_ratio() const { return last_ratio_; }

  double stored_energy() const {
    double energy = reserve_;
    for (uint64_t i = std::max<uint64_t>(entered_, size_); i < written_; ++i) {
      const double x = double(samples_[size_t(i) & mask_]);
      energy += x * x;
    }
    return energy;
  }

  void push(float x) {
    const size_t i = size_t(written_++) & mask_;
    samples_[i] = x;
    if (i < kMirror) samples_[i + size_] = x;
  }

  float read(double target) {
    float gain = 1.0f;
    if (target != delay_ || slew_ != 0.0) [[unlikely]] {
      gain = update_delay(target);
    }
    const uint64_t newest = written_ - first_;
    const float* taps = samples_.data() + (size_t(newest - uint64_t(kTaps)) & mask_);
    const f4 x0 = f4::load(taps), x1 = load_tail(taps + 4);
    const f4 products = x0 * weights0_ + x1 * weights1_;
    const float raw = gain * sum(products);

    double entering = 0.0;
    if (newest == entered_ + 1) [[likely]] {
      const double x = double(taps[kTaps - 1]);
      entering = x * x * kEnteringRounding;
      entered_ = newest;
    } else if (newest > entered_) [[unlikely]] {
      entering = entering_energy(taps, newest);
    }

    const double available = reserve_ + entering;
    const double window = double(sum(x0 * x0 + x1 * x1));
    held_ = std::max(window, held_ * kHeldKeep);

    const double raw_d = double(raw);
    if (trim_ == 1.0) [[likely]] {
      const double power = raw_d * raw_d;
      if (power <= available) [[likely]] {
        reserve_ = std::min(available - power, held_);
        last_ratio_ = 1.0;
        return raw;
      }
    }
    return limit_output(raw, raw_d, available);
  }

  static Pair read_pair(PassiveDelay& first, double target_a, PassiveDelay& second, double target_b) {
    if (first.calm_ && second.calm_ && target_a == first.delay_ && target_b == second.delay_) [[likely]] {
      const uint64_t newest_a = first.written_ - first.first_;
      const uint64_t newest_b = second.written_ - second.first_;
      if (newest_a == first.entered_ + 1 && newest_b == second.entered_ + 1) [[likely]] {
        const float* taps_a = first.samples_.data() + (size_t(newest_a - uint64_t(kTaps)) & first.mask_);
        const float* taps_b = second.samples_.data() + (size_t(newest_b - uint64_t(kTaps)) & second.mask_);
        const f4 a0 = f4::load(taps_a), a1 = load_tail(taps_a + 4);
        const f4 b0 = f4::load(taps_b), b1 = load_tail(taps_b + 4);
        const float raw_a = sum(a0 * first.weights0_ + a1 * first.weights1_);
        const float raw_b = sum(b0 * second.weights0_ + b1 * second.weights1_);
        const double xa = double(taps_a[kTaps - 1]);
        const double xb = double(taps_b[kTaps - 1]);
        const double avail_a = first.reserve_ + xa * xa * kEnteringRounding;
        const double avail_b = second.reserve_ + xb * xb * kEnteringRounding;
        const double win_a = double(sum(a0 * a0 + a1 * a1));
        const double win_b = double(sum(b0 * b0 + b1 * b1));
        const double held_a = std::max(win_a, first.held_ * kHeldKeep);
        const double held_b = std::max(win_b, second.held_ * kHeldKeep);
        const double pow_a = double(raw_a) * double(raw_a);
        const double pow_b = double(raw_b) * double(raw_b);
        if (pow_a <= avail_a && pow_b <= avail_b) [[likely]] {
          first.entered_ = newest_a;
          second.entered_ = newest_b;
          first.held_ = held_a;
          second.held_ = held_b;
          first.reserve_ = std::min(avail_a - pow_a, held_a);
          second.reserve_ = std::min(avail_b - pow_b, held_b);
          first.last_ratio_ = 1.0;
          second.last_ratio_ = 1.0;
          return {raw_a, raw_b};
        }
      }
    }
    return read_pair_slow(first, target_a, second, target_b);
  }

 private:
  static constexpr int kTaps = 6;
  static constexpr size_t kMirror = 8;
  static constexpr double kEnteringRounding = 1.0 + 0x1p-21;
  static constexpr double kHeldKeep = 1.0 - 0x1p-8;
  static constexpr double kTrimRelease = 0x1p-10;

  static f4 load_tail(const float* taps) {
    double pair;
    std::memcpy(&pair, taps, sizeof(pair));
    return f4(simde_mm_castpd_ps(simde_mm_set_sd(pair)));
  }

  static float sum(f4 v) {
    const simde__m128 pairs = simde_mm_add_ps(v.v, simde_mm_movehl_ps(v.v, v.v));
    return simde_mm_cvtss_f32(simde_mm_add_ss(pairs, simde_mm_shuffle_ps(pairs, pairs, 1)));
  }

  void update_calm() { calm_ = slew_ == 0.0 && trim_ == 1.0; }

  PMO_STRING_NOINLINE static Pair read_pair_slow(PassiveDelay& first, double target_a,
                                                 PassiveDelay& second, double target_b) {
    return {first.read(target_a), second.read(target_b)};
  }

  PMO_STRING_NOINLINE float update_delay(double target) {
    if (!std::isfinite(target)) return 1.0f;
    float gain = 1.0f;
    const bool moving = target != last_target_;
    last_target_ = target;
    if (delay_ < 0.0) {
      delay_ = target;
    } else {
      gain = float(std::sqrt(1.0 - advance(target, moving)));
    }
    set_weights();
    update_calm();
    return gain;
  }

  PMO_STRING_NOINLINE double entering_energy(const float* taps, uint64_t newest) {
    double entering = 0.0;
    const int count = int(std::min<uint64_t>(newest - entered_, uint64_t(kTaps)));
    for (int k = kTaps - count; k < kTaps; ++k) {
      const double x = double(taps[k]);
      entering += x * x;
    }
    entering *= kEnteringRounding;
    entered_ = newest;
    return entering;
  }

  PMO_STRING_NOINLINE float limit_output(float raw, double raw_d, double available) {
    double ratio = 1.0;
    if (trim_ < 1.0) {
      trim_ += (1.0 - trim_) * kTrimRelease;
      if (trim_ > 1.0 - 0x1p-24) trim_ = 1.0;
      ratio = trim_;
    }

    const double y = raw_d * ratio;
    const double power = y * y;
    if (!(power <= available)) {
      if (!(available > 0.0) || !std::isfinite(raw_d)) {
        reserve_ = std::isfinite(available) && available > 0.0 ? std::min(available, held_) : 0.0;
        trim_ = 0.0;
        last_ratio_ = 0.0;
        update_calm();
        return 0.0f;
      }
      const float out = float(std::copysign(std::sqrt(available), raw_d));
      const float safe = double(out) * double(out) <= available ? out : std::nextafter(out, 0.0f);
      reserve_ = std::min(std::max(available - double(safe) * double(safe), 0.0), held_);
      const double actual = std::fabs(double(safe) / raw_d);
      trim_ = std::min(trim_, actual);
      last_ratio_ = actual;
      update_calm();
      return safe;
    }

    const float out = ratio == 1.0 ? raw : float(y);
    const double out_power = double(out) * double(out);
    if (out_power <= available) {
      reserve_ = std::min(available - out_power, held_);
      last_ratio_ = ratio;
      update_calm();
      return out;
    }
    const float safe = std::nextafter(out, 0.0f);
    reserve_ = std::min(std::max(available - double(safe) * double(safe), 0.0), held_);
    last_ratio_ = raw_d != 0.0 ? std::fabs(double(safe) / raw_d) : ratio;
    update_calm();
    return safe;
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
      first_ = size_t(whole - 2);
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
  size_t mask_ = 0;
  size_t first_ = 0;
  uint64_t written_ = 0;
  uint64_t entered_ = 0;
  double reserve_ = 0.0;
  double held_ = 0.0;
  double delay_ = -1.0;
  double last_target_ = -1.0;
  double slew_ = 0.0;
  double trim_ = 1.0;
  double last_ratio_ = 1.0;
  bool calm_ = true;
};

}

#undef PMO_STRING_NOINLINE
