// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <clap/clap.h>
#include <nlohmann/json.hpp>
#include <pmo/engine.h>
#include <pmo/param_map.h>
#include <pmo/patch.h>
#include <pmo/registry.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

#include "engine/t57.h"
#include "../shell/gui/pmo_live_probe.h"
#include "voices/rules_model.h"

extern "C" {
bool clap_init(const char* plugin_path);
void clap_deinit(void);
const void* clap_get_factory(const char* factory_id);
}

namespace {

constexpr const char* kWrapperInfoId = "clap-wrapper.host-information/0";
constexpr const char* kVst3InfoId = "clap.plugin-info-as-vst3/0";
constexpr uint32_t kSlotBase = 1;

struct Host;

struct WrapperInfo {
  const char* (*get_flavor)(const clap_host_t*);
  const char* (*get_name)(const clap_host_t*);
};

struct Host {
  clap_host_t h{};
  clap_host_params_t params{};
  clap_host_voice_info_t voice{};
  clap_host_latency_t latency{};
  int restarts = 0;
  int voice_changes = 0;
  int param_rescans = 0;
  int latency_changes = 0;
  std::string flavor;
  bool wrapper_info = false;
  WrapperInfo wrapper{};
};

const char* wrapper_flavor(const clap_host_t* h) {
  return static_cast<Host*>(h->host_data)->flavor.c_str();
}
const char* wrapper_name(const clap_host_t*) { return nullptr; }

const void* host_get_extension(const clap_host_t* h, const char* id) {
  Host* host = static_cast<Host*>(h->host_data);
  if (std::strcmp(id, CLAP_EXT_PARAMS) == 0) return &host->params;
  if (std::strcmp(id, CLAP_EXT_VOICE_INFO) == 0) return &host->voice;
  if (std::strcmp(id, CLAP_EXT_LATENCY) == 0) return &host->latency;
  if (host->wrapper_info && std::strcmp(id, kWrapperInfoId) == 0) return &host->wrapper;
  return nullptr;
}
void host_restart(const clap_host_t* h) { ++static_cast<Host*>(h->host_data)->restarts; }
void host_noop(const clap_host_t*) {}
void host_params_rescan(const clap_host_t* h, uint32_t) {
  ++static_cast<Host*>(h->host_data)->param_rescans;
}
void host_params_clear(const clap_host_t*, clap_id, uint32_t) {}
void host_params_request_flush(const clap_host_t*) {}
void host_voice_changed(const clap_host_t* h) {
  ++static_cast<Host*>(h->host_data)->voice_changes;
}
void host_latency_changed(const clap_host_t* h) {
  ++static_cast<Host*>(h->host_data)->latency_changes;
}

const clap_plugin_entry_t* entry() {
  static const clap_plugin_entry_t e = {
      CLAP_VERSION_INIT,
      [](const char* p) -> bool { return clap_init(p); },
      [] { clap_deinit(); },
      [](const char* id) -> const void* { return clap_get_factory(id); }};
  return &e;
}

struct EntryScope {
  const clap_plugin_entry_t* e = entry();
  EntryScope() {
    REQUIRE(e != nullptr);
    REQUIRE(clap_version_is_compatible(e->clap_version));
    REQUIRE(e->init("pmo-test"));
  }
  ~EntryScope() { e->deinit(); }
  const clap_plugin_factory_t* factory() const {
    const auto* f = static_cast<const clap_plugin_factory_t*>(e->get_factory(CLAP_PLUGIN_FACTORY_ID));
    REQUIRE(f != nullptr);
    return f;
  }
  const clap_plugin_descriptor_t* desc() const {
    const auto* f = factory();
    REQUIRE(f->get_plugin_count(f) >= 1);
    return f->get_plugin_descriptor(f, 0);
  }
};

struct OutCtx {
  std::vector<clap_event_note_t> ends;
};
bool out_push(const clap_output_events_t* l, const clap_event_header_t* h) {
  auto* c = static_cast<OutCtx*>(l->ctx);
  if (h->space_id == CLAP_CORE_EVENT_SPACE_ID && h->type == CLAP_EVENT_NOTE_END &&
      h->size >= sizeof(clap_event_note_t)) {
    clap_event_note_t e{};
    std::memcpy(&e, h, sizeof(e));
    c->ends.push_back(e);
  }
  return true;
}

struct EventList {
  std::vector<std::array<uint8_t, 128>> raw;
  template <class T>
  T* add(uint16_t type, uint32_t time, uint16_t space = CLAP_CORE_EVENT_SPACE_ID) {
    raw.emplace_back();
    raw.back().fill(0);
    T* e = reinterpret_cast<T*>(raw.back().data());
    e->header.size = sizeof(T);
    e->header.time = time;
    e->header.space_id = space;
    e->header.type = type;
    e->header.flags = 0;
    return e;
  }
  clap_input_events_t iface() {
    return {this,
            [](const clap_input_events_t* l) -> uint32_t {
              return static_cast<uint32_t>(static_cast<const EventList*>(l->ctx)->raw.size());
            },
            [](const clap_input_events_t* l, uint32_t i) -> const clap_event_header_t* {
              return reinterpret_cast<const clap_event_header_t*>(
                  static_cast<const EventList*>(l->ctx)->raw[i].data());
            }};
  }
  void note(uint16_t type, uint32_t time, int key, double velocity, int channel = 0, int id = -1) {
    auto* e = add<clap_event_note>(type, time);
    e->note_id = id;
    e->port_index = 0;
    e->channel = int16_t(channel);
    e->key = int16_t(key);
    e->velocity = velocity;
  }
  void note_on(uint32_t time, int key, double velocity, int channel = 0, int id = -1) {
    note(CLAP_EVENT_NOTE_ON, time, key, velocity, channel, id);
  }
  void note_off(uint32_t time, int key, double velocity, int channel = 0, int id = -1) {
    note(CLAP_EVENT_NOTE_OFF, time, key, velocity, channel, id);
  }
  void choke(uint32_t time, int key, int channel = 0, int id = -1) {
    note(CLAP_EVENT_NOTE_CHOKE, time, key, 0.0, channel, id);
  }
  void expr(uint32_t time, int expression, double value, int key, int channel = 0, int id = -1) {
    auto* e = add<clap_event_note_expression>(CLAP_EVENT_NOTE_EXPRESSION, time);
    e->expression_id = expression;
    e->note_id = id;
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
                 int key = -1, int id = -1) {
    auto* e = add<clap_event_param_mod>(CLAP_EVENT_PARAM_MOD, time);
    e->param_id = kSlotBase + uint32_t(slot);
    e->note_id = id;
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
int64_t mem_write(const clap_ostream_t* s, const void* buf, uint64_t size) {
  static_cast<MemOut*>(s->ctx)->bytes.append(static_cast<const char*>(buf), size_t(size));
  return int64_t(size);
}
struct MemIn {
  const std::string* bytes = nullptr;
  size_t pos = 0;
};
int64_t mem_read(const clap_istream_t* s, void* buf, uint64_t size) {
  auto* i = static_cast<MemIn*>(s->ctx);
  const size_t left = i->bytes->size() - i->pos;
  if (left == 0 || size == 0) return 0;
  const size_t n = std::min<size_t>(left, size_t(size));
  std::memcpy(buf, i->bytes->data() + i->pos, n);
  i->pos += n;
  return int64_t(n);
}

struct Plugin {
  EntryScope entry;
  Host host;
  const clap_plugin_t* p = nullptr;
  bool active = false;

  explicit Plugin(bool with_wrapper = false, std::string flavor = {}) {
    host.params = {host_params_rescan, host_params_clear, host_params_request_flush};
    host.voice = {host_voice_changed};
    host.latency = {host_latency_changed};
    host.wrapper = {wrapper_flavor, wrapper_name};
    host.wrapper_info = with_wrapper;
    host.flavor = std::move(flavor);
    host.h = {CLAP_VERSION_INIT, &host, "pmo-test", "PM Orchestra", "", "0", host_get_extension,
              host_restart, host_noop, host_noop};
    const auto* f = entry.factory();
    const auto* d = entry.desc();
    p = f->create_plugin(f, &host.h, d->id);
    REQUIRE(p != nullptr);
    REQUIRE(p->init(p));
  }
  ~Plugin() {
    if (p != nullptr) {
      if (active) {
        p->stop_processing(p);
        p->deactivate(p);
      }
      p->destroy(p);
    }
  }
  Plugin(const Plugin&) = delete;
  Plugin& operator=(const Plugin&) = delete;

  template <class T>
  const T* ext(const char* id) const {
    auto* x = static_cast<const T*>(p->get_extension(p, id));
    REQUIRE_MESSAGE(x != nullptr, "missing extension ", id);
    return x;
  }
  bool load_state(const std::string& text) {
    auto* st = ext<clap_plugin_state_t>(CLAP_EXT_STATE);
    MemIn in{&text, 0};
    clap_istream_t is = {&in, mem_read};
    return st->load(p, &is);
  }
  std::string save_state() {
    auto* st = ext<clap_plugin_state_t>(CLAP_EXT_STATE);
    MemOut out;
    clap_ostream_t os = {&out, mem_write};
    REQUIRE(st->save(p, &os));
    return out.bytes;
  }
  void activate(double rate = 48000.0, uint32_t max_frames = 4096) {
    REQUIRE(p->activate(p, rate, 1, max_frames));
    REQUIRE(p->start_processing(p));
    active = true;
  }
  void deactivate() {
    if (!active) return;
    p->stop_processing(p);
    p->deactivate(p);
    active = false;
  }
  void main_thread() { p->on_main_thread(p); }
  uint32_t latency() {
    auto* lat = ext<clap_plugin_latency_t>(CLAP_EXT_LATENCY);
    return lat->get(p);
  }
};

struct Buffers {
  std::vector<float> in_l, in_r, out_l, out_r;
  explicit Buffers(size_t n)
      : in_l(n, 0.0f), in_r(n, 0.0f), out_l(n, 0.0f), out_r(n, 0.0f) {}
};

struct ProcessResult {
  std::vector<clap_event_note_t> ends;
};

ProcessResult process(Plugin& plug, uint32_t frames, size_t offset, EventList& events, Buffers& b,
                      double rate = 48000.0, double tempo = 120.0, int64_t steady = 0,
                      const clap_event_transport_t* transport = nullptr) {
  float* in_ch[2] = {b.in_l.data() + offset, b.in_r.data() + offset};
  std::fill(b.out_l.begin() + long(offset), b.out_l.begin() + long(offset + frames), 99.0f);
  std::fill(b.out_r.begin() + long(offset), b.out_r.begin() + long(offset + frames), 99.0f);
  float* out_ch[2] = {b.out_l.data() + offset, b.out_r.data() + offset};
  clap_audio_buffer_t ib{};
  ib.data32 = in_ch;
  ib.channel_count = 2;
  clap_audio_buffer_t ob{};
  ob.data32 = out_ch;
  ob.channel_count = 2;
  OutCtx out_ctx;
  clap_output_events_t out_events = {&out_ctx, out_push};
  clap_input_events_t in_events = events.iface();
  clap_event_transport_t tr{};
  if (transport == nullptr) {
    tr.header.size = sizeof(tr);
    tr.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
    tr.header.type = CLAP_EVENT_TRANSPORT;
    tr.flags = CLAP_TRANSPORT_HAS_TEMPO | CLAP_TRANSPORT_HAS_BEATS_TIMELINE |
               CLAP_TRANSPORT_IS_PLAYING;
    tr.tempo = tempo;
    tr.song_pos_beats = int64_t(std::llround(double(offset) * tempo / (60.0 * rate) *
                                             double(CLAP_BEATTIME_FACTOR)));
    transport = &tr;
  }
  clap_process_t pr{};
  pr.steady_time = steady;
  pr.frames_count = frames;
  pr.transport = transport;
  pr.audio_inputs = &ib;
  pr.audio_inputs_count = 1;
  pr.audio_outputs = &ob;
  pr.audio_outputs_count = 1;
  pr.in_events = &in_events;
  pr.out_events = &out_events;
  const clap_process_status st = plug.p->process(plug.p, &pr);
  REQUIRE(st != CLAP_PROCESS_ERROR);
  return {std::move(out_ctx.ends)};
}

std::string patch_text(const char* json) {
  pmo::Patch p;
  const pmo::LoadResult r = pmo::load_patch(json, pmo::Registry::global(), p);
  REQUIRE_MESSAGE(r.ok, r.error);
  return pmo::save_patch(p);
}

bool all_finite(const std::vector<float>& x) {
  for (float v : x)
    if (!std::isfinite(v)) return false;
  return true;
}

struct RenderRun {
  std::vector<float> l, r;
  std::vector<clap_event_note_t> ends;
};

RenderRun run_plugin(const std::string& state, const std::vector<std::pair<int, EventList>>& events,
                     size_t total_frames, double rate = 48000.0, uint32_t host_buffer = 16,
                     bool mpe = false) {
  Plugin plug(mpe, mpe ? "auv2" : "");
  REQUIRE_MESSAGE(plug.load_state(state), "state load failed");
  plug.activate(rate, std::max<uint32_t>(host_buffer, 16));
  Buffers b(total_frames);
  RenderRun out;
  out.l.assign(total_frames, 0.0f);
  out.r.assign(total_frames, 0.0f);
  std::vector<std::array<uint8_t, 128>> all;
  for (const auto& entry : events)
    for (const auto& raw : entry.second.raw) all.push_back(raw);
  std::stable_sort(all.begin(), all.end(), [](const auto& a, const auto& b) {
    return reinterpret_cast<const clap_event_header_t*>(a.data())->time <
           reinterpret_cast<const clap_event_header_t*>(b.data())->time;
  });
  size_t at = 0;
  size_t next = 0;
  while (at < total_frames) {
    const uint32_t n = uint32_t(std::min<size_t>(host_buffer, total_frames - at));
    EventList list;
    while (next < all.size()) {
      const int t = int(reinterpret_cast<const clap_event_header_t*>(all[next].data())->time);
      if (t >= int(at) + int(n)) break;
      auto raw = all[next++];
      auto* h = reinterpret_cast<clap_event_header_t*>(raw.data());
      h->time = uint32_t(std::max(int(h->time) - int(at), 0));
      list.raw.push_back(raw);
    }
    const ProcessResult pr = process(plug, n, at, list, b, rate, 120.0, int64_t(at));
    out.ends.insert(out.ends.end(), pr.ends.begin(), pr.ends.end());
    std::copy(b.out_l.begin() + long(at), b.out_l.begin() + long(at + n), out.l.begin() + long(at));
    std::copy(b.out_r.begin() + long(at), b.out_r.begin() + long(at + n), out.r.begin() + long(at));
    at += n;
  }
  plug.deactivate();
  return out;
}

const char* kMixerPatch = R"({
  "format": 1,
  "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
  "modules": [
    {"id": 1, "type": "mixer", "params": {"offset": 0.0}},
    {"id": 2, "type": "audio_out"}
  ],
  "cables": [
    {"from": {"module": 1, "outlet": "left"}, "to": {"module": 2, "inlet": "left"}}
  ],
  "exposed": [{"module": 1, "param": "offset", "slot": 0}]
})";

const char* kNoteVcaPatch = R"({
  "format": 1,
  "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
  "modules": [
    {"id": 1, "type": "note_in"},
    {"id": 2, "type": "vca", "params": {"gain": 0.25}},
    {"id": 3, "type": "audio_out"}
  ],
  "cables": [
    {"from": {"module": 1, "outlet": "gate"}, "to": {"module": 2, "inlet": "in"}},
    {"from": {"module": 2, "outlet": "out"}, "to": {"module": 3, "inlet": "left"}}
  ],
  "exposed": [{"module": 2, "param": "gain", "slot": 0}]
})";

}

TEST_CASE("plugin: note port dialect follows the wrapper host information") {
  {
    Plugin plug;
    auto* np = plug.ext<clap_plugin_note_ports_t>(CLAP_EXT_NOTE_PORTS);
    clap_note_port_info_t info{};
    REQUIRE(np->get(plug.p, 0, true, &info));
    CHECK(info.supported_dialects == (CLAP_NOTE_DIALECT_CLAP | CLAP_NOTE_DIALECT_MIDI |
                                      CLAP_NOTE_DIALECT_MIDI_MPE));
    CHECK(info.preferred_dialect == CLAP_NOTE_DIALECT_CLAP);
  }
  for (const char* flavor : {"auv2", "auv3"}) {
    CAPTURE(flavor);
    Plugin plug(true, flavor);
    auto* np = plug.ext<clap_plugin_note_ports_t>(CLAP_EXT_NOTE_PORTS);
    clap_note_port_info_t info{};
    REQUIRE(np->get(plug.p, 0, true, &info));
    CHECK(info.preferred_dialect == CLAP_NOTE_DIALECT_MIDI_MPE);
  }
  {
    Plugin plug(true, "vst3");
    auto* np = plug.ext<clap_plugin_note_ports_t>(CLAP_EXT_NOTE_PORTS);
    clap_note_port_info_t info{};
    REQUIRE(np->get(plug.p, 0, true, &info));
    CHECK(info.preferred_dialect == CLAP_NOTE_DIALECT_CLAP);
  }
}

TEST_CASE("plugin: VST3 note expression info advertises tuning, brightness and pressure") {
  Plugin plug;
  const auto* ext = static_cast<const void*>(plug.p->get_extension(plug.p, kVst3InfoId));
  REQUIRE(ext != nullptr);
  struct AsVst3 {
    uint32_t (*get_num_midi_channels)(const clap_plugin_t*, uint32_t);
    uint32_t (*supported_note_expressions)(const clap_plugin_t*);
  };
  const auto* v = static_cast<const AsVst3*>(ext);
  REQUIRE(v->supported_note_expressions != nullptr);
  const uint32_t map = v->supported_note_expressions(plug.p);
  CHECK((map & (1u << 2)) != 0);
  CHECK((map & (1u << 5)) != 0);
  CHECK((map & (1u << 6)) != 0);
  if (v->get_num_midi_channels != nullptr) CHECK(v->get_num_midi_channels(plug.p, 0) == 16);
}

TEST_CASE("plugin: the host is told the version of the project") {
  EntryScope scope;
  CHECK(std::string_view(scope.desc()->version) == PMO_VERSION);
}

TEST_CASE("plugin: state is canonical Patch JSON and a broken document keeps the old Patch") {
  const char* raw = R"({
    "format": 1,
    "settings": {"polyphony": 3, "block_size": 8, "seed": 5, "safety_limiter": false},
    "modules": [
      {"id": 7, "type": "noise", "params": {"color": 1.0}},
      {"id": 9, "type": "audio_out"}
    ],
    "cables": [
      {"from": {"module": 7, "outlet": "out"}, "to": {"module": 9, "inlet": "left"}}
    ]
  })";
  Plugin one;
  REQUIRE(one.load_state(raw));
  const std::string saved = one.save_state();
  const auto j = nlohmann::json::parse(saved);
  CHECK(j.at("format") == 1);
  CHECK(j.at("settings").at("polyphony") == 3);
  CHECK(j.at("settings").at("block_size") == 8);
  CHECK(saved == pmo::save_patch([&] {
          pmo::Patch p;
          REQUIRE(pmo::load_patch(raw, pmo::Registry::global(), p).ok);
          return p;
        }()));
  Plugin two;
  REQUIRE(two.load_state(saved));
  CHECK(two.save_state() == saved);
  for (const char* broken : {"not json", R"({"format": 1, "modules": [{"id": 1, "type": "nope"}]})",
                             R"({"format": 2, "settings": {"polyphony": 1}})",
                             R"({"format": 1, "settings": {"block_size": 12}})"}) {
    CAPTURE(broken);
    CHECK_FALSE(two.load_state(broken));
    CHECK(two.save_state() == saved);
  }
}

TEST_CASE("plugin: loading a state replaces every Modal Parameter of the running Patch") {
  const pmo::RegistryEntry* modal = pmo::Registry::global().find("modal");
  REQUIRE(modal != nullptr);
  for (int block : {1, 16, 64}) {
    const auto state = [&](const std::map<std::string, double>& changed) {
      nlohmann::json doc = nlohmann::json::parse(R"({
        "format": 1,
        "settings": {"polyphony": 1, "safety_limiter": false},
        "modules": [{"id": 1, "type": "audio_in"}, {"id": 2, "type": "modal"}, {"id": 3, "type": "audio_out"}],
        "cables": [{"from": {"module": 1, "outlet": "left"}, "to": {"module": 2, "inlet": "in"}},
                   {"from": {"module": 2, "outlet": "left"}, "to": {"module": 3, "inlet": "left"}},
                   {"from": {"module": 2, "outlet": "right"}, "to": {"module": 3, "inlet": "right"}}]})");
      doc["settings"]["block_size"] = block;
      doc["modules"][1]["params"] = {{"position", 0.13}};
      for (const auto& [id, value] : changed) doc["modules"][1]["params"][id] = value;
      return patch_text(doc.dump().c_str());
    };
    const auto strike = [](Plugin& plug) {
      Buffers b(1024);
      for (size_t i = 0; i < 16; ++i) b.in_l[i] = i % 2 == 0 ? 4.0f : -1.0f;
      EventList none;
      process(plug, 1024, 0, none, b);
      return b;
    };
    const auto wait = [](Plugin& plug) {
      Buffers b(512);
      EventList none;
      process(plug, 512, 0, none, b);
    };
    for (const pmo::ParamInfo& param : modal->info->params) {
      if (param.unit == pmo::Unit::Choice) continue;
      const std::string id = param.id;
      if (id == "b_ratio" || id == "coupling") continue;
      const double target = param.min + 0.4 * (double(param.max) - double(param.min));
      Plugin live, fresh;
      REQUIRE(live.load_state(state({})));
      live.activate();
      wait(live);
      REQUIRE(live.load_state(state({{id, target}})));
      wait(live);
      REQUIRE(fresh.load_state(state({{id, target}})));
      fresh.activate();
      wait(fresh);
      const Buffers got = strike(live), want = strike(fresh);
      CAPTURE(block);
      CAPTURE(id);
      CHECK(*std::max_element(want.out_l.begin(), want.out_l.end()) > 1e-6f);
      CHECK(got.out_l == want.out_l);
      CHECK(got.out_r == want.out_r);
    }
  }
}

TEST_CASE("plugin: latency follows rate class and block size and requests restart") {
  const char* make_patch = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "rate_class": "normal", "seed": 3, "safety_limiter": false},
    "modules": [
      {"id": 1, "type": "noise"},
      {"id": 2, "type": "audio_out"}
    ],
    "cables": [
      {"from": {"module": 1, "outlet": "out"}, "to": {"module": 2, "inlet": "left"}}
    ]
  })";
  Plugin plug;
  REQUIRE(plug.load_state(make_patch));
  plug.activate(48000.0);
  CHECK(plug.latency() == 16);
  CHECK(plug.host.latency_changes == 0);
  const int before = plug.host.restarts;
  auto doc = nlohmann::json::parse(make_patch);
  doc["settings"]["rate_class"] = "high";
  REQUIRE(plug.load_state(doc.dump()));
  CHECK(plug.host.restarts == before + 1);
  CHECK(plug.host.latency_changes == 0);
  plug.deactivate();
  plug.activate(48000.0);
  CHECK(plug.latency() == 10);
  CHECK(plug.host.latency_changes == 1);
  doc["settings"]["rate_class"] = "eco";
  REQUIRE(plug.load_state(doc.dump()));
  CHECK(plug.host.latency_changes == 1);
  plug.deactivate();
  plug.activate(48000.0);
  CHECK(plug.latency() == 36);
  CHECK(plug.host.latency_changes == 2);
  doc["settings"]["rate_class"] = "normal";
  doc["settings"]["block_size"] = 64;
  REQUIRE(plug.load_state(doc.dump()));
  CHECK(plug.host.latency_changes == 2);
  plug.deactivate();
  plug.activate(48000.0);
  CHECK(plug.latency() == 64);
  CHECK(plug.host.latency_changes == 3);
  doc["settings"]["block_size"] = 16;
  REQUIRE(plug.load_state(doc.dump()));
  CHECK(plug.host.latency_changes == 3);
  plug.deactivate();
  plug.activate(96000.0);
  CHECK(plug.latency() == 36);
  CHECK(plug.host.latency_changes == 4);
  doc["settings"]["polyphony"] = 8;
  REQUIRE(plug.load_state(doc.dump()));
  CHECK(plug.host.latency_changes == 4);
  plug.deactivate();
  plug.activate(96000.0);
  CHECK(plug.host.latency_changes == 4);
}

TEST_CASE("plugin: a 1.0.0 state keeps its Parameter values where its stored slots disagree with the curves of today") {
  const std::string saved = patch_text(R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
    "modules": [
      {"id": 1, "type": "filter", "params": {"cutoff": 69.0}},
      {"id": 2, "type": "envelope", "params": {"attack": 0.3}},
      {"id": 3, "type": "mixer", "params": {"offset": 0.0}},
      {"id": 4, "type": "audio_out"}
    ],
    "cables": [{"from": {"module": 3, "outlet": "left"}, "to": {"module": 4, "inlet": "left"}}],
    "exposed": [{"module": 1, "param": "cutoff", "slot": 0}, {"module": 2, "param": "attack", "slot": 1},
                {"module": 3, "param": "offset", "slot": 2}],
    "clap_slots": {"0": 0.5433070659637451, "1": 0.3162277638912201, "2": 0.5}
  })");
  const auto param = [](Plugin& plug, size_t module, const char* id) {
    return nlohmann::json::parse(plug.save_state()).at("modules").at(module).at("params").at(id).get<double>();
  };
  const auto info = [](const char* type, const char* id) {
    const pmo::RegistryEntry* entry = pmo::Registry::global().find(type);
    REQUIRE(entry != nullptr);
    return entry->info->params[size_t(pmo::index_of(entry->info->params, id))];
  };
  const double cutoff_slot = double(pmo::slot_from_param(info("filter", "cutoff"), 69.0f));
  const double attack_slot = double(pmo::slot_from_param(info("envelope", "attack"), 0.3f));
  REQUIRE(std::abs(cutoff_slot - 0.5433) > 0.01);
  REQUIRE(std::abs(attack_slot - 0.3162) > 0.01);
  for (const bool running : {false, true}) {
    CAPTURE(running);
    Plugin plug;
    if (running) plug.activate(48000.0, 64);
    REQUIRE(plug.load_state(saved));
    if (!running) plug.activate(48000.0, 64);
    const auto* params = plug.ext<clap_plugin_params_t>(CLAP_EXT_PARAMS);
    const auto check_kept = [&] {
      double raw = 0.0;
      REQUIRE(params->get_value(plug.p, kSlotBase, &raw));
      CHECK(raw == doctest::Approx(cutoff_slot));
      REQUIRE(params->get_value(plug.p, kSlotBase + 1, &raw));
      CHECK(raw == doctest::Approx(attack_slot));
      CHECK(param(plug, 0, "cutoff") == 69.0);
      CHECK(param(plug, 1, "attack") == 0.3);
    };
    check_kept();
    Buffers b(64);
    for (int i = 0; i < 20; ++i) {
      EventList list;
      if (i >= 5) list.slot_value(0, 2, double(i) / 20.0);
      process(plug, 0, 0, list, b, 48000.0, 120.0, int64_t(i) * 64);
      check_kept();
    }
    CHECK(param(plug, 2, "offset") == doctest::Approx(0.9));
    EventList list;
    list.slot_value(0, 0, 0.8);
    process(plug, 0, 0, list, b, 48000.0, 120.0, 20 * 64);
    CHECK(param(plug, 0, "cutoff") == doctest::Approx(double(pmo::param_from_slot(info("filter", "cutoff"), 0.8f))));
    CHECK(param(plug, 1, "attack") == 0.3);
    plug.deactivate();
  }
}

TEST_CASE("plugin: a save during a Control Slot write keeps the latest value") {
  const std::string base = patch_text(kMixerPatch);
  Plugin plug;
  REQUIRE(plug.load_state(base));
  plug.activate(48000.0, 64);
  const auto* params = plug.ext<clap_plugin_params_t>(CLAP_EXT_PARAMS);
  for (int round = 0; round < 50; ++round) {
    std::atomic<bool> stop{false};
    std::atomic<int> writes{0};
    std::atomic<double> last_written{0.0};
    std::thread audio([&] {
      Buffers b(64);
      for (int i = 0; !stop.load(std::memory_order_relaxed); ++i) {
        EventList list;
        const double value = double((i % 997) + 1) / 1000.0;
        list.slot_value(0, 0, value);
        process(plug, 0, 0, list, b, 48000.0, 120.0, int64_t(i) * 64);
        last_written.store(value, std::memory_order_release);
        writes.fetch_add(1, std::memory_order_release);
      }
    });
    while (writes.load(std::memory_order_acquire) == 0) std::this_thread::yield();
    for (int s = 0; s < 20; ++s) {
      const std::string saved = plug.save_state();
      const auto j = nlohmann::json::parse(saved);
      double saved_param = 0.0;
      for (const auto& module : j.at("modules"))
        if (module.at("id") == 1) saved_param = module.at("params").at("offset").get<double>();
      if (!j.contains("clap_slots") || !j.at("clap_slots").contains("0")) continue;
      const double saved_slot = j.at("clap_slots").at("0").get<double>();
      CAPTURE(round);
      CAPTURE(s);
      CAPTURE(saved_slot);
      CAPTURE(saved_param);
      CHECK(std::abs(saved_param - (2.0 * saved_slot - 1.0)) < 1e-5);
    }
    stop.store(true, std::memory_order_release);
    audio.join();
    REQUIRE(writes.load(std::memory_order_acquire) > 0);
    const double final_written = last_written.load(std::memory_order_acquire);
    const std::string final_saved = plug.save_state();
    const auto j = nlohmann::json::parse(final_saved);
    double saved_param = 0.0;
    for (const auto& module : j.at("modules"))
      if (module.at("id") == 1) saved_param = module.at("params").at("offset").get<double>();
    double raw = 0.0;
    REQUIRE(params->get_value(plug.p, kSlotBase, &raw));
    CAPTURE(round);
    CAPTURE(final_written);
    CAPTURE(raw);
    CAPTURE(saved_param);
    CHECK(std::abs(saved_param - (2.0 * final_written - 1.0)) < 1e-5);
    CHECK(std::abs(raw - final_written) < 1e-5);
  }
  plug.deactivate();
}

TEST_CASE("plugin: saving 64 Control Slots while they are written loses no dirty flag") {
  nlohmann::json doc;
  doc["format"] = 1;
  doc["settings"] = {{"polyphony", 4}, {"block_size", 16}, {"seed", 3}, {"safety_limiter", false}};
  doc["modules"] = nlohmann::json::array();
  doc["cables"] = nlohmann::json::array();
  doc["exposed"] = nlohmann::json::array();
  for (uint32_t i = 0; i < 64; ++i) {
    doc["modules"].push_back({{"id", i + 1}, {"type", "vca"}, {"params", {{"gain", 0.5}}}, {"pos", {0, 0}}});
    doc["exposed"].push_back({{"module", i + 1}, {"param", "gain"}, {"slot", i}});
  }
  const std::string base = patch_text(doc.dump().c_str());
  Plugin plug;
  REQUIRE(plug.load_state(base));
  plug.activate(48000.0, 64);
  const auto* params = plug.ext<clap_plugin_params_t>(CLAP_EXT_PARAMS);
  const pmo::RegistryEntry* entry = pmo::Registry::global().find("vca");
  REQUIRE(entry != nullptr);
  const pmo::ParamInfo& info = entry->info->params[0];
  for (int round = 0; round < 50; ++round) {
    std::atomic<bool> stop{false};
    std::atomic<int> writes{0};
    std::thread audio([&] {
      Buffers b(64);
      for (int i = 0; !stop.load(std::memory_order_relaxed); ++i) {
        EventList list;
        const double value = double((i % 997) + 1) / 1000.0;
        for (int slot = 0; slot < 64; ++slot) list.slot_value(0, slot, value);
        process(plug, 0, 0, list, b, 48000.0, 120.0, int64_t(i) * 64);
        writes.fetch_add(1, std::memory_order_release);
      }
    });
    while (writes.load(std::memory_order_acquire) == 0) std::this_thread::yield();
    for (int s = 0; s < 100; ++s) CHECK_FALSE(plug.save_state().empty());
    stop.store(true, std::memory_order_release);
    audio.join();
    const auto saved = nlohmann::json::parse(plug.save_state());
    std::array<double, 64> saved_gain{};
    for (const auto& module : saved.at("modules")) {
      const uint32_t id = module.at("id").get<uint32_t>();
      if (id >= 1 && id <= 64) saved_gain[id - 1] = module.at("params").at("gain").get<double>();
    }
    for (uint32_t slot = 0; slot < 64; ++slot) {
      double raw = 0.0;
      REQUIRE(params->get_value(plug.p, kSlotBase + slot, &raw));
      const double want = double(pmo::param_from_slot(info, float(raw)));
      CAPTURE(round);
      CAPTURE(slot);
      CAPTURE(raw);
      CAPTURE(saved_gain[slot]);
      CHECK(std::abs(saved_gain[slot] - want) < 1e-5);
    }
  }
  plug.deactivate();
}

TEST_CASE("plugin: a glide-time state load keeps held notes sounding") {
  const char* base = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false,
                 "glide_time": 0.0},
    "modules": [{"id": 1, "type": "note_in"}, {"id": 2, "type": "audio_out"}],
    "cables": [
      {"from": {"module": 1, "outlet": "gate"}, "to": {"module": 2, "inlet": "left"}},
      {"from": {"module": 1, "outlet": "gate"}, "to": {"module": 2, "inlet": "right"}}
    ]
  })";
  Plugin plug;
  REQUIRE(plug.load_state(patch_text(base)));
  plug.activate(48000.0, 4096);
  Buffers b(1024);
  EventList on;
  on.note_on(0, 60, 0.8, 0, 1);
  process(plug, 1024, 0, on, b, 48000.0, 120.0, 0);
  CHECK(b.out_l[1023] == 1.0f);
  auto doc = nlohmann::json::parse(patch_text(base));
  doc["settings"]["glide_time"] = 0.05;
  REQUIRE(plug.load_state(doc.dump()));
  Buffers after(512);
  EventList none;
  const ProcessResult pr = process(plug, 512, 0, none, after, 48000.0, 120.0, 1024);
  CHECK(pr.ends.empty());
  for (size_t i = 0; i < 512; ++i) {
    CAPTURE(i);
    REQUIRE(after.out_l[i] == 1.0f);
    REQUIRE(after.out_r[i] == 1.0f);
  }
  plug.deactivate();
}

TEST_CASE("plugin: voice info reports Polyphony with overlapping notes and announces changes") {
  const char* a = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
    "modules": [{"id": 1, "type": "noise"}, {"id": 2, "type": "audio_out"}],
    "cables": [{"from": {"module": 1, "outlet": "out"}, "to": {"module": 2, "inlet": "left"}}]
  })";
  Plugin plug;
  REQUIRE(plug.load_state(a));
  plug.activate();
  auto* vi = plug.ext<clap_plugin_voice_info_t>(CLAP_EXT_VOICE_INFO);
  clap_voice_info_t info{};
  REQUIRE(vi->get(plug.p, &info));
  CHECK(info.voice_count == 4);
  CHECK(info.voice_capacity == 4);
  CHECK((info.flags & CLAP_VOICE_INFO_SUPPORTS_OVERLAPPING_NOTES) != 0);
  auto doc = nlohmann::json::parse(a);
  doc["settings"]["polyphony"] = 7;
  const int before = plug.host.voice_changes;
  REQUIRE(plug.load_state(doc.dump()));
  CHECK(plug.host.voice_changes > before);
  REQUIRE(vi->get(plug.p, &info));
  CHECK(info.voice_count == 7);
  CHECK(info.voice_capacity == 7);
}

TEST_CASE("plugin: Control Slot PARAM_VALUE ramps an Exposed Control over 5 ms from its event block") {
  const std::string state = patch_text(kMixerPatch);
  Plugin plug;
  REQUIRE(plug.load_state(state));
  plug.activate();
  constexpr size_t kFrames = 1200;
  Buffers b(kFrames);
  constexpr int kEventFrame = 80;
  constexpr int kLatency = 16;
  size_t at = 0;
  bool sent = false;
  while (at < kFrames) {
    const uint32_t n = uint32_t(std::min<size_t>(16, kFrames - at));
    EventList list;
    if (!sent && at <= size_t(kEventFrame) && size_t(kEventFrame) < at + n) {
      list.slot_value(uint32_t(size_t(kEventFrame) - at), 0, 0.75);
      sent = true;
    }
    process(plug, n, at, list, b, 48000.0, 120.0, int64_t(at));
    at += n;
  }
  REQUIRE(sent);
  for (int i = 0; i < kEventFrame + kLatency; ++i) {
    CAPTURE(i);
    REQUIRE(b.out_l[size_t(i)] == 0.0f);
  }
  for (int i = 0; i < 240; ++i) {
    const double want = 0.5 * double(i + 1) / 240.0;
    CAPTURE(i);
    CHECK(std::abs(double(b.out_l[size_t(kEventFrame + kLatency + i)]) - want) <= 1e-5);
  }
  for (size_t i = size_t(kEventFrame + kLatency + 239); i < kFrames; ++i) {
    CAPTURE(i);
    REQUIRE(std::abs(double(b.out_l[i]) - 0.5) <= 1e-6);
  }
}

namespace {
double vca_gain_slot(float gain) {
  const pmo::ModuleInfo& vca = *pmo::Registry::global().find("vca")->info;
  return double(pmo::slot_from_param(vca.params[0], gain));
}
double quarter_to_nothing() { return vca_gain_slot(0.0f) - vca_gain_slot(0.25f); }
}

TEST_CASE("plugin: PARAM_MOD changes one Voice and replaces global modulation") {
  const std::string state = patch_text(kNoteVcaPatch);
  constexpr double kRate = 48000.0;
  constexpr size_t kFrames = 2000;
  const std::string base = pmo::save_patch([&] {
    pmo::Patch p;
    REQUIRE(pmo::load_patch(kNoteVcaPatch, pmo::Registry::global(), p).ok);
    return p;
  }());
  {
    std::vector<std::pair<int, EventList>> ev;
    EventList notes;
    notes.note_on(0, 60, 0.8, 0, 1);
    notes.note_on(0, 64, 0.8, 0, 2);
    ev.push_back({0, notes});
    EventList mod;
    mod.param_mod(800, 0, quarter_to_nothing(), -1, -1, -1, 1);
    ev.push_back({800, mod});
    const RenderRun r = run_plugin(state, ev, kFrames, kRate, 16);
    REQUIRE(all_finite(r.l));
    CHECK(std::abs(double(r.l[700]) - 0.5) < 1e-5);
    CHECK(std::abs(double(r.l[800 + 16 + 239]) - 0.25) < 1e-5);
    for (size_t i = 1056; i < kFrames; ++i) {
      CAPTURE(i);
      REQUIRE(std::abs(double(r.l[i]) - 0.25) < 1e-5);
    }
  }
  {
    std::vector<std::pair<int, EventList>> ev;
    EventList notes;
    notes.note_on(0, 64, 0.8, 0, 2);
    ev.push_back({0, notes});
    const RenderRun r = run_plugin(state, ev, kFrames, kRate, 16);
    CHECK(std::abs(double(r.l[1600]) - 0.25) < 1e-5);
  }
  {
    std::vector<std::pair<int, EventList>> ev;
    EventList notes;
    notes.note_on(0, 60, 0.8, 0, 1);
    notes.note_on(0, 64, 0.8, 0, 2);
    ev.push_back({0, notes});
    EventList global;
    global.param_mod(400, 0, quarter_to_nothing());
    ev.push_back({400, global});
    EventList addressed;
    addressed.param_mod(800, 0, 0.0, -1, -1, -1, 1);
    ev.push_back({800, addressed});
    const RenderRun r = run_plugin(state, ev, kFrames, kRate, 16);
    CHECK(std::abs(double(r.l[700]) - 0.0) < 1e-5);
    CHECK(std::abs(double(r.l[1100]) - 0.25) < 1e-5);
    for (size_t i = 1060; i < kFrames; ++i) {
      CAPTURE(i);
      REQUIRE(std::abs(double(r.l[i]) - 0.25) < 1e-5);
    }
  }
}

TEST_CASE("plugin: PARAM_MOD wildcard addresses match as CLAP defines") {
  const std::string state = patch_text(kNoteVcaPatch);
  constexpr size_t kFrames = 1400;
  struct Addr {
    int port, channel, key, id;
    double tail;
  };
  const Addr cases[] = {
      {-1, 0, 60, 10, 0.25}, {0, -1, 60, 10, 0.25}, {0, 0, -1, 10, 0.25},
      {0, 0, 60, -1, 0.25},  {-1, -1, -1, 10, 0.25}, {0, 0, 60, 10, 0.25},
      {5, -1, -1, -1, 0.5},  {-1, 0, 60, 20, 0.5},   {-1, 1, 64, 10, 0.5},
      {-1, -1, -1, -1, 0.0},
  };
  for (const Addr& a : cases) {
    CAPTURE(a.port);
    CAPTURE(a.channel);
    CAPTURE(a.key);
    CAPTURE(a.id);
    std::vector<std::pair<int, EventList>> ev;
    EventList notes;
    notes.note_on(0, 60, 0.8, 0, 10);
    notes.note_on(0, 64, 0.8, 1, 20);
    ev.push_back({0, notes});
    EventList mod;
    mod.param_mod(800, 0, quarter_to_nothing(), a.port, a.channel, a.key, a.id);
    ev.push_back({800, mod});
    const RenderRun r = run_plugin(state, ev, kFrames, 48000.0, 16);
    CHECK(std::abs(double(r.l[1300]) - a.tail) < 1e-5);
  }
}

TEST_CASE("plugin: a Slot on a once-per-Patch Module ignores per-note modulation and uses global") {
  const std::string state = patch_text(kMixerPatch);
  {
    std::vector<std::pair<int, EventList>> ev;
    EventList mod;
    mod.param_mod(400, 0, -0.25, -1, -1, -1, 1);
    ev.push_back({400, mod});
    const RenderRun r = run_plugin(state, ev, 1400, 48000.0, 16);
    CHECK(std::abs(double(r.l[1300])) < 1e-5);
  }
  {
    std::vector<std::pair<int, EventList>> ev;
    EventList mod;
    mod.param_mod(400, 0, -0.25);
    ev.push_back({400, mod});
    const RenderRun r = run_plugin(state, ev, 1400, 48000.0, 16);
    CHECK(std::abs(double(r.l[1300]) - (-0.5)) < 1e-5);
  }
}

TEST_CASE("plugin: NOTE_END is sent exactly once for every host note") {
  const char* voice_patch = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
    "modules": [
      {"id": 1, "type": "note_in"},
      {"id": 2, "type": "voice_mix", "params": {"max_tail": 0.01}},
      {"id": 3, "type": "audio_out"}
    ],
    "cables": [
      {"from": {"module": 1, "outlet": "gate"}, "to": {"module": 2, "inlet": "left"}},
      {"from": {"module": 1, "outlet": "gate"}, "to": {"module": 2, "inlet": "right"}},
      {"from": {"module": 2, "outlet": "left"}, "to": {"module": 3, "inlet": "left"}},
      {"from": {"module": 2, "outlet": "right"}, "to": {"module": 3, "inlet": "right"}}
    ]
  })";
  auto check_ends = [&](const RenderRun& r, const std::vector<std::array<int, 4>>& sent) {
    REQUIRE(r.ends.size() == sent.size());
    std::multiset<std::array<int, 4>> got;
    for (const auto& e : r.ends) got.insert({e.port_index, e.channel, e.key, e.note_id});
    std::multiset<std::array<int, 4>> want(sent.begin(), sent.end());
    CHECK(got == want);
  };
  {
    std::vector<std::pair<int, EventList>> ev;
    EventList on;
    on.note_on(0, 60, 0.8, 0, 1);
    on.note_on(100, 64, 0.8, 1, 2);
    on.note_on(200, 67, 0.8, 2, 3);
    ev.push_back({0, on});
    EventList off;
    off.note_off(1000, 60, 0.5, 0, 1);
    off.note_off(1100, 64, 0.5, 1, 2);
    off.note_off(1200, 67, 0.5, 2, 3);
    ev.push_back({1000, off});
    const RenderRun r = run_plugin(patch_text(voice_patch), ev, 12000, 48000.0, 16);
    check_ends(r, {{0, 0, 60, 1}, {0, 1, 64, 2}, {0, 2, 67, 3}});
  }
  {
    std::vector<std::pair<int, EventList>> ev;
    EventList on;
    on.note_on(0, 72, 0.8, 0, 9);
    ev.push_back({0, on});
    EventList ch;
    ch.choke(64, 72, 0, 9);
    ev.push_back({64, ch});
    const RenderRun r = run_plugin(patch_text(voice_patch), ev, 2000, 48000.0, 16);
    check_ends(r, {{0, 0, 72, 9}});
  }
  {
    auto doc = nlohmann::json::parse(voice_patch);
    doc["settings"]["polyphony"] = 2;
    std::vector<std::pair<int, EventList>> ev;
    EventList on;
    on.note_on(0, 60, 0.8, 0, 1);
    on.note_on(0, 64, 0.8, 0, 2);
    on.note_on(0, 67, 0.8, 0, 3);
    ev.push_back({0, on});
    EventList off;
    off.note_off(500, 60, 0.5, 0, 1);
    off.note_off(500, 64, 0.5, 0, 2);
    off.note_off(500, 67, 0.5, 0, 3);
    ev.push_back({500, off});
    const RenderRun r = run_plugin(patch_text(doc.dump().c_str()), ev, 12000, 48000.0, 16);
    check_ends(r, {{0, 0, 60, 1}, {0, 0, 64, 2}, {0, 0, 67, 3}});
  }
  {
    auto doc = nlohmann::json::parse(voice_patch);
    doc["settings"]["polyphony"] = 1;
    doc["settings"]["mono"] = true;
    doc["settings"]["legato"] = true;
    std::vector<std::pair<int, EventList>> ev;
    EventList on;
    on.note_on(0, 60, 0.8, 0, 1);
    on.note_on(1000, 64, 0.8, 0, 2);
    ev.push_back({0, on});
    EventList off;
    off.note_off(3000, 64, 0.5, 0, 2);
    off.note_off(3000, 60, 0.5, 0, 1);
    ev.push_back({3000, off});
    const RenderRun r =
        run_plugin(patch_text(doc.dump().c_str()), ev, 16000, 48000.0, 16);
    check_ends(r, {{0, 0, 60, 1}, {0, 0, 64, 2}});
  }
}

TEST_CASE("plugin: note expressions drive Pitch, Pressure and Slide") {
  const char* pitch_patch = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
    "modules": [
      {"id": 1, "type": "note_in"},
      {"id": 2, "type": "audio_out"}
    ],
    "cables": [
      {"from": {"module": 1, "outlet": "pitch"}, "to": {"module": 2, "inlet": "left"}},
      {"from": {"module": 1, "outlet": "pressure"}, "to": {"module": 2, "inlet": "right"}}
    ]
  })";
  {
    std::vector<std::pair<int, EventList>> ev;
    EventList on;
    on.note_on(0, 60, 0.8, 0, 7);
    ev.push_back({0, on});
    EventList ex;
    ex.expr(320, CLAP_NOTE_EXPRESSION_TUNING, 2.5, 60, 0, 7);
    ex.expr(400, CLAP_NOTE_EXPRESSION_PRESSURE, 0.25, 60, 0, 7);
    ev.push_back({320, ex});
    const RenderRun r = run_plugin(patch_text(pitch_patch), ev, 1024, 48000.0, 16);
    CHECK(r.l[16 + 319] == 60.0f);
    CHECK(std::abs(double(r.l[16 + 320]) - 62.5) < 1e-5);
    CHECK(std::abs(double(r.l[16 + 500]) - 62.5) < 1e-5);
    CHECK(r.r[16 + 399] == 0.0f);
    CHECK(std::abs(double(r.r[16 + 400]) - 0.25 / 240.0) < 1e-5);
    CHECK(std::abs(double(r.r[16 + 500]) - 0.25 * 101.0 / 240.0) < 1e-5);
    CHECK(std::abs(double(r.r[16 + 639]) - 0.25) < 1e-5);
    CHECK(std::abs(double(r.r[16 + 640]) - 0.25) < 1e-5);
  }
  {
    const char* slide_patch = R"({
      "format": 1,
      "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
      "modules": [{"id": 1, "type": "note_in"}, {"id": 2, "type": "audio_out"}],
      "cables": [{"from": {"module": 1, "outlet": "slide"}, "to": {"module": 2, "inlet": "left"}}]
    })";
    std::vector<std::pair<int, EventList>> ev;
    EventList on;
    on.note_on(0, 60, 0.8, 0, 8);
    ev.push_back({0, on});
    EventList ex;
    ex.expr(300, CLAP_NOTE_EXPRESSION_BRIGHTNESS, 0.75, 60, 0, 8);
    ev.push_back({300, ex});
    const RenderRun r = run_plugin(patch_text(slide_patch), ev, 800, 48000.0, 16);
    CHECK(r.l[16 + 299] == 0.0f);
    CHECK(std::abs(double(r.l[16 + 300]) - 0.75 / 240.0) < 1e-5);
    CHECK(std::abs(double(r.l[16 + 539]) - 0.75) < 1e-5);
    CHECK(std::abs(double(r.l[16 + 540]) - 0.75) < 1e-5);
  }
}

TEST_CASE("plugin: MIDI notes, MPE bend and held controller state reach Note In") {
  const char* mpe_patch = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
    "modules": [
      {"id": 1, "type": "note_in"},
      {"id": 2, "type": "audio_out"}
    ],
    "cables": [
      {"from": {"module": 1, "outlet": "pitch"}, "to": {"module": 2, "inlet": "left"}},
      {"from": {"module": 1, "outlet": "gate"}, "to": {"module": 2, "inlet": "right"}}
    ]
  })";
  std::vector<std::pair<int, EventList>> ev;
  EventList m1;
  m1.midi(0, 0x90, 60, 100);
  ev.push_back({0, m1});
  EventList bend;
  bend.midi(200, 0xE0, 0x7F, 0x7F);
  ev.push_back({200, bend});
  EventList off;
  off.midi(500, 0x80, 60, 64);
  ev.push_back({500, off});
  const RenderRun r1 = run_plugin(patch_text(mpe_patch), ev, 900, 48000.0, 16);
  CHECK(r1.r[16 + 100] == 1.0f);
  CHECK(std::abs(double(r1.l[16 + 100]) - 60.0) < 1e-5);
  CHECK(std::abs(double(r1.l[16 + 300]) - (60.0 + 2.0 * 8191.0 / 8192.0)) < 1e-5);
  CHECK(r1.r[16 + 500] == 0.0f);

  std::vector<std::pair<int, EventList>> ev2;
  EventList pre;
  pre.midi(0, 0xE1, 0x7F, 0x7F);
  ev2.push_back({0, pre});
  EventList on;
  on.midi(100, 0x91, 60, 100);
  ev2.push_back({100, on});
  const RenderRun r2 = run_plugin(patch_text(mpe_patch), ev2, 500, 48000.0, 16, true);
  CHECK(std::abs(double(r2.l[16 + 101]) - (60.0 + 48.0 * 8191.0 / 8192.0)) < 1e-5);
}

TEST_CASE("plugin: plain MIDI channels 2-16 use a 2-semitone bend unless MPE is on") {
  const char* mpe_patch = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
    "modules": [
      {"id": 1, "type": "note_in"},
      {"id": 2, "type": "audio_out"}
    ],
    "cables": [
      {"from": {"module": 1, "outlet": "pitch"}, "to": {"module": 2, "inlet": "left"}},
      {"from": {"module": 1, "outlet": "gate"}, "to": {"module": 2, "inlet": "right"}}
    ]
  })";
  std::vector<std::pair<int, EventList>> ev;
  EventList pre;
  pre.midi(0, 0xE1, 0x7F, 0x7F);
  ev.push_back({0, pre});
  EventList on;
  on.midi(100, 0x91, 60, 100);
  ev.push_back({100, on});
  const RenderRun plain = run_plugin(patch_text(mpe_patch), ev, 500, 48000.0, 16);
  CHECK(std::abs(double(plain.l[16 + 101]) - (60.0 + 2.0 * 8191.0 / 8192.0)) < 1e-5);

  std::vector<std::pair<int, EventList>> ev_other;
  EventList other_bend;
  other_bend.midi(0, 0xE0, 0x7F, 0x7F);
  ev_other.push_back({0, other_bend});
  EventList on_two;
  on_two.midi(100, 0x91, 60, 100);
  ev_other.push_back({100, on_two});
  const RenderRun plain_two = run_plugin(patch_text(mpe_patch), ev_other, 500, 48000.0, 16);
  CHECK(std::abs(double(plain_two.l[16 + 101]) - 60.0) < 1e-5);

  const RenderRun mpe = run_plugin(patch_text(mpe_patch), ev, 500, 48000.0, 16, true);
  CHECK(std::abs(double(mpe.l[16 + 101]) - (60.0 + 48.0 * 8191.0 / 8192.0)) < 1e-5);
}

TEST_CASE("plugin: MPE Lower Zone bends and RPN 0 and 6 change the ranges exactly") {
  const char* mpe_patch = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
    "modules": [
      {"id": 1, "type": "note_in"},
      {"id": 2, "type": "audio_out"}
    ],
    "cables": [
      {"from": {"module": 1, "outlet": "pitch"}, "to": {"module": 2, "inlet": "left"}},
      {"from": {"module": 1, "outlet": "gate"}, "to": {"module": 2, "inlet": "right"}}
    ]
  })";
  const double max_bend = 8191.0 / 8192.0;
  {
    EventList e;
    e.midi(0, 0xE1, 0x7F, 0x7F);
    e.midi(100, 0x91, 60, 100);
    const RenderRun r = run_plugin(patch_text(mpe_patch), {{0, e}}, 400, 48000.0, 16, true);
    CHECK(std::abs(double(r.l[16 + 100]) - (60.0 + 48.0 * max_bend)) < 1e-5);
    CHECK(std::abs(double(r.l[16 + 101]) - (60.0 + 48.0 * max_bend)) < 1e-5);
  }
  {
    EventList e;
    e.midi(0, 0xE0, 0x7F, 0x7F);
    e.midi(100, 0x90, 60, 100);
    const RenderRun r = run_plugin(patch_text(mpe_patch), {{0, e}}, 400, 48000.0, 16, true);
    CHECK(std::abs(double(r.l[16 + 100]) - (60.0 + 2.0 * max_bend)) < 1e-5);
  }
  {
    EventList e;
    e.midi(0, 0xE0, 0x7F, 0x7F);
    e.midi(0, 0xE1, 0x7F, 0x7F);
    e.midi(100, 0x91, 60, 100);
    const RenderRun r = run_plugin(patch_text(mpe_patch), {{0, e}}, 400, 48000.0, 16, true);
    CHECK(std::abs(double(r.l[16 + 100]) - (60.0 + 50.0 * max_bend)) < 1e-5);
  }
  {
    EventList e;
    e.midi(0, 0xB1, 101, 0);
    e.midi(0, 0xB1, 100, 0);
    e.midi(0, 0xB1, 6, 12);
    e.midi(10, 0xE1, 0x7F, 0x7F);
    e.midi(100, 0x91, 60, 100);
    const RenderRun r = run_plugin(patch_text(mpe_patch), {{0, e}}, 400, 48000.0, 16, true);
    CHECK(std::abs(double(r.l[16 + 100]) - (60.0 + 12.0 * max_bend)) < 1e-5);
  }
  {
    EventList e;
    e.midi(0, 0xB1, 101, 0);
    e.midi(0, 0xB1, 100, 0);
    e.midi(0, 0xB1, 6, 7);
    e.midi(0, 0xB1, 38, 50);
    e.midi(10, 0xE1, 0x7F, 0x7F);
    e.midi(100, 0x91, 60, 100);
    const RenderRun r = run_plugin(patch_text(mpe_patch), {{0, e}}, 400, 48000.0, 16, true);
    CHECK(std::abs(double(r.l[16 + 100]) - (60.0 + 7.5 * max_bend)) < 1e-5);
  }
  {
    EventList e;
    e.midi(0, 0xB0, 101, 0);
    e.midi(0, 0xB0, 100, 6);
    e.midi(0, 0xB0, 6, 2);
    e.midi(10, 0xE1, 0x7F, 0x7F);
    e.midi(100, 0x91, 60, 100);
    const RenderRun r = run_plugin(patch_text(mpe_patch), {{0, e}}, 400, 48000.0, 16, true);
    CHECK(std::abs(double(r.l[16 + 100]) - (60.0 + 48.0 * max_bend)) < 1e-5);
  }
  {
    EventList e;
    e.midi(0, 0xB0, 101, 0);
    e.midi(0, 0xB0, 100, 6);
    e.midi(0, 0xB0, 6, 2);
    e.midi(10, 0xE3, 0x7F, 0x7F);
    e.midi(100, 0x93, 60, 100);
    const RenderRun r = run_plugin(patch_text(mpe_patch), {{0, e}}, 400, 48000.0, 16, true);
    CHECK(std::abs(double(r.l[16 + 100]) - (60.0 + 2.0 * max_bend)) < 1e-5);
  }
  {
    EventList e;
    e.midi(0, 0xB0, 101, 0);
    e.midi(0, 0xB0, 100, 6);
    e.midi(0, 0xB0, 6, 2);
    e.midi(0, 0xB0, 101, 0);
    e.midi(0, 0xB0, 100, 6);
    e.midi(0, 0xB0, 6, 15);
    e.midi(10, 0xE3, 0x7F, 0x7F);
    e.midi(100, 0x93, 60, 100);
    const RenderRun r = run_plugin(patch_text(mpe_patch), {{0, e}}, 400, 48000.0, 16, true);
    CHECK(std::abs(double(r.l[16 + 100]) - (60.0 + 48.0 * max_bend)) < 1e-5);
  }
}

TEST_CASE("plugin: RPN data entry is per RPN and ignores unselected or NRPN data") {
  const char* pitch_patch = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
    "modules": [{"id": 1, "type": "note_in"}, {"id": 2, "type": "audio_out"}],
    "cables": [{"from": {"module": 1, "outlet": "pitch"}, "to": {"module": 2, "inlet": "left"}}]
  })";
  const std::string state = patch_text(pitch_patch);
  auto check = [&](EventList& e, double want) {
    e.midi(10, 0xE0, 0x00, 0x00);
    e.midi(100, 0x90, 60, 100);
    const RenderRun r = run_plugin(state, {{0, e}}, 400, 48000.0, 16, true);
    CHECK(std::abs(double(r.l[16 + 100]) - want) < 1e-5);
    CHECK(std::abs(double(r.l[16 + 101]) - want) < 1e-5);
  };
  {
    EventList e;
    e.midi(0, 0xB0, 101, 0);
    e.midi(0, 0xB0, 100, 0);
    e.midi(0, 0xB0, 6, 7);
    e.midi(0, 0xB0, 38, 50);
    e.midi(0, 0xB0, 6, 12);
    check(e, 48.0);
  }
  {
    EventList e;
    e.midi(0, 0xB0, 100, 0);
    e.midi(0, 0xB0, 6, 12);
    check(e, 58.0);
  }
  {
    EventList e;
    e.midi(0, 0xB0, 101, 0);
    e.midi(0, 0xB0, 6, 12);
    check(e, 58.0);
  }
  {
    EventList e;
    e.midi(0, 0xB0, 101, 0);
    e.midi(0, 0xB0, 100, 0);
    e.midi(0, 0xB0, 6, 12);
    check(e, 48.0);
  }
  {
    EventList e;
    e.midi(0, 0xB0, 101, 0);
    e.midi(0, 0xB0, 100, 1);
    e.midi(0, 0xB0, 6, 64);
    e.midi(0, 0xB0, 38, 37);
    e.midi(0, 0xB0, 101, 0);
    e.midi(0, 0xB0, 100, 0);
    e.midi(0, 0xB0, 6, 12);
    check(e, 48.0);
  }
  {
    EventList e;
    e.midi(0, 0xB0, 101, 0);
    e.midi(0, 0xB0, 100, 0);
    e.midi(0, 0xB0, 38, 50);
    check(e, 57.5);
  }
  {
    EventList e;
    e.midi(0, 0xB0, 38, 0);
    check(e, 58.0);
  }
  {
    EventList e;
    e.midi(0, 0xB0, 6, 0);
    check(e, 58.0);
  }
  {
    EventList e;
    e.midi(0, 0xB0, 99, 0);
    e.midi(0, 0xB0, 98, 0);
    e.midi(0, 0xB0, 6, 0);
    e.midi(0, 0xB0, 38, 0);
    check(e, 58.0);
  }
  {
    EventList e;
    e.midi(0, 0xB0, 99, 64);
    e.midi(0, 0xB0, 98, 64);
    e.midi(0, 0xB0, 6, 64);
    check(e, 58.0);
  }
  {
    EventList e;
    e.midi(0, 0xB0, 101, 127);
    e.midi(0, 0xB0, 100, 127);
    e.midi(0, 0xB0, 6, 12);
    e.midi(0, 0xB0, 38, 50);
    check(e, 58.0);
  }
}

TEST_CASE("plugin: RPN 0 on a Member broadcasts to all Members") {
  const char* pitch_patch = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
    "modules": [{"id": 1, "type": "note_in"}, {"id": 2, "type": "audio_out"}],
    "cables": [{"from": {"module": 1, "outlet": "pitch"}, "to": {"module": 2, "inlet": "left"}}]
  })";
  EventList e;
  e.midi(0, 0xB1, 101, 0);
  e.midi(0, 0xB1, 100, 0);
  e.midi(0, 0xB1, 6, 24);
  e.midi(10, 0xE2, 0x00, 0x00);
  e.midi(100, 0x92, 60, 100);
  const RenderRun r =
      run_plugin(patch_text(pitch_patch), {{0, e}}, 400, 48000.0, 16, true);
  CHECK(std::abs(double(r.l[16 + 100]) - 36.0) < 1e-5);
}

TEST_CASE("plugin: RPN 6 resets custom ranges and only the Manager may send it") {
  const char* pitch_patch = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
    "modules": [{"id": 1, "type": "note_in"}, {"id": 2, "type": "audio_out"}],
    "cables": [{"from": {"module": 1, "outlet": "pitch"}, "to": {"module": 2, "inlet": "left"}}]
  })";
  const std::string state = patch_text(pitch_patch);
  auto pitch_of = [&](EventList& e, int channel) {
    e.midi(100, uint8_t(0x90 + channel), 60, 100);
    const RenderRun r = run_plugin(state, {{0, e}}, 400, 48000.0, 16, true);
    return double(r.l[16 + 100]);
  };
  {
    EventList e;
    e.midi(0, 0xB1, 101, 0);
    e.midi(0, 0xB1, 100, 0);
    e.midi(0, 0xB1, 6, 24);
    e.midi(0, 0xB2, 101, 0);
    e.midi(0, 0xB2, 100, 6);
    e.midi(0, 0xB2, 6, 2);
    e.midi(10, 0xE1, 0x00, 0x00);
    CHECK(std::abs(pitch_of(e, 1) - 36.0) < 1e-5);
  }
  {
    EventList e;
    e.midi(0, 0xB0, 101, 0);
    e.midi(0, 0xB0, 100, 0);
    e.midi(0, 0xB0, 6, 5);
    e.midi(0, 0xB1, 101, 0);
    e.midi(0, 0xB1, 100, 0);
    e.midi(0, 0xB1, 6, 24);
    e.midi(0, 0xB0, 101, 0);
    e.midi(0, 0xB0, 100, 6);
    e.midi(0, 0xB0, 6, 2);
    e.midi(10, 0xE0, 0x00, 0x00);
    CHECK(std::abs(pitch_of(e, 0) - 58.0) < 1e-5);
    EventList e2;
    e2.midi(0, 0xB0, 101, 0);
    e2.midi(0, 0xB0, 100, 0);
    e2.midi(0, 0xB0, 6, 5);
    e2.midi(0, 0xB1, 101, 0);
    e2.midi(0, 0xB1, 100, 0);
    e2.midi(0, 0xB1, 6, 24);
    e2.midi(0, 0xB0, 101, 0);
    e2.midi(0, 0xB0, 100, 6);
    e2.midi(0, 0xB0, 6, 2);
    e2.midi(10, 0xE1, 0x00, 0x00);
    CHECK(std::abs(pitch_of(e2, 1) - 12.0) < 1e-5);
    EventList e3;
    e3.midi(0, 0xB0, 101, 0);
    e3.midi(0, 0xB0, 100, 6);
    e3.midi(0, 0xB0, 6, 2);
    e3.midi(10, 0xE3, 0x00, 0x00);
    CHECK(std::abs(pitch_of(e3, 3) - 58.0) < 1e-5);
  }
}

TEST_CASE("plugin: RPN 0 updates a held note's pitch") {
  const char* pitch_patch = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
    "modules": [{"id": 1, "type": "note_in"}, {"id": 2, "type": "audio_out"}],
    "cables": [{"from": {"module": 1, "outlet": "pitch"}, "to": {"module": 2, "inlet": "left"}}]
  })";
  EventList e;
  e.midi(0, 0x90, 60, 100);
  e.midi(100, 0xE0, 0x00, 0x00);
  e.midi(200, 0xB0, 101, 0);
  e.midi(201, 0xB0, 100, 0);
  e.midi(202, 0xB0, 6, 12);
  const RenderRun r =
      run_plugin(patch_text(pitch_patch), {{0, e}}, 500, 48000.0, 16, true);
  CHECK(std::abs(double(r.l[16 + 99]) - 60.0) < 1e-5);
  CHECK(std::abs(double(r.l[16 + 100]) - 58.0) < 1e-5);
  CHECK(std::abs(double(r.l[16 + 201]) - 58.0) < 1e-5);
  CHECK(std::abs(double(r.l[16 + 202]) - 48.0) < 1e-5);
  CHECK(std::abs(double(r.l[16 + 300]) - 48.0) < 1e-5);
}

TEST_CASE("plugin: Manager bend is added only to Members") {
  const char* pitch_patch = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
    "modules": [{"id": 1, "type": "note_in"}, {"id": 2, "type": "audio_out"}],
    "cables": [{"from": {"module": 1, "outlet": "pitch"}, "to": {"module": 2, "inlet": "left"}}]
  })";
  const std::string state = patch_text(pitch_patch);
  auto pitch_of = [&](int channel) {
    EventList e;
    e.midi(0, 0xB0, 101, 0);
    e.midi(0, 0xB0, 100, 6);
    e.midi(0, 0xB0, 6, 2);
    e.midi(10, 0xE0, 0x00, 0x00);
    e.midi(100, uint8_t(0x90 + channel), 60, 100);
    const RenderRun r = run_plugin(state, {{0, e}}, 400, 48000.0, 16, true);
    return double(r.l[16 + 100]);
  };
  CHECK(std::abs(pitch_of(1) - 58.0) < 1e-5);
  CHECK(std::abs(pitch_of(2) - 58.0) < 1e-5);
  CHECK(std::abs(pitch_of(3) - 60.0) < 1e-5);
}

TEST_CASE("plugin: reset clears MIDI bend, pressure and RPN state") {
  const char* pitch_pressure_patch = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
    "modules": [{"id": 1, "type": "note_in"}, {"id": 2, "type": "audio_out"}],
    "cables": [
      {"from": {"module": 1, "outlet": "pitch"}, "to": {"module": 2, "inlet": "left"}},
      {"from": {"module": 1, "outlet": "pressure"}, "to": {"module": 2, "inlet": "right"}}
    ]
  })";
  const char* slide_patch = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
    "modules": [{"id": 1, "type": "note_in"}, {"id": 2, "type": "audio_out"}],
    "cables": [
      {"from": {"module": 1, "outlet": "slide"}, "to": {"module": 2, "inlet": "left"}}
    ]
  })";
  auto after_reset = [](const char* patch) {
    Plugin plug(true, "auv2");
    REQUIRE(plug.load_state(patch_text(patch)));
    plug.activate(48000.0, 4096);
    Buffers b(1024);
    EventList pre;
    pre.midi(0, 0xB0, 101, 0);
    pre.midi(0, 0xB0, 100, 0);
    pre.midi(0, 0xB0, 6, 12);
    pre.midi(0, 0xE0, 0x7F, 0x7F);
    pre.midi(0, 0xD0, 64, 0);
    pre.midi(0, 0xB0, 74, 100);
    process(plug, 16, 0, pre, b, 48000.0, 120.0, 0);
    plug.p->reset(plug.p);
    EventList on;
    on.midi(0, 0xE0, 0x00, 0x00);
    on.midi(0, 0x90, 60, 100);
    process(plug, 64, 100, on, b, 48000.0, 120.0, 100);
    plug.deactivate();
    return std::pair<double, double>{double(b.out_l[100 + 16]), double(b.out_r[100 + 16])};
  };
  const auto pitch_pressure = after_reset(pitch_pressure_patch);
  CHECK(std::abs(pitch_pressure.first - 58.0) < 1e-5);
  CHECK(std::abs(pitch_pressure.second) < 1e-5);
  const auto slide = after_reset(slide_patch);
  CHECK(std::abs(slide.first) < 1e-5);
}

TEST_CASE("plugin: MPE pre-note state is kept per channel and applies from the first sample") {
  const char* pitch_pressure = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
    "modules": [
      {"id": 1, "type": "note_in"},
      {"id": 2, "type": "audio_out"}
    ],
    "cables": [
      {"from": {"module": 1, "outlet": "pitch"}, "to": {"module": 2, "inlet": "left"}},
      {"from": {"module": 1, "outlet": "pressure"}, "to": {"module": 2, "inlet": "right"}}
    ]
  })";
  const double max_bend = 8191.0 / 8192.0;
  {
    EventList e;
    e.midi(0, 0xE1, 0x7F, 0x7F);
    e.midi(0, 0xD1, 64, 0);
    e.midi(0, 0xB1, 74, 100);
    e.midi(200, 0x91, 60, 100);
    const RenderRun r =
        run_plugin(patch_text(pitch_pressure), {{0, e}}, 800, 48000.0, 16, true);
    CHECK(std::abs(double(r.l[16 + 200]) - (60.0 + 48.0 * max_bend)) < 1e-5);
    CHECK(std::abs(double(r.l[16 + 201]) - (60.0 + 48.0 * max_bend)) < 1e-5);
    CHECK(std::abs(double(r.r[16 + 200]) - 64.0 / 127.0) < 1e-5);
    CHECK(std::abs(double(r.r[16 + 201]) - 64.0 / 127.0) < 1e-5);
  }
  {
    const char* slide_patch = R"({
      "format": 1,
      "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
      "modules": [{"id": 1, "type": "note_in"}, {"id": 2, "type": "audio_out"}],
      "cables": [
        {"from": {"module": 1, "outlet": "slide"}, "to": {"module": 2, "inlet": "left"}}
      ]
    })";
    EventList e;
    e.midi(0, 0xB2, 74, 100);
    e.midi(200, 0x92, 60, 100);
    const RenderRun r =
        run_plugin(patch_text(slide_patch), {{0, e}}, 800, 48000.0, 16, true);
    CHECK(std::abs(double(r.l[16 + 200]) - 100.0 / 127.0) < 1e-5);
    CHECK(std::abs(double(r.l[16 + 201]) - 100.0 / 127.0) < 1e-5);
  }
  {
    EventList e;
    e.midi(0, 0xE1, 0x7F, 0x7F);
    e.midi(0, 0xD1, 64, 0);
    e.midi(0, 0xE2, 0x00, 0x00);
    e.midi(0, 0xD2, 32, 0);
    e.midi(100, 0x91, 60, 100);
    e.midi(100, 0x92, 72, 100);
    e.midi(300, 0xD1, 127, 0);
    const RenderRun r =
        run_plugin(patch_text(pitch_pressure), {{0, e}}, 800, 48000.0, 16, true);
    const double pitch_sum = 60.0 + 48.0 * max_bend + 72.0 - 48.0;
    CHECK(std::abs(double(r.l[16 + 150]) - pitch_sum) < 1e-4);
    CHECK(std::abs(double(r.r[16 + 150]) - (64.0 + 32.0) / 127.0) < 1e-5);
    CHECK(std::abs(double(r.l[16 + 350]) - pitch_sum) < 1e-4);
    const double ramp_pressure =
        (64.0 + (127.0 - 64.0) * 51.0 / 240.0 + 32.0) / 127.0;
    CHECK(std::abs(double(r.r[16 + 350]) - ramp_pressure) < 1e-4);
    CHECK(std::abs(double(r.r[16 + 539]) - (127.0 + 32.0) / 127.0) < 1e-5);
  }
}

TEST_CASE("plugin: Channel 1 with MPE on behaves as a normal 2-semitone bend keyboard") {
  const char* mpe_patch = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
    "modules": [{"id": 1, "type": "note_in"}, {"id": 2, "type": "audio_out"}],
    "cables": [
      {"from": {"module": 1, "outlet": "pitch"}, "to": {"module": 2, "inlet": "left"}}
    ]
  })";
  const double max_bend = 8191.0 / 8192.0;
  EventList up;
  up.midi(0, 0xE0, 0x7F, 0x7F);
  up.midi(100, 0x90, 60, 100);
  const RenderRun r_up =
      run_plugin(patch_text(mpe_patch), {{0, up}}, 400, 48000.0, 16, true);
  CHECK(std::abs(double(r_up.l[16 + 100]) - (60.0 + 2.0 * max_bend)) < 1e-5);
  EventList down;
  down.midi(0, 0xE0, 0x00, 0x00);
  down.midi(100, 0x90, 60, 100);
  const RenderRun r_down =
      run_plugin(patch_text(mpe_patch), {{0, down}}, 400, 48000.0, 16, true);
  CHECK(std::abs(double(r_down.l[16 + 100]) - 58.0) < 1e-5);
}

TEST_CASE("plugin: MIDI Release Velocity reaches Note In at the note-off sample") {
  const char* patch = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
    "modules": [{"id": 1, "type": "note_in"}, {"id": 2, "type": "audio_out"}],
    "cables": [
      {"from": {"module": 1, "outlet": "release_velocity"}, "to": {"module": 2, "inlet": "left"}},
      {"from": {"module": 1, "outlet": "gate"}, "to": {"module": 2, "inlet": "right"}}
    ]
  })";
  EventList e;
  e.midi(0, 0x90, 60, 100);
  e.midi(100, 0x80, 60, 64);
  const RenderRun r = run_plugin(patch_text(patch), {{0, e}}, 400, 48000.0, 16);
  CHECK(r.l[16 + 99] == 0.0f);
  CHECK(std::abs(double(r.l[16 + 100]) - 64.0 / 127.0) < 1e-5);
  CHECK(r.r[16 + 99] == 1.0f);
  CHECK(r.r[16 + 100] == 0.0f);
}

TEST_CASE("plugin: NOTE_END events carry their real sample time") {
  const char* voice_patch = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
    "modules": [
      {"id": 1, "type": "note_in"},
      {"id": 2, "type": "voice_mix", "params": {"max_tail": 0.01}},
      {"id": 3, "type": "audio_out"}
    ],
    "cables": [
      {"from": {"module": 1, "outlet": "gate"}, "to": {"module": 2, "inlet": "left"}},
      {"from": {"module": 1, "outlet": "gate"}, "to": {"module": 2, "inlet": "right"}},
      {"from": {"module": 2, "outlet": "left"}, "to": {"module": 3, "inlet": "left"}},
      {"from": {"module": 2, "outlet": "right"}, "to": {"module": 3, "inlet": "right"}}
    ]
  })";
  {
    Plugin plug;
    REQUIRE(plug.load_state(patch_text(voice_patch)));
    plug.activate(48000.0, 4096);
    Buffers b(512);
    EventList list;
    list.note_on(0, 60, 0.8, 0, 1);
    list.choke(64, 60, 0, 1);
    const ProcessResult r = process(plug, 512, 0, list, b, 48000.0, 120.0, 0);
    REQUIRE(r.ends.size() == 1);
    CHECK(r.ends[0].header.time == 64);
    plug.deactivate();
  }
  {
    Plugin plug;
    REQUIRE(plug.load_state(patch_text(voice_patch)));
    plug.activate(48000.0, 4096);
    Buffers b(2048);
    EventList list;
    list.note_on(0, 60, 0.8, 0, 1);
    list.note_off(100, 60, 0.5, 0, 1);
    const ProcessResult r = process(plug, 2048, 0, list, b, 48000.0, 120.0, 0);
    REQUIRE(r.ends.size() == 1);
    INFO("NOTE_END time ", r.ends[0].header.time);
    CHECK(r.ends[0].header.time >= 580);
    CHECK(r.ends[0].header.time <= 600);
    plug.deactivate();
  }
}

TEST_CASE("plugin: reset clears Voices, Module state and delay tails") {
  {
    const char* gate_patch = R"({
      "format": 1,
      "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
      "modules": [{"id": 1, "type": "note_in"}, {"id": 2, "type": "audio_out"}],
      "cables": [
        {"from": {"module": 1, "outlet": "gate"}, "to": {"module": 2, "inlet": "left"}},
        {"from": {"module": 1, "outlet": "gate"}, "to": {"module": 2, "inlet": "right"}}
      ]
    })";
    Plugin plug;
    REQUIRE(plug.load_state(patch_text(gate_patch)));
    plug.activate(48000.0, 4096);
    Buffers b(256);
    EventList on;
    on.note_on(0, 60, 0.8, 0, 1);
    process(plug, 64, 0, on, b, 48000.0, 120.0, 0);
    CHECK(b.out_l[63] == 1.0f);
    plug.p->reset(plug.p);
    EventList none;
    process(plug, 64, 64, none, b, 48000.0, 120.0, 64);
    for (size_t i = 64; i < 128; ++i) CHECK(b.out_l[i] == 0.0f);
    EventList again;
    again.note_on(0, 64, 0.8, 0, 2);
    process(plug, 64, 128, again, b, 48000.0, 120.0, 128);
    CHECK(b.out_l[128 + 16 + 16] == 1.0f);
    plug.deactivate();
  }
  {
    const char* delay_patch = R"({
      "format": 1,
      "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
      "modules": [
        {"id": 1, "type": "audio_in"},
        {"id": 2, "type": "delay", "params": {"time": 0.01, "feedback": 0.8, "mix": 0.5}},
        {"id": 3, "type": "audio_out"}
      ],
      "cables": [
        {"from": {"module": 1, "outlet": "left"}, "to": {"module": 2, "inlet": "left"}},
        {"from": {"module": 1, "outlet": "right"}, "to": {"module": 2, "inlet": "right"}},
        {"from": {"module": 2, "outlet": "left"}, "to": {"module": 3, "inlet": "left"}},
        {"from": {"module": 2, "outlet": "right"}, "to": {"module": 3, "inlet": "right"}}
      ]
    })";
    Plugin plug;
    REQUIRE(plug.load_state(patch_text(delay_patch)));
    plug.activate(48000.0, 4096);
    Buffers b(1024);
    b.in_l[0] = 1.0f;
    b.in_r[0] = 1.0f;
    EventList none;
    process(plug, 1024, 0, none, b, 48000.0, 120.0, 0);
    bool tail = false;
    for (size_t i = 512; i < 1024; ++i)
      if (std::abs(double(b.out_l[i])) > 1e-4) tail = true;
    CHECK(tail);
    plug.p->reset(plug.p);
    Buffers quiet(256);
    process(plug, 128, 0, none, quiet, 48000.0, 120.0, 1024);
    for (size_t i = 0; i < 128; ++i) {
      CAPTURE(i);
      CHECK(quiet.out_l[i] == 0.0f);
      CHECK(quiet.out_r[i] == 0.0f);
    }
    plug.deactivate();
  }
}

TEST_CASE("plugin: per-note PARAM_MOD survives a live graph swap for sounding Voices") {
  const std::string base = patch_text(kNoteVcaPatch);
  auto doc = nlohmann::json::parse(base);
  doc["modules"].push_back({{"id", 9}, {"type", "vca"}});
  const std::string edited = doc.dump(2);
  Plugin plug;
  REQUIRE(plug.load_state(base));
  plug.activate(48000.0, 4096);
  Buffers b(2000);
  EventList notes;
  notes.note_on(0, 60, 0.8, 0, 1);
  notes.note_on(0, 64, 0.8, 0, 2);
  process(plug, 16, 0, notes, b, 48000.0, 120.0, 0);
  size_t at = 16;
  while (at < 400) {
    EventList none;
    process(plug, 16, at, none, b, 48000.0, 120.0, int64_t(at));
    at += 16;
  }
  {
    EventList mod;
    mod.param_mod(0, 0, quarter_to_nothing(), -1, -1, -1, 1);
    process(plug, 16, at, mod, b, 48000.0, 120.0, int64_t(at));
    at += 16;
  }
  while (at < 800) {
    EventList none;
    process(plug, 16, at, none, b, 48000.0, 120.0, int64_t(at));
    at += 16;
  }
  CHECK(std::abs(double(b.out_l[700]) - 0.25) < 1e-5);
  REQUIRE(plug.load_state(edited));
  while (at < 1600) {
    EventList none;
    process(plug, 16, at, none, b, 48000.0, 120.0, int64_t(at));
    at += 16;
  }
  for (size_t i = 900; i < 1600; ++i) {
    CAPTURE(i);
    REQUIRE(std::abs(double(b.out_l[i]) - 0.25) < 1e-5);
  }
  plug.deactivate();
}

TEST_CASE("plugin: saving during audio-thread Control Slot writes never loses the last value") {
  const std::string base = patch_text(kMixerPatch);
  Plugin plug;
  REQUIRE(plug.load_state(base));
  plug.activate(48000.0, 64);
  std::atomic<bool> stop{false};
  for (int round = 0; round < 1000; ++round) {
    stop.store(false, std::memory_order_relaxed);
    std::thread audio([&] {
      Buffers b(64);
      for (int i = 0; !stop.load(std::memory_order_relaxed); ++i) {
        EventList list;
        const double value = double((i % 997) + 1) / 1000.0;
        list.slot_value(0, 0, value);
        process(plug, 0, 0, list, b, 48000.0, 120.0, int64_t(i) * 64);
      }
    });
    for (int s = 0; s < 20; ++s) {
      const std::string saved = plug.save_state();
      CHECK_FALSE(saved.empty());
      const auto j = nlohmann::json::parse(saved);
      double saved_param = 0.0;
      for (const auto& module : j.at("modules"))
        if (module.at("id") == 1) saved_param = module.at("params").at("offset").get<double>();
      if (!j.contains("clap_slots") || !j.at("clap_slots").contains("0")) continue;
      const double saved_slot = j.at("clap_slots").at("0").get<double>();
      CAPTURE(round);
      CAPTURE(s);
      CAPTURE(saved_slot);
      CAPTURE(saved_param);
      CHECK(std::abs(saved_param - (2.0 * saved_slot - 1.0)) < 1e-5);
    }
    stop.store(true, std::memory_order_release);
    audio.join();
    const std::string final_state = plug.save_state();
    const auto j = nlohmann::json::parse(final_state);
    double saved_param = 0.0;
    for (const auto& module : j.at("modules"))
      if (module.at("id") == 1) saved_param = module.at("params").at("offset").get<double>();
    double raw = 0.0;
    const auto* params = plug.ext<clap_plugin_params_t>(CLAP_EXT_PARAMS);
    REQUIRE(params->get_value(plug.p, kSlotBase, &raw));
    CAPTURE(round);
    CAPTURE(raw);
    CAPTURE(saved_param);
    CHECK(std::abs(saved_param - (2.0 * raw - 1.0)) < 1e-5);
  }
  plug.deactivate();
}

TEST_CASE("plugin: live edits move a Module between per-Voice and once-per-Patch without a click") {
  const char* patch_a = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
    "modules": [
      {"id": 1, "type": "note_in"},
      {"id": 2, "type": "mixer", "params": {"offset": 0.25}},
      {"id": 3, "type": "vca"},
      {"id": 4, "type": "vca"},
      {"id": 5, "type": "audio_out"}
    ],
    "cables": [
      {"from": {"module": 1, "outlet": "gate"}, "to": {"module": 3, "param": "gain"}},
      {"from": {"module": 2, "outlet": "left"}, "to": {"module": 3, "inlet": "in"}},
      {"from": {"module": 3, "outlet": "out"}, "to": {"module": 5, "inlet": "left"}}
    ]
  })";
  const char* patch_b = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
    "modules": [
      {"id": 1, "type": "note_in"},
      {"id": 2, "type": "mixer", "params": {"offset": 0.25}},
      {"id": 3, "type": "vca"},
      {"id": 4, "type": "vca"},
      {"id": 5, "type": "audio_out"}
    ],
    "cables": [
      {"from": {"module": 1, "outlet": "gate"}, "to": {"module": 3, "param": "gain"}},
      {"from": {"module": 2, "outlet": "left"}, "to": {"module": 3, "inlet": "in"}},
      {"from": {"module": 2, "outlet": "left"}, "to": {"module": 4, "inlet": "in"}},
      {"from": {"module": 3, "outlet": "out"}, "to": {"module": 5, "inlet": "left"}}
    ]
  })";
  auto dump_of = [](const char* text) {
    pmo::Patch p;
    REQUIRE_MESSAGE(pmo::load_patch(text, pmo::Registry::global(), p).ok, "bad patch");
    pmo::CompileResult c = pmo::compile(p, pmo::Registry::global(), 48000.0);
    REQUIRE_MESSAGE(c.schedule != nullptr, c.error);
    return pmo::dump(*c.schedule);
  };
  CHECK(dump_of(patch_a).find("per-voice: 1 2 3") != std::string::npos);
  CHECK(dump_of(patch_b).find("per-voice: 1 3") != std::string::npos);
  CHECK(dump_of(patch_b).find("once-per-patch: 2 4") != std::string::npos);

  const std::string a = patch_text(patch_a);
  const std::string b = patch_text(patch_b);
  Plugin plug;
  REQUIRE(plug.load_state(a));
  plug.activate();
  constexpr size_t kFrames = 3008;
  Buffers buf(kFrames);
  size_t at = 0;
  EventList on;
  on.note_on(0, 60, 0.8, 0, 1);
  process(plug, 16, 0, on, buf, 48000.0, 120.0, 0);
  at = 16;
  while (at < 800) {
    EventList none;
    process(plug, 16, at, none, buf, 48000.0, 120.0, int64_t(at));
    at += 16;
  }
  const int restarts_before = plug.host.restarts;
  REQUIRE(plug.load_state(b));
  CHECK(plug.host.restarts == restarts_before);
  while (at < 1800) {
    EventList none;
    process(plug, 16, at, none, buf, 48000.0, 120.0, int64_t(at));
    at += 16;
  }
  REQUIRE(plug.load_state(a));
  CHECK(plug.host.restarts == restarts_before);
  while (at < kFrames) {
    EventList none;
    process(plug, 16, at, none, buf, 48000.0, 120.0, int64_t(at));
    at += 16;
  }
  plug.deactivate();
  REQUIRE(all_finite(buf.out_l));
  REQUIRE(all_finite(buf.out_r));
  for (size_t i = 64; i < kFrames; ++i) {
    CAPTURE(i);
    CHECK(std::abs(double(buf.out_l[i]) - 0.25) < 1e-5);
  }
  double max_step = 0.0;
  for (size_t i = 64; i < kFrames; ++i)
    max_step = std::max(max_step, std::abs(double(buf.out_l[i]) - double(buf.out_l[i - 1])));
  CHECK(max_step <= 0.001);
}

TEST_CASE("plugin: Safety Limiter setting in the Patch reaches Audio Out") {
  const char* base = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": %s},
    "modules": [
      {"id": 1, "type": "noise", "params": {"density": 0.0, "rate": 0.0, "seed": 99.0}},
      {"id": 2, "type": "mixer", "params": {"level1": 6.0, "pan1": 0.0}},
      {"id": 3, "type": "audio_out"}
    ],
    "cables": [
      {"from": {"module": 1, "outlet": "out"}, "to": {"module": 2, "inlet": "in1_l"}},
      {"from": {"module": 2, "outlet": "left"}, "to": {"module": 3, "inlet": "left"}}
    ]
  })";
  char on_buf[2048], off_buf[2048];
  std::snprintf(on_buf, sizeof(on_buf), base, "true");
  std::snprintf(off_buf, sizeof(off_buf), base, "false");
  const RenderRun on = run_plugin(patch_text(on_buf), {}, 4000, 48000.0, 16);
  const RenderRun off = run_plugin(patch_text(off_buf), {}, 4000, 48000.0, 16);
  auto peak = [](const std::vector<float>& x) {
    double p = 0.0;
    for (float v : x) p = std::max(p, std::abs(double(v)));
    return p;
  };
  CHECK(all_finite(on.l));
  CHECK(all_finite(off.l));
  CHECK(peak(on.l) <= 1.0);
  CHECK(peak(off.l) > 1.0);
}

TEST_CASE("plugin: reported latency matches a measured impulse for every rate class") {
  const char* patch = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "rate_class": "%s", "seed": 3, "safety_limiter": false},
    "modules": [
      {"id": 1, "type": "note_in"},
      {"id": 2, "type": "audio_out"}
    ],
    "cables": [
      {"from": {"module": 1, "outlet": "gate"}, "to": {"module": 2, "inlet": "left"}}
    ]
  })";
  for (const char* cls : {"eco", "normal", "high"}) {
    CAPTURE(cls);
    char buf[2048];
    std::snprintf(buf, sizeof(buf), patch, cls);
    Plugin plug;
    REQUIRE(plug.load_state(patch_text(buf)));
    plug.activate(48000.0);
    const uint32_t latency = plug.latency();
    Buffers b(4096);
    EventList on;
    on.note_on(0, 60, 0.8, 0, 1);
    process(plug, 4096, 0, on, b, 48000.0, 120.0, 0);
    double sum = 0.0, weighted = 0.0, previous = 0.0;
    for (size_t i = 0; i < b.out_l.size(); ++i) {
      const double d = double(b.out_l[i]) - previous;
      previous = b.out_l[i];
      sum += d;
      weighted += d * double(i);
    }
    REQUIRE(std::abs(sum - 1.0) < 1e-3);
    const double measured = weighted / sum;
    CAPTURE(latency);
    CAPTURE(measured);
    CHECK(std::abs(measured - double(latency)) <= 1.0);
  }
}

namespace {

std::string structural_state_patch(int mode) {
  char buf[4096];
  std::snprintf(buf, sizeof(buf), R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
    "modules": [
      {"id": 2, "type": "t57_probe", "params": {"mode": %d}},
      {"id": 3, "type": "audio_out"}
    ],
    "cables": [
      {"from": {"module": 2, "outlet": "state"}, "to": {"module": 3, "inlet": "left"}},
      {"from": {"module": 2, "outlet": "state"}, "to": {"module": 3, "inlet": "right"}}
    ],
    "exposed": [{"module": 2, "param": "mode", "slot": 0}]
  })",
                mode);
  return patch_text(buf);
}

const char* kStructuralSinePatch = R"({
  "format": 1,
  "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
  "modules": [
    {"id": 1, "type": "audio_in"},
    {"id": 2, "type": "t57_probe", "params": {"mode": 0}},
    {"id": 3, "type": "audio_out"}
  ],
  "cables": [
    {"from": {"module": 1, "outlet": "left"}, "to": {"module": 2, "inlet": "in"}},
    {"from": {"module": 2, "outlet": "out"}, "to": {"module": 3, "inlet": "left"}},
    {"from": {"module": 2, "outlet": "out"}, "to": {"module": 3, "inlet": "right"}}
  ],
  "exposed": [{"module": 2, "param": "mode", "slot": 0}]
})";

}

TEST_CASE("plugin: a structural Choice reports its prepared value after Control Slot and Patch load") {
  t57::prepares.store(0);
  t57::live.store(0);
  t57::last_prepared.store(-1);
  {
    Plugin plug;
    REQUIRE(plug.load_state(structural_state_patch(0)));
    plug.activate();
    CHECK(t57::prepares.load() == 1);
    CHECK(t57::last_prepared.load() == 0);
    CHECK(t57::live.load() == 1);
    Buffers b(4096);
    size_t at = 0;
    while (at < 256) {
      EventList none;
      process(plug, 16, at, none, b, 48000.0, 120.0, int64_t(at));
      at += 16;
    }
    CHECK(std::abs(double(b.out_l[at - 1])) < 1e-6);
    EventList slot;
    slot.slot_value(0, 0, 0.5);
    process(plug, 16, at, slot, b, 48000.0, 120.0, int64_t(at));
    at += 16;
    const long before_idle = t57::prepares.load();
    plug.main_thread();
    CHECK(t57::prepares.load() == before_idle + 1);
    CHECK(t57::last_prepared.load() == 1);
    while (at < 256 + 16 + 512) {
      EventList none;
      process(plug, 16, at, none, b, 48000.0, 120.0, int64_t(at));
      at += 16;
    }
    CHECK(std::abs(double(b.out_l[at - 1]) - 1.0) < 1e-4);
    CHECK(all_finite(b.out_l));
    CHECK(all_finite(b.out_r));
    const long before_load = t57::prepares.load();
    REQUIRE(plug.load_state(structural_state_patch(2)));
    CHECK(t57::prepares.load() == before_load + 1);
    CHECK(t57::last_prepared.load() == 2);
    while (at < 256 + 16 + 512 + 512) {
      EventList none;
      process(plug, 16, at, none, b, 48000.0, 120.0, int64_t(at));
      at += 16;
    }
    CHECK(std::abs(double(b.out_l[at - 1]) - 2.0) < 1e-4);
    plug.deactivate();
    CHECK(t57::live.load() == 0);
  }
  CHECK(t57::live.load() == 0);
}

TEST_CASE("plugin: a structural Choice swap has no output step with a steady sine input") {
  t57::prepares.store(0);
  t57::live.store(0);
  t57::last_prepared.store(-1);
  constexpr size_t kTotal = 3008;
  constexpr double kPi = 3.14159265358979323846;
  Plugin plug;
  REQUIRE(plug.load_state(patch_text(kStructuralSinePatch)));
  plug.activate();
  Buffers b(kTotal);
  for (size_t i = 0; i < kTotal; ++i) {
    const float v = float(0.08 * std::sin(2.0 * kPi * 20.0 * double(i) / 48000.0));
    b.in_l[i] = v;
    b.in_r[i] = v;
  }
  size_t at = 0;
  while (at < kTotal) {
    EventList events;
    if (at == 800) events.slot_value(0, 0, 1.0);
    process(plug, 16, at, events, b, 48000.0, 120.0, int64_t(at));
    if (at == 800) {
      plug.main_thread();
      CHECK(t57::last_prepared.load() == 2);
    }
    at += 16;
  }
  CHECK(all_finite(b.out_l));
  CHECK(all_finite(b.out_r));
  double max_step = 0.0;
  for (size_t i = 64; i < kTotal; ++i)
    max_step = std::max(max_step, std::abs(double(b.out_l[i]) - double(b.out_l[i - 1])));
  CAPTURE(max_step);
  CHECK(max_step <= 0.001);
  double sum = 0.0;
  for (size_t i = kTotal - 1000; i < kTotal; ++i) sum += double(b.out_l[i]) * b.out_l[i];
  CHECK(std::sqrt(sum / 1000.0) > 0.03);
  plug.deactivate();
  CHECK(t57::live.load() == 0);
}

TEST_CASE("plugin: pending structural requests coalesce to the latest value") {
  t57::prepares.store(0);
  t57::live.store(0);
  t57::last_prepared.store(-1);
  Plugin plug;
  REQUIRE(plug.load_state(structural_state_patch(0)));
  plug.activate();
  Buffers b(4096);
  size_t at = 0;
  while (at < 256) {
    EventList none;
    process(plug, 16, at, none, b, 48000.0, 120.0, int64_t(at));
    at += 16;
  }
  const long baseline = t57::prepares.load();
  for (int i = 0; i < 40; ++i) {
    EventList slot;
    const float value = i == 39 ? 1.0f : ((i % 3) == 0 ? 0.0f : (i % 3) == 1 ? 0.5f : 1.0f);
    slot.slot_value(0, 0, value);
    process(plug, 16, at, slot, b, 48000.0, 120.0, int64_t(at));
    at += 16;
  }
  CHECK(t57::prepares.load() == baseline);
  plug.main_thread();
  CHECK(t57::prepares.load() == baseline + 1);
  CHECK(t57::last_prepared.load() == 2);
  while (at < 256 + 640 + 512) {
    EventList none;
    process(plug, 16, at, none, b, 48000.0, 120.0, int64_t(at));
    at += 16;
  }
  CHECK(std::abs(double(b.out_l[at - 1]) - 2.0) < 1e-4);
  plug.deactivate();
  CHECK(t57::live.load() == 0);
}

TEST_CASE("plugin: rapid structural Choice toggling ends on the last value without leaking") {
  t57::prepares.store(0);
  t57::live.store(0);
  t57::last_prepared.store(-1);
  {
    Plugin plug;
    REQUIRE(plug.load_state(structural_state_patch(0)));
    plug.activate();
    constexpr size_t kTotal = 49024;
    Buffers b(kTotal);
    size_t at = 0;
    for (int i = 0; i < 100; ++i) {
      const size_t when = size_t(i) * 480;
      while (at < when) {
        EventList none;
        process(plug, 16, at, none, b, 48000.0, 120.0, int64_t(at));
        at += 16;
      }
      EventList slot;
      const float value = i == 99 ? 1.0f : ((i % 3) == 0 ? 0.0f : (i % 3) == 1 ? 0.5f : 1.0f);
      slot.slot_value(0, 0, value);
      process(plug, 16, at, slot, b, 48000.0, 120.0, int64_t(at));
      at += 16;
      plug.main_thread();
    }
    while (at < kTotal) {
      EventList none;
      process(plug, 16, at, none, b, 48000.0, 120.0, int64_t(at));
      at += 16;
      plug.main_thread();
    }
    CHECK(t57::last_prepared.load() == 2);
    CHECK(t57::live.load() == 1);
    CHECK(all_finite(b.out_l));
    CHECK(all_finite(b.out_r));
    CHECK(std::abs(double(b.out_l[at - 1]) - 2.0) < 1e-4);
    plug.deactivate();
    CHECK(t57::live.load() == 0);
  }
  CHECK(t57::live.load() == 0);
}

TEST_CASE("plugin: a structural request equal to the prepared value skips the recompile") {
  t57::tap.fill(0.0f);
  t57::prepares.store(0);
  t57::live.store(0);
  t57::last_prepared.store(-1);
  Plugin plug;
  REQUIRE(plug.load_state(patch_text(R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 64, "seed": 3, "safety_limiter": false},
    "modules": [
      {"id": 2, "type": "t57_rng", "params": {"mode": 1}},
      {"id": 4, "type": "t57_tap"},
      {"id": 3, "type": "audio_out"}
    ],
    "cables": [
      {"from": {"module": 2, "outlet": "out"}, "to": {"module": 4, "inlet": "in"}},
      {"from": {"module": 4, "outlet": "out"}, "to": {"module": 3, "inlet": "left"}},
      {"from": {"module": 4, "outlet": "out"}, "to": {"module": 3, "inlet": "right"}}
    ],
    "exposed": [{"module": 2, "param": "mode", "slot": 0}]
  })")));
  plug.activate();
  CHECK(t57::prepares.load() == 1);
  CHECK(t57::last_prepared.load() == 1);
  Buffers b(1024);
  EventList none;
  process(plug, 64, 0, none, b, 48000.0, 120.0, 0);
  process(plug, 64, 64, none, b, 48000.0, 120.0, 64);
  const float first = t57::tap[0];
  EventList slot;
  slot.slot_value(0, 0, 0.5);
  process(plug, 64, 128, slot, b, 48000.0, 120.0, 128);
  const long baseline = t57::prepares.load();
  plug.main_thread();
  CHECK(t57::prepares.load() == baseline);
  CHECK(t57::last_prepared.load() == 1);
  CHECK(t57::live.load() == 1);
  process(plug, 64, 192, none, b, 48000.0, 120.0, 192);
  process(plug, 64, 256, none, b, 48000.0, 120.0, 256);
  CHECK(std::abs(double(t57::tap[192]) - double(first)) > 1e-4);
  EventList different;
  different.slot_value(0, 0, 1.0);
  EventList same;
  same.slot_value(0, 0, 0.5);
  process(plug, 64, 320, different, b, 48000.0, 120.0, 320);
  process(plug, 64, 384, same, b, 48000.0, 120.0, 384);
  plug.main_thread();
  CHECK(t57::prepares.load() == baseline);
  CHECK(t57::last_prepared.load() == 1);
  CHECK(t57::live.load() == 1);
  process(plug, 64, 448, none, b, 48000.0, 120.0, 448);
  process(plug, 64, 512, none, b, 48000.0, 120.0, 512);
  CHECK(std::abs(double(t57::tap[448]) - double(first)) > 1e-4);
  plug.deactivate();
  CHECK(t57::live.load() == 0);
}

TEST_CASE("plugin: Bend to Pitch Off ignores MIDI and MPE pitch bends but keeps CLAP Tuning and the Pitch Bend Outlet") {
  const char* off_patch = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
    "modules": [
      {"id": 1, "type": "note_in", "params": {"bend_to_pitch": 0}},
      {"id": 2, "type": "audio_out"}
    ],
    "cables": [
      {"from": {"module": 1, "outlet": "pitch"}, "to": {"module": 2, "inlet": "left"}},
      {"from": {"module": 1, "outlet": "pitch_bend"}, "to": {"module": 2, "inlet": "right"}}
    ]
  })";
  const double max_bend = 8191.0 / 8192.0;
  {
    std::vector<std::pair<int, EventList>> events;
    EventList on;
    on.midi(0, 0x90, 60, 100);
    events.push_back({0, on});
    EventList bend;
    bend.midi(100, 0xE0, 0x7F, 0x7F);
    events.push_back({100, bend});
    EventList tune;
    tune.expr(200, CLAP_NOTE_EXPRESSION_TUNING, 2.5, 60, 0, -1);
    events.push_back({200, tune});
    const RenderRun r = run_plugin(patch_text(off_patch), events, 600, 48000.0, 16);
    CHECK(r.l[16 + 99] == 60.0f);
    CHECK(r.l[16 + 100] == 60.0f);
    CHECK(r.l[16 + 199] == 60.0f);
    CHECK(std::abs(double(r.l[16 + 200]) - 62.5) < 1e-5);
    CHECK(std::abs(double(r.l[16 + 400]) - 62.5) < 1e-5);
    CHECK(r.r[16 + 99] == 0.0f);
    CHECK(std::abs(double(r.r[16 + 100]) - max_bend / 240.0) < 1e-5);
    CHECK(std::abs(double(r.r[16 + 339]) - max_bend) < 1e-5);
  }
  {
    std::vector<std::pair<int, EventList>> events;
    EventList on;
    on.midi(0, 0x91, 64, 100);
    events.push_back({0, on});
    EventList bend;
    bend.midi(100, 0xE1, 0x7F, 0x7F);
    events.push_back({100, bend});
    EventList tune;
    tune.expr(200, CLAP_NOTE_EXPRESSION_TUNING, 1.5, 64, 1, -1);
    events.push_back({200, tune});
    const RenderRun r = run_plugin(patch_text(off_patch), events, 600, 48000.0, 16, true);
    CHECK(r.l[16 + 99] == 64.0f);
    CHECK(r.l[16 + 100] == 64.0f);
    CHECK(r.l[16 + 199] == 64.0f);
    CHECK(std::abs(double(r.l[16 + 200]) - 65.5) < 1e-5);
    CHECK(std::abs(double(r.l[16 + 400]) - 65.5) < 1e-5);
    CHECK(r.r[16 + 99] == 0.0f);
    CHECK(std::abs(double(r.r[16 + 100]) - max_bend / 240.0) < 1e-5);
    CHECK(std::abs(double(r.r[16 + 339]) - max_bend) < 1e-5);
  }
}

TEST_CASE("plugin: MIDI CC 1, CC 11 and CC 121 follow the note's channel and the MPE manager zone") {
  const char* patch_json = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
    "modules": [{"id": 1, "type": "note_in"}, {"id": 2, "type": "audio_out"}],
    "cables": [
      {"from": {"module": 1, "outlet": "mod_wheel"}, "to": {"module": 2, "inlet": "left"}},
      {"from": {"module": 1, "outlet": "expression"}, "to": {"module": 2, "inlet": "right"}}
    ]
  })";
  const std::string state = patch_text(patch_json);
  {
    std::vector<std::pair<int, EventList>> events;
    EventList on;
    on.midi(0, 0x90, 60, 100);
    events.push_back({0, on});
    EventList cc1;
    cc1.midi(100, 0xB0, 1, 64);
    events.push_back({100, cc1});
    EventList cc11;
    cc11.midi(200, 0xB0, 11, 32);
    events.push_back({200, cc11});
    EventList reset;
    reset.midi(500, 0xB0, 121, 0);
    events.push_back({500, reset});
    const RenderRun r = run_plugin(state, events, 900, 48000.0, 16);
    CHECK(r.l[16 + 0] == 0.0f);
    CHECK(r.r[16 + 0] == 1.0f);
    const double mod = 64.0 / 127.0;
    const double expr = 32.0 / 127.0;
    CHECK(std::abs(double(r.l[16 + 100]) - mod / 240.0) < 2e-5);
    CHECK(std::abs(double(r.l[16 + 340]) - mod) < 1e-5);
    CHECK(std::abs(double(r.r[16 + 200]) - (1.0 - (1.0 - expr) / 240.0)) < 2e-5);
    CHECK(std::abs(double(r.r[16 + 440]) - expr) < 1e-5);
    CHECK(std::abs(double(r.l[16 + 499]) - mod) < 1e-5);
    CHECK(std::abs(double(r.r[16 + 499]) - expr) < 1e-5);
    CHECK(std::abs(double(r.l[16 + 740])) < 1e-5);
    CHECK(std::abs(double(r.r[16 + 740]) - 1.0) < 1e-5);
  }
  {
    std::vector<std::pair<int, EventList>> events;
    EventList on;
    on.midi(0, 0x90, 60, 100);
    events.push_back({0, on});
    EventList other;
    other.midi(100, 0xB1, 1, 127);
    other.midi(100, 0xB1, 11, 0);
    events.push_back({100, other});
    const RenderRun r = run_plugin(state, events, 400, 48000.0, 16);
    for (int n : {0, 100, 200, 350}) {
      CAPTURE(n);
      CHECK(r.l[16 + n] == 0.0f);
      CHECK(r.r[16 + n] == 1.0f);
    }
  }
  {
    std::vector<std::pair<int, EventList>> events;
    EventList cc;
    cc.midi(0, 0xB0, 1, 64);
    cc.midi(0, 0xB0, 11, 64);
    events.push_back({0, cc});
    EventList on;
    on.midi(0, 0x91, 60, 100);
    on.midi(0, 0x92, 64, 100);
    events.push_back({0, on});
    EventList cc0;
    cc0.midi(300, 0xB0, 1, 0);
    events.push_back({300, cc0});
    EventList reset;
    reset.midi(600, 0xB0, 121, 0);
    events.push_back({600, reset});
    const RenderRun r = run_plugin(state, events, 1000, 48000.0, 16, true);
    const double v = 64.0 / 127.0;
    CHECK(std::abs(double(r.l[16 + 0]) - 2.0 * v) < 1e-4);
    CHECK(std::abs(double(r.r[16 + 0]) - 2.0 * v) < 1e-4);
    CHECK(std::abs(double(r.l[16 + 299]) - 2.0 * v) < 1e-5);
    CHECK(std::abs(double(r.l[16 + 540])) < 1e-5);
    CHECK(std::abs(double(r.l[16 + 750])) < 1e-5);
    CHECK(std::abs(double(r.l[16 + 900])) < 1e-5);
    CHECK(std::abs(double(r.r[16 + 599]) - 2.0 * v) < 1e-5);
    CHECK(std::abs(double(r.r[16 + 840]) - 2.0) < 1e-5);
    CHECK(std::abs(double(r.r[16 + 950]) - 2.0) < 1e-5);
  }
}

TEST_CASE("plugin: on-screen Pitch Bend, Mod Wheel and Expression share the MIDI path and stay out of Patch state") {
  const char* patch_json = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
    "modules": [{"id": 1, "type": "note_in"}, {"id": 2, "type": "audio_out"}],
    "cables": [
      {"from": {"module": 1, "outlet": "mod_wheel"}, "to": {"module": 2, "inlet": "left"}},
      {"from": {"module": 1, "outlet": "expression"}, "to": {"module": 2, "inlet": "right"}}
    ]
  })";
  const std::string state = patch_text(patch_json);
  Plugin plug;
  REQUIRE(plug.load_state(state));
  const std::string before_save = plug.save_state();
  plug.activate(48000.0, 16);
  const auto* probe = static_cast<const pmo_live_probe_t*>(
      plug.p->get_extension(plug.p, PMO_LIVE_PROBE_EXT));
  REQUIRE(probe != nullptr);
  REQUIRE(probe->set_controller != nullptr);
  REQUIRE(probe->release_controller != nullptr);
  REQUIRE(probe->controller_position != nullptr);
  CHECK(probe->controller_position(plug.p, 0) == 0.0f);
  CHECK(probe->controller_position(plug.p, 1) == 0.0f);
  CHECK(probe->controller_position(plug.p, 2) == 1.0f);
  constexpr size_t kTotal = 1920;
  constexpr uint32_t kChunk = 16;
  Buffers b(kTotal);
  std::vector<float> out_l(kTotal, 0.0f), out_r(kTotal, 0.0f);
  for (size_t at = 0; at < kTotal; at += kChunk) {
    EventList events;
    if (at == 0) {
      auto* e = events.add<clap_event_note>(CLAP_EVENT_NOTE_ON, 0);
      e->note_id = -1;
      e->port_index = 0;
      e->channel = 0;
      e->key = 60;
      e->velocity = 0.8;
    }
    if (at == 320) {
      auto* e = events.add<clap_event_midi>(CLAP_EVENT_MIDI, 0);
      e->port_index = 0;
      e->data[0] = 0xB0;
      e->data[1] = 1;
      e->data[2] = 64;
    }
    if (at == 64) probe->set_controller(plug.p, 1, 0.25f);
    if (at == 800) probe->set_controller(plug.p, 1, 0.75f);
    if (at == 1120) probe->set_controller(plug.p, 2, 0.4f);
    if (at == 1200) probe->release_controller(plug.p, 2);
    process(plug, kChunk, at, events, b, 48000.0, 120.0, int64_t(at));
    std::copy(b.out_l.begin() + long(at), b.out_l.begin() + long(at + kChunk), out_l.begin() + long(at));
    std::copy(b.out_r.begin() + long(at), b.out_r.begin() + long(at + kChunk), out_r.begin() + long(at));
    if (at == 64 + 16) CHECK(std::abs(probe->controller_position(plug.p, 1) - 0.25f) < 1e-7f);
    if (at == 128) CHECK(std::abs(probe->controller_position(plug.p, 1) - 0.25f) < 1e-7f);
    if (at == 320 + 16)
      CHECK(std::abs(probe->controller_position(plug.p, 1) - float(64.0 / 127.0)) < 1e-6f);
    if (at == 800 + 16) CHECK(std::abs(probe->controller_position(plug.p, 1) - 0.75f) < 1e-7f);
    if (at == 1120 + 16) CHECK(std::abs(probe->controller_position(plug.p, 2) - 0.4f) < 1e-7f);
    if (at == 1200 + 16) CHECK(std::abs(probe->controller_position(plug.p, 2) - 0.4f) < 1e-7f);
  }
  for (int n : {0, 1, 63}) {
    CAPTURE(n);
    CHECK(out_l[16 + n] == 0.0f);
    CHECK(out_r[16 + n] == 1.0f);
  }
  CHECK(std::abs(double(out_l[16 + 64]) - 0.25 / 240.0) < 2e-5);
  CHECK(std::abs(double(out_l[16 + 303]) - 0.25) < 1e-5);
  CHECK(std::abs(double(out_l[16 + 319]) - 0.25) < 1e-5);
  CHECK(std::abs(double(out_l[16 + 320]) -
                 (0.25 + (64.0 / 127.0 - 0.25) / 240.0)) < 2e-5);
  CHECK(std::abs(double(out_l[16 + 560]) - 64.0 / 127.0) < 1e-5);
  CHECK(std::abs(double(out_l[16 + 799]) - 64.0 / 127.0) < 1e-5);
  CHECK(std::abs(double(out_l[16 + 800]) -
                 (64.0 / 127.0 + (0.75 - 64.0 / 127.0) / 240.0)) < 2e-5);
  CHECK(std::abs(double(out_l[16 + 1040]) - 0.75) < 1e-5);
  CHECK(std::abs(double(out_r[16 + 1119]) - 1.0) < 1e-5);
  CHECK(std::abs(double(out_r[16 + 1120]) - (1.0 - 0.6 / 240.0)) < 2e-5);
  CHECK(std::abs(double(out_r[16 + 1360]) - 0.4) < 1e-5);
  CHECK(std::abs(double(out_r[16 + 1500]) - 0.4) < 1e-5);
  CHECK(plug.save_state() == before_save);
  plug.deactivate();
  {
    const char* bend_patch = R"({
      "format": 1,
      "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
      "modules": [
        {"id": 1, "type": "note_in", "params": {"bend_to_pitch": 0}},
        {"id": 2, "type": "audio_out"}
      ],
      "cables": [
        {"from": {"module": 1, "outlet": "pitch_bend"}, "to": {"module": 2, "inlet": "left"}},
        {"from": {"module": 1, "outlet": "pitch"}, "to": {"module": 2, "inlet": "right"}}
      ]
    })";
    Plugin bp;
    REQUIRE(bp.load_state(patch_text(bend_patch)));
    bp.activate(48000.0, 16);
    const auto* p = static_cast<const pmo_live_probe_t*>(
        bp.p->get_extension(bp.p, PMO_LIVE_PROBE_EXT));
    REQUIRE(p != nullptr);
    Buffers bb(960);
    std::vector<float> l(960), r(960);
    for (size_t at = 0; at < 960; at += 16) {
      EventList events;
      if (at == 0) {
        auto* e = events.add<clap_event_note>(CLAP_EVENT_NOTE_ON, 0);
        e->note_id = -1;
        e->port_index = 0;
        e->channel = 0;
        e->key = 60;
        e->velocity = 0.8;
      }
      if (at == 64) p->set_controller(bp.p, 0, 0.5f);
      if (at == 400) p->release_controller(bp.p, 0);
      if (at == 704) {
        auto* e = events.add<clap_event_midi>(CLAP_EVENT_MIDI, 0);
        e->port_index = 0;
        e->data[0] = 0xE0;
        e->data[1] = 0x7F;
        e->data[2] = 0x7F;
      }
      process(bp, 16, at, events, bb, 48000.0, 120.0, int64_t(at));
      std::copy(bb.out_l.begin() + long(at), bb.out_l.begin() + long(at + 16), l.begin() + long(at));
      std::copy(bb.out_r.begin() + long(at), bb.out_r.begin() + long(at + 16), r.begin() + long(at));
      if (at == 64 + 16) CHECK(std::abs(p->controller_position(bp.p, 0) - 0.5f) < 1e-7f);
      if (at == 400 + 16) CHECK(p->controller_position(bp.p, 0) == 0.0f);
      if (at == 704 + 16)
        CHECK(std::abs(p->controller_position(bp.p, 0) - float(8191.0 / 8192.0)) < 1e-6f);
    }
    CHECK(std::abs(double(l[16 + 303]) - 0.5) < 1e-5);
    CHECK(std::abs(double(l[16 + 399]) - 0.5) < 1e-5);
    CHECK(std::abs(double(l[16 + 400]) - (0.5 - 0.5 / 240.0)) < 2e-5);
    CHECK(std::abs(double(l[16 + 639])) < 1e-5);
    CHECK(std::abs(double(l[16 + 703])) < 1e-5);
    CHECK(std::abs(double(l[16 + 704]) - (8191.0 / 8192.0) / 240.0) < 2e-5);
    CHECK(std::abs(double(l[16 + 943]) - 8191.0 / 8192.0) < 1e-5);
    for (int n : {0, 100, 303, 639, 943}) {
      CAPTURE(n);
      CHECK(r[16 + n] == 60.0f);
    }
    bp.deactivate();
    Plugin fresh;
    REQUIRE(fresh.load_state(before_save));
    fresh.activate(48000.0, 16);
    const auto* fp = static_cast<const pmo_live_probe_t*>(
        fresh.p->get_extension(fresh.p, PMO_LIVE_PROBE_EXT));
    REQUIRE(fp != nullptr);
    CHECK(fp->controller_position(fresh.p, 0) == 0.0f);
    CHECK(fp->controller_position(fresh.p, 1) == 0.0f);
    CHECK(fp->controller_position(fresh.p, 2) == 1.0f);
    fresh.deactivate();
  }
}

TEST_CASE("plugin: with MPE off, on-screen controllers reach every channel for sounding and later notes") {
  const char* mod_expr_patch = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
    "modules": [{"id": 1, "type": "note_in"}, {"id": 2, "type": "audio_out"}],
    "cables": [
      {"from": {"module": 1, "outlet": "mod_wheel"}, "to": {"module": 2, "inlet": "left"}},
      {"from": {"module": 1, "outlet": "expression"}, "to": {"module": 2, "inlet": "right"}}
    ]
  })";
  const char* bend_patch = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
    "modules": [{"id": 1, "type": "note_in"}, {"id": 2, "type": "audio_out"}],
    "cables": [
      {"from": {"module": 1, "outlet": "pitch_bend"}, "to": {"module": 2, "inlet": "left"}},
      {"from": {"module": 1, "outlet": "pitch"}, "to": {"module": 2, "inlet": "right"}}
    ]
  })";
  struct Case {
    int channel = 0;
    int control = 0;
    bool later_note = false;
  };
  std::vector<Case> cases;
  for (int channel : {0, 1, 15})
    for (int control : {0, 1, 2})
      for (bool later_note : {false, true}) cases.push_back({channel, control, later_note});
  for (const Case& c : cases) {
    CAPTURE(c.channel);
    CAPTURE(c.control);
    CAPTURE(c.later_note);
    const bool bend = c.control == 0;
    const float target = c.control == 0 ? 0.5f : c.control == 1 ? 0.25f : 0.4f;
    Plugin plug;
    REQUIRE(plug.load_state(patch_text(bend ? bend_patch : mod_expr_patch)));
    plug.activate(48000.0, 16);
    const auto* probe = static_cast<const pmo_live_probe_t*>(
        plug.p->get_extension(plug.p, PMO_LIVE_PROBE_EXT));
    REQUIRE(probe != nullptr);
    constexpr size_t kTotal = 1024;
    constexpr uint32_t kChunk = 16;
    Buffers b(kTotal);
    std::vector<float> out_l(kTotal, 0.0f), out_r(kTotal, 0.0f);
    for (size_t at = 0; at < kTotal; at += kChunk) {
      EventList events;
      if (at == 0) {
        auto* midi = events.add<clap_event_midi>(CLAP_EVENT_MIDI, 0);
        midi->port_index = 0;
        if (bend) {
          midi->data[0] = uint8_t(0xE0 + c.channel);
          midi->data[1] = 0x7F;
          midi->data[2] = 0x7F;
        } else {
          midi->data[0] = uint8_t(0xB0 + c.channel);
          midi->data[1] = c.control == 1 ? 1 : 11;
          midi->data[2] = 127;
        }
        if (!c.later_note) {
          auto* note = events.add<clap_event_note>(CLAP_EVENT_NOTE_ON, 0);
          note->note_id = -1;
          note->port_index = 0;
          note->channel = int16_t(c.channel);
          note->key = 60;
          note->velocity = 0.8;
        }
      }
      if (c.later_note && at == 512) {
        auto* note = events.add<clap_event_note>(CLAP_EVENT_NOTE_ON, 0);
        note->note_id = -1;
        note->port_index = 0;
        note->channel = int16_t(c.channel);
        note->key = 64;
        note->velocity = 0.8;
      }
      if (at == 64) probe->set_controller(plug.p, c.control, target);
      process(plug, kChunk, at, events, b, 48000.0, 120.0, int64_t(at));
      std::copy(b.out_l.begin() + long(at), b.out_l.begin() + long(at + kChunk),
                out_l.begin() + long(at));
      std::copy(b.out_r.begin() + long(at), b.out_r.begin() + long(at + kChunk),
                out_r.begin() + long(at));
    }
    CHECK(std::abs(probe->controller_position(plug.p, c.control) - target) < 1e-6f);
    if (bend) {
      CHECK(std::abs(double(out_l[kTotal - 1]) - double(target)) < 1e-5);
      const double key = c.later_note ? 64.0 : 60.0;
      CHECK(std::abs(double(out_r[kTotal - 1]) - (key + 2.0 * double(target))) < 1e-4);
    } else if (c.control == 1) {
      CHECK(std::abs(double(out_l[kTotal - 1]) - double(target)) < 1e-5);
      CHECK(std::abs(double(out_r[kTotal - 1]) - 1.0) < 1e-5);
    } else {
      CHECK(std::abs(double(out_l[kTotal - 1])) < 1e-5);
      CHECK(std::abs(double(out_r[kTotal - 1]) - double(target)) < 1e-5);
    }
    plug.deactivate();
  }
}

TEST_CASE("plugin: a full live Parameter buffer keeps the latest on-screen values for the next block") {
  const char* mod_expr_patch = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
    "modules": [
      {"id": 1, "type": "note_in"},
      {"id": 2, "type": "audio_out"},
      {"id": 3, "type": "vca", "params": {"gain": 0}}
    ],
    "cables": [
      {"from": {"module": 1, "outlet": "mod_wheel"}, "to": {"module": 2, "inlet": "left"}},
      {"from": {"module": 1, "outlet": "expression"}, "to": {"module": 2, "inlet": "right"}}
    ]
  })";
  const char* bend_patch = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
    "modules": [
      {"id": 1, "type": "note_in"},
      {"id": 2, "type": "audio_out"},
      {"id": 3, "type": "vca", "params": {"gain": 0}}
    ],
    "cables": [
      {"from": {"module": 1, "outlet": "pitch_bend"}, "to": {"module": 2, "inlet": "left"}},
      {"from": {"module": 1, "outlet": "pitch"}, "to": {"module": 2, "inlet": "right"}}
    ]
  })";
  auto run = [&](bool bend) {
    CAPTURE(bend);
    Plugin plug;
    REQUIRE(plug.load_state(patch_text(bend ? bend_patch : mod_expr_patch)));
    plug.activate(48000.0, 16);
    const auto* probe = static_cast<const pmo_live_probe_t*>(
        plug.p->get_extension(plug.p, PMO_LIVE_PROBE_EXT));
    REQUIRE(probe != nullptr);
    REQUIRE(probe->edit_param != nullptr);
    constexpr size_t kTotal = 1024;
    constexpr uint32_t kChunk = 16;
    Buffers b(kTotal);
    std::vector<float> out_l(kTotal, 0.0f), out_r(kTotal, 0.0f);
    for (size_t at = 0; at < kTotal; at += kChunk) {
      EventList events;
      if (at == 0) {
        auto* note = events.add<clap_event_note>(CLAP_EVENT_NOTE_ON, 0);
        note->note_id = -1;
        note->port_index = 0;
        note->channel = 0;
        note->key = 60;
        note->velocity = 0.8;
      }
      if (at == 16) {
        for (int i = 0; i < 128; ++i)
          REQUIRE(probe->edit_param(plug.p, 3, "gain", double(i) / 256.0));
        probe->set_controller(plug.p, 0, 0.5f);
        probe->set_controller(plug.p, 1, 0.25f);
        probe->set_controller(plug.p, 2, 0.4f);
      }
      if (at == 32) probe->set_controller(plug.p, 1, 0.7f);
      process(plug, kChunk, at, events, b, 48000.0, 120.0, int64_t(at));
      std::copy(b.out_l.begin() + long(at), b.out_l.begin() + long(at + kChunk),
                out_l.begin() + long(at));
      std::copy(b.out_r.begin() + long(at), b.out_r.begin() + long(at + kChunk),
                out_r.begin() + long(at));
      if (at == 16) {
        CHECK(probe->controller_position(plug.p, 0) == 0.0f);
        CHECK(probe->controller_position(plug.p, 1) == 0.0f);
        CHECK(probe->controller_position(plug.p, 2) == 1.0f);
      }
      if (at == 32) {
        CHECK(std::abs(probe->controller_position(plug.p, 0) - 0.5f) < 1e-6f);
        CHECK(std::abs(probe->controller_position(plug.p, 1) - 0.7f) < 1e-6f);
        CHECK(std::abs(probe->controller_position(plug.p, 2) - 0.4f) < 1e-6f);
      }
    }
    if (bend) {
      CHECK(std::abs(double(out_l[kTotal - 1]) - 0.5) < 1e-5);
      CHECK(std::abs(double(out_r[kTotal - 1]) - 61.0) < 1e-4);
    } else {
      CHECK(std::abs(double(out_l[kTotal - 1]) - 0.7) < 1e-5);
      CHECK(std::abs(double(out_r[kTotal - 1]) - 0.4) < 1e-5);
    }
    plug.deactivate();
  };
  run(false);
  run(true);
}

TEST_CASE("plugin: MIDI moves cancel pending on-screen values per control") {
  const char* mod_expr_patch = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
    "modules": [
      {"id": 1, "type": "note_in"},
      {"id": 2, "type": "audio_out"},
      {"id": 3, "type": "vca", "params": {"gain": 0}}
    ],
    "cables": [
      {"from": {"module": 1, "outlet": "mod_wheel"}, "to": {"module": 2, "inlet": "left"}},
      {"from": {"module": 1, "outlet": "expression"}, "to": {"module": 2, "inlet": "right"}}
    ]
  })";
  const char* bend_patch = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
    "modules": [
      {"id": 1, "type": "note_in"},
      {"id": 2, "type": "audio_out"},
      {"id": 3, "type": "vca", "params": {"gain": 0}}
    ],
    "cables": [
      {"from": {"module": 1, "outlet": "pitch_bend"}, "to": {"module": 2, "inlet": "left"}},
      {"from": {"module": 1, "outlet": "pitch"}, "to": {"module": 2, "inlet": "right"}}
    ]
  })";
  auto run = [&](int control) {
    CAPTURE(control);
    const bool bend = control == 0;
    Plugin plug;
    REQUIRE(plug.load_state(patch_text(bend ? bend_patch : mod_expr_patch)));
    plug.activate(48000.0, 16);
    const auto* probe = static_cast<const pmo_live_probe_t*>(
        plug.p->get_extension(plug.p, PMO_LIVE_PROBE_EXT));
    REQUIRE(probe != nullptr);
    constexpr size_t kTotal = 1024;
    constexpr uint32_t kChunk = 16;
    Buffers b(kTotal);
    std::vector<float> out_l(kTotal, 0.0f), out_r(kTotal, 0.0f);
    for (size_t at = 0; at < kTotal; at += kChunk) {
      EventList events;
      if (at == 0) {
        auto* note = events.add<clap_event_note>(CLAP_EVENT_NOTE_ON, 0);
        note->note_id = -1;
        note->port_index = 0;
        note->channel = 0;
        note->key = 60;
        note->velocity = 0.8;
      }
      if (at == 16) {
        for (int i = 0; i < 128; ++i)
          REQUIRE(probe->edit_param(plug.p, 3, "gain", double(i) / 256.0));
        probe->set_controller(plug.p, 0, 0.5f);
        probe->set_controller(plug.p, 1, 0.25f);
        probe->set_controller(plug.p, 2, 0.4f);
        auto* midi = events.add<clap_event_midi>(CLAP_EVENT_MIDI, 0);
        midi->port_index = 0;
        if (control == 0) {
          midi->data[0] = 0xE0;
          midi->data[1] = 0x7F;
          midi->data[2] = 0x7F;
        } else {
          midi->data[0] = 0xB0;
          midi->data[1] = control == 1 ? 1 : 11;
          midi->data[2] = 127;
        }
      }
      process(plug, kChunk, at, events, b, 48000.0, 120.0, int64_t(at));
      std::copy(b.out_l.begin() + long(at), b.out_l.begin() + long(at + kChunk),
                out_l.begin() + long(at));
      std::copy(b.out_r.begin() + long(at), b.out_r.begin() + long(at + kChunk),
                out_r.begin() + long(at));
    }
    const double max_bend = 8191.0 / 8192.0;
    const double midi_value = control == 0 ? max_bend : 1.0;
    CHECK(std::abs(double(probe->controller_position(plug.p, control)) - midi_value) < 1e-6);
    if (control == 1) {
      CHECK(std::abs(probe->controller_position(plug.p, 0) - 0.5f) < 1e-6f);
      CHECK(std::abs(probe->controller_position(plug.p, 2) - 0.4f) < 1e-6f);
      CHECK(std::abs(double(out_l[kTotal - 1]) - 1.0) < 1e-5);
      CHECK(std::abs(double(out_r[kTotal - 1]) - 0.4) < 1e-5);
    } else if (control == 2) {
      CHECK(std::abs(probe->controller_position(plug.p, 0) - 0.5f) < 1e-6f);
      CHECK(std::abs(probe->controller_position(plug.p, 1) - 0.25f) < 1e-6f);
      CHECK(std::abs(double(out_l[kTotal - 1]) - 0.25) < 1e-5);
      CHECK(std::abs(double(out_r[kTotal - 1]) - 1.0) < 1e-5);
    } else {
      CHECK(std::abs(probe->controller_position(plug.p, 1) - 0.25f) < 1e-6f);
      CHECK(std::abs(probe->controller_position(plug.p, 2) - 0.4f) < 1e-6f);
      CHECK(std::abs(double(out_l[kTotal - 1]) - max_bend) < 1e-5);
      CHECK(std::abs(double(out_r[kTotal - 1]) - (60.0 + 2.0 * max_bend)) < 1e-4);
    }
    plug.deactivate();
  };
  for (int control : {0, 1, 2}) run(control);
}

TEST_CASE("plugin: another channel's MIDI move cancels only its pending bits") {
  const char* mod_expr_patch = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
    "modules": [
      {"id": 1, "type": "note_in"},
      {"id": 2, "type": "audio_out"},
      {"id": 3, "type": "vca", "params": {"gain": 0}}
    ],
    "cables": [
      {"from": {"module": 1, "outlet": "mod_wheel"}, "to": {"module": 2, "inlet": "left"}},
      {"from": {"module": 1, "outlet": "expression"}, "to": {"module": 2, "inlet": "right"}}
    ]
  })";
  const char* bend_patch = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
    "modules": [
      {"id": 1, "type": "note_in"},
      {"id": 2, "type": "audio_out"},
      {"id": 3, "type": "vca", "params": {"gain": 0}}
    ],
    "cables": [
      {"from": {"module": 1, "outlet": "pitch_bend"}, "to": {"module": 2, "inlet": "left"}},
      {"from": {"module": 1, "outlet": "pitch"}, "to": {"module": 2, "inlet": "right"}}
    ]
  })";
  auto run = [&](int control) {
    CAPTURE(control);
    const bool bend = control == 0;
    Plugin plug;
    REQUIRE(plug.load_state(patch_text(bend ? bend_patch : mod_expr_patch)));
    plug.activate(48000.0, 16);
    const auto* probe = static_cast<const pmo_live_probe_t*>(
        plug.p->get_extension(plug.p, PMO_LIVE_PROBE_EXT));
    REQUIRE(probe != nullptr);
    constexpr size_t kTotal = 1024;
    constexpr uint32_t kChunk = 16;
    Buffers b(kTotal);
    std::vector<float> out_l(kTotal, 0.0f), out_r(kTotal, 0.0f);
    for (size_t at = 0; at < kTotal; at += kChunk) {
      EventList events;
      if (at == 0) {
        for (int channel : {0, 1}) {
          auto* note = events.add<clap_event_note>(CLAP_EVENT_NOTE_ON, 0);
          note->note_id = -1;
          note->port_index = 0;
          note->channel = int16_t(channel);
          note->key = channel == 0 ? 60 : 64;
          note->velocity = 0.8;
        }
      }
      if (at == 16) {
        for (int i = 0; i < 128; ++i)
          REQUIRE(probe->edit_param(plug.p, 3, "gain", double(i) / 256.0));
        probe->set_controller(plug.p, 0, 0.5f);
        probe->set_controller(plug.p, 1, 0.25f);
        probe->set_controller(plug.p, 2, 0.4f);
        auto* midi = events.add<clap_event_midi>(CLAP_EVENT_MIDI, 0);
        midi->port_index = 0;
        if (control == 0) {
          midi->data[0] = 0xE1;
          midi->data[1] = 0x7F;
          midi->data[2] = 0x7F;
        } else {
          midi->data[0] = 0xB1;
          midi->data[1] = control == 1 ? 1 : 11;
          midi->data[2] = 127;
        }
      }
      process(plug, kChunk, at, events, b, 48000.0, 120.0, int64_t(at));
      std::copy(b.out_l.begin() + long(at), b.out_l.begin() + long(at + kChunk),
                out_l.begin() + long(at));
      std::copy(b.out_r.begin() + long(at), b.out_r.begin() + long(at + kChunk),
                out_r.begin() + long(at));
    }
    const double max_bend = 8191.0 / 8192.0;
    const double midi_value = control == 0 ? max_bend : 1.0;
    CHECK(std::abs(double(probe->controller_position(plug.p, control)) - midi_value) < 1e-6);
    if (control == 1) {
      CHECK(std::abs(double(out_l[kTotal - 1]) - 1.25) < 1e-4);
      CHECK(std::abs(double(out_r[kTotal - 1]) - 0.8) < 1e-4);
      CHECK(std::abs(probe->controller_position(plug.p, 2) - 0.4f) < 1e-6f);
    } else if (control == 2) {
      CHECK(std::abs(double(out_r[kTotal - 1]) - 1.4) < 1e-4);
      CHECK(std::abs(double(out_l[kTotal - 1]) - 0.5) < 1e-4);
      CHECK(std::abs(probe->controller_position(plug.p, 1) - 0.25f) < 1e-6f);
    } else {
      CHECK(std::abs(double(out_l[kTotal - 1]) - (0.5 + max_bend)) < 1e-4);
      CHECK(std::abs(double(out_r[kTotal - 1]) - (125.0 + 2.0 * max_bend)) < 1e-3);
      CHECK(std::abs(probe->controller_position(plug.p, 1) - 0.25f) < 1e-6f);
    }
    plug.deactivate();
  };
  for (int control : {0, 1, 2}) run(control);
}

TEST_CASE("plugin: CC 121 clears pending on-screen bits on its channels") {
  const char* mod_expr_patch = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
    "modules": [
      {"id": 1, "type": "note_in"},
      {"id": 2, "type": "audio_out"},
      {"id": 3, "type": "vca", "params": {"gain": 0}}
    ],
    "cables": [
      {"from": {"module": 1, "outlet": "mod_wheel"}, "to": {"module": 2, "inlet": "left"}},
      {"from": {"module": 1, "outlet": "expression"}, "to": {"module": 2, "inlet": "right"}}
    ]
  })";
  const char* bend_patch = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
    "modules": [
      {"id": 1, "type": "note_in"},
      {"id": 2, "type": "audio_out"},
      {"id": 3, "type": "vca", "params": {"gain": 0}}
    ],
    "cables": [
      {"from": {"module": 1, "outlet": "pitch_bend"}, "to": {"module": 2, "inlet": "left"}},
      {"from": {"module": 1, "outlet": "pitch"}, "to": {"module": 2, "inlet": "right"}}
    ]
  })";
  auto run = [&](bool bend) {
    CAPTURE(bend);
    Plugin plug;
    REQUIRE(plug.load_state(patch_text(bend ? bend_patch : mod_expr_patch)));
    plug.activate(48000.0, 16);
    const auto* probe = static_cast<const pmo_live_probe_t*>(
        plug.p->get_extension(plug.p, PMO_LIVE_PROBE_EXT));
    REQUIRE(probe != nullptr);
    constexpr size_t kTotal = 1024;
    constexpr uint32_t kChunk = 16;
    Buffers b(kTotal);
    std::vector<float> out_l(kTotal, 0.0f), out_r(kTotal, 0.0f);
    for (size_t at = 0; at < kTotal; at += kChunk) {
      EventList events;
      if (at == 0) {
        auto* note = events.add<clap_event_note>(CLAP_EVENT_NOTE_ON, 0);
        note->note_id = -1;
        note->port_index = 0;
        note->channel = 0;
        note->key = 60;
        note->velocity = 0.8;
      }
      if (at == 16) {
        for (int i = 0; i < 128; ++i)
          REQUIRE(probe->edit_param(plug.p, 3, "gain", double(i) / 256.0));
        probe->set_controller(plug.p, 0, 0.5f);
        probe->set_controller(plug.p, 1, 0.25f);
        probe->set_controller(plug.p, 2, 0.4f);
        auto* midi = events.add<clap_event_midi>(CLAP_EVENT_MIDI, 0);
        midi->port_index = 0;
        midi->data[0] = 0xB0;
        midi->data[1] = 121;
        midi->data[2] = 0;
      }
      process(plug, kChunk, at, events, b, 48000.0, 120.0, int64_t(at));
      std::copy(b.out_l.begin() + long(at), b.out_l.begin() + long(at + kChunk),
                out_l.begin() + long(at));
      std::copy(b.out_r.begin() + long(at), b.out_r.begin() + long(at + kChunk),
                out_r.begin() + long(at));
    }
    CHECK(probe->controller_position(plug.p, 0) == 0.0f);
    CHECK(probe->controller_position(plug.p, 1) == 0.0f);
    CHECK(probe->controller_position(plug.p, 2) == 1.0f);
    if (bend) {
      CHECK(std::abs(double(out_l[kTotal - 1])) < 1e-5);
      CHECK(std::abs(double(out_r[kTotal - 1]) - 60.0) < 1e-4);
    } else {
      CHECK(std::abs(double(out_l[kTotal - 1])) < 1e-5);
      CHECK(std::abs(double(out_r[kTotal - 1]) - 1.0) < 1e-5);
    }
    plug.deactivate();
  };
  run(false);
  run(true);
}

TEST_CASE("plugin: MPE on-screen pending values reach the zone and ordinary channels and manager MIDI wins in its zone") {
  const char* patch_json = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
    "modules": [
      {"id": 1, "type": "note_in"},
      {"id": 2, "type": "audio_out"},
      {"id": 3, "type": "vca", "params": {"gain": 0}}
    ],
    "cables": [
      {"from": {"module": 1, "outlet": "mod_wheel"}, "to": {"module": 2, "inlet": "left"}},
      {"from": {"module": 1, "outlet": "expression"}, "to": {"module": 2, "inlet": "right"}}
    ]
  })";
  auto run = [&](bool manager_midi) {
    CAPTURE(manager_midi);
    Plugin plug(true, "auv2");
    REQUIRE(plug.load_state(patch_text(patch_json)));
    plug.activate(48000.0, 16);
    const auto* probe = static_cast<const pmo_live_probe_t*>(
        plug.p->get_extension(plug.p, PMO_LIVE_PROBE_EXT));
    REQUIRE(probe != nullptr);
    constexpr size_t kTotal = 1024;
    constexpr uint32_t kChunk = 16;
    Buffers b(kTotal);
    std::vector<float> out_l(kTotal, 0.0f), out_r(kTotal, 0.0f);
    for (size_t at = 0; at < kTotal; at += kChunk) {
      EventList events;
      if (at == 0) {
        auto* cc = events.add<clap_event_midi>(CLAP_EVENT_MIDI, 0);
        cc->port_index = 0;
        cc->data[0] = 0xB0;
        cc->data[1] = 101;
        cc->data[2] = 0;
        cc = events.add<clap_event_midi>(CLAP_EVENT_MIDI, 0);
        cc->port_index = 0;
        cc->data[0] = 0xB0;
        cc->data[1] = 100;
        cc->data[2] = 6;
        cc = events.add<clap_event_midi>(CLAP_EVENT_MIDI, 0);
        cc->port_index = 0;
        cc->data[0] = 0xB0;
        cc->data[1] = 6;
        cc->data[2] = 2;
        for (int channel : {1, 3}) {
          auto* note = events.add<clap_event_note>(CLAP_EVENT_NOTE_ON, 0);
          note->note_id = -1;
          note->port_index = 0;
          note->channel = int16_t(channel);
          note->key = channel == 1 ? 60 : 67;
          note->velocity = 0.8;
        }
      }
      if (at == 16) {
        for (int i = 0; i < 128; ++i)
          REQUIRE(probe->edit_param(plug.p, 3, "gain", double(i) / 256.0));
        probe->set_controller(plug.p, 0, 0.5f);
        probe->set_controller(plug.p, 1, 0.25f);
        probe->set_controller(plug.p, 2, 0.4f);
        if (manager_midi) {
          auto* midi = events.add<clap_event_midi>(CLAP_EVENT_MIDI, 0);
          midi->port_index = 0;
          midi->data[0] = 0xB0;
          midi->data[1] = 1;
          midi->data[2] = 127;
        }
      }
      process(plug, kChunk, at, events, b, 48000.0, 120.0, int64_t(at));
      std::copy(b.out_l.begin() + long(at), b.out_l.begin() + long(at + kChunk),
                out_l.begin() + long(at));
      std::copy(b.out_r.begin() + long(at), b.out_r.begin() + long(at + kChunk),
                out_r.begin() + long(at));
    }
    if (manager_midi) {
      CHECK(std::abs(double(out_l[kTotal - 1]) - 1.25) < 1e-4);
      CHECK(std::abs(double(out_r[kTotal - 1]) - 0.8) < 1e-4);
      CHECK(std::abs(probe->controller_position(plug.p, 1) - 1.0f) < 1e-6f);
      CHECK(std::abs(probe->controller_position(plug.p, 2) - 0.4f) < 1e-6f);
    } else {
      CHECK(std::abs(double(out_l[kTotal - 1]) - 0.5) < 1e-4);
      CHECK(std::abs(double(out_r[kTotal - 1]) - 0.8) < 1e-4);
      CHECK(std::abs(probe->controller_position(plug.p, 1) - 0.25f) < 1e-6f);
      CHECK(std::abs(probe->controller_position(plug.p, 2) - 0.4f) < 1e-6f);
      CHECK(std::abs(probe->controller_position(plug.p, 0) - 0.5f) < 1e-6f);
    }
    plug.deactivate();
  };
  run(false);
  run(true);
}

TEST_CASE("plugin: loading state while an on-screen value is pending keeps it pending") {
  const char* patch_json = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
    "modules": [
      {"id": 1, "type": "note_in"},
      {"id": 2, "type": "audio_out"},
      {"id": 3, "type": "vca", "params": {"gain": 0}}
    ],
    "cables": [
      {"from": {"module": 1, "outlet": "mod_wheel"}, "to": {"module": 2, "inlet": "left"}},
      {"from": {"module": 1, "outlet": "expression"}, "to": {"module": 2, "inlet": "right"}}
    ]
  })";
  const std::string state = patch_text(patch_json);
  Plugin plug;
  REQUIRE(plug.load_state(state));
  plug.activate(48000.0, 16);
  const auto* probe = static_cast<const pmo_live_probe_t*>(
      plug.p->get_extension(plug.p, PMO_LIVE_PROBE_EXT));
  REQUIRE(probe != nullptr);
  constexpr size_t kTotal = 1024;
  constexpr uint32_t kChunk = 16;
  Buffers b(kTotal);
  std::vector<float> out_l(kTotal, 0.0f), out_r(kTotal, 0.0f);
  for (size_t at = 0; at < kTotal; at += kChunk) {
    EventList events;
    if (at == 0) {
      auto* note = events.add<clap_event_note>(CLAP_EVENT_NOTE_ON, 0);
      note->note_id = -1;
      note->port_index = 0;
      note->channel = 0;
      note->key = 60;
      note->velocity = 0.8;
    }
    if (at == 16) {
      for (int i = 0; i < 128; ++i)
        REQUIRE(probe->edit_param(plug.p, 3, "gain", double(i) / 256.0));
      probe->set_controller(plug.p, 0, 0.5f);
      probe->set_controller(plug.p, 1, 0.25f);
      probe->set_controller(plug.p, 2, 0.4f);
    }
    if (at == 32) {
      CHECK(probe->controller_position(plug.p, 1) == 0.0f);
      REQUIRE(plug.load_state(state));
    }
    process(plug, kChunk, at, events, b, 48000.0, 120.0, int64_t(at));
    std::copy(b.out_l.begin() + long(at), b.out_l.begin() + long(at + kChunk),
              out_l.begin() + long(at));
    std::copy(b.out_r.begin() + long(at), b.out_r.begin() + long(at + kChunk),
              out_r.begin() + long(at));
  }
  CHECK(std::abs(probe->controller_position(plug.p, 0) - 0.5f) < 1e-6f);
  CHECK(std::abs(probe->controller_position(plug.p, 1) - 0.25f) < 1e-6f);
  CHECK(std::abs(probe->controller_position(plug.p, 2) - 0.4f) < 1e-6f);
  CHECK(std::abs(double(out_l[kTotal - 1]) - 0.25) < 1e-4);
  CHECK(std::abs(double(out_r[kTotal - 1]) - 0.4) < 1e-4);
  plug.deactivate();
}

TEST_CASE("plugin: a long stream of live Parameter edits does not starve pending controllers") {
  const char* patch_json = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
    "modules": [
      {"id": 1, "type": "note_in"},
      {"id": 2, "type": "audio_out"},
      {"id": 3, "type": "vca", "params": {"gain": 0}}
    ],
    "cables": [
      {"from": {"module": 1, "outlet": "mod_wheel"}, "to": {"module": 2, "inlet": "left"}},
      {"from": {"module": 1, "outlet": "expression"}, "to": {"module": 2, "inlet": "right"}}
    ]
  })";
  Plugin plug;
  REQUIRE(plug.load_state(patch_text(patch_json)));
  plug.activate(48000.0, 16);
  const auto* probe = static_cast<const pmo_live_probe_t*>(
      plug.p->get_extension(plug.p, PMO_LIVE_PROBE_EXT));
  REQUIRE(probe != nullptr);
  constexpr size_t kTotal = 1024;
  constexpr uint32_t kChunk = 16;
  Buffers b(kTotal);
  std::vector<float> out_l(kTotal, 0.0f), out_r(kTotal, 0.0f);
  int found_at = -1;
  bool streaming = true;
  for (size_t at = 0; at < kTotal; at += kChunk) {
    EventList events;
    if (at == 0) {
      auto* note = events.add<clap_event_note>(CLAP_EVENT_NOTE_ON, 0);
      note->note_id = -1;
      note->port_index = 0;
      note->channel = 0;
      note->key = 60;
      note->velocity = 0.8;
    }
    if (at == 16) probe->set_controller(plug.p, 1, 0.25f);
    if (at == 32) probe->set_controller(plug.p, 1, 0.7f);
    if (streaming && at >= 16 && at <= 128) {
      for (int i = 0; i < 128; ++i)
        REQUIRE(probe->edit_param(plug.p, 3, "gain", double((at + size_t(i)) % 256) / 256.0));
    }
    process(plug, kChunk, at, events, b, 48000.0, 120.0, int64_t(at));
    std::copy(b.out_l.begin() + long(at), b.out_l.begin() + long(at + kChunk),
              out_l.begin() + long(at));
    std::copy(b.out_r.begin() + long(at), b.out_r.begin() + long(at + kChunk),
              out_r.begin() + long(at));
    if (found_at < 0 && std::abs(probe->controller_position(plug.p, 1) - 0.7f) < 1e-6f)
      found_at = int(at);
    if (at >= 32 && found_at >= 0) streaming = false;
  }
  CHECK(found_at >= 0);
  CHECK(found_at <= 32 + 16 * 3);
  CHECK(std::abs(probe->controller_position(plug.p, 1) - 0.7f) < 1e-6f);
  CHECK(std::abs(double(out_l[kTotal - 1]) - 0.7) < 1e-4);
  plug.deactivate();
}

struct ControllerModel {
  bool mpe = false;
  int members = 15;
  std::array<double, 16> bend{};
  std::array<double, 16> range{};
  std::array<double, 16> wheel{};
  std::array<double, 16> expression{};
  std::array<double, 3> position{0.0, 0.0, 1.0};
  std::array<bool, 16> screen_bend{};

  explicit ControllerModel(bool mpe_on) : mpe(mpe_on) {
    expression.fill(1.0);
    reset_ranges();
  }

  bool in_zone(int channel) const { return mpe && channel >= 1 && channel <= members; }
  void reset_ranges() {
    for (int c = 0; c < 16; ++c) range[size_t(c)] = in_zone(c) ? 48.0 : 2.0;
  }
  void set(int control, int channel, double value) {
    if (control == 0) bend[size_t(channel)] = value;
    for (int c = 0; c < 16; ++c) {
      if (c != channel && !(channel == 0 && in_zone(c))) continue;
      if (control == 0) screen_bend[size_t(c)] = false;
      if (control == 1) wheel[size_t(c)] = value;
      if (control == 2) expression[size_t(c)] = value;
    }
    position[size_t(control)] = value;
  }
  void on_screen(int control, double value) {
    for (int c = 0; c < 16; ++c)
      if (!in_zone(c)) set(control, c, value);
    if (control == 0) screen_bend.fill(true);
  }
  void reset_controllers(int channel) {
    for (int c = 0; c < 16; ++c)
      if (c == channel || (channel == 0 && in_zone(c))) bend[size_t(c)] = 0.0;
    set(0, channel, 0.0);
    set(1, channel, 0.0);
    set(2, channel, 1.0);
  }
  void resize(int count) {
    if (!mpe) return;
    for (int c = 1; c < 16; ++c) {
      const bool was_member = in_zone(c);
      const bool is_member = c <= count;
      if (was_member == is_member || !screen_bend[size_t(c)]) continue;
      bend[size_t(c)] = is_member ? 0.0 : bend[0];
      screen_bend[size_t(c)] = screen_bend[0];
    }
    members = count;
    reset_ranges();
  }
  double shown_bend(int channel) const {
    const double manager = in_zone(channel) ? bend[0] : 0.0;
    return std::clamp(bend[size_t(channel)] + manager, -1.0, 1.0);
  }
  double pitch(int channel, int key) const {
    const double manager = in_zone(channel) ? bend[0] * range[0] : 0.0;
    return double(key) + bend[size_t(channel)] * range[size_t(channel)] + manager;
  }
};

struct ControllerRig {
  static constexpr uint32_t kChunk = 16;
  static constexpr int kKey = 60;
  Plugin plug;
  ControllerModel model;
  const pmo_live_probe_t* probe = nullptr;
  std::string state;
  bool bend_outlets = false;
  int listen = 0;
  size_t at = 0;
  Buffers buffers{kChunk};
  EventList events;

  ControllerRig(bool mpe, bool bend, int listen_channel)
      : plug(mpe, mpe ? "auv2" : ""), model(mpe), bend_outlets(bend), listen(listen_channel) {
    const std::string left = bend ? "pitch_bend" : "mod_wheel";
    const std::string right = bend ? "pitch" : "expression";
    const std::string json =
        R"({"format": 1,
            "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
            "modules": [{"id": 1, "type": "note_in"}, {"id": 2, "type": "audio_out"},
                        {"id": 3, "type": "vca", "params": {"gain": 0}}],
            "cables": [
              {"from": {"module": 1, "outlet": ")" + left +
        R"("}, "to": {"module": 2, "inlet": "left"}},
              {"from": {"module": 1, "outlet": ")" + right +
        R"("}, "to": {"module": 2, "inlet": "right"}}]})";
    state = patch_text(json.c_str());
    REQUIRE(plug.load_state(state));
    plug.activate(48000.0, kChunk);
    probe = static_cast<const pmo_live_probe_t*>(
        plug.p->get_extension(plug.p, PMO_LIVE_PROBE_EXT));
    REQUIRE(probe != nullptr);
  }
  ~ControllerRig() { plug.deactivate(); }

  void send(int status, int a, int b) {
    auto* e = events.add<clap_event_midi>(CLAP_EVENT_MIDI, 0);
    e->port_index = 0;
    e->data[0] = uint8_t(status);
    e->data[1] = uint8_t(a);
    e->data[2] = uint8_t(b);
  }
  void note() { send(0x90 + listen, kKey, 100); }
  void midi(int control, int channel, int msb) {
    if (control == 0) {
      send(0xE0 + channel, 0, msb);
      model.set(0, channel, double(msb * 128 - 8192) / 8192.0);
    } else {
      send(0xB0 + channel, control == 1 ? 1 : 11, msb);
      model.set(control, channel, double(msb) / 127.0);
    }
  }
  void reset_all(int channel) {
    send(0xB0 + channel, 121, 0);
    model.reset_controllers(channel);
  }
  void resize(int count) {
    send(0xB0, 101, 0);
    send(0xB0, 100, 6);
    send(0xB0, 6, count);
    model.resize(count);
  }
  void on_screen(int control, double value) {
    probe->set_controller(plug.p, control, float(value));
    model.on_screen(control, value);
  }
  void fill_buffer() {
    for (int i = 0; i < 128; ++i)
      REQUIRE(probe->edit_param(plug.p, 3, "gain", double(i) / 256.0));
  }
  void load() { REQUIRE(plug.load_state(state)); }
  void reset() {
    plug.p->reset(plug.p);
    model = ControllerModel(model.mpe);
  }
  void block() {
    process(plug, kChunk, 0, events, buffers, 48000.0, 120.0, int64_t(at));
    events = EventList{};
    at += kChunk;
  }
  void check() {
    for (int i = 0; i < 24; ++i) block();
    for (int c = 0; c < 3; ++c) {
      CAPTURE(c);
      CHECK(std::abs(double(probe->controller_position(plug.p, c)) - model.position[size_t(c)]) <
            1e-6);
    }
    const double left = double(buffers.out_l[kChunk - 1]);
    const double right = double(buffers.out_r[kChunk - 1]);
    if (bend_outlets) {
      CHECK(std::abs(left - model.shown_bend(listen)) < 1e-5);
      CHECK(std::abs(right - model.pitch(listen, kKey)) < 1e-4);
    } else {
      CHECK(std::abs(left - model.wheel[size_t(listen)]) < 1e-5);
      CHECK(std::abs(right - model.expression[size_t(listen)]) < 1e-5);
    }
  }
};

TEST_CASE("plugin: on-screen controllers match the reference model before every following event") {
  enum Action {
    Nothing, MidiManager, MidiMember, MidiOther, ResetManager, ResetMember, ResetOther,
    Shrink, Grow, ZoneOff, ZoneOffAndOn, ShrinkThenMove, ShrinkThenMidi,
    OffThenMove, OffMoveMidiManager, OffMoveMidiOther, OffMoveResetManager, OffMoveResetOther,
    ShrinkMoveMidiOther, ShrinkMoveResetOther, ShrinkMoveGrow, ShrinkMoveMidiManagerGrow,
    ShrinkMoveMidiOtherGrow, ShrinkMoveGrowShrink, LoadState, PluginReset,
    ActionCount
  };
  for (int control = 0; control < 3; ++control)
    for (bool mpe : {false, true})
      for (bool pending : {false, true})
        for (bool prior : {false, true})
          for (int action = 0; action < ActionCount; ++action)
            for (int listen : {0, 1, 5, 15}) {
              CAPTURE(control);
              CAPTURE(mpe);
              CAPTURE(pending);
              CAPTURE(prior);
              CAPTURE(action);
              CAPTURE(listen);
              ControllerRig rig(mpe, control == 0, listen);
              if (action == Grow) rig.resize(3);
              if (prior) rig.midi(control, listen, 80);
              rig.note();
              rig.block();
              rig.on_screen(control, 0.5);
              if (pending) {
                const float before = rig.probe->controller_position(rig.plug.p, control);
                rig.fill_buffer();
                if (action >= LoadState) {
                  rig.block();
                  CHECK(rig.probe->controller_position(rig.plug.p, control) == before);
                }
              } else {
                rig.block();
              }
              auto resize_then_move = [&](int count) {
                rig.resize(count);
                rig.block();
                rig.on_screen(control, 0.25);
                if (pending) rig.fill_buffer();
                else rig.block();
              };
              switch (action) {
                case MidiManager: rig.midi(control, 0, 100); break;
                case MidiMember: rig.midi(control, 1, 100); break;
                case MidiOther: rig.midi(control, 15, 100); break;
                case ResetManager: rig.reset_all(0); break;
                case ResetMember: rig.reset_all(1); break;
                case ResetOther: rig.reset_all(15); break;
                case Shrink: rig.resize(3); break;
                case Grow: rig.resize(15); break;
                case ZoneOff: rig.resize(0); break;
                case ZoneOffAndOn:
                  rig.resize(0);
                  rig.resize(15);
                  break;
                case ShrinkThenMove:
                  rig.resize(3);
                  rig.block();
                  rig.on_screen(control, 0.25);
                  break;
                case ShrinkThenMidi:
                  rig.resize(3);
                  rig.midi(control, 0, 100);
                  break;
                case OffThenMove: resize_then_move(0); break;
                case OffMoveMidiManager:
                  resize_then_move(0);
                  rig.midi(control, 0, 100);
                  break;
                case OffMoveMidiOther:
                  resize_then_move(0);
                  rig.midi(control, 5, 100);
                  break;
                case OffMoveResetManager:
                  resize_then_move(0);
                  rig.reset_all(0);
                  break;
                case OffMoveResetOther:
                  resize_then_move(0);
                  rig.reset_all(5);
                  break;
                case ShrinkMoveMidiOther:
                  resize_then_move(3);
                  rig.midi(control, 5, 100);
                  break;
                case ShrinkMoveResetOther:
                  resize_then_move(3);
                  rig.reset_all(5);
                  break;
                case ShrinkMoveGrow:
                  resize_then_move(3);
                  rig.resize(15);
                  break;
                case ShrinkMoveMidiManagerGrow:
                  resize_then_move(3);
                  rig.midi(control, 0, 100);
                  rig.resize(15);
                  break;
                case ShrinkMoveMidiOtherGrow:
                  resize_then_move(3);
                  rig.midi(control, 5, 100);
                  rig.resize(15);
                  break;
                case ShrinkMoveGrowShrink:
                  resize_then_move(3);
                  rig.resize(15);
                  rig.resize(3);
                  break;
                case LoadState: rig.load(); break;
                case PluginReset:
                  rig.reset();
                  rig.note();
                  break;
                default: break;
              }
              rig.check();
            }
}

TEST_CASE("plugin: on-screen controllers match the reference model on 300 random streams") {
  std::mt19937 random(65);
  auto pick = [&](int count) { return int(random() % uint32_t(count)); };
  for (int stream = 0; stream < 300; ++stream) {
    CAPTURE(stream);
    ControllerRig rig(pick(3) != 0, pick(2) == 0, pick(16));
    rig.note();
    rig.block();
    for (int step = 0; step < 24; ++step) {
      for (int control = 0; control < 3; ++control)
        if (pick(3) == 0) rig.on_screen(control, double(pick(5)) / 4.0);
      if (pick(2) == 0) rig.fill_buffer();
      for (int i = pick(4); i > 0; --i) {
        const int channel = pick(3) == 0 ? 0 : pick(2) == 0 ? rig.listen : pick(16);
        const int kind = pick(8);
        if (kind == 0) rig.reset_all(channel);
        else if (kind == 1) rig.resize(pick(16));
        else rig.midi(pick(3), channel, pick(128));
      }
      rig.block();
      if (pick(16) == 0) rig.load();
    }
    rig.check();
  }
}

TEST_CASE("plugin: chokes match the reference model at Note In outlets on 200 random streams") {
  struct StreamEvent {
    enum Kind { NoteOn, NoteOff, Choke, Expression, Sustain };
    uint32_t time = 0;
    Kind kind = NoteOn;
    int channel = 0;
    int key = 60;
    int id = -1;
    float velocity = 0.8f;
    float release = 0.5f;
    int expression = 1;
    float value = 0.0f;
    bool sustain_on = false;
  };
  constexpr int kBlock = 16;
  constexpr int kEndingBlocks = 60000;
  const int keys[] = {36, 40, 43, 48, 52, 55, 60, 64, 67, 72};
  const rules_model::Mode modes[] = {rules_model::Mode::Poly, rules_model::Mode::Mono,
                                     rules_model::Mode::Legato};
  const rules_model::Priority priorities[] = {rules_model::Priority::Last,
                                              rules_model::Priority::Low,
                                              rules_model::Priority::High};
  auto make_patch = [=](rules_model::Mode mode, rules_model::Priority priority) {
    nlohmann::json j;
    j["format"] = 1;
    j["settings"] = {{"polyphony", 128},
                     {"block_size", kBlock},
                     {"seed", 3},
                     {"safety_limiter", false},
                     {"mono", mode != rules_model::Mode::Poly},
                     {"legato", mode == rules_model::Mode::Legato},
                     {"note_priority", priority == rules_model::Priority::Last
                                           ? "last"
                                           : priority == rules_model::Priority::Low ? "low" : "high"}};
    j["modules"] = nlohmann::json::array(
        {{{"id", 1}, {"type", "note_in"}, {"params", nlohmann::json::object()}},
         {{"id", 2}, {"type", "t57_note_in_probe"}, {"params", nlohmann::json::object()}},
         {{"id", 3}, {"type", "audio_out"}, {"params", nlohmann::json::object()}}});
    j["cables"] = nlohmann::json::array(
        {{{"from", {{"module", 1}, {"outlet", "pitch"}}}, {"to", {{"module", 2}, {"inlet", "pitch"}}}},
         {{"from", {{"module", 1}, {"outlet", "gate"}}}, {"to", {{"module", 2}, {"inlet", "gate"}}}},
         {{"from", {{"module", 1}, {"outlet", "pressure"}}},
          {"to", {{"module", 2}, {"inlet", "pressure"}}}},
         {{"from", {{"module", 1}, {"outlet", "slide"}}},
          {"to", {{"module", 2}, {"inlet", "slide"}}}},
         {{"from", {{"module", 2}, {"outlet", "out"}}}, {"to", {{"module", 3}, {"inlet", "left"}}}},
         {{"from", {{"module", 2}, {"outlet", "out"}}},
          {"to", {{"module", 3}, {"inlet", "right"}}}}});
    j["exposed"] = nlohmann::json::array();
    const std::string json = j.dump();
    return patch_text(json.c_str());
  };
  auto apply_model = [](rules_model::Model& model, const StreamEvent& e, int frame) {
    switch (e.kind) {
      case StreamEvent::NoteOn:
        model.note_on(0, e.channel, e.key, e.id, e.velocity, 0.0f, frame);
        break;
      case StreamEvent::NoteOff:
        model.note_off(0, e.channel, e.key, e.id, frame);
        break;
      case StreamEvent::Choke:
        model.choke(0, e.channel, e.key, e.id, frame);
        break;
      case StreamEvent::Expression:
        model.expression(0, e.channel, e.key, e.id, e.expression, e.value, frame);
        break;
      case StreamEvent::Sustain:
        model.sustain(e.channel, e.sustain_on, frame);
        break;
    }
  };
  auto append_clap = [](EventList& list, const StreamEvent& e, uint32_t relative) {
    switch (e.kind) {
      case StreamEvent::NoteOn:
        list.note_on(relative, e.key, e.velocity, e.channel, e.id);
        break;
      case StreamEvent::NoteOff:
        list.note_off(relative, e.key, e.release, e.channel, e.id);
        break;
      case StreamEvent::Choke:
        list.choke(relative, e.key, e.channel, e.id);
        break;
      case StreamEvent::Expression: {
        const int expression = e.expression == 1  ? CLAP_NOTE_EXPRESSION_TUNING
                               : e.expression == 2 ? CLAP_NOTE_EXPRESSION_PRESSURE
                                                   : CLAP_NOTE_EXPRESSION_BRIGHTNESS;
        list.expr(relative, expression, e.value, e.key, e.channel, e.id);
        break;
      }
      case StreamEvent::Sustain:
        list.midi(relative, uint8_t(0xB0 + e.channel), 64, e.sustain_on ? 127 : 0);
        break;
    }
  };
  auto describe = [](const StreamEvent& e) {
    std::ostringstream out;
    out << "t=" << e.time << " ";
    if (e.kind == StreamEvent::NoteOn)
      out << "on ch=" << e.channel << " key=" << e.key << " id=" << e.id
          << " vel=" << e.velocity;
    else if (e.kind == StreamEvent::NoteOff)
      out << "off ch=" << e.channel << " key=" << e.key << " id=" << e.id
          << " rel=" << e.release;
    else if (e.kind == StreamEvent::Choke)
      out << "choke ch=" << e.channel << " key=" << e.key << " id=" << e.id;
    else if (e.kind == StreamEvent::Expression)
      out << "expr ch=" << e.channel << " key=" << e.key << " id=" << e.id
          << " which=" << e.expression << " value=" << e.value;
    else
      out << "sustain ch=" << e.channel << " on=" << e.sustain_on;
    return out.str();
  };
  auto run_stream = [&](rules_model::Mode mode, rules_model::Priority priority,
                        const std::vector<StreamEvent>& events, std::string* failure) {
    auto fail = [&](const std::string& text) {
      if (failure != nullptr) *failure = text;
      return false;
    };
    Plugin plug;
    if (!plug.load_state(make_patch(mode, priority))) return fail("state load failed");
    plug.activate(48000.0, kBlock);
    uint32_t max_time = 0;
    for (const StreamEvent& e : events) max_time = std::max(max_time, e.time);
    const int blocks = int(max_time / uint32_t(kBlock)) + 5;
    Buffers b(size_t(blocks * kBlock));
    rules_model::Model model(mode, priority, 128, kEndingBlocks);
    t57::NoteInLog log;
    struct CaptureScope {
      explicit CaptureScope(t57::NoteInLog* target) { t57::note_in_log = target; }
      ~CaptureScope() { t57::note_in_log = nullptr; }
    } scope(&log);
    size_t next = 0;
    auto state_text = [](const std::vector<std::tuple<float, float, float, float>>& states) {
      std::ostringstream out;
      out << "[";
      for (size_t i = 0; i < states.size(); ++i) {
        if (i != 0) out << ",";
        out << "(" << std::get<0>(states[i]) << "," << std::get<1>(states[i]) << ","
            << std::get<2>(states[i]) << "," << std::get<3>(states[i]) << ")";
      }
      out << "]";
      return out.str();
    };
    for (int block = 0; block < blocks; ++block) {
      const uint32_t start = uint32_t(block * kBlock);
      EventList list;
      log.lanes.clear();
      while (next < events.size() && events[next].time < start + uint32_t(kBlock)) {
        const StreamEvent& e = events[next++];
        append_clap(list, e, e.time - start);
        apply_model(model, e, int(e.time - start));
      }
      model.block_end();
      process(plug, kBlock, start, list, b, 48000.0, 120.0, int64_t(start));
      std::vector<std::tuple<float, float, float, float>> want;
      std::vector<std::tuple<float, float, float, float>> got;
      for (const rules_model::VoiceState& s : model.voice_view())
        want.emplace_back(s.pitch, s.gate, s.pressure, s.slide);
      for (const t57::NoteInRecord& r : log.lanes)
        got.emplace_back(r.pitch, r.gate, r.pressure, r.slide);
      std::sort(want.begin(), want.end());
      std::sort(got.begin(), got.end());
      if (want != got) {
        std::ostringstream out;
        out << "block=" << block << " expected=" << state_text(want)
            << " observed=" << state_text(got);
        plug.deactivate();
        return fail(out.str());
      }
    }
    plug.deactivate();
    return true;
  };
  auto make_stream = [&](int index, rules_model::Mode* out_mode,
                         rules_model::Priority* out_priority) {
    std::mt19937 rng(0x37A1B2C3u + uint32_t(index) * 2654435761u);
    *out_mode = modes[rng() % 3];
    *out_priority = priorities[rng() % 3];
    rules_model::Model generator(*out_mode, *out_priority, 128, kEndingBlocks);
    std::vector<StreamEvent> events;
    int next_id = 1;
    int choke_count = 0;
    auto active_notes = [&]() {
      std::vector<rules_model::Note> active;
      for (const rules_model::Note& n : generator.notes())
        if (!n.ended) active.push_back(n);
      return active;
    };
    auto add = [&](const StreamEvent& e) {
      apply_model(generator, e, int(e.time % uint32_t(kBlock)));
      events.push_back(e);
      if (e.kind == StreamEvent::Choke) ++choke_count;
    };
    for (int block = 0; block < 24; ++block) {
      struct Pending {
        int frame = 0;
        StreamEvent event;
      };
      std::vector<Pending> pending;
      const int count = int(rng() % 3u);
      for (int j = 0; j < count; ++j) {
        Pending p;
        p.frame = int(rng() % uint32_t(kBlock));
        p.event.time = uint32_t(block * kBlock + p.frame);
        const uint32_t roll = rng() % 100u;
        if (roll < 34)
          p.event.kind = StreamEvent::NoteOn;
        else if (roll < 56)
          p.event.kind = StreamEvent::NoteOff;
        else if (roll < 76)
          p.event.kind = StreamEvent::Choke;
        else if (roll < 90)
          p.event.kind = StreamEvent::Expression;
        else
          p.event.kind = StreamEvent::Sustain;
        const std::vector<rules_model::Note> active = active_notes();
        if (active.empty() && (p.event.kind == StreamEvent::NoteOff ||
                               p.event.kind == StreamEvent::Choke ||
                               p.event.kind == StreamEvent::Expression))
          p.event.kind = StreamEvent::NoteOn;
        if (p.event.kind == StreamEvent::NoteOn) {
          p.event.channel = int(rng() % 4u);
          p.event.key = keys[rng() % 10u];
          p.event.id = (rng() % 4u) == 0u ? -1 : next_id++;
          p.event.velocity = 0.1f + 0.9f * float(rng() % 101u) / 100.0f;
        } else if (p.event.kind == StreamEvent::NoteOff) {
          const rules_model::Note& n = active[rng() % active.size()];
          p.event.channel = n.channel;
          p.event.key = n.key;
          p.event.id = n.id;
          const uint32_t variant = rng() % 10u;
          if (variant == 0) p.event.id = -1;
          else if (variant == 1) p.event.channel = -1;
          else if (variant == 2) p.event.key = -1;
          p.event.release = 0.2f + 0.6f * float(rng() % 101u) / 100.0f;
        } else if (p.event.kind == StreamEvent::Choke) {
          const rules_model::Note& n = active[rng() % active.size()];
          p.event.channel = n.channel;
          p.event.key = n.key;
          p.event.id = n.id;
          const uint32_t variant = rng() % 12u;
          if (variant == 0) p.event.id = -1;
          else if (variant == 1) p.event.channel = -1;
          else if (variant == 2) p.event.key = -1;
          else if (variant == 3) {
            p.event.channel = -1;
            p.event.key = -1;
            p.event.id = -1;
          } else if (variant == 4) {
            p.event.channel = int(rng() % 4u);
            p.event.key = keys[rng() % 10u];
            p.event.id = next_id++ + 1000;
          }
        } else if (p.event.kind == StreamEvent::Expression) {
          const rules_model::Note& n = active[rng() % active.size()];
          p.event.channel = (rng() % 8u) == 0u ? -1 : n.channel;
          p.event.key = (rng() % 8u) == 0u ? -1 : n.key;
          p.event.id = (rng() % 4u) == 0u ? -1 : n.id;
          p.event.expression = 1 + int(rng() % 3u);
          p.event.value = p.event.expression == 1
                              ? float(int(rng() % 9u) - 4) * 0.5f
                              : float(rng() % 101u) / 100.0f;
        } else {
          p.event.channel = int(rng() % 4u);
          p.event.sustain_on = (rng() % 2u) == 0u;
        }
        pending.push_back(p);
      }
      std::stable_sort(pending.begin(), pending.end(),
                       [](const Pending& a, const Pending& b) { return a.frame < b.frame; });
      for (const Pending& p : pending) add(p.event);
    }
    if (choke_count == 0) {
      uint32_t time = events.empty() ? 0u : events.back().time + 1u;
      std::vector<rules_model::Note> active = active_notes();
      if (active.empty()) {
        StreamEvent on;
        on.time = time++;
        on.kind = StreamEvent::NoteOn;
        on.channel = 0;
        on.key = 60;
        on.id = next_id++;
        on.velocity = 0.8f;
        add(on);
        active = active_notes();
      }
      StreamEvent choke;
      choke.time = time;
      choke.kind = StreamEvent::Choke;
      if (!active.empty()) {
        choke.channel = active.back().channel;
        choke.key = active.back().key;
        choke.id = active.back().id;
      }
      add(choke);
    }
    return events;
  };
  auto describe_stream = [&](rules_model::Mode mode, rules_model::Priority priority,
                             const std::vector<StreamEvent>& events) {
    std::ostringstream out;
    out << "mode=" << int(mode) << " priority=" << int(priority) << " events=" << events.size();
    for (const StreamEvent& e : events) out << "\n  " << describe(e);
    return out.str();
  };
  for (int index = 0; index < 200; ++index) {
    rules_model::Mode mode = rules_model::Mode::Poly;
    rules_model::Priority priority = rules_model::Priority::Last;
    const std::vector<StreamEvent> events = make_stream(index, &mode, &priority);
    std::string failure;
    if (run_stream(mode, priority, events, &failure)) continue;
    std::vector<StreamEvent> minimal = events;
    std::string minimal_failure = failure;
    bool changed = true;
    while (changed) {
      changed = false;
      for (size_t i = 0; i < minimal.size(); ++i) {
        std::vector<StreamEvent> candidate = minimal;
        candidate.erase(candidate.begin() + long(i));
        std::string candidate_failure;
        if (run_stream(mode, priority, candidate, &candidate_failure)) continue;
        minimal = std::move(candidate);
        minimal_failure = std::move(candidate_failure);
        changed = true;
        break;
      }
    }
    std::ostringstream message;
    message << "stream index " << index << " failed: " << minimal_failure << "\n"
            << describe_stream(mode, priority, minimal);
    FAIL_CHECK(message.str());
    return;
  }
  MESSAGE("Note In outlet random streams matched exactly: 200");
}
