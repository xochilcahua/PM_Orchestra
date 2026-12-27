// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cmath>

namespace pmo::string {

class BuzzAllPass {
 public:
  void reset() { state_ = 0.0f; }
  bool active() const { return state_ != 0.0f; }
  double stored_energy() const { return double(state_) * double(state_); }

  float tick(float input, float depth) {
    const float sigma = state_ / std::sqrt(state_ * state_ + kSoftKnee * kSoftKnee);
    const float extra = depth * (1.0f + sigma);
    const float a = -extra / (2.0f + extra);
    const float b = std::sqrt(std::max(0.0f, (1.0f - a) * (1.0f + a)));
    const float out = kKeep * (a * input + b * state_);
    state_ = kKeep * (b * input - a * state_);
    return out;
  }

  float tick_linear(float input, float fade) {
    const float fade_sq = fade * fade;
    const float inv = 1.0f / (1.0f + fade_sq);
    const float a = (1.0f - fade_sq) * inv;
    const float b = (2.0f * fade) * inv;
    const float out = kKeep * (a * input + b * state_);
    state_ = kKeep * (b * input - a * state_);
    return out;
  }

  void decay_idle() {
    state_ *= kIdleDecay;
    if (std::fabs(state_) < kFlushThreshold) state_ = 0.0f;
  }

 private:
  static constexpr float kSoftKnee = 0.1f;
  static constexpr float kKeep = 1.0f - 0x1p-20f;
  static constexpr float kIdleDecay = 0.998f;
  static constexpr float kFlushThreshold = 1.0e-15f;

  float state_ = 0.0f;
};

}
