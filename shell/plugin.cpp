// SPDX-License-Identifier: GPL-3.0-or-later
#include <clap/clap.h>
#include <clap/ext/gui.h>
#include <clap/ext/timer-support.h>
#include <clapwrapper/vst3.h>
#include <clapwrapper/wrapper_host.h>
#include <pmo/controllers.h>
#include <pmo/engine.h>
#include <pmo/midi_mpe.h>
#include <pmo/mcp/server.h>
#include <pmo/param_map.h>
#include <pmo/patch.h>
#include <pmo/registry.h>
#include <pmo/render/notes.h>

#include "pmo_gl_tracker.h"
#include "pmo_live_probe.h"
#include "plugin_gui.h"
#include "pmo_window_probe.h"
#include "standalone_audio_midi_host.h"

#include <meter/meter.h>

#include <patchbay/patch_editor.h>
#include <patchbay/patchbay.h>
#include <tad/font.h>
#include <tad/theme.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cerrno>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <mutex>
#include <new>
#include <numeric>
#include <optional>
#include <span>
#include <stdexcept>
#include <streambuf>
#include <string>
#include <thread>
#include <vector>

#if defined(__APPLE__)
#include <crt_externs.h>
#elif defined(_WIN32)
#include <windows.h>
#endif
#if !defined(_WIN32)
#include <poll.h>
#include <unistd.h>
#endif

namespace {

constexpr uint32_t kNumSlots = uint32_t(pmo::kControlSlots);
constexpr size_t kEditQueueCapacity = 1024;
constexpr clap_id kSlotIdBase = 1;
constexpr const char* kPluginId = "org.pmorchestra.pm-orchestra";

const char* const kFeatures[] = {CLAP_PLUGIN_FEATURE_INSTRUMENT, CLAP_PLUGIN_FEATURE_SYNTHESIZER,
                                 CLAP_PLUGIN_FEATURE_STEREO, nullptr};

const clap_plugin_descriptor_t kDescriptor = {
    CLAP_VERSION_INIT,
    kPluginId,
    "PM Orchestra",
    "PM Orchestra contributors",
    "https://github.com/xochilcahua/PM_Orchestra",
    "",
    "",
    "1.0.0",
    "A modular physical-modeling synthesizer.",
    kFeatures};

struct LiveParam {
  uint32_t module = 0;
  int index = 0;
  float value = 0.0f;
  bool slot = false;
  uint64_t state = 0;
};

struct LiveController;

struct LiveNoteEvent {
  uint64_t frame = 0;
  pmo::Event event;
};

struct Shell {
  Shell() : editor(pmo::Registry::global()) {
    editor.on_edit = [this](const pmo::ui::Edit& edit) { apply_editor_edit(edit); };
    for (size_t c = 0; c < 2; ++c) {
      meter_peak_bits[c].store(0, std::memory_order_relaxed);
      meter_sum_bits[c].store(0, std::memory_order_relaxed);
    }
  }

  void apply_editor_edit(const pmo::ui::Edit& edit);

  clap_plugin_t plugin;
  const clap_host_t* host;
  std::atomic<bool> active{false};
  double sample_rate = 48000.0;
  uint32_t max_frames = 4096;
  pmo::Patch patch;
  pmo::ui::PatchEditor editor;
  std::unique_ptr<pmo::Engine> engine;
  std::unique_ptr<pmo::gui::PluginGui> gui;
  std::unique_ptr<pmo::ui::AudioMidiHost> audio_midi_host;
  pmo::NodeCache node_cache;
  pmo::PatchSettings active_settings;
  bool have_active_settings = false;
  bool live_dirty = false;
  bool live_reset_pending = false;
  bool pending_restart = false;
  clap_id timer_id = 0;
  bool timer_registered = false;
  std::vector<LiveParam> waiting_params;
  std::atomic<bool> main_wanted{false};
  std::atomic<bool> main_requested{false};
  std::vector<float> silence_l, silence_r, scratch_l, scratch_r;
  std::atomic<uint64_t> slots[kNumSlots];
  const clap_output_events_t* out_events = nullptr;
  pmo::MidiMpeState midi_state;
  std::array<float, 16> midi_pressure{};
  std::array<float, 16> midi_brightness{};
  pmo::LiveControllers controllers;
  std::array<float, 16> mod_wheel{};
  std::array<float, 16> expression{};
  std::array<float, 3> controller_last{};
  std::array<uint16_t, 3> controller_unsent{};
  uint16_t on_screen_bend = 0;
  int callback_offset = 0;
  int callback_frames = 0;
  bool mpe_enabled = false;
  uint32_t reported_latency = 0;
  LiveController* live = nullptr;
  std::atomic<bool> live_enabled{false};
  static constexpr uint32_t kLiveNoteCapacity = 4096;
  std::array<LiveNoteEvent, kLiveNoteCapacity> live_note_events{};
  std::atomic<uint32_t> live_note_read{0};
  std::atomic<uint32_t> live_note_write{0};
  uint64_t last_note_frame = 0;
  std::atomic<uint64_t> live_clock{0};
  std::array<std::atomic<uint32_t>, 2> meter_peak_bits{};
  std::array<std::atomic<uint64_t>, 2> meter_sum_bits{};
  std::atomic<uint64_t> meter_frames{0};
  pmo::ui::MeterFeed meter;
  std::atomic<uint64_t> guard_total{0};
  uint64_t guard_seen = 0;
};

Shell* self(const clap_plugin_t* p) { return static_cast<Shell*>(p->plugin_data); }

uint32_t octaves_for(pmo::RateClass rate_class, double host_rate) {
  const double wanted = rate_class == pmo::RateClass::Eco ? 24000.0
                       : rate_class == pmo::RateClass::Normal ? 48000.0
                                                              : 96000.0;
  return uint32_t(std::llround(std::log2(wanted / host_rate)));
}

uint32_t computed_latency(const pmo::PatchSettings& settings, double host_rate) {
  const int octaves = int(octaves_for(settings.rate_class, host_rate));
  const int ratio = 1 << std::abs(octaves);
  const int host_frames = octaves <= 0 ? settings.block_size * ratio
                                       : std::max(settings.block_size / ratio, 1);
  return uint32_t(host_frames + pmo::output_converter_delay(octaves));
}

bool slot_index(clap_id id, uint32_t& i) {
  if (id < kSlotIdBase || id >= kSlotIdBase + kNumSlots) return false;
  i = id - kSlotIdBase;
  return true;
}

void drain_returned(Shell* s) {
  if (!s->engine) return;
  while (std::unique_ptr<pmo::CompiledSchedule> old = s->engine->poll_replaced()) {
  }
}

void request_main_if_pending(Shell* s) {
  if (s == nullptr || !s->engine) return;
  if (!s->engine->has_structural_request() && !s->main_wanted.load(std::memory_order_acquire)) return;
  if (s->main_requested.exchange(true, std::memory_order_acq_rel)) return;
  if (s->host != nullptr && s->host->request_callback != nullptr)
    s->host->request_callback(s->host);
  else
    s->main_requested.store(false, std::memory_order_release);
}

void announce_voice_info(Shell* s) {
  if (s->host == nullptr || s->host->get_extension == nullptr) return;
  auto* vi = static_cast<const clap_host_voice_info_t*>(
      s->host->get_extension(s->host, CLAP_EXT_VOICE_INFO));
  if (vi != nullptr && vi->changed != nullptr) vi->changed(s->host);
}

void request_restart(Shell* s) {
  if (s->host != nullptr && s->host->request_restart != nullptr)
    s->host->request_restart(s->host);
}

void destroy_gui(Shell* s) {
  if (s->gui) s->gui.reset();
  if (s->timer_registered && s->host != nullptr && s->host->get_extension != nullptr) {
    auto* ht = static_cast<const clap_host_timer_support_t*>(
        s->host->get_extension(s->host, CLAP_EXT_TIMER_SUPPORT));
    if (ht != nullptr && ht->unregister_timer != nullptr) ht->unregister_timer(s->host, s->timer_id);
    s->timer_registered = false;
    s->timer_id = 0;
  }
}

void announce_params_rescan(Shell* s) {
  if (s->host == nullptr || s->host->get_extension == nullptr) return;
  auto* hp = static_cast<const clap_host_params_t*>(
      s->host->get_extension(s->host, CLAP_EXT_PARAMS));
  if (hp != nullptr && hp->rescan != nullptr) hp->rescan(s->host, CLAP_PARAM_RESCAN_VALUES);
}

void announce_latency_changed(Shell* s) {
  if (s->host == nullptr || s->host->get_extension == nullptr) return;
  auto* hl = static_cast<const clap_host_latency_t*>(
      s->host->get_extension(s->host, CLAP_EXT_LATENCY));
  if (hl != nullptr && hl->changed != nullptr) hl->changed(s->host);
}

bool find_patch_module(pmo::Patch& patch, uint32_t id, pmo::PatchModule*& out) {
  for (pmo::PatchModule& m : patch.modules)
    if (m.id == id) {
      out = &m;
      return true;
    }
  return false;
}

const pmo::RegistryEntry* entry_for(const pmo::PatchModule& module) {
  return pmo::Registry::global().find(module.type);
}

struct SlotTarget {
  uint32_t module = 0;
  std::string param;
  const pmo::ParamInfo* info = nullptr;
};

std::optional<SlotTarget> slot_target(const pmo::Patch& patch, int slot) {
  for (const pmo::ExposedControl& control : patch.exposed) {
    if (control.slot != slot) continue;
    const pmo::PatchModule* module = nullptr;
    for (const pmo::PatchModule& m : patch.modules)
      if (m.id == control.module) {
        module = &m;
        break;
      }
    if (module == nullptr) continue;
    const pmo::RegistryEntry* entry = entry_for(*module);
    if (entry == nullptr) continue;
    const int p = pmo::index_of(entry->info->params, control.param);
    if (p < 0) continue;
    return SlotTarget{control.module, control.param, &entry->info->params[size_t(p)]};
  }
  return std::nullopt;
}

float slot_value_in_patch(const pmo::Patch& patch, int slot) {
  if (const std::optional<SlotTarget> target = slot_target(patch, slot)) {
    for (const pmo::PatchModule& module : patch.modules)
      if (module.id == target->module) {
        const auto stored = module.params.find(target->param);
        const float value = stored != module.params.end() && std::isfinite(stored->second)
                                ? float(stored->second)
                                : target->info->def;
        return pmo::slot_from_param(*target->info, value);
      }
  }
  if (patch.unknown.is_object()) {
    const auto at = patch.unknown.find("clap_slots");
    if (at != patch.unknown.end() && at->is_object()) {
      const auto item = at->find(std::to_string(slot));
      if (item != at->end() && item->is_number()) {
        const double v = item->get<double>();
        if (std::isfinite(v)) return float(std::clamp(v, 0.0, 1.0));
      }
    }
  }
  return 0.0f;
}

void store_slot_value(pmo::Patch& patch, int slot, float value) {
  if (!patch.unknown.is_object()) patch.unknown = pmo::Json::object();
  pmo::Json& stored = patch.unknown["clap_slots"];
  if (!stored.is_object()) stored = pmo::Json::object();
  stored[std::to_string(slot)] = double(value);
}

void apply_slot_value(pmo::Patch& patch, int slot, float value) {
  store_slot_value(patch, slot, value);
  const std::optional<SlotTarget> target = slot_target(patch, slot);
  if (!target) return;
  pmo::PatchModule* module = nullptr;
  if (!find_patch_module(patch, target->module, module)) return;
  module->params[target->param] = double(pmo::param_from_slot(*target->info, value));
}

bool replace_slot(std::atomic<uint64_t>& slot, uint64_t& old, float value) {
  return slot.compare_exchange_strong(old, pmo::SlotState::pack(value, false, pmo::SlotState::count(old)),
                                      std::memory_order_acq_rel, std::memory_order_acquire);
}

float accept_host_value(std::atomic<uint64_t>& slot, uint64_t old) {
  while (!replace_slot(slot, old, pmo::SlotState::value(old))) {
  }
  return pmo::SlotState::value(old);
}

std::optional<float> take_host_value(std::atomic<uint64_t>& slot) {
  const uint64_t old = slot.load(std::memory_order_acquire);
  if (!pmo::SlotState::dirty(old)) return std::nullopt;
  return accept_host_value(slot, old);
}

void main_set_slot(pmo::Patch& patch, std::atomic<uint64_t>& slot, int index, float value, bool host_wins) {
  uint64_t old = slot.load(std::memory_order_acquire);
  const bool keep_host = host_wins && pmo::SlotState::dirty(old);
  if (!keep_host && replace_slot(slot, old, value)) return;
  apply_slot_value(patch, index, accept_host_value(slot, old));
}

void update_slots_from_patch(Shell* s, pmo::Patch& patch, bool host_wins = false) {
  for (uint32_t i = 0; i < kNumSlots; ++i)
    main_set_slot(patch, s->slots[i], int(i), slot_value_in_patch(patch, int(i)), host_wins);
}

pmo::SlotCounts slot_counts(const Shell* s) {
  pmo::SlotCounts counts;
  for (uint32_t i = 0; i < kNumSlots; ++i)
    counts[i] = pmo::SlotState::count(s->slots[i].load(std::memory_order_acquire));
  return counts;
}

struct PatchSnapshot {
  pmo::Patch patch;
  pmo::SlotCounts counts;
};

PatchSnapshot patch_with_automation(const Shell* s) {
  PatchSnapshot snapshot{s->patch, {}};
  for (uint32_t i = 0; i < kNumSlots; ++i) {
    const uint64_t state = s->slots[i].load(std::memory_order_acquire);
    snapshot.counts[i] = pmo::SlotState::count(state);
    if (pmo::SlotState::dirty(state)) apply_slot_value(snapshot.patch, int(i), pmo::SlotState::value(state));
  }
  return snapshot;
}

bool sync_patch_from_slots(Shell* s) {
  bool any = false;
  for (uint32_t i = 0; i < kNumSlots; ++i)
    if (const std::optional<float> value = take_host_value(s->slots[i])) {
      apply_slot_value(s->patch, int(i), *value);
      any = true;
    }
  return any;
}

bool post_live(Shell* s, const LiveParam& edit) {
  return edit.slot ? s->engine->post_slot(edit.index, edit.state)
                   : s->engine->post_param(edit.module, edit.index, edit.value);
}

bool flush_waiting_params(Shell* s) {
  size_t sent = 0;
  while (sent < s->waiting_params.size() && post_live(s, s->waiting_params[sent])) ++sent;
  s->waiting_params.erase(s->waiting_params.begin(), s->waiting_params.begin() + std::ptrdiff_t(sent));
  if (s->waiting_params.empty()) return true;
  s->main_wanted.store(true, std::memory_order_release);
  return false;
}

void push_live(Shell* s, const LiveParam& edit) {
  if (flush_waiting_params(s) && post_live(s, edit)) return;
  std::erase_if(s->waiting_params, [&](const LiveParam& old) {
    return old.slot == edit.slot && old.module == edit.module && old.index == edit.index;
  });
  s->waiting_params.push_back(edit);
  s->main_wanted.store(true, std::memory_order_release);
}

void push_live_param(Shell* s, uint32_t module, int index, float value) {
  push_live(s, {module, index, value, false});
}

void push_live_slot(Shell* s, int slot) {
  push_live(s, {0, slot, 0.0f, true, s->slots[size_t(slot)].load(std::memory_order_acquire)});
}

struct CarriedSlot {
  int slot = 0;
  float slot_value = 0.0f;
  std::optional<SlotTarget> target;
};

std::vector<CarriedSlot> take_dirty_slots(Shell* s, const pmo::Patch& patch) {
  std::vector<CarriedSlot> carried;
  for (uint32_t i = 0; i < kNumSlots; ++i)
    if (const std::optional<float> value = take_host_value(s->slots[i]))
      carried.push_back({int(i), *value, slot_target(patch, int(i))});
  return carried;
}

void carry_slots(pmo::Patch& patch, const std::vector<CarriedSlot>& carried,
                 const pmo::ui::Edit& edit) {
  for (const CarriedSlot& c : carried) {
    if (c.target && edit.kind == pmo::ui::Edit::Parameter && edit.module == c.target->module &&
        edit.param == c.target->param)
      continue;
    store_slot_value(patch, c.slot, c.slot_value);
    pmo::PatchModule* module = nullptr;
    if (c.target && find_patch_module(patch, c.target->module, module))
      module->params[c.target->param] = double(pmo::param_from_slot(*c.target->info, c.slot_value));
  }
}

bool same_slot_binding(const pmo::Patch& a, const pmo::Patch& b, int slot) {
  const std::optional<SlotTarget> ta = slot_target(a, slot);
  const std::optional<SlotTarget> tb = slot_target(b, slot);
  return ta && tb && ta->module == tb->module && ta->param == tb->param;
}

void commit_loaded_slots(Shell* s, const pmo::Patch& previous, pmo::Patch& loaded,
                         const pmo::SlotCounts& counts) {
  for (uint32_t i = 0; i < kNumSlots; ++i) {
    const bool keeps_host = same_slot_binding(previous, loaded, int(i));
    const float value = slot_value_in_patch(loaded, int(i));
    uint64_t old = s->slots[i].load(std::memory_order_acquire);
    const auto host_wins = [&] { return keeps_host && pmo::SlotState::count(old) != counts[i]; };
    while (!host_wins() && !replace_slot(s->slots[i], old, value)) {
    }
    if (host_wins())
      apply_slot_value(loaded, int(i), pmo::SlotState::value(old));
  }
}

bool post_live_schedule(Shell* s, std::unique_ptr<pmo::CompiledSchedule> schedule, bool restored,
                        const pmo::SlotCounts& counts) {
  if (restored) s->waiting_params.clear();
  const bool posted =
      flush_waiting_params(s) && s->engine->post_schedule(std::move(schedule), restored, counts);
  s->live_dirty = !posted;
  s->live_reset_pending = !posted && (s->live_reset_pending || restored);
  if (!posted) s->main_wanted.store(true, std::memory_order_release);
  return posted;
}

void reset_live_audio_state(Shell* s) {
  s->live_note_read.store(0, std::memory_order_relaxed);
  s->live_note_write.store(0, std::memory_order_relaxed);
  s->last_note_frame = 0;
  s->live_clock.store(0, std::memory_order_relaxed);
  for (size_t c = 0; c < 2; ++c) {
    s->meter_peak_bits[c].store(0, std::memory_order_relaxed);
    s->meter_sum_bits[c].store(0, std::memory_order_relaxed);
  }
  s->meter_frames.store(0, std::memory_order_relaxed);
  s->meter.clear();
  s->guard_total.store(0, std::memory_order_relaxed);
  s->guard_seen = 0;
}

std::optional<uint64_t> schedule_live_notes(Shell* s, const std::vector<pmo::Event>& events,
                                           std::string& error) {
  if (!s->active.load(std::memory_order_acquire) || s->engine == nullptr) {
    error = "no active Engine";
    return std::nullopt;
  }
  const uint64_t block = std::max<uint64_t>(s->max_frames, 1);
  const uint64_t alignment = std::lcm(block, uint64_t(64));
  const uint64_t clock = s->live_clock.load(std::memory_order_acquire);
  uint64_t base = clock + 2 * alignment;
  if (s->last_note_frame + 1 > base) base = s->last_note_frame + 1;
  const uint64_t start = ((base + alignment - 1) / alignment) * alignment;
  const uint32_t w = s->live_note_write.load(std::memory_order_relaxed);
  const uint32_t r = s->live_note_read.load(std::memory_order_acquire);
  if (events.size() > size_t(Shell::kLiveNoteCapacity) - size_t(w - r)) {
    error = "live note queue is full";
    return std::nullopt;
  }
  uint32_t at = w;
  uint64_t last = start;
  for (const pmo::Event& event : events) {
    const uint64_t rel = event.frame < 0 ? 0 : uint64_t(event.frame);
    LiveNoteEvent& slot = s->live_note_events[at % Shell::kLiveNoteCapacity];
    slot.frame = start + rel;
    slot.event = event;
    slot.event.frame = 0;
    last = std::max(last, slot.frame);
    ++at;
  }
  s->live_note_write.store(at, std::memory_order_release);
  s->last_note_frame = last;
  return start;
}

const LiveNoteEvent* peek_live_note(Shell* s, uint64_t block_start, uint64_t block_end, uint64_t& rel) {
  const uint32_t r = s->live_note_read.load(std::memory_order_relaxed);
  const uint32_t w = s->live_note_write.load(std::memory_order_acquire);
  if (r == w) return nullptr;
  const LiveNoteEvent& slot = s->live_note_events[r % Shell::kLiveNoteCapacity];
  if (slot.frame >= block_end) return nullptr;
  rel = slot.frame <= block_start ? 0 : slot.frame - block_start;
  return &slot;
}

void pop_live_note(Shell* s) {
  const uint32_t r = s->live_note_read.load(std::memory_order_relaxed);
  s->live_note_read.store(r + 1, std::memory_order_release);
}

void atomic_max_float_bits(std::atomic<uint32_t>& target, float value) {
  uint32_t bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  uint32_t current = target.load(std::memory_order_relaxed);
  while (bits > current && !target.compare_exchange_weak(current, bits, std::memory_order_relaxed)) {
  }
}

void atomic_add_double_bits(std::atomic<uint64_t>& target, double value) {
  uint64_t current = target.load(std::memory_order_relaxed);
  for (;;) {
    double current_value = 0.0;
    std::memcpy(&current_value, &current, sizeof(current));
    const double next_value = current_value + value;
    uint64_t next = 0;
    std::memcpy(&next, &next_value, sizeof(next));
    if (target.compare_exchange_weak(current, next, std::memory_order_relaxed)) return;
  }
}

void update_meters(Shell* s, const float* left, const float* right, int frames, bool live) {
  if (frames <= 0) return;
  const float* channels[2] = {left, right};
  float peaks[2] = {0.0f, 0.0f};
  float rms[2] = {0.0f, 0.0f};
  for (size_t c = 0; c < 2; ++c) {
    float peak = 0.0f;
    double sum = 0.0;
    const float* samples = channels[c];
    for (int i = 0; i < frames; ++i) {
      const float x = samples[i];
      const float magnitude = std::fabs(x);
      if (magnitude > peak) peak = magnitude;
      sum += double(x) * double(x);
    }
    peaks[c] = peak;
    rms[c] = sum > 0.0 ? float(std::sqrt(sum / double(frames))) : 0.0f;
    if (live) {
      atomic_max_float_bits(s->meter_peak_bits[c], peak);
      if (sum > 0.0) atomic_add_double_bits(s->meter_sum_bits[c], sum);
    }
  }
  if (live) s->meter_frames.fetch_add(uint64_t(frames), std::memory_order_relaxed);
  s->meter.publish(peaks[0], peaks[1], rms[0], rms[1]);
}

void mark_host_state_dirty(Shell* s) {
  if (s == nullptr || s->host == nullptr || s->host->get_extension == nullptr) return;
  auto* state = static_cast<const clap_host_state_t*>(s->host->get_extension(s->host, CLAP_EXT_STATE));
  if (state != nullptr && state->mark_dirty != nullptr) state->mark_dirty(s->host);
}

void push_exposed_live(Shell* s, const pmo::Patch& patch) {
  if (!s->engine || !s->active.load(std::memory_order_acquire)) return;
  for (const pmo::ExposedControl& control : patch.exposed) {
    if (control.slot < 0 || control.slot >= int(kNumSlots)) continue;
    const pmo::ModuleInfo* info = s->editor.info_of(control.module);
    const pmo::PatchModule* module = s->editor.find_module(control.module);
    if (info == nullptr || module == nullptr) continue;
    const int p = pmo::index_of(info->params, control.param);
    if (p < 0) continue;
    const auto stored = module->params.find(control.param);
    if (stored == module->params.end()) continue;
    const float value = float(stored->second);
    push_live_param(s, control.module, p, value);
    push_live_slot(s, control.slot);
  }
}

void Shell::apply_editor_edit(const pmo::ui::Edit& edit) {
  mark_host_state_dirty(this);
  const bool restored = edit.restored || edit.kind == pmo::ui::Edit::Loaded;
  const pmo::Patch previous = patch;
  const pmo::SlotCounts counts = slot_counts(this);
  std::vector<CarriedSlot> carried;
  if (!restored) carried = take_dirty_slots(this, patch);
  patch = editor.patch();
  if (!restored) carry_slots(patch, carried, edit);
  if (!restored) editor.replace_patch_silently(patch);
  if (edit.kind == pmo::ui::Edit::Parameter) {
    const pmo::PatchModule* module = editor.find_module(edit.module);
    const pmo::ModuleInfo* info = editor.info_of(edit.module);
    if (module != nullptr && info != nullptr) {
      const int p = pmo::index_of(info->params, edit.param);
      if (p >= 0) {
        if (engine && active.load(std::memory_order_acquire))
          push_live_param(this, edit.module, p, float(edit.value));
        if (edit.restored) update_slots_from_patch(this, patch);
        for (const pmo::ExposedControl& control : patch.exposed) {
          if (control.module != edit.module || control.param != edit.param) continue;
          if (control.slot < 0 || control.slot >= int(kNumSlots)) continue;
          const pmo::ParamInfo& param = info->params[size_t(p)];
          main_set_slot(patch, slots[size_t(control.slot)], control.slot,
                        pmo::slot_from_param(param, float(edit.value)), !edit.restored);
          if (engine && active.load(std::memory_order_acquire)) push_live_slot(this, control.slot);
        }
        editor.replace_patch_silently(patch);
        if (edit.restored) push_exposed_live(this, patch);
      }
    }
    return;
  }
  if (edit.kind == pmo::ui::Edit::PatchOnly) {
    if (edit.restored) {
      update_slots_from_patch(this, patch);
      editor.replace_patch_silently(patch);
      push_exposed_live(this, patch);
    }
    return;
  }
  if (!restored) update_slots_from_patch(this, patch, true);
  if (!restored) editor.replace_patch_silently(patch);
  const bool is_active = active.load(std::memory_order_acquire) && engine != nullptr;
  if (!is_active) {
    if (restored) {
      commit_loaded_slots(this, previous, patch, counts);
      editor.replace_patch_silently(patch);
    }
    return;
  }
  if (have_active_settings &&
      (patch.settings.block_size != active_settings.block_size ||
       patch.settings.rate_class != active_settings.rate_class ||
       patch.settings.polyphony != active_settings.polyphony)) {
    if (patch.settings.polyphony != active_settings.polyphony) announce_voice_info(this);
    if (restored) {
      commit_loaded_slots(this, previous, patch, counts);
      editor.replace_patch_silently(patch);
    }
    pending_restart = true;
    request_restart(this);
    return;
  }
  const PatchSnapshot snapshot = restored ? PatchSnapshot{patch, counts} : patch_with_automation(this);
  pmo::CompileResult compiled =
      pmo::compile(snapshot.patch, pmo::Registry::global(), sample_rate, &node_cache);
  const bool reset = restored || live_reset_pending;
  if (restored) {
    commit_loaded_slots(this, previous, patch, counts);
    editor.replace_patch_silently(patch);
  }
  if (compiled.schedule == nullptr ||
      !post_live_schedule(this, std::move(compiled.schedule), reset, snapshot.counts)) {
    live_dirty = true;
    live_reset_pending = reset;
    if (host != nullptr && host->request_callback != nullptr) host->request_callback(host);
  }
}

const char* wrapper_flavor(const clap_host_t* host) {
  if (host == nullptr || host->get_extension == nullptr) return nullptr;
  auto* info = static_cast<const clap_wrapper_host_information_t*>(
      host->get_extension(host, CLAP_WRAPPER_HOST_INFORMATION));
  if (info == nullptr || info->get_wrapper_flavor == nullptr) return nullptr;
  return info->get_wrapper_flavor(host);
}

bool mpe_active(const Shell* s) {
  const char* flavor = wrapper_flavor(s->host);
  return flavor != nullptr &&
         (std::strcmp(flavor, CLAP_WRAPPER_HOST_FLAVOR_AUV2) == 0 ||
          std::strcmp(flavor, CLAP_WRAPPER_HOST_FLAVOR_AUV3) == 0);
}

uint32_t ap_count(const clap_plugin_t*, bool) { return 1; }
bool ap_get(const clap_plugin_t*, uint32_t index, bool is_input, clap_audio_port_info_t* info) {
  if (index != 0) return false;
  std::memset(info, 0, sizeof(*info));
  info->id = is_input ? 0 : 1;
  std::snprintf(info->name, sizeof(info->name), "%s", is_input ? "Audio In" : "Audio Out");
  info->flags = CLAP_AUDIO_PORT_IS_MAIN;
  info->channel_count = 2;
  info->port_type = CLAP_PORT_STEREO;
  info->in_place_pair = CLAP_INVALID_ID;
  return true;
}
const clap_plugin_audio_ports_t kAudioPorts = {ap_count, ap_get};

uint32_t np_count(const clap_plugin_t*, bool is_input) { return is_input ? 1 : 0; }
bool np_get(const clap_plugin_t* p, uint32_t index, bool is_input, clap_note_port_info_t* info) {
  if (index != 0 || !is_input) return false;
  std::memset(info, 0, sizeof(*info));
  info->id = 0;
  info->supported_dialects =
      CLAP_NOTE_DIALECT_CLAP | CLAP_NOTE_DIALECT_MIDI | CLAP_NOTE_DIALECT_MIDI_MPE;
  const char* flavor = wrapper_flavor(self(p)->host);
  info->preferred_dialect = (flavor != nullptr &&
                             (std::strcmp(flavor, CLAP_WRAPPER_HOST_FLAVOR_AUV2) == 0 ||
                              std::strcmp(flavor, CLAP_WRAPPER_HOST_FLAVOR_AUV3) == 0))
                                ? CLAP_NOTE_DIALECT_MIDI_MPE
                                : CLAP_NOTE_DIALECT_CLAP;
  std::snprintf(info->name, sizeof(info->name), "Notes");
  return true;
}
const clap_plugin_note_ports_t kNotePorts = {np_count, np_get};

uint32_t pr_count(const clap_plugin_t*) { return kNumSlots; }
bool pr_get_info(const clap_plugin_t*, uint32_t i, clap_param_info_t* info) {
  if (i >= kNumSlots) return false;
  std::memset(info, 0, sizeof(*info));
  info->id = kSlotIdBase + i;
  info->flags = CLAP_PARAM_IS_AUTOMATABLE | CLAP_PARAM_IS_MODULATABLE |
                CLAP_PARAM_IS_MODULATABLE_PER_NOTE_ID | CLAP_PARAM_IS_MODULATABLE_PER_KEY |
                CLAP_PARAM_IS_MODULATABLE_PER_CHANNEL;
  info->cookie = nullptr;
  std::snprintf(info->name, sizeof(info->name), "Slot %u", i + 1);
  info->module[0] = '\0';
  info->min_value = 0.0;
  info->max_value = 1.0;
  info->default_value = 0.0;
  return true;
}
bool pr_get_value(const clap_plugin_t* p, clap_id id, double* v) {
  uint32_t i;
  if (!slot_index(id, i)) return false;
  *v = double(pmo::SlotState::value(self(p)->slots[i].load(std::memory_order_relaxed)));
  return true;
}
bool pr_value_to_text(const clap_plugin_t*, clap_id id, double v, char* out, uint32_t n) {
  uint32_t i;
  if (!slot_index(id, i)) return false;
  std::snprintf(out, n, "%.3f", v);
  return true;
}
bool pr_text_to_value(const clap_plugin_t*, clap_id id, const char* text, double* v) {
  uint32_t i;
  if (!slot_index(id, i)) return false;
  double d;
  if (std::sscanf(text, "%lf", &d) != 1 || !std::isfinite(d)) return false;
  *v = std::clamp(d, 0.0, 1.0);
  return true;
}

uint32_t lat_get(const clap_plugin_t* p) {
  Shell* s = self(p);
  if (s->engine && s->active.load(std::memory_order_acquire)) return uint32_t(s->engine->latency());
  return computed_latency(s->patch.settings, s->sample_rate);
}
const clap_plugin_latency_t kLatency = {lat_get};

bool voice_get(const clap_plugin_t* p, clap_voice_info_t* info) {
  if (info == nullptr) return false;
  Shell* s = self(p);
  const uint32_t polyphony = uint32_t(s->patch.settings.polyphony);
  info->voice_count = polyphony;
  info->voice_capacity = polyphony;
  info->flags = CLAP_VOICE_INFO_SUPPORTS_OVERLAPPING_NOTES;
  return true;
}
const clap_plugin_voice_info_t kVoiceInfo = {voice_get};

uint32_t vst3_midi_channels(const clap_plugin_t*, uint32_t) { return 16; }
uint32_t vst3_note_expressions(const clap_plugin_t*) {
  return AS_VST3_NOTE_EXPRESSION_TUNING | AS_VST3_NOTE_EXPRESSION_BRIGHTNESS |
         AS_VST3_NOTE_EXPRESSION_PRESSURE;
}
const clap_plugin_as_vst3_t kVst3Info = {vst3_midi_channels, vst3_note_expressions};

void note_end_callback(void* context, const pmo::NoteEnd& note) {
  Shell* s = static_cast<Shell*>(context);
  if (s->out_events == nullptr || s->out_events->try_push == nullptr) return;
  long time = long(s->callback_offset) + long(note.frame);
  if (s->callback_frames > 0)
    time = std::clamp(time, 0L, long(s->callback_offset + s->callback_frames - 1));
  else
    time = std::max(time, 0L);
  clap_event_note_t event{};
  event.header.size = sizeof(event);
  event.header.time = uint32_t(time);
  event.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
  event.header.type = CLAP_EVENT_NOTE_END;
  event.header.flags = 0;
  event.note_id = note.note_id;
  event.port_index = int16_t(note.port);
  event.channel = int16_t(note.channel);
  event.key = int16_t(note.key);
  event.velocity = 0.0;
  s->out_events->try_push(s->out_events, &event.header);
}

void set_event_address(pmo::Event& e, int port, int channel, int key, int note_id) {
  e.port = port;
  e.channel = channel;
  e.key = key;
  e.note_id = note_id;
}

constexpr uint16_t kAllChannels = 0xFFFFu;
constexpr std::array<pmo::Controller, 3> kControllers = {
    pmo::Controller::PitchBend, pmo::Controller::ModWheel, pmo::Controller::Expression};
constexpr size_t kControllerReserve = kControllers.size() * 16;

void reset_midi_state(Shell* s) {
  s->midi_state.reset(s->mpe_enabled);
  s->midi_pressure.fill(0.0f);
  s->midi_brightness.fill(0.0f);
  s->controllers.reset();
  s->mod_wheel.fill(pmo::controller_rest(pmo::Controller::ModWheel));
  s->expression.fill(pmo::controller_rest(pmo::Controller::Expression));
  for (pmo::Controller c : kControllers)
    s->controller_last[size_t(c)] = pmo::controller_rest(c);
  s->controller_unsent.fill(0);
  s->on_screen_bend = 0;
}

uint16_t controller_targets(const pmo::MidiMpeState& st, uint16_t sources) {
  if (!st.mpe_enabled() || (sources & 1u) == 0) return sources;
  const uint32_t zone = (2u << std::clamp(st.member_channels(), 0, 15)) - 1u;
  return uint16_t(sources | zone);
}

uint16_t zone_members(const pmo::MidiMpeState& st) {
  return st.mpe_enabled() ? uint16_t(controller_targets(st, 1u) & ~1u) : uint16_t(0);
}

template <class Fn>
void for_each_channel(uint16_t channels, Fn&& fn) {
  for (int c = 0; c < 16; ++c)
    if ((channels & (1u << c)) != 0) fn(c);
}

size_t append_controller(pmo::Event* out, size_t count, size_t cap, int frame,
                         pmo::Event::Kind kind, int channel, float value,
                         float bend_semitones = 0.0f) {
  if (count >= cap) return count;
  pmo::Event& e = out[count++];
  e = pmo::Event{};
  e.kind = kind;
  e.frame = frame;
  set_event_address(e, 0, channel, -1, -1);
  e.value = value;
  e.bend_semitones = bend_semitones;
  return count;
}

size_t append_controller_state(const Shell* s, pmo::Controller controller, pmo::Event* out,
                               size_t count, size_t cap, int frame, int channel) {
  const size_t ch = size_t(channel);
  if (controller == pmo::Controller::ModWheel)
    return append_controller(out, count, cap, frame, pmo::Event::ModWheel, channel,
                             s->mod_wheel[ch]);
  if (controller == pmo::Controller::Expression)
    return append_controller(out, count, cap, frame, pmo::Event::Expression, channel,
                             s->expression[ch]);
  return append_controller(out, count, cap, frame, pmo::Event::PitchBend, channel,
                           float(s->midi_state.total_bend_normalized(channel)),
                           float(s->midi_state.tuning(channel)));
}

uint16_t move_controller(Shell* s, pmo::Controller controller, uint16_t sources, float value) {
  const uint16_t targets = controller_targets(s->midi_state, sources);
  if (controller == pmo::Controller::PitchBend) {
    s->on_screen_bend = uint16_t(s->on_screen_bend & ~targets);
    for_each_channel(sources, [&](int c) { s->midi_state.set_bend_normalized(c, double(value)); });
  } else {
    auto& values = controller == pmo::Controller::ModWheel ? s->mod_wheel : s->expression;
    for_each_channel(targets, [&](int c) { values[size_t(c)] = value; });
  }
  s->controller_last[size_t(controller)] = value;
  return targets;
}

void carry_on_screen_bend(Shell* s, uint16_t old_members) {
  const uint16_t members = zone_members(s->midi_state);
  const uint16_t moved = uint16_t((old_members ^ members) & s->on_screen_bend);
  const double manager = s->midi_state.bend_normalized(0);
  for_each_channel(moved, [&](int c) {
    const bool joined = (members & (1u << c)) != 0;
    s->midi_state.set_bend_normalized(c, joined ? 0.0 : manager);
  });
  if ((s->on_screen_bend & 1u) == 0) s->on_screen_bend = uint16_t(s->on_screen_bend & ~moved);
}

size_t send_controller(Shell* s, pmo::Controller controller, uint16_t channels, pmo::Event* out,
                       size_t count, size_t cap, int frame) {
  const size_t i = size_t(controller);
  if (count + size_t(std::popcount(channels)) > cap) {
    s->controller_unsent[i] = uint16_t(s->controller_unsent[i] | channels);
    return count;
  }
  for_each_channel(channels, [&](int c) {
    count = append_controller_state(s, controller, out, count, cap, frame, c);
  });
  s->controller_unsent[i] = uint16_t(s->controller_unsent[i] & ~channels);
  s->controllers.publish(controller, s->controller_last[i]);
  return count;
}

size_t map_midi(Shell* s, const clap_event_midi_t* midi, int frame, pmo::Event* out, size_t cap) {
  const uint8_t status = midi->data[0];
  if (status < 0x80) return 0;
  const uint8_t type = status & 0xF0;
  const int channel = int(status & 0x0F);
  const uint16_t source = uint16_t(1u << channel);
  size_t count = 0;
  auto add = [&](pmo::Event::Kind kind, int ch, int key, int note_id, float value) -> pmo::Event* {
    if (count >= cap) return nullptr;
    pmo::Event& e = out[count++];
    e = pmo::Event{};
    e.kind = kind;
    e.frame = frame;
    set_event_address(e, 0, ch, key, note_id);
    e.value = value;
    return &e;
  };
  if (type == 0x90 || type == 0x80) {
    const int key = midi->data[1] & 0x7F;
    const int raw_vel = midi->data[2] & 0x7F;
    if (type == 0x90 && raw_vel > 0) {
      const float velocity = float(double(raw_vel) / 127.0);
      pmo::Event* on = add(pmo::Event::NoteOn, channel, key, -1, velocity);
      if (on != nullptr) on->velocity = velocity;
      if (s->midi_pressure[size_t(channel)] != 0.0f) {
        pmo::Event* e = add(pmo::Event::NoteExpression, channel, key, -1,
                            s->midi_pressure[size_t(channel)]);
        if (e != nullptr) e->index = 2;
      }
      if (s->midi_brightness[size_t(channel)] != 0.0f) {
        pmo::Event* e = add(pmo::Event::NoteExpression, channel, key, -1,
                            s->midi_brightness[size_t(channel)]);
        if (e != nullptr) e->index = 3;
      }
    } else {
      const float release = float(double(raw_vel) / 127.0);
      pmo::Event* off = add(pmo::Event::NoteOff, channel, key, -1, release);
      if (off != nullptr) off->release_velocity = release;
    }
    return count;
  }
  if (type == 0xB0) {
    const int cc = midi->data[1] & 0x7F;
    const int val = midi->data[2] & 0x7F;
    if (cc == 1 || cc == 11) {
      const pmo::Controller controller =
          cc == 1 ? pmo::Controller::ModWheel : pmo::Controller::Expression;
      const uint16_t targets =
          move_controller(s, controller, source, float(double(val) / 127.0));
      return send_controller(s, controller, targets, out, count, cap, frame);
    }
    if (cc == 121) {
      for_each_channel(controller_targets(s->midi_state, source),
                       [&](int c) { s->midi_state.reset_controllers(c); });
      for (pmo::Controller controller : kControllers) {
        const uint16_t targets =
            move_controller(s, controller, source, pmo::controller_rest(controller));
        count = send_controller(s, controller, targets, out, count, cap, frame);
      }
      return count;
    }
    if (cc == 64) {
      pmo::Event* e = add(pmo::Event::Sustain, channel, -1, -1, val >= 64 ? 1.0f : 0.0f);
      if (e != nullptr) e->channel = channel;
      return count;
    }
    if (cc == 74) {
      s->midi_brightness[size_t(channel)] = float(double(val) / 127.0);
      pmo::Event* e = add(pmo::Event::NoteExpression, channel, -1, -1,
                          s->midi_brightness[size_t(channel)]);
      if (e != nullptr) e->index = 3;
      return count;
    }
    if (cc == 101 || cc == 100 || cc == 99 || cc == 98 || cc == 6 || cc == 38) {
      const uint16_t old_members = zone_members(s->midi_state);
      if (s->midi_state.handle_control_change(channel, cc, val)) {
        carry_on_screen_bend(s, old_members);
        count = send_controller(s, pmo::Controller::PitchBend, kAllChannels, out, count, cap, frame);
      }
      return count;
    }
    if (cc == 123) {
      pmo::Event* e = add(pmo::Event::NoteOff, channel, -1, -1, 0.0f);
      if (e != nullptr) e->release_velocity = 0.0f;
      return count;
    }
    return count;
  }
  if (type == 0xD0) {
    const int val = midi->data[1] & 0x7F;
    s->midi_pressure[size_t(channel)] = float(double(val) / 127.0);
    pmo::Event* e =
        add(pmo::Event::NoteExpression, channel, -1, -1, s->midi_pressure[size_t(channel)]);
    if (e != nullptr) e->index = 2;
    return count;
  }
  if (type == 0xA0) {
    const int key = midi->data[1] & 0x7F;
    const int val = midi->data[2] & 0x7F;
    s->midi_pressure[size_t(channel)] = float(double(val) / 127.0);
    pmo::Event* e = add(pmo::Event::NoteExpression, channel, key, -1,
                        s->midi_pressure[size_t(channel)]);
    if (e != nullptr) e->index = 2;
    return count;
  }
  if (type == 0xE0) {
    const int lsb = midi->data[1] & 0x7F;
    const int msb = midi->data[2] & 0x7F;
    const int raw = lsb | (msb << 7);
    const uint16_t targets = move_controller(s, pmo::Controller::PitchBend, source,
                                             float(double(raw - 8192) / 8192.0));
    return send_controller(s, pmo::Controller::PitchBend, targets, out, count, cap, frame);
  }
  return 0;
}

size_t drain_on_screen_controllers(Shell* s, pmo::Event* out, size_t cap, size_t count) {
  const uint16_t sources = uint16_t(~zone_members(s->midi_state));
  for (pmo::Controller controller : kControllers) {
    uint16_t channels = s->controller_unsent[size_t(controller)];
    float value = 0.0f;
    if (s->controllers.take(controller, value)) {
      channels = uint16_t(channels | move_controller(s, controller, sources, value));
      if (controller == pmo::Controller::PitchBend) s->on_screen_bend = kAllChannels;
    }
    if (channels != 0) count = send_controller(s, controller, channels, out, count, cap, 0);
  }
  return count;
}

size_t map_event(Shell* s, const clap_event_header_t* h, pmo::Event* out, size_t cap) {
  if (h == nullptr || cap == 0 || h->space_id != CLAP_CORE_EVENT_SPACE_ID) return 0;
  const uint32_t type = h->type;
  if (type == CLAP_EVENT_NOTE_ON || type == CLAP_EVENT_NOTE_OFF || type == CLAP_EVENT_NOTE_CHOKE) {
    if (h->size < sizeof(clap_event_note_t)) return 0;
    const auto* e = reinterpret_cast<const clap_event_note_t*>(h);
    if (type == CLAP_EVENT_NOTE_ON) {
      if (e->port_index != 0 || e->channel < 0 || e->channel > 15 || e->key < 0 || e->key > 127 ||
          e->note_id < -1 || !std::isfinite(e->velocity))
        return 0;
    } else {
      if (e->port_index < -1 || e->port_index > 0 || e->channel < -1 || e->channel > 15 ||
          e->key < -1 || e->key > 127 || e->note_id < -1 || !std::isfinite(e->velocity))
        return 0;
    }
    pmo::Event& ev = out[0];
    ev = pmo::Event{};
    ev.frame = 0;
    ev.port = e->port_index;
    ev.channel = e->channel;
    ev.key = e->key;
    ev.note_id = e->note_id;
    const double velocity = std::clamp(e->velocity, 0.0, 1.0);
    if (type == CLAP_EVENT_NOTE_ON) {
      ev.kind = pmo::Event::NoteOn;
      ev.velocity = float(velocity);
      ev.retune = 0.0f;
    } else if (type == CLAP_EVENT_NOTE_OFF) {
      ev.kind = pmo::Event::NoteOff;
      ev.release_velocity = float(velocity);
    } else {
      ev.kind = pmo::Event::NoteChoke;
    }
    return 1;
  }
  if (type == CLAP_EVENT_NOTE_EXPRESSION) {
    if (h->size < sizeof(clap_event_note_expression_t)) return 0;
    const auto* e = reinterpret_cast<const clap_event_note_expression_t*>(h);
    int index = 0;
    if (e->expression_id == CLAP_NOTE_EXPRESSION_TUNING) index = 1;
    else if (e->expression_id == CLAP_NOTE_EXPRESSION_PRESSURE) index = 2;
    else if (e->expression_id == CLAP_NOTE_EXPRESSION_BRIGHTNESS) index = 3;
    else return 0;
    if (e->port_index < -1 || e->port_index > 0 || e->channel < -1 || e->channel > 15 ||
        e->key < -1 || e->key > 127 || e->note_id < -1 || !std::isfinite(e->value))
      return 0;
    double value = e->value;
    if (index == 1) value = std::clamp(value, -120.0, 120.0);
    else value = std::clamp(value, 0.0, 1.0);
    pmo::Event& ev = out[0];
    ev = pmo::Event{};
    ev.kind = pmo::Event::NoteExpression;
    ev.index = index;
    ev.value = float(value);
    set_event_address(ev, e->port_index, e->channel, e->key, e->note_id);
    return 1;
  }
  if (type == CLAP_EVENT_PARAM_VALUE) {
    if (h->size < sizeof(clap_event_param_value_t)) return 0;
    const auto* e = reinterpret_cast<const clap_event_param_value_t*>(h);
    uint32_t slot = 0;
    if (!slot_index(e->param_id, slot) || !std::isfinite(e->value)) return 0;
    const double value = std::clamp(e->value, 0.0, 1.0);
    pmo::SlotState::write_host(s->slots[slot], float(value));
    pmo::Event& ev = out[0];
    ev = pmo::Event{};
    ev.kind = pmo::Event::Slot;
    ev.index = int(slot);
    ev.value = float(value);
    return 1;
  }
  if (type == CLAP_EVENT_PARAM_MOD) {
    if (h->size < sizeof(clap_event_param_mod_t)) return 0;
    const auto* e = reinterpret_cast<const clap_event_param_mod_t*>(h);
    uint32_t slot = 0;
    if (!slot_index(e->param_id, slot) || !std::isfinite(e->amount)) return 0;
    if (e->port_index < -1 || e->port_index > 0 || e->channel < -1 || e->channel > 15 ||
        e->key < -1 || e->key > 127 || e->note_id < -1)
      return 0;
    pmo::Event& ev = out[0];
    ev = pmo::Event{};
    ev.kind = pmo::Event::ParamMod;
    ev.index = int(slot);
    ev.value = float(std::clamp(e->amount, -1000.0, 1000.0));
    set_event_address(ev, e->port_index, e->channel, e->key, e->note_id);
    return 1;
  }
  if (type == CLAP_EVENT_MIDI) {
    if (h->size < sizeof(clap_event_midi_t)) return 0;
    const auto* e = reinterpret_cast<const clap_event_midi_t*>(h);
    if (e->port_index != 0) return 0;
    return map_midi(s, e, 0, out, cap);
  }
  return 0;
}

void flush_engine(Shell* s, pmo::Event* events, size_t count) {
  if (!s->engine) return;
  const float* in[2] = {nullptr, nullptr};
  float* out[2] = {nullptr, nullptr};
  pmo::Transport transport{};
  s->callback_offset = 0;
  s->callback_frames = 0;
  s->engine->process(in, out, 0, transport, std::span<const pmo::Event>(events, count));
  request_main_if_pending(s);
}

void pr_flush(const clap_plugin_t* p, const clap_input_events_t* in, const clap_output_events_t* out) {
  Shell* s = self(p);
  if (in == nullptr) return;
  const uint32_t n = in->size(in);
  s->out_events = out;
  for (uint32_t i = 0; i < n; ++i) {
    const clap_event_header_t* h = in->get(in, i);
    pmo::Event mapped[128];
    const size_t count = map_event(s, h, mapped, 128);
    if (count > 0) flush_engine(s, mapped, count);
  }
  s->out_events = nullptr;
}
const clap_plugin_params_t kParams = {pr_count,         pr_get_info,     pr_get_value,
                                      pr_value_to_text, pr_text_to_value, pr_flush};

bool load_patch_state(Shell* s, const std::string& text, std::string* error = nullptr) {
  pmo::Patch next;
  const pmo::LoadResult loaded =
      pmo::load_patch(text, pmo::Registry::global(), next, float(s->sample_rate));
  if (!loaded.ok) {
    if (error != nullptr) *error = loaded.error;
    return false;
  }
  const bool active = s->active.load(std::memory_order_acquire) && s->engine != nullptr;
  const bool same_shape = next.settings.block_size == s->patch.settings.block_size &&
                          next.settings.rate_class == s->patch.settings.rate_class &&
                          next.settings.polyphony == s->patch.settings.polyphony;
  const bool polyphony_changed = next.settings.polyphony != s->patch.settings.polyphony;
  const pmo::Patch previous = s->patch;
  const pmo::SlotCounts counts = slot_counts(s);
  std::unique_ptr<pmo::CompiledSchedule> schedule;
  if (active && same_shape) {
    pmo::CompileResult compiled =
        pmo::compile(next, pmo::Registry::global(), s->sample_rate, &s->node_cache);
    if (compiled.schedule == nullptr) {
      if (error != nullptr) *error = compiled.error;
      return false;
    }
    schedule = std::move(compiled.schedule);
  }
  commit_loaded_slots(s, previous, next, counts);
  s->patch = next;
  s->editor.replace_patch_silently(s->patch);
  if (!active) {
    s->live_dirty = false;
    s->pending_restart = false;
  } else if (same_shape) {
    s->pending_restart = false;
    if (!post_live_schedule(s, std::move(schedule), true, counts) && s->host != nullptr &&
        s->host->request_callback != nullptr)
      s->host->request_callback(s->host);
  } else {
    s->live_dirty = false;
    s->pending_restart = true;
    request_restart(s);
  }
  if (polyphony_changed) announce_voice_info(s);
  announce_params_rescan(s);
  return true;
}

bool process_has_mcp_flag() {
#if defined(__APPLE__)
  int argc = *_NSGetArgc();
  char** argv = *_NSGetArgv();
  for (int i = 1; i < argc && argv != nullptr; ++i)
    if (argv[i] != nullptr && std::strcmp(argv[i], "--mcp") == 0) return true;
  return false;
#elif defined(_WIN32)
  for (int i = 1; i < __argc; ++i)
    if (__argv != nullptr && __argv[i] != nullptr && std::strcmp(__argv[i], "--mcp") == 0) return true;
  return false;
#else
  std::ifstream file("/proc/self/cmdline", std::ios::binary);
  if (!file.is_open()) return false;
  std::string data{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  size_t start = 0;
  while (start < data.size()) {
    size_t end = data.find('\0', start);
    if (end == std::string::npos) end = data.size();
    if (end - start == 5 && data.compare(start, 5, "--mcp") == 0) return true;
    start = end + 1;
  }
  return false;
#endif
}

class LiveInputBuffer : public std::streambuf {
 public:
  explicit LiveInputBuffer(std::atomic<bool>& stop) : stop_(stop) {}

 protected:
  int_type underflow() override {
    if (gptr() < egptr()) return traits_type::to_int_type(*gptr());
    while (!stop_.load(std::memory_order_relaxed)) {
#if defined(_WIN32)
      HANDLE handle = GetStdHandle(STD_INPUT_HANDLE);
      const DWORD wait = WaitForSingleObject(handle, 10);
      if (wait == WAIT_TIMEOUT) continue;
      if (wait != WAIT_OBJECT_0) return traits_type::eof();
      DWORD count = 0;
      if (!ReadFile(handle, buffer_, sizeof(buffer_), &count, nullptr) || count == 0)
        return traits_type::eof();
      setg(buffer_, buffer_, buffer_ + count);
      return traits_type::to_int_type(*gptr());
#else
      pollfd pfd{STDIN_FILENO, POLLIN, 0};
      const int ready = ::poll(&pfd, 1, 10);
      if (ready < 0) {
        if (errno == EINTR) continue;
        return traits_type::eof();
      }
      if (ready == 0) continue;
      if ((pfd.revents & POLLNVAL) != 0) return traits_type::eof();
      const ssize_t got = ::read(STDIN_FILENO, buffer_, sizeof(buffer_));
      if (got > 0) {
        setg(buffer_, buffer_, buffer_ + got);
        return traits_type::to_int_type(*gptr());
      }
      if (got < 0 && (errno == EINTR || errno == EAGAIN)) continue;
      return traits_type::eof();
#endif
    }
    return traits_type::eof();
  }

 private:
  std::atomic<bool>& stop_;
  char buffer_[4096];
};

std::string live_get_patch(Shell* s) {
  if (sync_patch_from_slots(s)) s->editor.replace_patch_silently(s->patch);
  const nlohmann::json patch = nlohmann::json::parse(pmo::save_patch(s->patch));
  return nlohmann::json{{"ok", true}, {"patch", patch}}.dump();
}

std::string live_load_patch_live(Shell* s, const std::string& text) {
  std::string error;
  if (load_patch_state(s, text, &error))
    return nlohmann::json{{"ok", true}}.dump();
  return nlohmann::json{{"ok", false}, {"error", error}}.dump();
}

std::string live_set_parameter(Shell* s, uint32_t module, const std::string& param, double value) {
  if (sync_patch_from_slots(s)) s->editor.replace_patch_silently(s->patch);
  const pmo::ModuleInfo* info = s->editor.info_of(module);
  const pmo::PatchModule* existing = s->editor.find_module(module);
  if (info == nullptr || existing == nullptr)
    throw pmo::mcp::InvalidParamsError("unknown Module: " + std::to_string(module));
  const int index = pmo::index_of(info->params, param);
  if (index < 0) throw pmo::mcp::InvalidParamsError("unknown Parameter: " + param);
  const pmo::ParamInfo& parameter = info->params[size_t(index)];
  if (!std::isfinite(value) || value < double(parameter.min) || value > double(parameter.max))
    throw pmo::mcp::InvalidParamsError("value for " + param + " must be from " +
                                       std::to_string(double(parameter.min)) + " to " +
                                       std::to_string(double(parameter.max)));
  if (!s->editor.set_param(module, param, value))
    throw pmo::mcp::InvalidParamsError("cannot set Parameter: " + param);
  double effective = value;
  if (const pmo::PatchModule* updated = s->editor.find_module(module)) {
    const auto at = updated->params.find(param);
    if (at != updated->params.end()) effective = at->second;
  }
  return nlohmann::json{{"ok", true}, {"value", effective}}.dump();
}

std::string live_play_notes(Shell* s, const std::string& text) {
  std::vector<pmo::Event> events;
  try {
    events = pmo::render::parse_notes(text);
  } catch (const std::exception& error) {
    throw pmo::mcp::InvalidParamsError(error.what());
  }
  std::string error;
  const std::optional<uint64_t> start = schedule_live_notes(s, events, error);
  if (!start) throw std::runtime_error(error);
  return nlohmann::json{{"ok", true}, {"start_frame", *start}}.dump();
}

std::string live_read_meters(Shell* s) {
  double peak[2] = {0.0, 0.0};
  double rms[2] = {0.0, 0.0};
  for (size_t c = 0; c < 2; ++c) {
    const uint32_t peak_bits = s->meter_peak_bits[c].exchange(0, std::memory_order_acq_rel);
    float peak_value = 0.0f;
    std::memcpy(&peak_value, &peak_bits, sizeof(peak_value));
    peak[c] = double(peak_value);
    const uint64_t sum_bits = s->meter_sum_bits[c].exchange(0, std::memory_order_acq_rel);
    double sum = 0.0;
    std::memcpy(&sum, &sum_bits, sizeof(sum));
    rms[c] = sum > 0.0 ? std::sqrt(sum) : 0.0;
  }
  const uint64_t frames = s->meter_frames.exchange(0, std::memory_order_acq_rel);
  if (frames > 0) {
    for (size_t c = 0; c < 2; ++c) rms[c] /= std::sqrt(double(frames));
  } else {
    rms[0] = 0.0;
    rms[1] = 0.0;
  }
  const uint64_t guard = s->guard_total.exchange(0, std::memory_order_acq_rel);
  return nlohmann::json{{"ok", true},
                        {"peak", nlohmann::json::array({peak[0], peak[1]})},
                        {"rms", nlohmann::json::array({rms[0], rms[1]})},
                        {"voice_guard_events", guard}}
      .dump();
}

struct LiveController final : pmo::mcp::LiveBackend {
  struct Job {
    enum Kind { GetPatch, LoadPatch, SetParameter, PlayNotes, ReadMeters } kind = GetPatch;
    std::string text;
    uint32_t module = 0;
    std::string param;
    double value = 0.0;
    std::string result;
    std::string error;
    bool invalid = false;
    bool failed = false;
    bool done = false;
  };

  explicit LiveController(Shell* owner) : shell(owner) {}

  std::string get_patch() override {
    Job job;
    job.kind = Job::GetPatch;
    return dispatch(job);
  }
  std::string load_patch_live(const std::string& text) override {
    Job job;
    job.kind = Job::LoadPatch;
    job.text = text;
    return dispatch(job);
  }
  std::string set_parameter(uint32_t module, const std::string& param, double value) override {
    Job job;
    job.kind = Job::SetParameter;
    job.module = module;
    job.param = param;
    job.value = value;
    return dispatch(job);
  }
  std::string play_notes(const std::string& text) override {
    Job job;
    job.kind = Job::PlayNotes;
    job.text = text;
    return dispatch(job);
  }
  std::string read_meters() override {
    Job job;
    job.kind = Job::ReadMeters;
    return dispatch(job);
  }

  std::string dispatch(Job& job) {
    {
      std::lock_guard lock(mutex);
      if (stopping) throw std::runtime_error("live MCP is stopping");
      queue.push_back(&job);
    }
    if (shell != nullptr && shell->host != nullptr && shell->host->request_callback != nullptr)
      shell->host->request_callback(shell->host);
    std::unique_lock lock(mutex);
    cv.wait(lock, [&]() { return job.done || stopping; });
    if (!job.done) throw std::runtime_error("live MCP is stopping");
    if (job.invalid) throw pmo::mcp::InvalidParamsError(job.error);
    if (job.failed) throw std::runtime_error(job.error);
    return job.result;
  }

  void execute(Job& job) {
    try {
      if (job.kind == Job::GetPatch) job.result = live_get_patch(shell);
      else if (job.kind == Job::LoadPatch) job.result = live_load_patch_live(shell, job.text);
      else if (job.kind == Job::SetParameter)
        job.result = live_set_parameter(shell, job.module, job.param, job.value);
      else if (job.kind == Job::PlayNotes) job.result = live_play_notes(shell, job.text);
      else job.result = live_read_meters(shell);
    } catch (const pmo::mcp::InvalidParamsError& error) {
      job.invalid = true;
      job.error = error.what();
    } catch (const std::exception& error) {
      job.failed = true;
      job.error = error.what();
    }
  }

  void run_thread() {
    LiveInputBuffer buffer(stop_input);
    std::istream in(&buffer);
    std::ostream out(std::cout.rdbuf());
    std::string root;
    if (const char* env = std::getenv("PMO_MCP_ROOT"); env != nullptr && *env != '\0') root = env;
    try {
      pmo::mcp::run(in, out, root, this);
    } catch (...) {
    }
  }

  Shell* shell = nullptr;
  std::mutex mutex;
  std::condition_variable cv;
  std::vector<Job*> queue;
  bool stopping = false;
  std::atomic<bool> stop_input{false};
  std::thread thread;
};

void pump_live_jobs(Shell* s) {
  LiveController* controller = s->live;
  if (controller == nullptr) return;
  std::vector<LiveController::Job*> jobs;
  {
    std::lock_guard lock(controller->mutex);
    jobs.swap(controller->queue);
  }
  if (jobs.empty()) return;
  for (LiveController::Job* job : jobs) controller->execute(*job);
  {
    std::lock_guard lock(controller->mutex);
    for (LiveController::Job* job : jobs) job->done = true;
  }
  controller->cv.notify_all();
}

void start_live_mcp(Shell* s) {
  if (s == nullptr || !process_has_mcp_flag()) return;
  const char* flavor = wrapper_flavor(s->host);
  if (flavor == nullptr || std::strcmp(flavor, CLAP_WRAPPER_HOST_FLAVOR_STANDALONE) != 0) return;
  auto* controller = new (std::nothrow) LiveController(s);
  if (controller == nullptr) return;
  s->live = controller;
  s->live_enabled.store(true, std::memory_order_release);
  try {
    controller->thread = std::thread([controller]() { controller->run_thread(); });
  } catch (...) {
    s->live = nullptr;
    s->live_enabled.store(false, std::memory_order_release);
    delete controller;
  }
}

void stop_live_mcp(Shell* s) {
  LiveController* controller = s->live;
  if (controller == nullptr) return;
  {
    std::lock_guard lock(controller->mutex);
    controller->stopping = true;
    controller->queue.clear();
  }
  controller->stop_input.store(true, std::memory_order_release);
  controller->cv.notify_all();
  if (controller->thread.joinable()) controller->thread.join();
  delete controller;
  s->live = nullptr;
  s->live_enabled.store(false, std::memory_order_release);
}

bool st_save(const clap_plugin_t* p, const clap_ostream_t* os) {
  Shell* s = self(p);
  if (sync_patch_from_slots(s)) s->editor.replace_patch_silently(s->patch);
  const std::string text = pmo::save_patch(s->patch);
  size_t done = 0;
  while (done < text.size()) {
    const int64_t w = os->write(os, text.data() + done, text.size() - done);
    if (w <= 0) return false;
    done += size_t(w);
  }
  return true;
}

bool st_load(const clap_plugin_t* p, const clap_istream_t* is) {
  Shell* s = self(p);
  std::string text;
  char buffer[4096];
  for (;;) {
    const int64_t r = is->read(is, buffer, sizeof(buffer));
    if (r < 0) return false;
    if (r == 0) break;
    text.append(buffer, size_t(r));
  }
  try {
    return load_patch_state(s, text);
  } catch (...) {
    return false;
  }
}
const clap_plugin_state_t kState = {st_save, st_load};

bool pl_init(const clap_plugin_t*) { return true; }
void pl_destroy(const clap_plugin_t* p) {
  Shell* s = self(p);
  stop_live_mcp(s);
  destroy_gui(s);
  delete s;
}
bool pl_activate(const clap_plugin_t* p, double sample_rate, uint32_t, uint32_t max_frames_count) {
  Shell* s = self(p);
  s->sample_rate = sample_rate;
  s->max_frames = std::max<uint32_t>(max_frames_count, 1);
  if (sync_patch_from_slots(s)) s->editor.replace_patch_silently(s->patch);
  s->waiting_params.clear();
  s->main_wanted.store(false, std::memory_order_relaxed);
  s->node_cache.clear();
  s->live_dirty = false;
  s->pending_restart = false;
  drain_returned(s);
  s->engine.reset();
  pmo::CompileResult compiled =
      pmo::compile(s->patch, pmo::Registry::global(), sample_rate, &s->node_cache);
  if (compiled.schedule == nullptr) return false;
  s->engine = std::make_unique<pmo::Engine>(std::move(compiled.schedule), kEditQueueCapacity, s->slots);
  s->engine->set_note_end_callback(s, note_end_callback);
  s->silence_l.assign(s->max_frames, 0.0f);
  s->silence_r.assign(s->max_frames, 0.0f);
  s->scratch_l.assign(s->max_frames, 0.0f);
  s->scratch_r.assign(s->max_frames, 0.0f);
  reset_midi_state(s);
  const uint32_t latency = uint32_t(s->engine->latency());
  if (latency != s->reported_latency) {
    s->reported_latency = latency;
    announce_latency_changed(s);
  }
  s->active_settings = s->patch.settings;
  s->have_active_settings = true;
  reset_live_audio_state(s);
  s->active.store(true, std::memory_order_release);
  return true;
}
void pl_deactivate(const clap_plugin_t* p) {
  Shell* s = self(p);
  s->active.store(false, std::memory_order_release);
  drain_returned(s);
  s->engine.reset();
  s->node_cache.clear();
  s->live_dirty = false;
  s->live_reset_pending = false;
  s->have_active_settings = false;
  s->waiting_params.clear();
  s->main_wanted.store(false, std::memory_order_relaxed);
  reset_live_audio_state(s);
}
bool pl_start(const clap_plugin_t*) { return true; }
void pl_stop(const clap_plugin_t*) {}
void pl_reset(const clap_plugin_t* p) {
  Shell* s = self(p);
  if (s->engine) s->engine->reset();
  reset_midi_state(s);
}

void on_main_thread(const clap_plugin_t* p) {
  Shell* s = self(p);
  s->main_requested.store(false, std::memory_order_release);
  s->main_wanted.store(false, std::memory_order_release);
  drain_returned(s);
  if (s->engine && s->engine->has_structural_request()) {
    const std::vector<pmo::StructuralRequest> requests = s->engine->take_structural_requests();
    bool changed = false;
    for (const pmo::StructuralRequest& request : requests) {
      pmo::PatchModule* module = nullptr;
      if (!find_patch_module(s->patch, request.module, module)) continue;
      const pmo::RegistryEntry* entry = entry_for(*module);
      if (entry == nullptr || request.param < 0 || size_t(request.param) >= entry->info->params.size())
        continue;
      const pmo::ParamInfo& info = entry->info->params[size_t(request.param)];
      const auto stored = module->params.find(info.id);
      const double current = stored != module->params.end() ? stored->second : double(info.def);
      if (int(std::floor(current + 0.5)) == request.value) continue;
      module->params[info.id] = double(request.value);
      changed = true;
    }
    if (changed) s->live_dirty = true;
  }
  const bool running = s->engine && s->active.load(std::memory_order_acquire);
  if (running && flush_waiting_params(s) && s->live_dirty) {
    const PatchSnapshot snapshot = patch_with_automation(s);
    pmo::CompileResult compiled =
        pmo::compile(snapshot.patch, pmo::Registry::global(), s->sample_rate, &s->node_cache);
    if (compiled.schedule != nullptr)
      post_live_schedule(s, std::move(compiled.schedule), s->live_reset_pending, snapshot.counts);
  }
  pump_live_jobs(s);
}

pmo::Transport clap_transport(const clap_event_transport_t* transport) {
  pmo::Transport out{};
  if (transport == nullptr) return out;
  out.playing = (transport->flags & CLAP_TRANSPORT_IS_PLAYING) != 0;
  out.tempo = (transport->flags & CLAP_TRANSPORT_HAS_TEMPO) != 0 && std::isfinite(transport->tempo) &&
                      transport->tempo > 0.0
                  ? transport->tempo
                  : 120.0;
  out.beat = (transport->flags & CLAP_TRANSPORT_HAS_BEATS_TIMELINE) != 0
                 ? double(transport->song_pos_beats) / double(CLAP_BEATTIME_FACTOR)
                 : 0.0;
  return out;
}

clap_process_status pl_process(const clap_plugin_t* p, const clap_process_t* pr) {
  Shell* s = self(p);
  if (s == nullptr || pr == nullptr || s->engine == nullptr) return CLAP_PROCESS_ERROR;
  const int frames = int(pr->frames_count);
  const float* in_l = s->silence_l.data();
  const float* in_r = s->silence_r.data();
  if (pr->audio_inputs_count > 0 && pr->audio_inputs != nullptr) {
    const clap_audio_buffer_t& ib = pr->audio_inputs[0];
    if (ib.data32 != nullptr && ib.channel_count > 0 && ib.data32[0] != nullptr) {
      in_l = ib.data32[0];
      in_r = ib.channel_count > 1 && ib.data32[1] != nullptr ? ib.data32[1] : ib.data32[0];
    }
  }
  float* out_l = s->scratch_l.data();
  float* out_r = s->scratch_r.data();
  if (pr->audio_outputs_count > 0 && pr->audio_outputs != nullptr) {
    clap_audio_buffer_t& ob = pr->audio_outputs[0];
    if (ob.data32 != nullptr && ob.channel_count > 0 && ob.data32[0] != nullptr) {
      out_l = ob.data32[0];
      out_r = ob.channel_count > 1 && ob.data32[1] != nullptr ? ob.data32[1] : s->scratch_r.data();
    }
  }
  const pmo::Transport base = clap_transport(pr->transport);
  s->out_events = pr->out_events;
  auto process_range = [&](int offset, int count, pmo::Event* events, size_t n_events) {
    if (count <= 0 && n_events == 0) return;
    const float* in[2] = {in_l + offset, in_r + offset};
    float* out[2] = {out_l + offset, out_r + offset};
    pmo::Transport t = base;
    if (t.playing) t.beat += double(offset) * t.tempo / (60.0 * s->sample_rate);
    s->callback_offset = offset;
    s->callback_frames = count;
    s->engine->process(in, out, count, t,
                       std::span<const pmo::Event>(events, n_events));
    request_main_if_pending(s);
  };
  const uint32_t n_events =
      pr->in_events != nullptr && pr->in_events->size != nullptr ? pr->in_events->size(pr->in_events)
                                                                : 0;
  const bool live = s->live_enabled.load(std::memory_order_relaxed);
  const uint64_t block_start = live ? s->live_clock.load(std::memory_order_relaxed) : 0;
  const uint64_t block_end = block_start + uint64_t(std::max(frames, 0));
  int at = 0;
  constexpr size_t kLiveEventCapacity = 128;
  pmo::Event live_events[kLiveEventCapacity];
  const bool controllers_unsent =
      std::ranges::any_of(s->controller_unsent, [](uint16_t channels) { return channels != 0; });
  const size_t edit_share =
      controllers_unsent ? kLiveEventCapacity - kControllerReserve : kLiveEventCapacity;
  const size_t edits = std::min(s->engine->queued_edits(), edit_share);
  const size_t live_count = drain_on_screen_controllers(s, live_events, kLiveEventCapacity, edits);
  if (live_count > edits) process_range(0, 0, live_events + edits, live_count - edits);
  uint32_t event_index = 0;
  for (;;) {
    const clap_event_header_t* host_event = nullptr;
    int host_time = frames;
    while (event_index < n_events && host_event == nullptr) {
      host_event = pr->in_events->get(pr->in_events, event_index);
      if (host_event == nullptr) {
        ++event_index;
        continue;
      }
      const int time = int(host_event->time);
      host_time = frames > 0 ? std::clamp(time, 0, frames - 1) : 0;
    }
    uint64_t live_rel = 0;
    const LiveNoteEvent* live_event =
        live && frames > 0 ? peek_live_note(s, block_start, block_end, live_rel) : nullptr;
    if (host_event == nullptr && live_event == nullptr) break;
    const bool choose_live =
        live_event != nullptr && (host_event == nullptr || int64_t(live_rel) <= int64_t(host_time));
    const int next_time = choose_live ? int(live_rel) : host_time;
    if (next_time > at) {
      process_range(at, next_time - at, nullptr, 0);
      at = next_time;
    }
    if (choose_live) {
      pmo::Event event = live_event->event;
      event.frame = 0;
      pop_live_note(s);
      process_range(at, 0, &event, 1);
    } else {
      pmo::Event mapped[128];
      const size_t count = map_event(s, host_event, mapped, 128);
      if (count > 0) process_range(at, 0, mapped, count);
      ++event_index;
    }
  }
  if (at < frames) process_range(at, frames - at, nullptr, 0);
  update_meters(s, out_l, out_r, frames, live);
  if (live) {
    s->live_clock.store(block_end, std::memory_order_release);
    const uint64_t current_guard = s->engine->voice_guard_events();
    const uint64_t delta =
        current_guard >= s->guard_seen ? current_guard - s->guard_seen : current_guard;
    s->guard_seen = current_guard;
    if (delta > 0) s->guard_total.fetch_add(delta, std::memory_order_relaxed);
  }
  s->out_events = nullptr;
  return CLAP_PROCESS_CONTINUE;
}

const char* platform_gui_api() {
#if defined(__APPLE__)
  return CLAP_WINDOW_API_COCOA;
#elif defined(_WIN32)
  return CLAP_WINDOW_API_WIN32;
#else
  return CLAP_WINDOW_API_X11;
#endif
}

bool gui_is_api_supported(const clap_plugin_t*, const char* api, bool is_floating) {
  if (api == nullptr || is_floating) return false;
  return std::strcmp(api, platform_gui_api()) == 0;
}

bool gui_get_preferred_api(const clap_plugin_t*, const char** api, bool* is_floating) {
  if (api == nullptr || is_floating == nullptr) return false;
  *api = platform_gui_api();
  *is_floating = false;
  return true;
}

bool gui_create(const clap_plugin_t* p, const char* api, bool is_floating) {
  Shell* s = self(p);
  if (s->gui || !gui_is_api_supported(p, api, is_floating)) return false;
  const char* flavor = wrapper_flavor(s->host);
  const bool standalone = flavor != nullptr && std::strcmp(flavor, CLAP_WRAPPER_HOST_FLAVOR_STANDALONE) == 0;
  s->gui = std::make_unique<pmo::gui::PluginGui>(s->editor, &s->meter, &s->controllers, standalone,
                                                 s->audio_midi_host.get());
  if (!s->gui->ok()) {
    s->gui.reset();
    return false;
  }
  if (s->host != nullptr && s->host->get_extension != nullptr) {
    auto* ht = static_cast<const clap_host_timer_support_t*>(
        s->host->get_extension(s->host, CLAP_EXT_TIMER_SUPPORT));
    if (ht != nullptr && ht->register_timer != nullptr) {
      if (ht->register_timer(s->host, 16, &s->timer_id)) s->timer_registered = true;
    }
  }
  return true;
}

void gui_destroy(const clap_plugin_t* p) { destroy_gui(self(p)); }

bool gui_set_scale(const clap_plugin_t* p, double scale) {
  Shell* s = self(p);
  return s->gui && s->gui->set_scale(scale);
}

bool gui_get_size(const clap_plugin_t* p, uint32_t* width, uint32_t* height) {
  Shell* s = self(p);
  return s->gui && s->gui->get_size(width, height);
}

bool gui_can_resize(const clap_plugin_t*) { return true; }

bool gui_get_resize_hints(const clap_plugin_t*, clap_gui_resize_hints_t* hints) {
  if (hints == nullptr) return false;
  std::memset(hints, 0, sizeof(*hints));
  hints->can_resize_horizontally = true;
  hints->can_resize_vertically = true;
  return true;
}

bool gui_adjust_size(const clap_plugin_t* p, uint32_t* width, uint32_t* height) {
  Shell* s = self(p);
  return s->gui && s->gui->adjust_size(width, height);
}

bool gui_set_size(const clap_plugin_t* p, uint32_t width, uint32_t height) {
  Shell* s = self(p);
  return s->gui && s->gui->set_size(width, height);
}

bool gui_set_parent(const clap_plugin_t* p, const clap_window_t* window) {
  Shell* s = self(p);
  return s->gui && s->gui->set_parent(window);
}

bool gui_show(const clap_plugin_t* p) {
  Shell* s = self(p);
  return s->gui && s->gui->show();
}

bool gui_hide(const clap_plugin_t* p) {
  Shell* s = self(p);
  return s->gui && s->gui->hide();
}

const clap_plugin_gui_t kGui = {gui_is_api_supported, gui_get_preferred_api, gui_create,
                                gui_destroy,         gui_set_scale,         gui_get_size,
                                gui_can_resize,      gui_get_resize_hints,  gui_adjust_size,
                                gui_set_size,        gui_set_parent,        nullptr,
                                nullptr,             gui_show,              gui_hide};

void on_plugin_timer(const clap_plugin_t* p, clap_id timer_id) {
  Shell* s = self(p);
  if (s == nullptr || timer_id != s->timer_id) return;
  if (s->engine && s->active.load(std::memory_order_acquire)) drain_returned(s);
  if (sync_patch_from_slots(s)) s->editor.replace_patch_silently(s->patch);
  if (s->gui) s->gui->tick();
  on_main_thread(p);
}

const clap_plugin_timer_support_t kTimer = {on_plugin_timer};

uint32_t probe_widget_count(const clap_plugin_t* p) {
  Shell* s = self(p);
  return s->gui ? s->gui->widget_count() : 0u;
}

const char* probe_widget_name(const clap_plugin_t* p, uint32_t index) {
  Shell* s = self(p);
  return s->gui ? s->gui->widget_name(index) : nullptr;
}

bool probe_widget_rect(const clap_plugin_t* p, const char* name, float* x0, float* y0, float* x1,
                       float* y1) {
  Shell* s = self(p);
  return s->gui && s->gui->widget_rect(name, x0, y0, x1, y1);
}

void probe_inject_mouse_pos(const clap_plugin_t* p, float x, float y) {
  Shell* s = self(p);
  if (s->gui) s->gui->inject_mouse_pos(x, y);
}

void probe_inject_mouse_button(const clap_plugin_t* p, int button, bool down) {
  Shell* s = self(p);
  if (s->gui) s->gui->inject_mouse_button(button, down);
}

void probe_inject_mouse_wheel(const clap_plugin_t* p, float dx, float dy) {
  Shell* s = self(p);
  if (s->gui) s->gui->inject_mouse_wheel(dx, dy);
}

void probe_inject_key(const clap_plugin_t* p, int key, bool down) {
  Shell* s = self(p);
  if (s->gui) s->gui->inject_key(key, down);
}

void probe_inject_text(const clap_plugin_t* p, const char* utf8) {
  Shell* s = self(p);
  if (s->gui) s->gui->inject_text(utf8);
}

uint32_t probe_live_imgui_contexts(const clap_plugin_t*) { return pmo::gui::live_imgui_contexts(); }
uint32_t probe_live_gl_objects(const clap_plugin_t*) { return pmo::gui::live_gl_objects(); }

uint64_t probe_rendered_frames(const clap_plugin_t* p) {
  Shell* s = self(p);
  return s->gui ? s->gui->rendered_frames() : 0u;
}

bool probe_read_framebuffer(const clap_plugin_t* p, uint8_t* rgba, uint32_t capacity, uint32_t* width,
                            uint32_t* height) {
  Shell* s = self(p);
  return s->gui && s->gui->read_framebuffer(rgba, capacity, width, height);
}

void probe_display_size(const clap_plugin_t* p, float* width, float* height) {
  Shell* s = self(p);
  if (s->gui) {
    s->gui->display_size(width, height);
  } else {
    if (width) *width = 0.0f;
    if (height) *height = 0.0f;
  }
}

float probe_display_scale(const clap_plugin_t* p) {
  Shell* s = self(p);
  return s->gui ? s->gui->display_scale() : 1.0f;
}

float probe_framebuffer_scale(const clap_plugin_t* p) {
  Shell* s = self(p);
  return s->gui ? s->gui->framebuffer_scale() : 1.0f;
}

int probe_swap_interval(const clap_plugin_t* p) {
  Shell* s = self(p);
  return s->gui ? s->gui->swap_interval() : -1;
}

const char* probe_class_name(const clap_plugin_t* p) {
  Shell* s = self(p);
  return s->gui ? s->gui->class_name() : nullptr;
}

uint64_t probe_structure_revision(const clap_plugin_t* p) { return self(p)->editor.structure_revision(); }
uint64_t probe_edit_revision(const clap_plugin_t* p) { return self(p)->editor.edit_revision(); }

bool probe_param_value(const clap_plugin_t* p, uint32_t module, const char* param, double* value) {
  Shell* s = self(p);
  if (param == nullptr || value == nullptr) return false;
  const pmo::PatchModule* m = s->editor.find_module(module);
  if (m == nullptr) return false;
  const auto at = m->params.find(param);
  if (at == m->params.end()) return false;
  *value = at->second;
  return true;
}

const char* probe_message(const clap_plugin_t* p) { return self(p)->editor.message().c_str(); }

uint64_t probe_last_render_ns(const clap_plugin_t* p) {
  Shell* s = self(p);
  return s->gui ? s->gui->last_render_ns() : 0u;
}

uint64_t probe_redraw_requests(const clap_plugin_t* p) {
  Shell* s = self(p);
  return s->gui ? s->gui->redraw_requests() : 0u;
}

const pmo_window_probe_t kProbe = {
    probe_widget_count,        probe_widget_name,       probe_widget_rect,
    probe_inject_mouse_pos,    probe_inject_mouse_button, probe_inject_key,
    probe_inject_text,         probe_live_imgui_contexts, probe_live_gl_objects,
    probe_rendered_frames,     probe_read_framebuffer,  probe_display_size,
    probe_display_scale,       probe_framebuffer_scale, probe_swap_interval,
    probe_class_name,          probe_structure_revision, probe_edit_revision,
    probe_param_value,         probe_message,           probe_last_render_ns,
    probe_redraw_requests,     probe_inject_mouse_wheel};

bool probe_live_edit_param(const clap_plugin_t* p, uint32_t module, const char* param, double value) {
  Shell* s = self(p);
  if (param == nullptr || !std::isfinite(value)) return false;
  return s->editor.set_param(module, param, value);
}

uint64_t probe_live_edit_revision(const clap_plugin_t* p) { return self(p)->editor.edit_revision(); }

void probe_set_controller(const clap_plugin_t* p, int which, float value) {
  if (which < 0 || which > 2) return;
  self(p)->controllers.set(static_cast<pmo::Controller>(which), value);
}

void probe_release_controller(const clap_plugin_t* p, int which) {
  if (which < 0 || which > 2) return;
  self(p)->controllers.release(static_cast<pmo::Controller>(which));
}

float probe_controller_position(const clap_plugin_t* p, int which) {
  if (which < 0 || which > 2) return 0.0f;
  return self(p)->controllers.position(static_cast<pmo::Controller>(which));
}

bool probe_set_exposed_group(const clap_plugin_t* p, int slot, const char* group) {
  if (group == nullptr) return false;
  return self(p)->editor.set_exposed_group(slot, group);
}

bool probe_set_exposed_widget(const clap_plugin_t* p, int slot, int widget) {
  if (widget < 0 || widget > 4) return false;
  return self(p)->editor.set_exposed_widget(slot, static_cast<pmo::ControlWidget>(widget));
}

bool probe_set_exposed_curve(const clap_plugin_t* p, int slot, int curve) {
  if (curve < 0 || curve > 2) return false;
  return self(p)->editor.set_exposed_curve(slot, static_cast<pmo::ControlCurve>(curve));
}

bool probe_set_exposed_visible(const clap_plugin_t* p, int slot, bool visible) {
  return self(p)->editor.set_exposed_visible(slot, visible);
}

bool probe_set_cable_amount(const clap_plugin_t* p, uint32_t index, double amount) {
  if (!std::isfinite(amount)) return false;
  return self(p)->editor.set_cable_amount(index, amount);
}

void* probe_editor(const clap_plugin_t* p) { return &self(p)->editor; }

bool probe_engine_param(const clap_plugin_t* p, uint32_t module, const char* param, double* value) {
  Shell* s = self(p);
  if (param == nullptr || value == nullptr || !s->engine || !s->active.load(std::memory_order_acquire))
    return false;
  const pmo::ModuleInfo* info = s->editor.info_of(module);
  if (info == nullptr) return false;
  const int index = pmo::index_of(info->params, param);
  if (index < 0) return false;
  float current = 0.0f;
  if (!s->engine->param_value(module, index, &current)) return false;
  *value = double(current);
  return true;
}

bool probe_load_starter(const clap_plugin_t* p, int kind) {
  if (kind < 0 || kind > 2) return false;
  Shell* s = self(p);
  pmo::ui::Theme theme;
  pmo::ui::FontSet fonts;
  pmo::ui::PatchBay bay(s->editor, theme, fonts);
  bay.load_starter(static_cast<pmo::ui::StarterPatch>(kind));
  return true;
}

const pmo_live_probe_t kLiveProbe = {probe_live_edit_param,      probe_param_value,
                                    probe_live_edit_revision,  probe_set_controller,
                                    probe_release_controller,   probe_controller_position,
                                    probe_set_exposed_group,   probe_set_exposed_widget,
                                    probe_set_exposed_curve,   probe_set_exposed_visible,
                                    probe_set_cable_amount,    probe_load_starter,
                                    probe_editor,              probe_engine_param};

const void* pl_get_extension(const clap_plugin_t*, const char* id) {
  if (std::strcmp(id, CLAP_EXT_AUDIO_PORTS) == 0) return &kAudioPorts;
  if (std::strcmp(id, CLAP_EXT_NOTE_PORTS) == 0) return &kNotePorts;
  if (std::strcmp(id, CLAP_EXT_PARAMS) == 0) return &kParams;
  if (std::strcmp(id, CLAP_EXT_STATE) == 0) return &kState;
  if (std::strcmp(id, CLAP_EXT_LATENCY) == 0) return &kLatency;
  if (std::strcmp(id, CLAP_EXT_VOICE_INFO) == 0) return &kVoiceInfo;
  if (std::strcmp(id, CLAP_PLUGIN_AS_VST3) == 0) return &kVst3Info;
  if (std::strcmp(id, CLAP_EXT_GUI) == 0) return &kGui;
  if (std::strcmp(id, CLAP_EXT_TIMER_SUPPORT) == 0) return &kTimer;
  if (std::strcmp(id, PMO_WINDOW_PROBE_EXT) == 0) return &kProbe;
  if (std::strcmp(id, PMO_LIVE_PROBE_EXT) == 0) return &kLiveProbe;
  return nullptr;
}

uint32_t fac_count(const clap_plugin_factory_t*) { return 1; }
const clap_plugin_descriptor_t* fac_desc(const clap_plugin_factory_t*, uint32_t i) {
  return i == 0 ? &kDescriptor : nullptr;
}
const clap_plugin_t* fac_create(const clap_plugin_factory_t*, const clap_host_t* host,
                                const char* id) {
  if (id == nullptr || std::strcmp(id, kPluginId) != 0) return nullptr;
  Shell* s = new (std::nothrow) Shell();
  if (s == nullptr) return nullptr;
  s->host = host;
  s->audio_midi_host = pmo::ui::make_standalone_audio_midi_host(host);
  s->mpe_enabled = mpe_active(s);
  for (uint32_t i = 0; i < kNumSlots; ++i) {
    s->slots[i].store(pmo::SlotState::pack(0.0f, false, 0), std::memory_order_relaxed);
  }
  const char* default_patch =
      R"({"format":1,"settings":{},"modules":[],"cables":[],"exposed":[]})";
  if (!pmo::load_patch(default_patch, pmo::Registry::global(), s->patch).ok) {
    delete s;
    return nullptr;
  }
  s->reported_latency = computed_latency(s->patch.settings, s->sample_rate);
  s->editor.replace_patch_silently(s->patch);
  s->plugin = {&kDescriptor, s,         pl_init,       pl_destroy,  pl_activate,
               pl_deactivate, pl_start, pl_stop,       pl_reset,    pl_process,
               pl_get_extension, on_main_thread};
  start_live_mcp(s);
  return &s->plugin;
}
const clap_plugin_factory_t kFactory = {fac_count, fac_desc, fac_create};

}

extern "C" {
bool clap_init(const char*) { return true; }
void clap_deinit(void) {}
const void* clap_get_factory(const char* factory_id) {
  return std::strcmp(factory_id, CLAP_PLUGIN_FACTORY_ID) == 0 ? &kFactory : nullptr;
}
}
