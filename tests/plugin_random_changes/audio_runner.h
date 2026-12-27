// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "random.h"
#include "../support/plugin_host.h"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace pmo::random_changes {

class AudioRunner {
 public:
  AudioRunner(pmo::test_support::PluginHost& plug, double sample_rate, uint32_t max_frames,
              uint64_t seed, bool threaded);
  ~AudioRunner();

  AudioRunner(const AudioRunner&) = delete;
  AudioRunner& operator=(const AudioRunner&) = delete;

  enum class LimiterCheck : int { Off = 0, WaitingForSwap = 1, DrainingHostOut = 2, Active = 3 };

  void set_limiter_off();
  void set_limiter_active();
  void begin_limiter_wait();
  void try_start_limiter_drain(int drain_frames);
  bool is_waiting_for_limiter_swap() const;
  bool is_limiter_active() const {
    return limiter_check_.load(std::memory_order_acquire) == int(LimiterCheck::Active);
  }
  void reconfigure(double sample_rate, uint32_t max_frames);

  void start_thread();
  void stop_thread();
  void pause_thread();
  void resume_thread();

  bool request_reset_and_wait();
  bool run_blocks(int count, std::string& error);
  void queue_automation(int slot, double value, bool mod = false, double amount = 0.0);

  bool has_failure() const { return failed_.load(std::memory_order_acquire); }
  std::string take_failure();

 private:
  struct PendingAuto {
    int slot = 0;
    double value = 0.0;
    bool mod = false;
    double amount = 0.0;
  };

  void thread_main();
  void watchdog_main();
  bool process_one_block(std::string& error);
  void fill_block_events(uint32_t frames, pmo::test_support::EventList& events);
  void fail(const std::string& message);

  pmo::test_support::PluginHost& plug_;
  double sample_rate_;
  uint32_t max_frames_;
  Random rng_;
  bool threaded_;
  pmo::test_support::Buffers buffers_;

  std::vector<std::pair<int, int>> held_notes_;
  int next_note_id_ = 1;
  bool playing_ = true;
  double tempo_ = 120.0;
  double beats_ = 0.0;
  int64_t steady_time_ = 0;

  std::atomic<int> limiter_check_{int(LimiterCheck::Off)};
  std::atomic<int> drain_frames_remaining_{0};
  std::atomic<uint64_t> limiter_gen_{0};
  std::atomic<uint64_t> blocks_{0};

  std::atomic<bool> stop_{false};
  std::atomic<bool> pause_requested_{false};
  std::atomic<bool> paused_{false};
  std::atomic<bool> reset_requested_{false};
  std::atomic<bool> failed_{false};

  std::atomic<int64_t> wall_block_start_ns_{0};
  std::atomic<bool> watchdog_stop_{false};

  std::mutex mutex_;
  std::string failure_message_;
  std::vector<PendingAuto> pending_auto_;

  std::thread audio_thread_;
  std::thread watchdog_thread_;
};

}
