// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <clap/clap.h>
#include <clap/ext/gui.h>
#include <clap/ext/timer-support.h>
#include <clapwrapper/vst3.h>
#include <pmo/controllers.h>
#include <pmo/engine.h>
#include <pmo/live_notes.h>
#include <pmo/midi_mpe.h>
#include <pmo/param_map.h>
#include <pmo/patch.h>
#include <pmo/registry.h>
#include <pmo/tap.h>

#include "host_lock.h"
#include "patch_identity.h"
#include "plugin_gui.h"
#include "pmo_live_probe.h"
#include "pmo_window_probe.h"
#include "standalone_audio_midi_host.h"

#include <output_meter/output_meter.h>

#include <patchbay/patch_editor.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace pmo::shell::detail {

inline constexpr uint32_t kNumSlots = uint32_t(pmo::kControlSlots);
inline constexpr size_t kEditQueueCapacity = 1024;
inline constexpr clap_id kSlotIdBase = 1;
inline constexpr const char* kPluginId = "org.pmorchestra.pm-orchestra";

inline constexpr std::array<pmo::Controller, 3> kControllers = {
    pmo::Controller::PitchBend, pmo::Controller::ModWheel, pmo::Controller::Expression};
inline constexpr size_t kControllerReserve = kControllers.size() * 16;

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
  std::shared_ptr<pmo::TapHub> taps = std::make_shared<pmo::TapHub>();
  std::unique_ptr<pmo::gui::PluginGui> gui;
  pmo::ui::FileState file_state;
  bool unannounced_edit = false;
  bool unannounced_params = false;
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
  pmo::LiveNotes laptop_notes;
  std::array<float, 16> mod_wheel{};
  std::array<float, 16> expression{};
  std::array<float, 3> controller_last{};
  std::array<uint16_t, 3> controller_unsent{};
  std::array<uint16_t, 3> controller_unsent_reset{};
  uint16_t on_screen_bend = 0;
  int callback_offset = 0;
  int callback_frames = 0;
  bool mpe_enabled = false;
  uint32_t reported_latency = 0;
  PatchIdentity identity;
  bool session_started = false;
  std::atomic<double> latency_seconds{-1.0};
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
  pmo_host_lock_t host_lock{};
};

struct PatchSnapshot {
  pmo::Patch patch;
  pmo::SlotCounts counts;
};

inline Shell* self(const clap_plugin_t* p) { return static_cast<Shell*>(p->plugin_data); }

inline bool slot_index(clap_id id, uint32_t& i) {
  if (id < kSlotIdBase || id >= kSlotIdBase + kNumSlots) return false;
  i = id - kSlotIdBase;
  return true;
}

inline bool matches_active_shape(const Shell* s, const pmo::PatchSettings& settings) {
  const pmo::PatchSettings& base = s->have_active_settings ? s->active_settings : s->patch.settings;
  return settings.block_size == base.block_size && settings.rate_class == base.rate_class &&
         settings.polyphony == base.polyphony;
}

uint32_t computed_latency(const pmo::PatchSettings& settings, double host_rate);
void drain_returned(Shell* s);
void request_main_if_pending(Shell* s);
void announce_voice_info(Shell* s);
void request_restart(Shell* s);
void announce_edit(Shell* s);
pmo::ui::FileState current_file(const Shell* s);
void destroy_gui(Shell* s);
void announce_params_rescan(Shell* s);
void on_main_thread(const clap_plugin_t* p);
const char* wrapper_flavor(const clap_host_t* host);
bool runs_standalone(const Shell* s);

bool find_patch_module(pmo::Patch& patch, uint32_t id, pmo::PatchModule*& out);
const pmo::RegistryEntry* entry_for(const pmo::PatchModule& module);
pmo::SlotCounts slot_counts(const Shell* s);
PatchSnapshot patch_with_automation(const Shell* s);
bool sync_patch_from_slots(Shell* s);
bool flush_waiting_params(Shell* s);
void commit_loaded_slots(Shell* s, const pmo::Patch& previous, pmo::Patch& loaded,
                         const pmo::SlotCounts& counts);
bool post_live_schedule(Shell* s, std::unique_ptr<pmo::CompiledSchedule> schedule, bool restored,
                        const pmo::SlotCounts& counts);

bool load_patch_state(Shell* s, const std::string& text, std::string* error = nullptr);

void note_end_callback(void* context, const pmo::NoteEnd& note);
void reset_midi_state(Shell* s);
size_t map_midi(Shell* s, const clap_event_midi_t* midi, int frame, pmo::Event* out, size_t cap);
size_t drain_on_screen_controllers(Shell* s, pmo::Event* out, size_t cap, size_t count);
size_t map_event(Shell* s, const clap_event_header_t* h, pmo::Event* out, size_t cap);

void reset_live_audio_state(Shell* s);
std::optional<uint64_t> schedule_live_notes(Shell* s, const std::vector<pmo::Event>& events,
                                            std::string& error);
clap_process_status pl_process(const clap_plugin_t* p, const clap_process_t* pr);

void pump_live_jobs(Shell* s);
void start_live_mcp(Shell* s);
void stop_live_mcp(Shell* s);

extern const clap_plugin_audio_ports_t kAudioPorts;
extern const clap_plugin_note_ports_t kNotePorts;
extern const clap_plugin_params_t kParams;
extern const clap_plugin_state_t kState;
extern const clap_plugin_latency_t kLatency;
extern const clap_plugin_voice_info_t kVoiceInfo;
extern const clap_plugin_as_vst3_t kVst3Info;
extern const clap_plugin_gui_t kGui;
extern const clap_plugin_timer_support_t kTimer;
extern const pmo_window_probe_t kProbe;
extern const pmo_live_probe_t kLiveProbe;
extern const pmo_plugin_active_latency_t kActiveLatency;
extern const pmo_plugin_host_lock_t kHostLock;

}
