// SPDX-License-Identifier: GPL-3.0-or-later
#include "audio_runner.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <sstream>

#if !defined(_WIN32)
#include <time.h>
#endif

namespace pmo::random_changes {

namespace {

constexpr double kLimiterMargin = 1.001;
constexpr double kHangSeconds = 2.0;
constexpr int64_t kDeadlockWallNs = 15'000'000'000LL;

int64_t steady_ns() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

#if !defined(_WIN32)
int64_t thread_cpu_ns() {
  timespec ts{};
  if (::clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts) != 0) return steady_ns();
  return int64_t(ts.tv_sec) * 1'000'000'000LL + int64_t(ts.tv_nsec);
}
#else
int64_t thread_cpu_ns() { return steady_ns(); }
#endif

}

AudioRunner::AudioRunner(pmo::test_support::PluginHost& plug, double sample_rate, uint32_t max_frames,
                         uint64_t seed, bool threaded)
    : plug_(plug),
      sample_rate_(sample_rate),
      max_frames_(std::max<uint32_t>(max_frames, 1)),
      rng_(seed ^ 0xA1B2C3D4E5F60718ull),
      threaded_(threaded),
      buffers_(std::max<size_t>(max_frames, 1)) {
  watchdog_thread_ = std::thread([this] { watchdog_main(); });
}

AudioRunner::~AudioRunner() {
  stop_thread();
  watchdog_stop_.store(true, std::memory_order_release);
  if (watchdog_thread_.joinable()) watchdog_thread_.join();
}

void AudioRunner::set_limiter_off() {
  limiter_gen_.fetch_add(1, std::memory_order_acq_rel);
  drain_frames_remaining_.store(0, std::memory_order_release);
  limiter_check_.store(int(LimiterCheck::Off), std::memory_order_release);
}

void AudioRunner::set_limiter_active() {
  limiter_gen_.fetch_add(1, std::memory_order_acq_rel);
  drain_frames_remaining_.store(0, std::memory_order_release);
  limiter_check_.store(int(LimiterCheck::Active), std::memory_order_release);
}

void AudioRunner::begin_limiter_wait() {
  limiter_gen_.fetch_add(1, std::memory_order_acq_rel);
  drain_frames_remaining_.store(0, std::memory_order_release);
  limiter_check_.store(int(LimiterCheck::WaitingForSwap), std::memory_order_release);
}

void AudioRunner::try_start_limiter_drain(int drain_frames) {
  int expected = int(LimiterCheck::WaitingForSwap);
  if (limiter_check_.load(std::memory_order_acquire) != expected) return;
  drain_frames_remaining_.store(std::max(0, drain_frames), std::memory_order_release);
  if (limiter_check_.compare_exchange_strong(expected, int(LimiterCheck::DrainingHostOut),
                                             std::memory_order_acq_rel, std::memory_order_acquire)) {
    if (drain_frames <= 0) {
      int draining = int(LimiterCheck::DrainingHostOut);
      limiter_check_.compare_exchange_strong(draining, int(LimiterCheck::Active),
                                               std::memory_order_acq_rel, std::memory_order_acquire);
    }
  }
}

bool AudioRunner::is_waiting_for_limiter_swap() const {
  return limiter_check_.load(std::memory_order_acquire) == int(LimiterCheck::WaitingForSwap);
}

void AudioRunner::reconfigure(double sample_rate, uint32_t max_frames) {
  sample_rate_ = sample_rate;
  max_frames_ = std::max<uint32_t>(max_frames, 1);
  buffers_ = pmo::test_support::Buffers(max_frames_);
}

void AudioRunner::start_thread() {
  if (!threaded_ || audio_thread_.joinable()) return;
  stop_.store(false, std::memory_order_release);
  pause_requested_.store(false, std::memory_order_release);
  paused_.store(false, std::memory_order_release);
  audio_thread_ = std::thread([this] { thread_main(); });
}

void AudioRunner::stop_thread() {
  if (!audio_thread_.joinable()) return;
  stop_.store(true, std::memory_order_release);
  pause_requested_.store(false, std::memory_order_release);
  audio_thread_.join();
}

void AudioRunner::pause_thread() {
  if (!audio_thread_.joinable()) return;
  pause_requested_.store(true, std::memory_order_release);
  while (!paused_.load(std::memory_order_acquire) && !stop_.load(std::memory_order_acquire) &&
         !failed_.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
}

void AudioRunner::resume_thread() {
  if (!audio_thread_.joinable()) return;
  pause_requested_.store(false, std::memory_order_release);
  while (paused_.load(std::memory_order_acquire) && !stop_.load(std::memory_order_acquire) &&
         !failed_.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
}

bool AudioRunner::request_reset_and_wait() {
  if (!audio_thread_.joinable()) {
    plug_.reset();
    held_notes_.clear();
    return true;
  }
  reset_requested_.store(true, std::memory_order_release);
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
  while (reset_requested_.load(std::memory_order_acquire) && !failed_.load(std::memory_order_acquire)) {
    if (std::chrono::steady_clock::now() > deadline) return false;
    std::this_thread::yield();
  }
  return !failed_.load(std::memory_order_acquire);
}

void AudioRunner::queue_automation(int slot, double value, bool mod, double amount) {
  std::lock_guard<std::mutex> lock(mutex_);
  pending_auto_.push_back({slot, value, mod, amount});
}

std::string AudioRunner::take_failure() {
  std::lock_guard<std::mutex> lock(mutex_);
  return failure_message_;
}

void AudioRunner::fail(const std::string& message) {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (failure_message_.empty()) failure_message_ = message;
  }
  failed_.store(true, std::memory_order_release);
}

void AudioRunner::watchdog_main() {
  while (!watchdog_stop_.load(std::memory_order_acquire)) {
    const int64_t start = wall_block_start_ns_.load(std::memory_order_acquire);
    if (start != 0 && steady_ns() - start > kDeadlockWallNs) {
      std::fprintf(stderr, "FATAL: audio process block hung for more than 15 s wall time\n");
      std::fflush(stderr);
      std::abort();
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
  }
}

void AudioRunner::thread_main() {
  while (!stop_.load(std::memory_order_acquire) && !failed_.load(std::memory_order_acquire)) {
    if (pause_requested_.load(std::memory_order_acquire)) {
      paused_.store(true, std::memory_order_release);
      while (pause_requested_.load(std::memory_order_acquire) && !stop_.load(std::memory_order_acquire)) {
        std::this_thread::yield();
      }
      paused_.store(false, std::memory_order_release);
      continue;
    }
    if (reset_requested_.exchange(false, std::memory_order_acq_rel)) {
      plug_.reset();
      held_notes_.clear();
      continue;
    }
    std::string error;
    if (!process_one_block(error)) {
      fail(error);
      break;
    }
  }
  paused_.store(true, std::memory_order_release);
}

bool AudioRunner::run_blocks(int count, std::string& error) {
  if (threaded_) {
    if (failed_.load(std::memory_order_acquire)) {
      error = take_failure();
      return false;
    }
    const uint64_t target = blocks_.load(std::memory_order_acquire) + uint64_t(std::max(1, count));
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (blocks_.load(std::memory_order_acquire) < target && !failed_.load(std::memory_order_acquire)) {
      if (std::chrono::steady_clock::now() > deadline) {
        error = "audio thread did not finish requested blocks within 10 s";
        return false;
      }
      std::this_thread::yield();
    }
    if (failed_.load(std::memory_order_acquire)) {
      error = take_failure();
      return false;
    }
    return true;
  }
  for (int i = 0; i < count; ++i) {
    if (!process_one_block(error)) {
      fail(error);
      return false;
    }
  }
  return true;
}

void AudioRunner::fill_block_events(uint32_t frames, pmo::test_support::EventList& events) {
  events.clear();
  std::vector<PendingAuto> queued;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    queued.swap(pending_auto_);
  }
  for (const PendingAuto& item : queued) {
    const uint32_t t = frames > 0 ? uint32_t(rng_.range(0, int(frames) - 1)) : 0u;
    if (item.mod) {
      events.param_mod(t, item.slot, item.amount);
    } else {
      events.slot_value(t, item.slot, item.value);
    }
  }

  const int count = rng_.range(0, 6);
  for (int i = 0; i < count; ++i) {
    const uint32_t t = frames > 0 ? uint32_t(rng_.range(0, int(frames) - 1)) : 0u;
    const int kind = rng_.range(0, 9);
    if (kind == 0 || kind == 1) {
      const int ch = rng_.range(0, 15);
      const int key = rng_.range(24, 96);
      const double vel = rng_.uniform(0.05, 1.0);
      const int id = next_note_id_++;
      events.note_on(t, key, vel, ch, id);
      if (held_notes_.size() < 32) held_notes_.push_back({ch, key});
    } else if (kind == 2) {
      if (!held_notes_.empty()) {
        const size_t idx = rng_.index(held_notes_.size());
        const auto [ch, key] = held_notes_[idx];
        held_notes_.erase(held_notes_.begin() + std::ptrdiff_t(idx));
        events.note_off(t, key, rng_.uniform(0.0, 1.0), ch, -1);
      } else {
        events.note_off(t, rng_.range(24, 96), 0.5, rng_.range(0, 15), -1);
      }
    } else if (kind == 3) {
      const int ch = held_notes_.empty() ? rng_.range(0, 15) : held_notes_[0].first;
      const int key = held_notes_.empty() ? -1 : held_notes_[0].second;
      events.choke(t, key, ch, -1);
    } else if (kind == 4) {
      const int ch = rng_.range(0, 15);
      const int key = held_notes_.empty() ? -1 : held_notes_[rng_.index(held_notes_.size())].second;
      constexpr int32_t kExprs[] = {
          CLAP_NOTE_EXPRESSION_TUNING,
          CLAP_NOTE_EXPRESSION_PRESSURE,
          CLAP_NOTE_EXPRESSION_BRIGHTNESS,
      };
      const int32_t expr = kExprs[rng_.index(3)];
      const double value = expr == CLAP_NOTE_EXPRESSION_TUNING ? rng_.uniform(-12.0, 12.0) : rng_.uniform(0.0, 1.0);
      events.note_expression(t, expr, value, key, ch, -1);
    } else if (kind == 5) {
      const int ch = rng_.range(0, 15);
      const int bend = rng_.range(0, 16383);
      events.midi(t, uint8_t(0xE0 | ch), uint8_t(bend & 0x7F), uint8_t((bend >> 7) & 0x7F));
    } else if (kind == 6 || kind == 7) {
      const int ch = rng_.range(0, 15);
      constexpr int kCcs[] = {1, 7, 11, 64, 74, 121, 123};
      const int cc = rng_.chance(0.75) ? kCcs[rng_.index(7)] : rng_.range(0, 119);
      const int val = rng_.chance(0.3) ? (rng_.chance(0.5) ? 0 : 127) : rng_.range(0, 127);
      events.midi(t, uint8_t(0xB0 | ch), uint8_t(cc), uint8_t(val));
    } else if (kind == 8) {
      const int slot = rng_.range(0, 63);
      const double val = rng_.chance(0.3) ? (rng_.chance(0.5) ? 0.0 : 1.0) : rng_.uniform(0.0, 1.0);
      events.slot_value(t, slot, val);
    } else {
      const int slot = rng_.range(0, 63);
      const int ch = rng_.chance(0.5) ? -1 : rng_.range(0, 15);
      const int key = rng_.chance(0.5) ? -1 : rng_.range(24, 96);
      events.param_mod(t, slot, rng_.uniform(-1.0, 1.0), -1, ch, key, -1);
    }
  }
  events.sort_by_time();
}

bool AudioRunner::process_one_block(std::string& error) {
  const uint32_t frames = uint32_t(rng_.range(1, int(max_frames_)));
  const int input_kind = rng_.range(0, 3);
  const float nan = std::numeric_limits<float>::quiet_NaN();
  for (uint32_t i = 0; i < frames; ++i) {
    float l = 0.0f;
    float r = 0.0f;
    if (input_kind == 1) {
      l = float(rng_.uniform(-0.5, 0.5));
      r = float(rng_.uniform(-0.5, 0.5));
    } else if (input_kind == 2) {
      l = float(rng_.uniform(-2.0, 2.0));
      r = float(rng_.uniform(-2.0, 2.0));
    }
    buffers_.in_l[i] = l;
    buffers_.in_r[i] = r;
    buffers_.out_l[i] = nan;
    buffers_.out_r[i] = nan;
  }

  if (rng_.chance(0.15)) playing_ = !playing_;
  if (rng_.chance(0.2)) tempo_ = rng_.uniform(40.0, 240.0);
  if (rng_.chance(0.1)) beats_ = rng_.uniform(0.0, 64.0);

  clap_event_transport_t tr{};
  tr.header.size = sizeof(tr);
  tr.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
  tr.header.type = CLAP_EVENT_TRANSPORT;
  tr.flags = CLAP_TRANSPORT_HAS_TEMPO | CLAP_TRANSPORT_HAS_BEATS_TIMELINE;
  if (playing_) tr.flags |= CLAP_TRANSPORT_IS_PLAYING;
  tr.tempo = tempo_;
  tr.song_pos_beats = int64_t(std::llround(beats_ * double(CLAP_BEATTIME_FACTOR)));

  pmo::test_support::EventList events;
  fill_block_events(frames, events);

  const int limiter_state = limiter_check_.load(std::memory_order_acquire);
  const uint64_t limiter_gen = limiter_gen_.load(std::memory_order_acquire);

  const int64_t cpu_start = thread_cpu_ns();
  wall_block_start_ns_.store(steady_ns(), std::memory_order_release);
  const clap_process_status status =
      pmo::test_support::process_block(plug_, frames, events, buffers_, tr, steady_time_);
  wall_block_start_ns_.store(0, std::memory_order_release);
  const double cpu_seconds = double(thread_cpu_ns() - cpu_start) * 1e-9;

  if (status == CLAP_PROCESS_ERROR) {
    error = "process() returned CLAP_PROCESS_ERROR";
    return false;
  }
  if (cpu_seconds > kHangSeconds) {
    std::ostringstream out;
    out << "process() exceeded " << kHangSeconds << " s thread CPU time: " << cpu_seconds << " s";
    error = out.str();
    return false;
  }

  const bool check_limiter =
      limiter_state == int(LimiterCheck::Active) &&
      limiter_check_.load(std::memory_order_acquire) == int(LimiterCheck::Active) &&
      limiter_gen_.load(std::memory_order_acquire) == limiter_gen;
  for (uint32_t i = 0; i < frames; ++i) {
    const float l = buffers_.out_l[i];
    const float r = buffers_.out_r[i];
    if (!std::isfinite(l) || !std::isfinite(r)) {
      std::ostringstream out;
      out << "non-finite output at frame " << i << " (l=" << l << ", r=" << r << ")";
      error = out.str();
      return false;
    }
    if (check_limiter && (std::fabs(double(l)) > kLimiterMargin || std::fabs(double(r)) > kLimiterMargin)) {
      std::ostringstream out;
      out << "Safety Limiter bound exceeded at frame " << i << " (l=" << l << ", r=" << r << ")";
      error = out.str();
      return false;
    }
  }

  if (limiter_state == int(LimiterCheck::DrainingHostOut) &&
      limiter_gen_.load(std::memory_order_acquire) == limiter_gen) {
    const int left = drain_frames_remaining_.fetch_sub(int(frames), std::memory_order_acq_rel) - int(frames);
    if (left <= 0) {
      int expected = int(LimiterCheck::DrainingHostOut);
      limiter_check_.compare_exchange_strong(expected, int(LimiterCheck::Active),
                                               std::memory_order_acq_rel, std::memory_order_acquire);
    }
  }

  steady_time_ += int64_t(frames);
  if (playing_) beats_ += double(frames) * tempo_ / (60.0 * sample_rate_);
  blocks_.fetch_add(1, std::memory_order_release);
  return true;
}

}
