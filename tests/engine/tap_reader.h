// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/engine.h>
#include <pmo/patch.h>
#include <pmo/registry.h>
#include <pmo/tap.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace tap_test {

using SlotPtr = std::shared_ptr<pmo::TapSlot>;

struct ScopeRead {
  bool ok = false;
  bool torn = false;
  uint64_t start = 0;
  uint64_t end = 0;
  std::vector<float> samples;
};

struct MeterReading {
  bool ok = false;
  float peak = 0.0f;
  double sum_sq = 0.0;
  float rms = 0.0f;
  float last = 0.0f;
  uint32_t frames = 0;
  uint32_t bad_count = 0;
};

inline std::shared_ptr<pmo::TapHub> hub_of(pmo::Engine& engine) {
  return engine.taps();
}

inline SlotPtr find_scope(pmo::TapHub& hub, uint32_t module_id) {
  return hub.find(module_id, pmo::TapKind::Scope);
}

inline SlotPtr find_meter(pmo::TapHub& hub, uint32_t module_id) {
  return hub.find(module_id, pmo::TapKind::Meter);
}

inline void set_watched(pmo::TapSlot& slot, bool watched) {
  slot.set_watched(watched);
}

inline uint64_t generation(const pmo::TapSlot& slot) {
  return slot.generation();
}

inline uint64_t scope_write_pos(const pmo::TapSlot& slot) {
  return slot.write_pos();
}

inline size_t scope_capacity(const pmo::TapSlot& slot) {
  return size_t(slot.capacity());
}

inline ScopeRead read_scope(const pmo::TapSlot& slot, uint64_t& last_read) {
  ScopeRead out;
  const uint32_t max_win = slot.max_window();
  if (max_win == 0u) return out;
  std::vector<float> buf(size_t(max_win), 0.0f);
  uint64_t start = 0;
  bool torn = false;
  const uint32_t n = slot.read_scope(last_read, buf.data(), max_win, start, torn);
  if (torn) {
    out.torn = true;
    return out;
  }
  buf.resize(size_t(n));
  out.ok = true;
  out.start = start;
  out.end = start + uint64_t(n);
  out.samples = std::move(buf);
  return out;
}

inline MeterReading read_meter(pmo::TapSlot& slot, bool ack = true) {
  MeterReading out;
  pmo::MeterReading raw{};
  if (!slot.read_meter(raw, ack)) return out;
  out.ok = true;
  out.peak = raw.peak;
  out.rms = raw.rms;
  out.sum_sq = double(raw.rms) * double(raw.rms) * double(raw.frames);
  out.last = raw.last;
  out.frames = raw.frames;
  out.bad_count = raw.bad_count;
  return out;
}

inline pmo::CompileResult compile_for_hub(const pmo::Patch& patch, double host_rate,
                                          pmo::NodeCache* cache,
                                          const std::shared_ptr<pmo::TapHub>& hub) {
  (void)hub;
  return pmo::compile(patch, pmo::Registry::global(), host_rate, cache);
}

}
