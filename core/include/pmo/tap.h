// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <pmo/math.h>

#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <vector>

namespace pmo {

static_assert(std::atomic<uint8_t>::is_always_lock_free);
static_assert(std::atomic<uint32_t>::is_always_lock_free);
static_assert(std::atomic<uint64_t>::is_always_lock_free);
static_assert(std::atomic<float>::is_always_lock_free);
static_assert(std::atomic<double>::is_always_lock_free);

enum class TapKind : uint8_t { Scope = 0, Meter = 1 };

struct MeterReading {
  float peak = 0.0f;
  float rms = 0.0f;
  float last = 0.0f;
  uint32_t frames = 0;
  uint32_t bad_count = 0;
  uint64_t seq = 0;
};

struct alignas(64) MeterRecord {
  std::atomic<uint64_t> seq{0};
  std::atomic<double> sum_sq{0.0};
  std::atomic<float> peak{0.0f};
  std::atomic<float> last{0.0f};
  std::atomic<uint32_t> frames{0};
  std::atomic<uint32_t> bad_count{0};
  std::atomic<uint32_t> ack_seq{0};
  uint32_t padding = 0;
};
static_assert(sizeof(MeterRecord) == 64);

namespace tap_detail {

inline bool is_finite_float(float x) noexcept {
  uint32_t bits = 0;
  std::memcpy(&bits, &x, sizeof(bits));
  return (bits & 0x7F800000u) != 0x7F800000u;
}

inline uint32_t next_pow2_u32(uint32_t n) noexcept {
  if (n <= 1u) return 1u;
  uint32_t p = 1u;
  while (p < n && p < 0x80000000u) p <<= 1u;
  return p;
}

}

class TapSlot {
 public:
  static constexpr uint32_t kGuardSamples = 256u;
  static constexpr uint32_t kMinScopeCapacity = 512u;

  TapSlot(uint32_t module_id, TapKind kind, double internal_rate, uint64_t generation,
          uint32_t capacity)
      : module_id_(module_id),
        kind_(kind),
        internal_rate_(internal_rate),
        generation_(generation),
        capacity_(kind == TapKind::Scope ? capacity : 0u),
        mask_(kind == TapKind::Scope && capacity > 0u ? capacity - 1u : 0u) {
    if (kind_ == TapKind::Scope && capacity_ > 0u) {
      ring_ = std::make_unique<std::atomic<float>[]>(capacity_);
      for (uint32_t i = 0; i < capacity_; ++i) ring_[i].store(0.0f, std::memory_order_relaxed);
    }
  }

  uint32_t module_id() const noexcept { return module_id_; }
  TapKind kind() const noexcept { return kind_; }
  double internal_rate() const noexcept { return internal_rate_; }
  uint64_t generation() const noexcept { return generation_; }
  uint32_t capacity() const noexcept { return capacity_; }
  uint32_t max_window() const noexcept {
    return capacity_ > kGuardSamples ? capacity_ - kGuardSamples : 0u;
  }

  void set_watched(bool on) noexcept {
    watched_.store(on ? uint8_t(1) : uint8_t(0), std::memory_order_relaxed);
  }
  bool watched() const noexcept { return watched_.load(std::memory_order_relaxed) != 0; }

  uint64_t write_pos() const noexcept { return write_pos_.load(std::memory_order_acquire); }

  void write_scope(const float* samples, int count) noexcept {
    if (count <= 0 || ring_ == nullptr || capacity_ == 0u) return;
    const uint64_t w = write_pos_.load(std::memory_order_relaxed);
    const uint64_t next = w + uint64_t(count);
    write_head_.store(next, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release);
    for (int i = 0; i < count; ++i)
      ring_[uint32_t((w + uint64_t(i)) & uint64_t(mask_))].store(samples[i],
                                                                  std::memory_order_relaxed);
    write_pos_.store(next, std::memory_order_release);
  }

  uint32_t read_scope(uint64_t& last_read, float* dst, uint32_t max_frames, uint64_t& out_start,
                      bool& torn) const noexcept {
    torn = false;
    if (kind_ != TapKind::Scope || ring_ == nullptr || dst == nullptr || max_frames == 0u) {
      out_start = last_read;
      return 0u;
    }
    const uint64_t w1 = write_pos_.load(std::memory_order_acquire);
    const uint64_t max_win = uint64_t(max_window());
    const uint64_t oldest = w1 > max_win ? w1 - max_win : 0u;
    uint64_t start = last_read > oldest ? last_read : oldest;
    if (start > w1) start = w1;
    uint64_t avail = w1 - start;
    if (avail == 0u) {
      out_start = start;
      return 0u;
    }
    if (avail > uint64_t(max_frames)) {
      start = w1 - uint64_t(max_frames);
      avail = uint64_t(max_frames);
    }
    const uint32_t n = uint32_t(avail);
    for (uint32_t i = 0; i < n; ++i)
      dst[i] = ring_[uint32_t((start + uint64_t(i)) & uint64_t(mask_))].load(
          std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_acquire);
    const uint64_t w2 = write_head_.load(std::memory_order_relaxed);
    if (w2 >= start && w2 - start >= uint64_t(capacity_)) {
      torn = true;
      return 0u;
    }
    out_start = start;
    last_read = start + avail;
    return n;
  }

  void write_meter(const float* samples, int count) noexcept {
    if (count <= 0) return;
    const uint32_t ack = meter_.ack_seq.load(std::memory_order_relaxed);
    if (ack != meter_ack_seen_) {
      meter_ack_seen_ = ack;
      meter_peak_ = 0.0f;
      meter_sum_sq_ = 0.0;
      meter_last_ = 0.0f;
      meter_frames_ = 0u;
      meter_bad_ = 0u;
    }
    for (int i = 0; i < count; ++i) {
      const float x = samples[i];
      if (tap_detail::is_finite_float(x)) {
        const float mag = math::abs(x);
        if (mag > meter_peak_) meter_peak_ = mag;
        meter_sum_sq_ += double(x) * double(x);
        meter_last_ = x;
        ++meter_frames_;
      } else {
        ++meter_bad_;
      }
    }
    const uint64_t seq = meter_.seq.load(std::memory_order_relaxed);
    meter_.seq.store(seq + 1u, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release);
    meter_.peak.store(meter_peak_, std::memory_order_relaxed);
    meter_.sum_sq.store(meter_sum_sq_, std::memory_order_relaxed);
    meter_.last.store(meter_last_, std::memory_order_relaxed);
    meter_.frames.store(meter_frames_, std::memory_order_relaxed);
    meter_.bad_count.store(meter_bad_, std::memory_order_relaxed);
    meter_.seq.store(seq + 2u, std::memory_order_release);
  }

  bool read_meter(MeterReading& out, bool acknowledge = true) noexcept {
    if (kind_ != TapKind::Meter) return false;
    for (int attempt = 0; attempt < 3; ++attempt) {
      const uint64_t s1 = meter_.seq.load(std::memory_order_acquire);
      if ((s1 & 1u) != 0u) continue;
      const float peak = meter_.peak.load(std::memory_order_relaxed);
      const double sum_sq = meter_.sum_sq.load(std::memory_order_relaxed);
      const float last = meter_.last.load(std::memory_order_relaxed);
      const uint32_t frames = meter_.frames.load(std::memory_order_relaxed);
      const uint32_t bad_count = meter_.bad_count.load(std::memory_order_relaxed);
      std::atomic_thread_fence(std::memory_order_acquire);
      const uint64_t s2 = meter_.seq.load(std::memory_order_relaxed);
      if (s1 == s2) {
        out.peak = peak;
        out.last = last;
        out.frames = frames;
        out.bad_count = bad_count;
        out.rms = frames > 0u ? float(std::sqrt(sum_sq / double(frames))) : 0.0f;
        out.seq = s1;
        if (acknowledge && (frames > 0u || bad_count > 0u)) {
          const uint32_t prev = meter_.ack_seq.load(std::memory_order_relaxed);
          meter_.ack_seq.store(prev + 1u, std::memory_order_relaxed);
        }
        return true;
      }
    }
    return false;
  }

 private:
  uint32_t module_id_ = 0;
  TapKind kind_ = TapKind::Scope;
  double internal_rate_ = 0.0;
  uint64_t generation_ = 0;
  uint32_t capacity_ = 0;
  uint32_t mask_ = 0;
  std::unique_ptr<std::atomic<float>[]> ring_;
  std::atomic<uint8_t> watched_{0};
  std::atomic<uint64_t> write_head_{0};
  std::atomic<uint64_t> write_pos_{0};
  MeterRecord meter_{};
  float meter_peak_ = 0.0f;
  double meter_sum_sq_ = 0.0;
  float meter_last_ = 0.0f;
  uint32_t meter_frames_ = 0;
  uint32_t meter_bad_ = 0;
  uint32_t meter_ack_seen_ = 0;
};

class TapHub {
 public:
  static constexpr size_t kMaxSlots = 64;

  static uint64_t next_generation() noexcept {
    static std::atomic<uint64_t> counter{1};
    return counter.fetch_add(1u, std::memory_order_relaxed);
  }

  static uint32_t scope_capacity_for(double internal_rate) noexcept {
    const double seconds = internal_rate > 0.0 ? internal_rate : 48000.0;
    const uint32_t need = uint32_t(std::ceil(seconds));
    const uint32_t pow2 = tap_detail::next_pow2_u32(need);
    return pow2 < TapSlot::kMinScopeCapacity ? TapSlot::kMinScopeCapacity : pow2;
  }

  static std::shared_ptr<TapSlot> make_slot(uint32_t module_id, TapKind kind,
                                            double internal_rate) {
    const uint32_t cap = kind == TapKind::Scope ? scope_capacity_for(internal_rate) : 0u;
    return std::make_shared<TapSlot>(module_id, kind, internal_rate, next_generation(), cap);
  }

  bool register_slot(const std::shared_ptr<TapSlot>& slot) {
    if (!slot) return false;
    std::lock_guard<std::mutex> lock(mutex_);
    size_t write = 0;
    for (size_t i = 0; i < slots_.size(); ++i) {
      std::shared_ptr<TapSlot> existing = slots_[i].lock();
      if (!existing || existing.get() == slot.get()) continue;
      slots_[write++] = std::move(slots_[i]);
    }
    slots_.resize(write);
    slots_.push_back(slot);
    return true;
  }

  std::shared_ptr<TapSlot> find(uint32_t module_id, TapKind kind) const {
    std::lock_guard<std::mutex> lock(mutex_);
    for (size_t i = slots_.size(); i > 0; --i) {
      std::shared_ptr<TapSlot> existing = slots_[i - 1].lock();
      if (!existing) continue;
      if (existing->module_id() == module_id && existing->kind() == kind) return existing;
    }
    return nullptr;
  }

  std::shared_ptr<TapSlot> slot(size_t index) const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (index >= slots_.size()) return nullptr;
    return slots_[slots_.size() - 1u - index].lock();
  }

  void set_watched(uint32_t module_id, TapKind kind, bool watched) const {
    const std::shared_ptr<TapSlot> found = find(module_id, kind);
    if (found) found->set_watched(watched);
  }

 private:
  mutable std::mutex mutex_;
  std::vector<std::weak_ptr<TapSlot>> slots_;
};

}
