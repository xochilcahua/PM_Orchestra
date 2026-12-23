// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>

namespace pmo {

enum class Controller : uint8_t { PitchBend = 0, ModWheel = 1, Expression = 2 };

inline float controller_rest(Controller c) noexcept {
  return c == Controller::Expression ? 1.0f : 0.0f;
}

inline bool controller_valid(Controller c) noexcept {
  return static_cast<uint8_t>(c) <= static_cast<uint8_t>(Controller::Expression);
}

inline float controller_clamp(Controller c, float value) noexcept {
  if (!std::isfinite(value)) return controller_rest(c);
  if (c == Controller::PitchBend) return value < -1.0f ? -1.0f : value > 1.0f ? 1.0f : value;
  return value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
}

class LiveControllers {
 public:
  LiveControllers() noexcept { reset(); }

  void reset() noexcept {
    for (size_t i = 0; i < kCount; ++i) {
      const float rest = controller_rest(static_cast<Controller>(i));
      values_[i].store(std::bit_cast<uint32_t>(rest), std::memory_order_relaxed);
      const uint32_t next = sequences_[i].load(std::memory_order_relaxed) + 1;
      sequences_[i].store(next, std::memory_order_release);
      seen_[i].store(next, std::memory_order_relaxed);
      shown_[i].store(std::bit_cast<uint32_t>(rest), std::memory_order_release);
    }
  }

  void set(Controller c, float value) noexcept {
    if (!controller_valid(c)) return;
    const size_t i = index(c);
    values_[i].store(std::bit_cast<uint32_t>(controller_clamp(c, value)), std::memory_order_relaxed);
    sequences_[i].fetch_add(1, std::memory_order_release);
  }

  void release(Controller c) noexcept {
    if (c == Controller::PitchBend) set(c, 0.0f);
  }

  float position(Controller c) const noexcept {
    if (!controller_valid(c)) return 0.0f;
    return std::bit_cast<float>(shown_[index(c)].load(std::memory_order_acquire));
  }

  bool take(Controller c, float& value) noexcept {
    if (!controller_valid(c)) return false;
    const size_t i = index(c);
    const uint32_t sequence = sequences_[i].load(std::memory_order_acquire);
    if (sequence == seen_[i].load(std::memory_order_relaxed)) return false;
    seen_[i].store(sequence, std::memory_order_relaxed);
    value = std::bit_cast<float>(values_[i].load(std::memory_order_relaxed));
    return true;
  }

  void publish(Controller c, float value) noexcept {
    if (!controller_valid(c)) return;
    shown_[index(c)].store(std::bit_cast<uint32_t>(controller_clamp(c, value)),
                           std::memory_order_release);
  }

 private:
  static constexpr size_t kCount = 3;
  static size_t index(Controller c) noexcept { return static_cast<size_t>(c); }

  std::array<std::atomic<uint32_t>, kCount> values_{};
  std::array<std::atomic<uint32_t>, kCount> sequences_{};
  std::array<std::atomic<uint32_t>, kCount> seen_{};
  std::array<std::atomic<uint32_t>, kCount> shown_{};
};

}
