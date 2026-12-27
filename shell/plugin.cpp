// SPDX-License-Identifier: GPL-3.0-or-later
#include "plugin_shell.h"

#include <clapwrapper/wrapper_host.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <vector>

namespace pmo::shell::detail {

namespace {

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
    PMO_VERSION,
    "A modular physical-modeling synthesizer.",
    kFeatures};

uint32_t octaves_for(pmo::RateClass rate_class, double host_rate) {
  const double wanted = rate_class == pmo::RateClass::Eco ? 24000.0
                       : rate_class == pmo::RateClass::Normal ? 48000.0
                                                              : 96000.0;
  return uint32_t(std::llround(std::log2(wanted / host_rate)));
}

}

uint32_t computed_latency(const pmo::PatchSettings& settings, double host_rate) {
  const int octaves = int(octaves_for(settings.rate_class, host_rate));
  const int ratio = 1 << std::abs(octaves);
  const int host_frames = octaves <= 0 ? settings.block_size * ratio
                                       : std::max(settings.block_size / ratio, 1);
  return uint32_t(host_frames + pmo::output_converter_delay(octaves));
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

namespace {

void mark_host_state_dirty(Shell* s) {
  if (s == nullptr || s->host == nullptr || s->host->get_extension == nullptr) return;
  auto* state = static_cast<const clap_host_state_t*>(s->host->get_extension(s->host, CLAP_EXT_STATE));
  if (state != nullptr && state->mark_dirty != nullptr) state->mark_dirty(s->host);
}

}

void announce_edit(Shell* s) {
  if ((!s->unannounced_edit && !s->unannounced_params) || (s->gui && s->gui->pointer_held())) return;
  const bool dirty = s->unannounced_edit;
  const bool params = s->unannounced_params;
  s->unannounced_edit = false;
  s->unannounced_params = false;
  if (dirty) mark_host_state_dirty(s);
  if (params) announce_params_rescan(s);
}

pmo::ui::FileState current_file(const Shell* s) { return s->gui ? s->gui->file_state() : s->file_state; }

void destroy_gui(Shell* s) {
  if (s->gui) {
    s->file_state = s->gui->file_state();
    s->gui.reset();
  }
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

namespace {

void announce_latency_changed(Shell* s) {
  if (s->host == nullptr || s->host->get_extension == nullptr) return;
  auto* hl = static_cast<const clap_host_latency_t*>(
      s->host->get_extension(s->host, CLAP_EXT_LATENCY));
  if (hl != nullptr && hl->changed != nullptr) hl->changed(s->host);
}

}

const char* wrapper_flavor(const clap_host_t* host) {
  if (host == nullptr || host->get_extension == nullptr) return nullptr;
  auto* info = static_cast<const clap_wrapper_host_information_t*>(
      host->get_extension(host, CLAP_WRAPPER_HOST_INFORMATION));
  if (info == nullptr || info->get_wrapper_flavor == nullptr) return nullptr;
  return info->get_wrapper_flavor(host);
}

bool runs_standalone(const Shell* s) {
  const char* flavor = wrapper_flavor(s->host);
  return flavor != nullptr && std::strcmp(flavor, CLAP_WRAPPER_HOST_FLAVOR_STANDALONE) == 0;
}

namespace {

bool mpe_active(const Shell* s) {
  const char* flavor = wrapper_flavor(s->host);
  return flavor != nullptr &&
         (std::strcmp(flavor, CLAP_WRAPPER_HOST_FLAVOR_AUV2) == 0 ||
          std::strcmp(flavor, CLAP_WRAPPER_HOST_FLAVOR_AUV3) == 0);
}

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
  s->engine =
      std::make_unique<pmo::Engine>(std::move(compiled.schedule), kEditQueueCapacity, s->slots,
                                    s->taps);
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
  s->latency_seconds.store(double(latency) / sample_rate, std::memory_order_release);
  s->active.store(true, std::memory_order_release);
  s->laptop_notes.start();
  return true;
}
void pl_deactivate(const clap_plugin_t* p) {
  Shell* s = self(p);
  s->latency_seconds.store(-1.0, std::memory_order_release);
  s->active.store(false, std::memory_order_release);
  s->laptop_notes.stop();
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
  s->laptop_notes.discard();
  reset_midi_state(s);
}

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
    pmo::NodeCache next_cache = s->node_cache;
    pmo::CompileResult compiled =
        pmo::compile(snapshot.patch, pmo::Registry::global(), s->sample_rate, &next_cache);
    if (compiled.schedule != nullptr &&
        post_live_schedule(s, std::move(compiled.schedule), s->live_reset_pending, snapshot.counts))
      s->node_cache = std::move(next_cache);
  }
  pump_live_jobs(s);
}

namespace {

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
  if (std::strcmp(id, PMO_HOST_LOCK_EXT) == 0) return &kHostLock;
  if (std::strcmp(id, PMO_ACTIVE_LATENCY_EXT) == 0) return &kActiveLatency;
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
  s->file_state.known = true;
  s->file_state.saved_text = s->editor.save();
  s->file_state.document = pmo::ui::new_document();
  s->plugin = {&kDescriptor, s,         pl_init,       pl_destroy,  pl_activate,
               pl_deactivate, pl_start, pl_stop,       pl_reset,    pl_process,
               pl_get_extension, on_main_thread};
  start_live_mcp(s);
  return &s->plugin;
}

}

const clap_plugin_factory_t kFactory = {fac_count, fac_desc, fac_create};

}

extern "C" {
bool clap_init(const char*) { return true; }
void clap_deinit(void) {}
const void* clap_get_factory(const char* factory_id) {
  return std::strcmp(factory_id, CLAP_PLUGIN_FACTORY_ID) == 0 ? &pmo::shell::detail::kFactory
                                                              : nullptr;
}
}
