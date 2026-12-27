// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pmo/module.h>
#include <pmo/patch.h>
#include <pmo/registry.h>
#include <pmo/tap.h>

#include <array>
#include <atomic>
#include <bit>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace pmo {

class CompiledSchedule {
 public:
  struct Impl;
  explicit CompiledSchedule(std::unique_ptr<Impl> impl);
  ~CompiledSchedule();
  Impl& impl() { return *impl_; }
  const Impl& impl() const { return *impl_; }
  static std::size_t live_count();

 private:
  std::unique_ptr<Impl> impl_;
};

struct NodeCacheEntry {
  std::string type;
  bool runs_per_voice = false;
  bool signal_per_voice = false;
  bool is_note_in = false;
  bool is_voice_mix = false;
  int groups = 1;
  int block = 0;
  int polyphony = 0;
  double internal_rate = 0.0;
  double host_rate = 0.0;
  std::shared_ptr<ModuleInstance> instance;
  std::vector<int> structural;
  bool fade_capable = false;
  std::shared_ptr<TapSlot> tap;
  std::shared_ptr<const Json> data_json;
  std::shared_ptr<const void> data;
};

struct StructuralRequest {
  uint32_t module = 0;
  int param = 0;
  int value = 0;
};

using NodeCache = std::map<uint32_t, NodeCacheEntry>;

struct CompileResult {
  std::unique_ptr<CompiledSchedule> schedule;
  std::string error;
};

CompileResult compile(const Patch& patch, const Registry& registry, double host_rate);
CompileResult compile(const Patch& patch, const Registry& registry, double host_rate, NodeCache* cache);
std::string dump(const CompiledSchedule& schedule);
int output_converter_delay(int octaves);
bool can_bypass(std::string_view type);

struct SlotState {
  static constexpr uint64_t kDirty = uint64_t(1) << 32;
  static constexpr int kCountShift = 33;
  static constexpr uint32_t kCountMask = 0x7fffffffu;
  static uint64_t pack(float value, bool dirty, uint32_t count) {
    return uint64_t(std::bit_cast<uint32_t>(value)) | (dirty ? kDirty : uint64_t(0)) |
           (uint64_t(count & kCountMask) << kCountShift);
  }
  static float value(uint64_t state) { return std::bit_cast<float>(uint32_t(state)); }
  static bool dirty(uint64_t state) { return (state & kDirty) != 0; }
  static uint32_t count(uint64_t state) { return uint32_t(state >> kCountShift) & kCountMask; }
  static void write_host(std::atomic<uint64_t>& slot, float value) {
    uint64_t old = slot.load(std::memory_order_relaxed);
    while (!slot.compare_exchange_weak(old, pack(value, true, count(old) + 1), std::memory_order_release,
                                       std::memory_order_relaxed)) {
    }
  }
};

using SlotCounts = std::array<uint32_t, kControlSlots>;

static_assert(std::atomic<uint64_t>::is_always_lock_free);

struct Event {
  enum Kind : uint8_t {
    Param,
    Slot,
    NoteOn,
    NoteOff,
    NoteExpression,
    ParamMod,
    NoteChoke,
    Sustain,
    PitchBend,
    ModWheel,
    Expression,
    ControlChange
  } kind = Param;
  int frame = 0;
  uint32_t module = 0;
  int index = 0;
  float value = 0.0f;
  int channel = 0;
  int key = 0;
  int note_id = -1;
  float velocity = 0.0f;
  float release_velocity = 0.0f;
  float retune = 0.0f;
  int port = 0;
  float bend_semitones = 0.0f;
  bool from_reset = false;
};

struct NoteEnd {
  int port = 0;
  int channel = 0;
  int key = 0;
  int note_id = -1;
  int frame = 0;
};

using NoteEndFn = void (*)(void* context, const NoteEnd& note);

class Engine {
 public:
  explicit Engine(std::unique_ptr<CompiledSchedule> schedule, std::size_t edit_queue_capacity = 64,
                  const std::atomic<uint64_t>* host_slots = nullptr,
                  std::shared_ptr<TapHub> taps = nullptr);
  ~Engine();

  void process(const float* const in[2], float* const out[2], int frames, const Transport& transport,
               std::span<const Event> events);
  void reset();
  int latency() const;
  double internal_rate() const;
  uint64_t scrub_events() const;
  uint64_t voice_guard_events() const;
  void set_note_end_callback(void* context, NoteEndFn callback);
  bool post_schedule(std::unique_ptr<CompiledSchedule> next, bool reset_values = false);
  bool post_schedule(std::unique_ptr<CompiledSchedule> next, bool reset_values, const SlotCounts& counts);
  SlotCounts slot_counts() const;
  bool post_param(uint32_t module, int index, float value);
  bool post_slot(int slot, uint64_t state);
  std::size_t queued_edits() const;
  std::unique_ptr<CompiledSchedule> poll_replaced();
  bool has_structural_request() const;
  std::vector<StructuralRequest> take_structural_requests();
  std::size_t live_structural_mailboxes();
  std::uint64_t full_structural_mailbox_posts() const;
  bool param_value(uint32_t module, int index, float* value) const;
  const std::shared_ptr<TapHub>& taps() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

class PatchEditor {
 public:
  PatchEditor(const Patch& patch, const Registry& registry, double host_rate);

  const Patch& patch() const;
  bool dirty() const;
  const std::string& error() const;

  CompileResult build();
  bool add_module(const PatchModule& module);
  bool delete_module(uint32_t id);
  bool add_cable(const PatchCable& cable);
  bool delete_cable(std::size_t index);
  bool set_parameter(uint32_t module, const std::string& param, double value);
  bool set_cable_amount(std::size_t index, double amount);
  bool set_data(uint32_t module, const Json& data);
  bool set_settings(const PatchSettings& settings);
  bool set_bypass(uint32_t module, bool bypass);
  bool flush(Engine& engine);
  void idle(Engine& engine);

 private:
  PatchModule* find_module(uint32_t id);

  Patch patch_;
  const Registry* registry_ = nullptr;
  double host_rate_ = 48000.0;
  NodeCache cache_;
  bool dirty_ = false;
  std::string error_;
};

}
