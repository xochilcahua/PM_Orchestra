// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <clap/clap.h>
#include <pmo/patch.h>
#include <pmo/registry.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "../../shell/gui/pmo_live_probe.h"

extern "C" {
bool clap_init(const char* plugin_path);
void clap_deinit(void);
const void* clap_get_factory(const char* factory_id);
}

namespace pmo::test_support {

inline constexpr uint32_t kSlotBase = 1;

struct HostState {
  clap_host_t h{};
  clap_host_params_t params{};
  clap_host_voice_info_t voice{};
  clap_host_latency_t latency{};
  std::atomic<int> restarts{0};
  std::atomic<int> callbacks{0};
  std::atomic<int> voice_changes{0};
  std::atomic<int> param_rescans{0};
  std::atomic<int> latency_changes{0};
};

inline const void* host_get_extension(const clap_host_t* h, const char* id) {
  auto* host = static_cast<HostState*>(h->host_data);
  if (std::strcmp(id, CLAP_EXT_PARAMS) == 0) return &host->params;
  if (std::strcmp(id, CLAP_EXT_VOICE_INFO) == 0) return &host->voice;
  if (std::strcmp(id, CLAP_EXT_LATENCY) == 0) return &host->latency;
  return nullptr;
}

inline void host_restart(const clap_host_t* h) {
  static_cast<HostState*>(h->host_data)->restarts.fetch_add(1, std::memory_order_release);
}
inline void host_noop(const clap_host_t*) {}
inline void host_callback(const clap_host_t* h) {
  static_cast<HostState*>(h->host_data)->callbacks.fetch_add(1, std::memory_order_release);
}
inline void host_params_rescan(const clap_host_t* h, uint32_t) {
  static_cast<HostState*>(h->host_data)->param_rescans.fetch_add(1, std::memory_order_release);
}
inline void host_params_clear(const clap_host_t*, clap_id, uint32_t) {}
inline void host_params_request_flush(const clap_host_t*) {}
inline void host_voice_changed(const clap_host_t* h) {
  static_cast<HostState*>(h->host_data)->voice_changes.fetch_add(1, std::memory_order_release);
}
inline void host_latency_changed(const clap_host_t* h) {
  static_cast<HostState*>(h->host_data)->latency_changes.fetch_add(1, std::memory_order_release);
}

inline const clap_plugin_entry_t* plugin_entry() {
  static const clap_plugin_entry_t e = {
      CLAP_VERSION_INIT,
      [](const char* p) -> bool { return clap_init(p); },
      [] { clap_deinit(); },
      [](const char* id) -> const void* { return clap_get_factory(id); }};
  return &e;
}

struct EntryScope {
  const clap_plugin_entry_t* e = plugin_entry();
  EntryScope() {
    if (e == nullptr || !clap_version_is_compatible(e->clap_version) || !e->init("pmo-test"))
      throw std::runtime_error("failed to initialize CLAP plugin entry");
  }
  ~EntryScope() { e->deinit(); }
  EntryScope(const EntryScope&) = delete;
  EntryScope& operator=(const EntryScope&) = delete;

  const clap_plugin_factory_t* factory() const {
    const auto* f = static_cast<const clap_plugin_factory_t*>(e->get_factory(CLAP_PLUGIN_FACTORY_ID));
    if (f == nullptr) throw std::runtime_error("missing CLAP plugin factory");
    return f;
  }
  const clap_plugin_descriptor_t* desc() const {
    const auto* f = factory();
    if (f->get_plugin_count(f) < 1) throw std::runtime_error("CLAP factory returned no plugins");
    const auto* d = f->get_plugin_descriptor(f, 0);
    if (d == nullptr) throw std::runtime_error("CLAP factory returned null descriptor");
    return d;
  }
};

struct EventList {
  std::vector<std::array<uint8_t, 128>> raw;

  void clear() { raw.clear(); }

  template <class T>
  T* add(uint16_t type, uint32_t time) {
    raw.emplace_back();
    raw.back().fill(0);
    auto* e = reinterpret_cast<T*>(raw.back().data());
    e->header.size = sizeof(T);
    e->header.time = time;
    e->header.space_id = CLAP_CORE_EVENT_SPACE_ID;
    e->header.type = type;
    e->header.flags = 0;
    return e;
  }

  void sort_by_time() {
    std::stable_sort(raw.begin(), raw.end(), [](const auto& a, const auto& b) {
      return reinterpret_cast<const clap_event_header_t*>(a.data())->time <
             reinterpret_cast<const clap_event_header_t*>(b.data())->time;
    });
  }

  clap_input_events_t iface() const {
    return {const_cast<EventList*>(this),
            [](const clap_input_events_t* l) -> uint32_t {
              return static_cast<uint32_t>(static_cast<const EventList*>(l->ctx)->raw.size());
            },
            [](const clap_input_events_t* l, uint32_t i) -> const clap_event_header_t* {
              return reinterpret_cast<const clap_event_header_t*>(
                  static_cast<const EventList*>(l->ctx)->raw[i].data());
            }};
  }

  void note_on(uint32_t time, int key, double velocity, int channel = 0, int note_id = -1) {
    auto* e = add<clap_event_note>(CLAP_EVENT_NOTE_ON, time);
    e->note_id = note_id;
    e->port_index = 0;
    e->channel = int16_t(channel);
    e->key = int16_t(key);
    e->velocity = velocity;
  }

  void note_off(uint32_t time, int key, double velocity = 0.0, int channel = 0, int note_id = -1) {
    auto* e = add<clap_event_note>(CLAP_EVENT_NOTE_OFF, time);
    e->note_id = note_id;
    e->port_index = 0;
    e->channel = int16_t(channel);
    e->key = int16_t(key);
    e->velocity = velocity;
  }

  void choke(uint32_t time, int key, int channel = 0, int note_id = -1) {
    auto* e = add<clap_event_note>(CLAP_EVENT_NOTE_CHOKE, time);
    e->note_id = note_id;
    e->port_index = 0;
    e->channel = int16_t(channel);
    e->key = int16_t(key);
    e->velocity = 0.0;
  }

  void note_expression(uint32_t time, int32_t expression, double value, int key,
                       int channel = 0, int note_id = -1) {
    auto* e = add<clap_event_note_expression>(CLAP_EVENT_NOTE_EXPRESSION, time);
    e->expression_id = expression;
    e->note_id = note_id;
    e->port_index = 0;
    e->channel = int16_t(channel);
    e->key = int16_t(key);
    e->value = value;
  }

  void slot_value(uint32_t time, int slot, double value) {
    auto* e = add<clap_event_param_value>(CLAP_EVENT_PARAM_VALUE, time);
    e->param_id = kSlotBase + uint32_t(slot);
    e->note_id = -1;
    e->port_index = -1;
    e->channel = -1;
    e->key = -1;
    e->value = value;
  }

  void param_mod(uint32_t time, int slot, double amount, int port = -1, int channel = -1,
                 int key = -1, int note_id = -1) {
    auto* e = add<clap_event_param_mod>(CLAP_EVENT_PARAM_MOD, time);
    e->param_id = kSlotBase + uint32_t(slot);
    e->note_id = note_id;
    e->port_index = int16_t(port);
    e->channel = int16_t(channel);
    e->key = int16_t(key);
    e->amount = amount;
  }

  void midi(uint32_t time, uint8_t a, uint8_t b, uint8_t c) {
    auto* e = add<clap_event_midi>(CLAP_EVENT_MIDI, time);
    e->port_index = 0;
    e->data[0] = a;
    e->data[1] = b;
    e->data[2] = c;
  }
};

struct MemOut {
  std::string bytes;
};

inline int64_t mem_write(const clap_ostream_t* s, const void* buf, uint64_t size) {
  static_cast<MemOut*>(s->ctx)->bytes.append(static_cast<const char*>(buf), size_t(size));
  return int64_t(size);
}

struct MemIn {
  const std::string* bytes = nullptr;
  size_t pos = 0;
};

inline int64_t mem_read(const clap_istream_t* s, void* buf, uint64_t size) {
  auto* i = static_cast<MemIn*>(s->ctx);
  const size_t left = i->bytes->size() - i->pos;
  if (left == 0 || size == 0) return 0;
  const size_t n = std::min<size_t>(left, size_t(size));
  std::memcpy(buf, i->bytes->data() + i->pos, n);
  i->pos += n;
  return int64_t(n);
}

inline bool discard_out_event(const clap_output_events_t*, const clap_event_header_t*) {
  return true;
}

struct PluginHost {
  EntryScope entry;
  HostState host;
  const clap_plugin_t* p = nullptr;
  bool active = false;

  PluginHost() {
    host.params = {host_params_rescan, host_params_clear, host_params_request_flush};
    host.voice = {host_voice_changed};
    host.latency = {host_latency_changed};
    host.h = {CLAP_VERSION_INIT, &host, "pmo-test", "PM Orchestra", "", "0", host_get_extension,
              host_restart, host_noop, host_callback};
    const auto* f = entry.factory();
    const auto* d = entry.desc();
    p = f->create_plugin(f, &host.h, d->id);
    if (p == nullptr) throw std::runtime_error("create_plugin returned null");
    if (!p->init(p)) {
      p->destroy(p);
      p = nullptr;
      throw std::runtime_error("plugin init failed");
    }
  }

  ~PluginHost() {
    if (p != nullptr) {
      deactivate();
      p->destroy(p);
    }
  }

  PluginHost(const PluginHost&) = delete;
  PluginHost& operator=(const PluginHost&) = delete;

  template <class T>
  const T* ext(const char* id) const {
    auto* x = static_cast<const T*>(p->get_extension(p, id));
    if (x == nullptr) throw std::runtime_error(std::string("missing extension ") + id);
    return x;
  }

  const pmo_live_probe_t* probe() const { return ext<pmo_live_probe_t>(PMO_LIVE_PROBE_EXT); }

  bool load_state(const std::string& text) {
    auto* st = ext<clap_plugin_state_t>(CLAP_EXT_STATE);
    MemIn in{&text, 0};
    clap_istream_t is = {&in, mem_read};
    return st->load(p, &is);
  }

  bool save_state(std::string& out_bytes) {
    auto* st = ext<clap_plugin_state_t>(CLAP_EXT_STATE);
    MemOut out;
    clap_ostream_t os = {&out, mem_write};
    if (!st->save(p, &os)) return false;
    out_bytes = std::move(out.bytes);
    return true;
  }

  std::string save_state() {
    std::string out;
    if (!save_state(out)) throw std::runtime_error("state save failed");
    return out;
  }

  bool activate(double rate = 48000.0, uint32_t max_frames = 64) {
    if (!p->activate(p, rate, 1, max_frames)) return false;
    if (!p->start_processing(p)) {
      p->deactivate(p);
      return false;
    }
    active = true;
    return true;
  }

  void deactivate() {
    if (!active) return;
    p->stop_processing(p);
    p->deactivate(p);
    active = false;
  }

  void reset() { p->reset(p); }
  void main_thread() { p->on_main_thread(p); }
};

struct Buffers {
  std::vector<float> in_l, in_r, out_l, out_r;
  explicit Buffers(size_t n) : in_l(n, 0.0f), in_r(n, 0.0f), out_l(n, 0.0f), out_r(n, 0.0f) {}
};

inline clap_process_status process_block(PluginHost& plug, uint32_t frames, const EventList& events,
                                         Buffers& b, const clap_event_transport_t& transport,
                                         int64_t steady_time) {
  float* in_ch[2] = {b.in_l.data(), b.in_r.data()};
  float* out_ch[2] = {b.out_l.data(), b.out_r.data()};
  clap_audio_buffer_t ib{};
  ib.data32 = in_ch;
  ib.channel_count = 2;
  clap_audio_buffer_t ob{};
  ob.data32 = out_ch;
  ob.channel_count = 2;
  clap_output_events_t out_events = {nullptr, discard_out_event};
  clap_input_events_t in_events = events.iface();
  clap_process_t pr{};
  pr.steady_time = steady_time;
  pr.frames_count = frames;
  pr.transport = &transport;
  pr.audio_inputs = &ib;
  pr.audio_inputs_count = 1;
  pr.audio_outputs = &ob;
  pr.audio_outputs_count = 1;
  pr.in_events = &in_events;
  pr.out_events = &out_events;
  return plug.p->process(plug.p, &pr);
}

inline std::string canonical_patch_text(std::string_view json) {
  pmo::Patch p;
  const pmo::LoadResult r = pmo::load_patch(json, pmo::Registry::global(), p);
  if (!r.ok) throw std::runtime_error("invalid Patch JSON: " + r.error);
  return pmo::save_patch(p);
}

}
