// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <atomic>
#include <cstdint>

namespace pmo {

struct LiveNote {
  uint8_t key = 0;
  uint8_t velocity = 0;
};

class LiveNotes {
 public:
  static constexpr uint32_t kCapacity = 256;

  void start() noexcept {
    discard();
    running_.store(true, std::memory_order_release);
  }

  void stop() noexcept {
    running_.store(false, std::memory_order_release);
    discard();
  }

  void discard() noexcept {
    release_all_.store(false, std::memory_order_relaxed);
    read_.store(write_.load(std::memory_order_acquire), std::memory_order_release);
  }

  void note_on(int key, int velocity) noexcept {
    if (velocity > 0) push(key, velocity);
  }

  void note_off(int key) noexcept {
    if (!push(key, 0)) release_all_.store(true, std::memory_order_release);
  }

  template <class Play, class ReleaseAll>
  void take(Play&& play, ReleaseAll&& release_all) noexcept {
    const bool release = release_all_.load(std::memory_order_acquire);
    const uint32_t end = write_.load(std::memory_order_acquire);
    uint32_t at = read_.load(std::memory_order_relaxed);
    for (; at != end; ++at) play(notes_[at % kCapacity]);
    read_.store(at, std::memory_order_release);
    if (!release) return;
    release_all();
    release_all_.store(false, std::memory_order_release);
  }

 private:
  bool push(int key, int velocity) noexcept {
    if (key < 0 || key > 127 || velocity > 127) return true;
    if (!running_.load(std::memory_order_acquire)) return true;
    if (release_all_.load(std::memory_order_acquire)) return velocity == 0;
    const uint32_t at = write_.load(std::memory_order_relaxed);
    if (at - read_.load(std::memory_order_acquire) >= kCapacity) return false;
    notes_[at % kCapacity] = {uint8_t(key), uint8_t(velocity)};
    write_.store(at + 1, std::memory_order_release);
    return true;
  }

  std::array<LiveNote, kCapacity> notes_{};
  std::atomic<uint32_t> read_{0};
  std::atomic<uint32_t> write_{0};
  std::atomic<bool> release_all_{false};
  std::atomic<bool> running_{false};
};

}
