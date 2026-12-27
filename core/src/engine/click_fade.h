// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/math.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace pmo {

inline float within_fade_range(float x) {
  constexpr float kLargest = 1e4f;
  return std::isfinite(x) ? std::clamp(x, -kLargest, kLargest) : 0.0f;
}

struct RecentPeak {
  static constexpr float kSeconds = 0.015f;

  float now = 0.0f;
  float before = 0.0f;

  static int frames_held(float sample_rate) { return std::max(1, int(kSeconds * sample_rate)); }
  void renew() {
    before = now;
    now = 0.0f;
  }
  float value() const { return within_fade_range(std::max(now, before)); }
};

struct LastSamples {
  float newest = 0.0f;
  float second = 0.0f;
  float third = 0.0f;

  void push(float sample) {
    third = second;
    second = newest;
    newest = sample;
  }

  LastSamples within_range() const {
    return {within_fade_range(newest), within_fade_range(second), within_fade_range(third)};
  }

  float slope() const { return newest - second; }

  bool jumped(float loudest) const {
    constexpr float kSmallestJump = 0.12f;
    const float slope_before = second - third;
    const float bend = std::fabs(slope() - slope_before);
    return bend > kSmallestJump * loudest && bend > std::fabs(slope_before);
  }
};

class ClickFade {
 public:
  static constexpr float kSeconds = 0.002f;
  static constexpr float kE = 2.718281828459045f;
  static constexpr float kMargin = 1.122f;
  static constexpr float kFramesAfterJump = 2.0f;

  void prepare(float sample_rate) {
    inv_rate_ = 1.0f / sample_rate;
    length_ = sample_rate * kSeconds;
    decay_ = math::exp2(-1.0f / (sample_rate * kSeconds) * kLog2E);
    float length = length_;
    for (float& decay : short_decay_) {
      length *= 0.5f;
      decay = math::exp2(-1.0f / length * kLog2E);
    }
    clear();
  }

  void clear() {
    value_ = 0.0f;
    slope_ = {};
    short_slopes_ = {};
    short_frames_ = 0;
  }

  static float room_for_slope(float value, float slope, float loudest) {
    const float limit = kMargin * loudest;
    return std::max(slope * value > 0.0f ? limit - std::fabs(value) : limit, 0.0f);
  }

  void add(float value, float slope, float room, bool jumped) {
    const float reach = reach_of(slope, room, jumped);
    value_ += value * decay_;
    const bool fits = reach >= length_;
    slope_.start((fits ? slope : 0.0f) + value * inv_rate_ / kSeconds, decay_);
    if (!fits) add_short_slope(slope, reach);
  }

  void add_for_age(float value, float slope, float room, bool jumped, float frames_sounded) {
    const float longest = 0.5f * frames_sounded;
    if (longest >= length_) {
      add(value, slope, room, jumped);
      return;
    }
    size_t k = 0;
    float length = length_ * 0.5f;
    while (k + 1 < kShortLengths && length > longest) {
      length *= 0.5f;
      ++k;
    }
    short_slopes_[k].height += value * short_decay_[k];
    short_slopes_[k].start(value / length, short_decay_[k]);
    add_short_slope(slope, std::min(reach_of(slope, room, jumped), length));
  }

  void add_to(float* samples, int frames) {
    for (int i = 0; i < frames; ++i) {
      samples[i] = samples[i] + value_ + slope_.height;
      value_ *= decay_;
      slope_.advance(decay_);
    }
    if (short_frames_ <= 0) return;
    for (int i = 0; i < frames; ++i) {
      float sum = 0.0f;
      for (size_t k = 0; k < kShortLengths; ++k) {
        sum += short_slopes_[k].height;
        short_slopes_[k].advance(short_decay_[k]);
      }
      samples[i] += sum;
    }
    short_frames_ -= frames;
    if (short_frames_ <= 0) short_slopes_ = {};
  }

  bool finished() const {
    return short_frames_ <= 0 &&
           std::fabs(value_) + std::fabs(slope_.rate) + std::fabs(slope_.height) < 1e-12f;
  }

 private:
  static constexpr size_t kShortLengths = 8;
  static constexpr float kLog2E = 1.4426950408889634f;
  static constexpr float kSilentAfterLengths = 40.0f;

  struct Slope {
    float rate = 0.0f;
    float height = 0.0f;
    void start(float per_frame, float decay) {
      rate += per_frame * decay;
      height += per_frame * decay;
    }
    void advance(float decay) {
      height = decay * (height + rate);
      rate *= decay;
    }
  };

  float reach_of(float slope, float room, bool jumped) const {
    const float steepness = std::fabs(slope);
    if (steepness == 0.0f) return length_;
    const float reach = kE * room / steepness;
    return jumped ? std::min(reach, kFramesAfterJump) : reach;
  }

  void add_short_slope(float slope, float reach) {
    float longer = length_;
    for (size_t k = 0; k < kShortLengths; ++k) {
      const float shorter = longer * 0.5f;
      if (reach >= shorter) {
        const float part = (reach - shorter) / (longer - shorter);
        if (k > 0)
          short_slopes_[k - 1].start(slope * part, short_decay_[k - 1]);
        else
          slope_.start(slope * part, decay_);
        short_slopes_[k].start(slope * (1.0f - part), short_decay_[k]);
        break;
      }
      if (k + 1 == kShortLengths) short_slopes_[k].start(slope * reach / shorter, short_decay_[k]);
      longer = shorter;
    }
    short_frames_ = int(kSilentAfterLengths * 0.5f * length_);
  }

  float inv_rate_ = 0.0f;
  float length_ = 1.0f;
  float decay_ = 0.0f;
  float value_ = 0.0f;
  Slope slope_;
  std::array<float, kShortLengths> short_decay_{};
  std::array<Slope, kShortLengths> short_slopes_{};
  int short_frames_ = 0;
};

}
