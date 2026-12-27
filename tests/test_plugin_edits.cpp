// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <clap/clap.h>
#include <nlohmann/json.hpp>
#include <patchbay/history.h>
#include <patchbay/patch_editor.h>
#include <patchbay/patchbay.h>
#include <pmo/engine.h>
#include <pmo/param_map.h>
#include <pmo/patch.h>
#include <pmo/registry.h>
#include <tad/font.h>
#include <tad/theme.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <thread>
#include <cmath>
#include <random>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "../shell/gui/pmo_live_probe.h"
#include "session.h"

extern "C" {
bool clap_init(const char* plugin_path);
void clap_deinit(void);
const void* clap_get_factory(const char* factory_id);
}

namespace {

constexpr uint32_t kSlotBase = 1;

struct Host {
  clap_host_t h{};
  clap_host_params_t params{};
  clap_host_voice_info_t voice{};
  clap_host_latency_t latency{};
  int restarts = 0;
  int callbacks = 0;
  int voice_changes = 0;
  int param_rescans = 0;
  uint32_t last_rescan_flags = 0;
  std::function<void()> on_rescan;
};

const void* host_get_extension(const clap_host_t* h, const char* id) {
  Host* host = static_cast<Host*>(h->host_data);
  if (std::strcmp(id, CLAP_EXT_PARAMS) == 0) return &host->params;
  if (std::strcmp(id, CLAP_EXT_VOICE_INFO) == 0) return &host->voice;
  if (std::strcmp(id, CLAP_EXT_LATENCY) == 0) return &host->latency;
  return nullptr;
}
void host_restart(const clap_host_t* h) { ++static_cast<Host*>(h->host_data)->restarts; }
void host_noop(const clap_host_t*) {}
void host_callback(const clap_host_t* h) { ++static_cast<Host*>(h->host_data)->callbacks; }
void host_params_rescan(const clap_host_t* h, uint32_t flags) {
  Host* host = static_cast<Host*>(h->host_data);
  ++host->param_rescans;
  host->last_rescan_flags = flags;
  if (host->on_rescan) host->on_rescan();
}
void host_params_clear(const clap_host_t*, clap_id, uint32_t) {}
void host_params_request_flush(const clap_host_t*) {}
void host_voice_changed(const clap_host_t* h) { ++static_cast<Host*>(h->host_data)->voice_changes; }
void host_latency_changed(const clap_host_t*) {}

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

struct EventList {
  std::vector<std::array<uint8_t, 128>> raw;
  template <class T>
  T* add(uint16_t type, uint32_t time) {
    raw.emplace_back();
    raw.back().fill(0);
    T* e = reinterpret_cast<T*>(raw.back().data());
    e->header.size = sizeof(T);
    e->header.time = time;
    e->header.space_id = CLAP_CORE_EVENT_SPACE_ID;
    e->header.type = type;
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
  void note_on(uint32_t time, int key, double velocity, int channel = 0) {
    auto* e = add<clap_event_note>(CLAP_EVENT_NOTE_ON, time);
    e->note_id = -1;
    e->port_index = 0;
    e->channel = int16_t(channel);
    e->key = int16_t(key);
    e->velocity = velocity;
  }
  void note_off(uint32_t time, int key) {
    auto* e = add<clap_event_note>(CLAP_EVENT_NOTE_OFF, time);
    e->note_id = -1;
    e->port_index = 0;
    e->channel = 0;
    e->key = int16_t(key);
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

bool out_push(const clap_output_events_t*, const clap_event_header_t*) { return true; }

struct Plugin {
  EntryScope entry;
  Host host;
  const clap_plugin_t* p = nullptr;
  bool active = false;

  Plugin() {
    host.params = {host_params_rescan, host_params_clear, host_params_request_flush};
    host.voice = {host_voice_changed};
    host.latency = {host_latency_changed};
    host.h = {CLAP_VERSION_INIT, &host, "pmo-test", "PM Orchestra", "", "0", host_get_extension,
              host_restart, host_noop, host_callback};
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
  const pmo_live_probe_t* probe() const { return ext<pmo_live_probe_t>(PMO_LIVE_PROBE_EXT); }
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
  void activate(double rate = 48000.0, uint32_t max_frames = 16) {
    REQUIRE(p->activate(p, rate, 1, max_frames));
    REQUIRE(p->start_processing(p));
    active = true;
  }
};

struct Buffers {
  std::vector<float> in_l, in_r, out_l, out_r;
  explicit Buffers(size_t n) : in_l(n, 0.0f), in_r(n, 0.0f), out_l(n, 0.0f), out_r(n, 0.0f) {}
};

void process(Plugin& plug, uint32_t frames, size_t offset, EventList& events, Buffers& b, float input) {
  for (size_t i = offset; i < offset + frames; ++i) {
    b.in_l[i] = input;
    b.in_r[i] = input;
    b.out_l[i] = 99.0f;
    b.out_r[i] = 99.0f;
  }
  float* in_ch[2] = {b.in_l.data() + offset, b.in_r.data() + offset};
  float* out_ch[2] = {b.out_l.data() + offset, b.out_r.data() + offset};
  clap_audio_buffer_t ib{};
  ib.data32 = in_ch;
  ib.channel_count = 2;
  clap_audio_buffer_t ob{};
  ob.data32 = out_ch;
  ob.channel_count = 2;
  clap_output_events_t out_events = {nullptr, out_push};
  clap_input_events_t in_events = events.iface();
  clap_event_transport_t tr{};
  tr.header.size = sizeof(tr);
  tr.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
  tr.header.type = CLAP_EVENT_TRANSPORT;
  tr.flags = CLAP_TRANSPORT_HAS_TEMPO | CLAP_TRANSPORT_HAS_BEATS_TIMELINE | CLAP_TRANSPORT_IS_PLAYING;
  tr.tempo = 120.0;
  clap_process_t pr{};
  pr.steady_time = int64_t(offset);
  pr.frames_count = frames;
  pr.transport = &tr;
  pr.audio_inputs = &ib;
  pr.audio_inputs_count = 1;
  pr.audio_outputs = &ob;
  pr.audio_outputs_count = 1;
  pr.in_events = &in_events;
  pr.out_events = &out_events;
  const clap_process_status st = plug.p->process(plug.p, &pr);
  REQUIRE(st != CLAP_PROCESS_ERROR);
}

std::string patch_text(const char* json) {
  pmo::Patch p;
  const pmo::LoadResult r = pmo::load_patch(json, pmo::Registry::global(), p);
  REQUIRE_MESSAGE(r.ok, r.error);
  return pmo::save_patch(p);
}

const char* kEditableExposedPatch = R"({
  "format": 1,
  "settings": {"polyphony": 2, "block_size": 16, "seed": 0, "safety_limiter": false},
  "modules": [
    {"id": 1, "type": "analog_filter", "params": {"cutoff": 84.0}}
  ],
  "cables": [],
  "exposed": [
    {"module": 1, "param": "cutoff", "label": "Brightness", "slot": 4,
     "group": "OLD", "widget": "touchpad", "curve": "SCURVE", "visible": true}
  ]
})";

const char* kAudioCablePatch = R"({
  "format": 1,
  "settings": {"polyphony": 1, "block_size": 16, "seed": 0, "safety_limiter": false},
  "modules": [
    {"id": 1, "type": "audio_in"},
    {"id": 2, "type": "audio_out"}
  ],
  "cables": [
    {"from": {"module": 1, "outlet": "left"}, "to": {"module": 2, "inlet": "left"}, "amount": 1.0}
  ],
  "exposed": []
})";

}

TEST_CASE("patch editor: notifying setters, starter replace and explicit silent host replace") {
  pmo::Registry& registry = pmo::Registry::global();
  pmo::ensure_builtin_modules();
  pmo::ui::PatchEditor ed(registry);
  std::vector<pmo::ui::Edit> edits;
  ed.on_edit = [&](const pmo::ui::Edit& e) { edits.push_back(e); };
  const char* source = R"({
    "format": 1,
    "settings": {"polyphony": 1, "block_size": 16, "safety_limiter": false},
    "modules": [
      {"id": 1, "type": "analog_filter", "params": {"cutoff": 84.0}},
      {"id": 2, "type": "audio_out"}
    ],
    "cables": [
      {"from": {"module": 1, "outlet": "out"}, "to": {"module": 2, "inlet": "left"}, "amount": 1.0}
    ],
    "exposed": [
      {"module": 1, "param": "cutoff", "label": "Brightness", "slot": 4,
       "group": "OLD", "widget": "touchpad", "curve": "SCURVE", "visible": true}
    ]
  })";
  REQUIRE(ed.load(source).ok);
  edits.clear();

  CHECK(ed.set_exposed_group(4, "TIMBRE"));
  REQUIRE(ed.exposed_in_slot(4) != nullptr);
  CHECK(*ed.exposed_in_slot(4)->group == "TIMBRE");
  REQUIRE(edits.size() == 1);
  CHECK(edits.back().kind == pmo::ui::Edit::PatchOnly);
  CHECK(edits.back().module == 1);
  CHECK(edits.back().param == "cutoff");
  CHECK(edits.back().value == 4.0);

  CHECK(ed.set_exposed_widget(4, pmo::ControlWidget::TickSlider));
  CHECK(ed.exposed_in_slot(4)->widget == pmo::ControlWidget::TickSlider);
  CHECK_FALSE(ed.exposed_in_slot(4)->widget_raw.has_value());
  CHECK(edits.back().kind == pmo::ui::Edit::PatchOnly);
  CHECK(edits.back().value == 4.0);

  CHECK(ed.set_exposed_curve(4, pmo::ControlCurve::Exp));
  CHECK(ed.exposed_in_slot(4)->curve == pmo::ControlCurve::Exp);
  CHECK_FALSE(ed.exposed_in_slot(4)->curve_raw.has_value());
  CHECK(edits.back().kind == pmo::ui::Edit::PatchOnly);
  CHECK(edits.back().value == 4.0);

  CHECK(ed.set_exposed_visible(4, false));
  REQUIRE(ed.exposed_in_slot(4)->visible.has_value());
  CHECK_FALSE(*ed.exposed_in_slot(4)->visible);
  CHECK(edits.back().kind == pmo::ui::Edit::PatchOnly);
  CHECK(edits.back().value == 4.0);

  const size_t before_bad = edits.size();
  CHECK_FALSE(ed.set_exposed_group(99, "NOPE"));
  CHECK_FALSE(ed.set_exposed_widget(99, pmo::ControlWidget::Knob));
  CHECK_FALSE(ed.set_exposed_curve(99, pmo::ControlCurve::Linear));
  CHECK_FALSE(ed.set_exposed_visible(99, true));
  CHECK(edits.size() == before_bad);

  CHECK(ed.set_cable_amount(0, 0.5));
  CHECK(ed.patch().cables[0].amount == doctest::Approx(0.5));
  CHECK(edits.back().kind == pmo::ui::Edit::Structure);
  CHECK(edits.back().module == 2);
  CHECK(edits.back().value == doctest::Approx(0.5));
  const size_t before_bad_amount = edits.size();
  CHECK_FALSE(ed.set_cable_amount(0, std::nan("")));
  CHECK_FALSE(ed.set_cable_amount(9, 1.0));
  CHECK(edits.size() == before_bad_amount);
  const nlohmann::json saved = nlohmann::json::parse(ed.save());
  CHECK(saved.at("exposed").at(0).at("group") == "TIMBRE");
  CHECK(saved.at("exposed").at(0).at("widget") == "tick");
  CHECK(saved.at("exposed").at(0).at("curve") == "EXP");
  CHECK(saved.at("exposed").at(0).at("visible") == false);
  CHECK(saved.at("cables").at(0).at("amount") == 0.5);

  pmo::Patch renamed = ed.patch();
  renamed.name = "REPLACED";
  const uint64_t rev_before = ed.edit_revision();
  ed.replace_patch(renamed);
  REQUIRE_FALSE(edits.empty());
  CHECK(edits.back().kind == pmo::ui::Edit::Loaded);
  CHECK(ed.edit_revision() == rev_before + 1);
  CHECK(ed.patch().name.has_value());
  CHECK(*ed.patch().name == "REPLACED");

  pmo::Patch silent = renamed;
  silent.name = "SILENT";
  const size_t events_before_silent = edits.size();
  const uint64_t rev_before_silent = ed.edit_revision();
  ed.replace_patch_silently(silent);
  CHECK(edits.size() == events_before_silent);
  CHECK(ed.edit_revision() == rev_before_silent + 1);
  CHECK(*ed.patch().name == "SILENT");

  pmo::ui::Theme theme;
  pmo::ui::FontSet fonts;
  pmo::ui::PatchBay bay(ed, theme, fonts);
  edits.clear();
  bay.load_starter(pmo::ui::StarterPatch::Synthesizer);
  REQUIRE_FALSE(edits.empty());
  CHECK(edits.back().kind == pmo::ui::Edit::Loaded);
  REQUIRE(ed.patch().name.has_value());
  CHECK(*ed.patch().name == "NEW SYNTHESIZER");
  CHECK(ed.patch().modules.size() >= 5);
  CHECK(ed.patch().cables.size() >= 5);
}

TEST_CASE("shell: Group, Widget, Curve and Visible edits save, reload and survive a slot sync") {
  Plugin plug;
  REQUIRE(plug.load_state(patch_text(kEditableExposedPatch)));
  plug.activate();
  const pmo_live_probe_t* probe = plug.probe();
  REQUIRE(probe->set_exposed_group != nullptr);
  REQUIRE(probe->set_exposed_widget != nullptr);
  REQUIRE(probe->set_exposed_curve != nullptr);
  REQUIRE(probe->set_exposed_visible != nullptr);

  auto exposed_of = [](const std::string& text) {
    const auto j = nlohmann::json::parse(text);
    REQUIRE(j.at("exposed").size() == 1);
    return j.at("exposed").at(0);
  };
  auto round_trip = [&](const std::string& saved) {
    Plugin fresh;
    REQUIRE(fresh.load_state(saved));
    CHECK(fresh.save_state() == saved);
    return exposed_of(saved);
  };

  CHECK(probe->set_exposed_group(plug.p, 4, "TIMBRE"));
  std::string saved = plug.save_state();
  CHECK(exposed_of(saved).at("group") == "TIMBRE");
  CHECK(round_trip(saved).at("group") == "TIMBRE");

  CHECK(probe->set_exposed_widget(plug.p, 4, int(pmo::ControlWidget::TickSlider)));
  saved = plug.save_state();
  CHECK(exposed_of(saved).at("widget") == "tick");
  CHECK_FALSE(exposed_of(saved).contains("widget_raw"));
  CHECK(round_trip(saved).at("widget") == "tick");

  CHECK(probe->set_exposed_curve(plug.p, 4, int(pmo::ControlCurve::Exp)));
  saved = plug.save_state();
  CHECK(exposed_of(saved).at("curve") == "EXP");
  CHECK_FALSE(exposed_of(saved).contains("curve_raw"));
  CHECK(round_trip(saved).at("curve") == "EXP");

  CHECK(probe->set_exposed_visible(plug.p, 4, false));
  saved = plug.save_state();
  CHECK(exposed_of(saved).at("visible") == false);
  CHECK(round_trip(saved).at("visible") == false);

  CHECK_FALSE(probe->set_exposed_group(plug.p, 99, "NOPE"));
  CHECK_FALSE(probe->set_exposed_widget(plug.p, 99, 0));
  CHECK_FALSE(probe->set_exposed_curve(plug.p, 99, 0));
  CHECK_FALSE(probe->set_exposed_visible(plug.p, 99, true));

  Buffers buf(64);
  EventList slot_event;
  slot_event.slot_value(0, 4, 0.5);
  process(plug, 16, 0, slot_event, buf, 0.0f);
  plug.p->on_main_thread(plug.p);
  saved = plug.save_state();
  const auto after_sync = exposed_of(saved);
  CHECK(after_sync.at("group") == "TIMBRE");
  CHECK(after_sync.at("widget") == "tick");
  CHECK(after_sync.at("curve") == "EXP");
  CHECK(after_sync.at("visible") == false);
  CHECK(round_trip(saved).at("group") == "TIMBRE");
  CHECK(round_trip(saved).at("widget") == "tick");
  CHECK(round_trip(saved).at("curve") == "EXP");
  CHECK(round_trip(saved).at("visible") == false);
}

TEST_CASE("shell: audio Cable Amount changes the sound at once without a click and survives save/load") {
  Plugin plug;
  REQUIRE(plug.load_state(patch_text(kAudioCablePatch)));
  plug.activate();
  const pmo_live_probe_t* probe = plug.probe();
  REQUIRE(probe->set_cable_amount != nullptr);

  constexpr size_t kFrames = 4096;
  Buffers buf(kFrames);
  size_t at = 0;
  auto run_blocks = [&](size_t count) {
    for (size_t i = 0; i < count; ++i) {
      EventList none;
      process(plug, 16, at, none, buf, 0.25f);
      at += 16;
    }
  };
  run_blocks(8);
  for (size_t i = 64; i < at; ++i) CHECK(buf.out_l[i] == doctest::Approx(0.25f).epsilon(1e-5));

  CHECK(probe->set_cable_amount(plug.p, 0, 0.5));
  const std::string saved = plug.save_state();
  CHECK(nlohmann::json::parse(saved).at("cables").at(0).at("amount") == 0.5);
  CHECK_FALSE(probe->set_cable_amount(plug.p, 0, std::nan("")));
  CHECK_FALSE(probe->set_cable_amount(plug.p, 9, 0.5));

  const size_t transition = at;
  run_blocks(80);
  REQUIRE(at == transition + 1280);
  CHECK(buf.out_l[transition] == doctest::Approx(0.25f).epsilon(1e-5));
  const size_t changed = transition + 16;
  CHECK(buf.out_l[changed] > 0.249f);
  CHECK(buf.out_l[changed] < 0.25f + 1e-4f);
  CHECK(buf.out_l[changed + 15] < 0.25f - 0.001f);
  CHECK(buf.out_l[changed + 15] > 0.125f);
  CHECK(buf.out_l[changed + 96] < 0.23f);
  double max_step = 0.0;
  for (size_t i = transition - 1; i < at; ++i)
    max_step = std::max(max_step, std::abs(double(buf.out_l[i]) - double(buf.out_l[i - 1])));
  CHECK(max_step <= 0.005);
  for (size_t i = changed + 1000; i < at; ++i)
    CHECK(std::abs(double(buf.out_l[i]) - 0.125) <= 0.001);

  Plugin fresh;
  REQUIRE(fresh.load_state(saved));
  CHECK(fresh.save_state() == saved);
  fresh.activate();
  Buffers reloaded(256);
  for (size_t i = 0; i < 256; i += 16) {
    EventList none;
    process(fresh, 16, i, none, reloaded, 0.25f);
  }
  for (size_t i = 64; i < 256; ++i) CHECK(reloaded.out_l[i] == doctest::Approx(0.125f).epsilon(1e-5));
}

TEST_CASE("shell: starter Patches reach host state save, reload and the running Engine") {
  Plugin plug;
  plug.activate();
  const pmo_live_probe_t* probe = plug.probe();
  REQUIRE(probe->load_starter != nullptr);
  const char* names[] = {"NEW SYNTHESIZER", "NEW AUDIO EFFECT", "NEW MIDI TOOL"};
  for (int kind = 0; kind < 3; ++kind) {
    CAPTURE(kind);
    REQUIRE(probe->load_starter(plug.p, kind));
    const std::string saved = plug.save_state();
    const auto j = nlohmann::json::parse(saved);
    CHECK(j.at("name") == names[kind]);
    CHECK_FALSE(j.at("modules").empty());
    CHECK_FALSE(j.at("cables").empty());
    Plugin fresh;
    REQUIRE(fresh.load_state(saved));
    CHECK(fresh.save_state() == saved);
  }
  REQUIRE(probe->load_starter(plug.p, 0));
  constexpr size_t kFrames = 1024;
  Buffers buf(kFrames);
  EventList on;
  on.note_on(0, 60, 0.8);
  process(plug, 16, 0, on, buf, 0.0f);
  for (size_t at = 16; at < kFrames; at += 16) {
    EventList none;
    process(plug, 16, at, none, buf, 0.0f);
  }
  double peak = 0.0;
  for (size_t i = 0; i < kFrames; ++i) {
    CHECK(std::isfinite(buf.out_l[i]));
    CHECK(std::isfinite(buf.out_r[i]));
    peak = std::max(peak, std::abs(double(buf.out_l[i])));
  }
  CHECK(peak > 1e-4);
}

TEST_CASE("shell: a new Patch under a held note ends it without a click and undo leaves no note hanging") {
  for (const bool released_while_empty : {false, true}) {
    CAPTURE(released_while_empty);
    Plugin plug;
    plug.activate();
    const pmo_live_probe_t* probe = plug.probe();
    REQUIRE(probe->load_starter(plug.p, 0));
    auto* editor = static_cast<pmo::ui::PatchEditor*>(probe->editor(plug.p));
    pmo::ui::PatchHistory history(*editor);
    constexpr size_t kPart = 24000;
    Buffers buf(3 * kPart);
    size_t at = 0;
    const auto run_to = [&](size_t end) {
      for (; at < end; at += 16) {
        EventList none;
        process(plug, 16, at, none, buf, 0.0f);
      }
    };
    EventList on;
    on.note_on(0, 60, 0.8);
    process(plug, 16, 0, on, buf, 0.0f);
    at = 16;
    run_to(kPart);
    const auto release = [&] {
      EventList off;
      off.note_off(0, 60);
      process(plug, 16, at, off, buf, 0.0f);
      at += 16;
    };
    const std::string sounding = plug.save_state();
    REQUIRE(history.load("NEW PATCH", [&] { return editor->load(pmo::save_patch(pmo::Patch{})).ok; }));
    run_to(2 * kPart);
    CHECK(nlohmann::json::parse(plug.save_state()).at("modules").empty());
    if (released_while_empty) release();
    REQUIRE(history.undo());
    if (!released_while_empty) release();
    run_to(3 * kPart);
    CHECK(plug.save_state() == sounding);
    const auto peak = [&](size_t from, size_t to) {
      double top = 0.0;
      for (size_t i = from; i < to; ++i) top = std::max(top, std::abs(double(buf.out_l[i])));
      return top;
    };
    const auto step = [&](size_t from, size_t to) {
      double top = 0.0;
      for (size_t i = from + 1; i < to; ++i) top = std::max(top, std::abs(double(buf.out_l[i]) - double(buf.out_l[i - 1])));
      return top;
    };
    REQUIRE(peak(kPart / 2, kPart) > 1e-3);
    CHECK(step(kPart - 1, 2 * kPart) <= 1.05 * step(kPart / 2, kPart));
    CHECK(peak(kPart + 4800, 2 * kPart) < 1e-6);
    CHECK(peak(3 * kPart - 4800, 3 * kPart) < 1e-4);
    if (released_while_empty) CHECK(peak(2 * kPart, 3 * kPart) < 1e-6);
  }
}

TEST_CASE("shell: undoing deletion of a Module with an Exposed Control rebuilds the Engine and marks the host dirty") {
  const char* patched = R"({
    "format": 1,
    "settings": {"polyphony": 1, "block_size": 16, "seed": 0, "safety_limiter": false},
    "modules": [
      {"id": 1, "type": "audio_in"},
      {"id": 2, "type": "vca", "params": {"gain": 1.0}},
      {"id": 3, "type": "audio_out", "params": {"gain": 0.0}}
    ],
    "cables": [
      {"from": {"module": 1, "outlet": "left"}, "to": {"module": 2, "inlet": "in"}},
      {"from": {"module": 2, "outlet": "out"}, "to": {"module": 3, "inlet": "left"}}
    ],
    "exposed": [
      {"module": 2, "param": "gain", "label": "LEVEL", "slot": 0}
    ]
  })";
  Plugin plug;
  REQUIRE(plug.load_state(patch_text(patched)));
  plug.activate();
  const pmo_live_probe_t* probe = plug.probe();
  REQUIRE(probe->editor != nullptr);
  auto* editor = static_cast<pmo::ui::PatchEditor*>(probe->editor(plug.p));
  pmo::ui::PatchHistory history(*editor);
  constexpr size_t kFrames = 8192;
  Buffers buf(kFrames);
  size_t at = 0;
  auto run = [&](size_t blocks) {
    for (size_t i = 0; i < blocks; ++i) {
      EventList none;
      process(plug, 16, at, none, buf, 0.25f);
      at += 16;
    }
  };
  run(8);
  CHECK(buf.out_l[at - 1] > 0.2f);
  const uint64_t before = probe->edit_revision(plug.p);
  history.record("DELETE MODULE");
  REQUIRE(editor->delete_module(2));
  run(128);
  CHECK(std::abs(double(buf.out_l[at - 1])) < 1e-5);
  const uint64_t deleted = probe->edit_revision(plug.p);
  CHECK(deleted > before);
  REQUIRE(history.undo());
  const uint64_t undone = probe->edit_revision(plug.p);
  CHECK(undone > deleted);
  const auto saved = nlohmann::json::parse(plug.save_state());
  CHECK(saved.at("modules").size() == 3);
  CHECK(saved.at("exposed").size() == 1);
  run(128);
  CHECK(buf.out_l[at - 1] > 0.2f);
  REQUIRE(history.redo());
  run(128);
  CHECK(std::abs(double(buf.out_l[at - 1])) < 1e-5);
}

TEST_CASE("shell: live Module bypass through the real plugin crossfades click-free and save/reload keeps it") {
  const char* patch = R"({
    "format": 1,
    "settings": {"polyphony": 1, "block_size": 16, "seed": 0, "safety_limiter": false},
    "modules": [
      {"id": 1, "type": "audio_in"},
      {"id": 2, "type": "vca", "params": {"gain": 0.5}},
      {"id": 3, "type": "audio_out", "params": {"gain": 0.0}}
    ],
    "cables": [
      {"from": {"module": 1, "outlet": "left"}, "to": {"module": 2, "inlet": "in"}},
      {"from": {"module": 2, "outlet": "out"}, "to": {"module": 3, "inlet": "left"}},
      {"from": {"module": 2, "outlet": "out"}, "to": {"module": 3, "inlet": "right"}}
    ],
    "exposed": []
  })";
  Plugin plug;
  REQUIRE(plug.load_state(patch_text(patch)));
  plug.activate(48000.0, 16);
  const pmo_live_probe_t* probe = plug.probe();
  REQUIRE(probe->editor != nullptr);
  auto* editor = static_cast<pmo::ui::PatchEditor*>(probe->editor(plug.p));
  constexpr size_t kFrames = 8192;
  Buffers buf(kFrames);
  size_t at = 0;
  auto run = [&](size_t blocks) {
    for (size_t i = 0; i < blocks; ++i) {
      EventList none;
      process(plug, 16, at, none, buf, 0.1f);
      at += 16;
    }
  };
  run(16);
  for (size_t i = at - 64; i < at; ++i) CHECK(buf.out_l[i] == doctest::Approx(0.05f).epsilon(1e-4));
  const size_t transition = at;
  REQUIRE(editor->set_bypass(2, true));
  const std::string bypassed = plug.save_state();
  CHECK(nlohmann::json::parse(bypassed).at("modules").at(1).at("bypass") == true);
  run(80);
  CHECK(buf.out_l[transition] == doctest::Approx(0.05f).epsilon(1e-4));
  double max_step = 0.0;
  for (size_t i = transition + 1; i < at; ++i)
    max_step = std::max(max_step, std::abs(double(buf.out_l[i]) - double(buf.out_l[i - 1])));
  CAPTURE(max_step);
  CHECK(max_step <= 0.005);
  for (size_t i = transition + 16 + 260; i < at; ++i)
    CHECK(buf.out_l[i] == doctest::Approx(0.1f).epsilon(1e-4));

  Plugin fresh;
  REQUIRE(fresh.load_state(bypassed));
  REQUIRE(fresh.save_state() == bypassed);
  fresh.activate(48000.0, 16);
  Buffers reloaded(kFrames);
  size_t fresh_at = 0;
  auto fresh_run = [&](size_t blocks) {
    for (size_t i = 0; i < blocks; ++i) {
      EventList none;
      process(fresh, 16, fresh_at, none, reloaded, 0.1f);
      fresh_at += 16;
    }
  };
  fresh_run(32);
  for (size_t i = fresh_at - 64; i < fresh_at; ++i)
    CHECK(reloaded.out_l[i] == doctest::Approx(0.1f).epsilon(1e-4));

  auto* fresh_editor = static_cast<pmo::ui::PatchEditor*>(fresh.probe()->editor(fresh.p));
  REQUIRE(fresh_editor != nullptr);
  REQUIRE(fresh_editor->set_bypass(2, false));
  const size_t return_at = fresh_at;
  fresh_run(80);
  CHECK(reloaded.out_l[return_at] == doctest::Approx(0.1f).epsilon(1e-4));
  for (size_t i = return_at + 16 + 260; i < fresh_at; ++i)
    CHECK(reloaded.out_l[i] == doctest::Approx(0.05f).epsilon(1e-4));
}

namespace {

std::string audit_patch_text(double gain, double mix, const char* name, bool extra_cable) {
  nlohmann::json doc;
  doc["format"] = 1;
  if (name != nullptr) doc["name"] = name;
  doc["settings"] = {{"polyphony", 4}, {"block_size", 16}, {"rate_class", "normal"}, {"seed", 3},
                     {"safety_limiter", false}};
  doc["modules"] = nlohmann::json::array({
      {{"id", 1}, {"type", "audio_in"}},
      {{"id", 2}, {"type", "vca"}, {"params", {{"gain", gain}}}},
      {{"id", 4}, {"type", "drive"}, {"params", {{"drive", 4.0}, {"level", mix}}}},
      {{"id", 3}, {"type", "audio_out"}, {"params", {{"gain", 0.0}}}},
  });
  doc["cables"] = nlohmann::json::array({
      {{"from", {{"module", 1}, {"outlet", "left"}}}, {"to", {{"module", 2}, {"inlet", "in"}}}},
      {{"from", {{"module", 2}, {"outlet", "out"}}}, {"to", {{"module", 4}, {"inlet", "in"}}}},
      {{"from", {{"module", 4}, {"outlet", "out"}}}, {"to", {{"module", 3}, {"inlet", "left"}}}},
  });
  if (extra_cable)
    doc["cables"].push_back(
        {{"from", {{"module", 4}, {"outlet", "out"}}}, {"to", {{"module", 3}, {"inlet", "right"}}}});
  doc["exposed"] = nlohmann::json::array({
      {{"module", 2}, {"param", "gain"}, {"label", "LEVEL"}, {"slot", 0}},
      {{"module", 4}, {"param", "level"}, {"label", "LEVEL"}, {"slot", 1}},
  });
  return doc.dump();
}

const char* kAuditPatch = R"({
  "format": 1,
  "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
  "modules": [
    {"id": 1, "type": "audio_in"},
    {"id": 2, "type": "vca", "params": {"gain": 1.0}},
    {"id": 3, "type": "audio_out", "params": {"gain": 0.0}}
  ],
  "cables": [
    {"from": {"module": 1, "outlet": "left"}, "to": {"module": 2, "inlet": "in"}},
    {"from": {"module": 2, "outlet": "out"}, "to": {"module": 3, "inlet": "left"}}
  ],
  "exposed": [{"module": 2, "param": "gain", "label": "LEVEL", "slot": 0}]
})";

void timer_tick(Plugin& plug) {
  const auto* timer = plug.ext<clap_plugin_timer_support_t>(CLAP_EXT_TIMER_SUPPORT);
  REQUIRE(timer != nullptr);
  timer->on_timer(plug.p, 0);
}

double host_slot(Plugin& plug, int slot) {
  const auto* params = plug.ext<clap_plugin_params_t>(CLAP_EXT_PARAMS);
  double value = -1.0;
  REQUIRE(params != nullptr);
  REQUIRE(params->get_value(plug.p, kSlotBase + uint32_t(slot), &value));
  return value;
}

const pmo::ParamInfo& audit_vca_gain() {
  const pmo::RegistryEntry* entry = pmo::Registry::global().find("vca");
  REQUIRE(entry != nullptr);
  return entry->info->params[0];
}

double gain_slot(double gain) { return double(pmo::slot_from_param(audit_vca_gain(), float(gain))); }

const pmo::ParamInfo& audit_audio_out_gain() {
  const pmo::RegistryEntry* entry = pmo::Registry::global().find("audio_out");
  REQUIRE(entry != nullptr);
  const int index = pmo::index_of(entry->info->params, "gain");
  REQUIRE(index >= 0);
  return entry->info->params[size_t(index)];
}

}

TEST_CASE("shell: undoing a structural edit keeps later host automation in Engine, Slot and saved Patch") {
  Plugin plug;
  REQUIRE(plug.load_state(patch_text(kAuditPatch)));
  plug.activate();
  const pmo_live_probe_t* probe = plug.probe();
  REQUIRE(probe->editor != nullptr);
  REQUIRE(probe->engine_param != nullptr);
  auto* editor = static_cast<pmo::ui::PatchEditor*>(probe->editor(plug.p));
  pmo::ui::PatchHistory history(*editor);
  Buffers buf(4096);
  size_t at = 0;
  auto run = [&](size_t blocks, float input = 0.25f) {
    for (size_t i = 0; i < blocks; ++i) {
      EventList none;
      process(plug, 16, at, none, buf, input);
      at += 16;
    }
  };
  run(16);
  CHECK(buf.out_l[at - 1] == doctest::Approx(0.25f).epsilon(1e-5));

  history.record("ADD MODULE");
  REQUIRE(editor->add_module("vca", 420.0, 320.0) != 0);
  run(4);
  {
    EventList slot;
    slot.slot_value(0, 0, gain_slot(-0.5));
    process(plug, 16, at, slot, buf, 0.25f);
    at += 16;
  }
  timer_tick(plug);
  run(24);
  CHECK(editor->find_module(2)->params.at("gain") == doctest::Approx(-0.5));
  CHECK(probe->engine_param(plug.p, 2, "gain", nullptr) == false);
  double live = 0.0;
  REQUIRE(probe->engine_param(plug.p, 2, "gain", &live));
  CHECK(live == doctest::Approx(-0.5).epsilon(1e-5));
  CHECK(buf.out_l[at - 1] == doctest::Approx(-0.125f).epsilon(1e-5));
  CHECK(host_slot(plug, 0) == doctest::Approx(gain_slot(-0.5)).epsilon(1e-5));

  REQUIRE(history.undo());
  run(48);
  CHECK(editor->save().find("420") == std::string::npos);
  const auto saved = nlohmann::json::parse(plug.save_state());
  CHECK(saved.at("modules").size() == 3);
  for (const auto& m : saved.at("modules"))
    if (m.at("id") == 2) CHECK(m.at("params").at("gain") == doctest::Approx(-0.5));
  REQUIRE(probe->engine_param(plug.p, 2, "gain", &live));
  CHECK(live == doctest::Approx(-0.5).epsilon(1e-5));
  CHECK(host_slot(plug, 0) == doctest::Approx(gain_slot(-0.5)).epsilon(1e-5));
  CHECK(buf.out_l[at - 1] == doctest::Approx(-0.125f).epsilon(1e-5));

  REQUIRE(history.redo());
  run(48);
  const auto redone = nlohmann::json::parse(plug.save_state());
  CHECK(redone.at("modules").size() == 4);
  REQUIRE(probe->engine_param(plug.p, 2, "gain", &live));
  CHECK(live == doctest::Approx(-0.5).epsilon(1e-5));
  CHECK(host_slot(plug, 0) == doctest::Approx(gain_slot(-0.5)).epsilon(1e-5));
  CHECK(buf.out_l[at - 1] == doctest::Approx(-0.125f).epsilon(1e-5));
}

TEST_CASE("shell: undoing a Cable deletion restores the Cable and keeps later host automation in Engine and Slot") {
  Plugin plug;
  REQUIRE(plug.load_state(patch_text(kAuditPatch)));
  plug.activate();
  const pmo_live_probe_t* probe = plug.probe();
  auto* editor = static_cast<pmo::ui::PatchEditor*>(probe->editor(plug.p));
  pmo::ui::PatchHistory history(*editor);
  Buffers buf(4096);
  size_t at = 0;
  auto run = [&](size_t blocks) {
    for (size_t i = 0; i < blocks; ++i) {
      EventList none;
      process(plug, 16, at, none, buf, 0.25f);
      at += 16;
    }
  };
  history.record("DISCONNECT CABLE");
  REQUIRE(editor->remove_cable(1));
  run(8);
  {
    EventList slot;
    slot.slot_value(0, 0, gain_slot(-0.5));
    process(plug, 16, at, slot, buf, 0.25f);
    at += 16;
  }
  timer_tick(plug);
  run(24);
  CHECK(editor->patch().cables.size() == 1);
  double live = 0.0;
  REQUIRE(probe->engine_param(plug.p, 2, "gain", &live));
  CHECK(live == doctest::Approx(-0.5).epsilon(1e-5));
  CHECK(host_slot(plug, 0) == doctest::Approx(gain_slot(-0.5)).epsilon(1e-5));

  REQUIRE(history.undo());
  run(160);
  CHECK(editor->patch().cables.size() == 2);
  const auto saved = nlohmann::json::parse(plug.save_state());
  CHECK(saved.at("cables").size() == 2);
  CHECK(editor->find_module(2)->params.at("gain") == doctest::Approx(-0.5));
  REQUIRE(probe->engine_param(plug.p, 2, "gain", &live));
  CHECK(live == doctest::Approx(-0.5).epsilon(1e-5));
  CHECK(host_slot(plug, 0) == doctest::Approx(gain_slot(-0.5)).epsilon(1e-5));
  CHECK(buf.out_l[at - 1] == doctest::Approx(-0.125f).epsilon(1e-5));
}

TEST_CASE("shell: open and state load restore Engine and Slot after a knob turn without a click") {
  const std::string old_text = patch_text(kAuditPatch);
  Plugin plug;
  REQUIRE(plug.load_state(old_text));
  plug.activate();
  const pmo_live_probe_t* probe = plug.probe();
  auto* editor = static_cast<pmo::ui::PatchEditor*>(probe->editor(plug.p));
  pmo::ui::PatchHistory history(*editor);
  Buffers buf(8192);
  size_t at = 0;
  auto run = [&](size_t blocks) {
    for (size_t i = 0; i < blocks; ++i) {
      EventList none;
      process(plug, 16, at, none, buf, 0.25f);
      at += 16;
    }
  };
  double live = 0.0;
  REQUIRE(editor->set_param(2, "gain", 0.5));
  run(32);
  REQUIRE(probe->engine_param(plug.p, 2, "gain", &live));
  CHECK(live == doctest::Approx(0.5).epsilon(1e-5));
  CHECK(host_slot(plug, 0) == doctest::Approx(gain_slot(0.5)).epsilon(1e-5));

  const size_t load_start = at;
  REQUIRE(plug.load_state(old_text));
  run(48);
  double peak_step = 0.0;
  for (size_t i = load_start + 1; i < at; ++i)
    peak_step = std::max(peak_step, std::abs(double(buf.out_l[i]) - double(buf.out_l[i - 1])));
  CAPTURE(peak_step);
  CHECK(peak_step <= 0.005);
  REQUIRE(probe->engine_param(plug.p, 2, "gain", &live));
  CHECK(live == doctest::Approx(1.0).epsilon(1e-5));
  CHECK(host_slot(plug, 0) == doctest::Approx(1.0).epsilon(1e-5));
  CHECK(buf.out_l[at - 1] == doctest::Approx(0.25f).epsilon(1e-5));

  REQUIRE(editor->set_param(2, "gain", 0.5));
  run(32);
  REQUIRE(probe->engine_param(plug.p, 2, "gain", &live));
  CHECK(live == doctest::Approx(0.5).epsilon(1e-5));
  const std::string before_open = editor->save();
  REQUIRE(history.group("OPEN FILE", [&] { REQUIRE(editor->load(old_text).ok); }));
  run(48);
  REQUIRE(probe->engine_param(plug.p, 2, "gain", &live));
  CHECK(live == doctest::Approx(1.0).epsilon(1e-5));
  CHECK(host_slot(plug, 0) == doctest::Approx(1.0).epsilon(1e-5));
  CHECK(buf.out_l[at - 1] == doctest::Approx(0.25f).epsilon(1e-5));

  REQUIRE(history.undo());
  run(48);
  CHECK(editor->save() == before_open);
  REQUIRE(probe->engine_param(plug.p, 2, "gain", &live));
  CHECK(live == doctest::Approx(0.5).epsilon(1e-5));
  CHECK(host_slot(plug, 0) == doctest::Approx(gain_slot(0.5)).epsilon(1e-5));
  CHECK(buf.out_l[at - 1] == doctest::Approx(0.125f).epsilon(1e-5));

  REQUIRE(history.redo());
  run(48);
  REQUIRE(probe->engine_param(plug.p, 2, "gain", &live));
  CHECK(live == doctest::Approx(1.0).epsilon(1e-5));
  CHECK(host_slot(plug, 0) == doctest::Approx(1.0).epsilon(1e-5));
  CHECK(buf.out_l[at - 1] == doctest::Approx(0.25f).epsilon(1e-5));
}

namespace {

std::atomic<bool> compile_hook_armed{false};
std::atomic<bool> compile_hook_entered{false};
std::atomic<bool> compile_hook_release{false};

struct CompileHook {
  enum In { kIn };
  enum Out { kOut };
  static constexpr pmo::PortInfo inlets[] = {{"in", "In"}};
  static constexpr pmo::PortInfo outlets[] = {{"out", "Out"}};
  static constexpr std::array<pmo::ParamInfo, 0> params{};
  static constexpr pmo::ModuleInfo info = {"compile_hook", "Compile Hook", inlets, outlets, params, "Test", ""};
  void prepare(const pmo::Setup&) {
    if (!compile_hook_armed.exchange(false)) return;
    compile_hook_entered.store(true);
    while (!compile_hook_release.load()) std::this_thread::yield();
  }
  void reset() {}
  void process(const pmo::LaneIo& io) {
    const float* in = io.in(kIn);
    float* out = io.out(kOut);
    for (int i = 0; i < io.frames; ++i) out[i] = in[i];
  }
};

const char* kCompileHookPatch = R"({
  "format": 1,
  "settings": {"polyphony": 1, "block_size": 16, "seed": 0, "safety_limiter": false},
  "modules": [
    {"id": 1, "type": "audio_in"},
    {"id": 9, "type": "compile_hook"},
    {"id": 2, "type": "vca", "params": {"gain": 1.0}},
    {"id": 3, "type": "audio_out", "params": {"gain": 0.0}}
  ],
  "cables": [
    {"from": {"module": 1, "outlet": "left"}, "to": {"module": 9, "inlet": "in"}},
    {"from": {"module": 9, "outlet": "out"}, "to": {"module": 2, "inlet": "in"}},
    {"from": {"module": 2, "outlet": "out"}, "to": {"module": 3, "inlet": "left"}}
  ],
  "exposed": [{"module": 2, "param": "gain", "label": "LEVEL", "slot": 0}]
})";

const char* kNoCompileHookPatch = R"({
  "format": 1,
  "settings": {"polyphony": 1, "block_size": 16, "seed": 0, "safety_limiter": false},
  "modules": [
    {"id": 1, "type": "audio_in"},
    {"id": 2, "type": "vca", "params": {"gain": 1.0}},
    {"id": 3, "type": "audio_out", "params": {"gain": 0.0}}
  ],
  "cables": [
    {"from": {"module": 1, "outlet": "left"}, "to": {"module": 2, "inlet": "in"}},
    {"from": {"module": 2, "outlet": "out"}, "to": {"module": 3, "inlet": "left"}}
  ],
  "exposed": [{"module": 2, "param": "gain", "label": "LEVEL", "slot": 0}]
})";

}

TEST_CASE("shell: a re-sent Slot value never replaces newer host automation") {
  Plugin plug;
  REQUIRE(plug.load_state(patch_text(kAuditPatch)));
  plug.activate();
  const pmo_live_probe_t* probe = plug.probe();
  REQUIRE(probe->editor != nullptr);
  auto* editor = static_cast<pmo::ui::PatchEditor*>(probe->editor(plug.p));
  Buffers buf(2048);
  size_t at = 0;
  auto run = [&](size_t blocks) {
    for (size_t i = 0; i < blocks; ++i) {
      EventList none;
      process(plug, 16, at, none, buf, 0.1f);
      at += 16;
    }
  };
  run(8);
  {
    EventList slot;
    slot.slot_value(0, 0, gain_slot(0.5));
    process(plug, 16, at, slot, buf, 0.1f);
    at += 16;
  }
  for (int i = 0; i < 2043; ++i) REQUIRE(editor->set_param(3, "gain", double(i % 100) / 100.0));
  REQUIRE(editor->set_cable_amount(0, 0.5));
  {
    EventList slot;
    slot.slot_value(0, 0, gain_slot(-0.5));
    process(plug, 16, at, slot, buf, 0.1f);
    at += 16;
  }
  plug.p->on_main_thread(plug.p);
  run(32);
  double live = 0.0;
  REQUIRE(probe->engine_param(plug.p, 2, "gain", &live));
  CHECK(live == doctest::Approx(-0.5).epsilon(1e-5));
  CHECK(host_slot(plug, 0) == doctest::Approx(gain_slot(-0.5)).epsilon(1e-5));
}

TEST_CASE("shell: a queued Slot edit keeps its value when its control is unexposed or rebound") {
  {
    Plugin plug;
    REQUIRE(plug.load_state(patch_text(kAuditPatch)));
    plug.activate();
    const pmo_live_probe_t* probe = plug.probe();
    auto* editor = static_cast<pmo::ui::PatchEditor*>(probe->editor(plug.p));
    Buffers buf(2048);
    size_t at = 0;
    auto run = [&](size_t blocks) {
      for (size_t i = 0; i < blocks; ++i) {
        EventList none;
        process(plug, 16, at, none, buf, 0.1f);
        at += 16;
      }
    };
    run(8);
    REQUIRE(editor->set_param(2, "gain", 0.5));
    REQUIRE(editor->set_param(2, "gain", 1.0));
    REQUIRE(editor->unexpose(2, "gain"));
    run(32);
    double live = 0.0;
    REQUIRE(probe->engine_param(plug.p, 2, "gain", &live));
    CHECK(live == doctest::Approx(1.0).epsilon(1e-5));
    CHECK(editor->find_module(2)->params.at("gain") == doctest::Approx(1.0));
  }
  {
    Plugin plug;
    REQUIRE(plug.load_state(patch_text(kAuditPatch)));
    plug.activate();
    const pmo_live_probe_t* probe = plug.probe();
    auto* editor = static_cast<pmo::ui::PatchEditor*>(probe->editor(plug.p));
    Buffers buf(2048);
    size_t at = 0;
    auto run = [&](size_t blocks) {
      for (size_t i = 0; i < blocks; ++i) {
        EventList none;
        process(plug, 16, at, none, buf, 0.1f);
        at += 16;
      }
    };
    run(8);
    REQUIRE(editor->set_param(2, "gain", 0.5));
    REQUIRE(editor->set_param(2, "gain", 1.0));
    REQUIRE(editor->unexpose(2, "gain"));
    REQUIRE(editor->expose(3, "gain") >= 0);
    run(32);
    double live = 0.0;
    REQUIRE(probe->engine_param(plug.p, 2, "gain", &live));
    CHECK(live == doctest::Approx(1.0).epsilon(1e-5));
    CHECK(editor->find_module(2)->params.at("gain") == doctest::Approx(1.0));
  }
}

TEST_CASE("shell: unexposing after host automation keeps its value in Patch and Engine") {
  Plugin plug;
  REQUIRE(plug.load_state(patch_text(kAuditPatch)));
  plug.activate();
  const pmo_live_probe_t* probe = plug.probe();
  auto* editor = static_cast<pmo::ui::PatchEditor*>(probe->editor(plug.p));
  Buffers buf(2048);
  size_t at = 0;
  auto run = [&](size_t blocks) {
    for (size_t i = 0; i < blocks; ++i) {
      EventList none;
      process(plug, 16, at, none, buf, 0.1f);
      at += 16;
    }
  };
  run(8);
  {
    EventList slot;
    slot.slot_value(0, 0, gain_slot(-0.5));
    process(plug, 16, at, slot, buf, 0.1f);
    at += 16;
  }
  REQUIRE(editor->unexpose(2, "gain"));
  run(32);
  double live = 0.0;
  REQUIRE(probe->engine_param(plug.p, 2, "gain", &live));
  CHECK(live == doctest::Approx(-0.5).epsilon(1e-5));
  CHECK(editor->find_module(2)->params.at("gain") == doctest::Approx(-0.5));
}

TEST_CASE("shell: exposing onto an automated free Slot starts at the control value") {
  Plugin plug;
  REQUIRE(plug.load_state(patch_text(kAuditPatch)));
  plug.activate();
  const pmo_live_probe_t* probe = plug.probe();
  auto* editor = static_cast<pmo::ui::PatchEditor*>(probe->editor(plug.p));
  Buffers buf(2048);
  size_t at = 0;
  auto run = [&](size_t blocks) {
    for (size_t i = 0; i < blocks; ++i) {
      EventList none;
      process(plug, 16, at, none, buf, 0.1f);
      at += 16;
    }
  };
  run(8);
  {
    EventList slot;
    slot.slot_value(0, 1, 0.9);
    process(plug, 16, at, slot, buf, 0.1f);
    at += 16;
  }
  REQUIRE(editor->expose(3, "gain") == 1);
  const double expected = double(pmo::slot_from_param(audit_audio_out_gain(), 0.0f));
  CHECK(host_slot(plug, 1) == doctest::Approx(expected).epsilon(1e-5));
  CHECK(host_slot(plug, 1) != doctest::Approx(0.9));
  run(32);
  double live = 0.0;
  REQUIRE(probe->engine_param(plug.p, 3, "gain", &live));
  CHECK(live == doctest::Approx(0.0).epsilon(1e-5));
  CHECK(editor->find_module(3)->params.at("gain") == doctest::Approx(0.0));
}

TEST_CASE("shell: exposing a second control while the host automates the first keeps Slot, Patch and Engine in agreement") {
  Plugin plug;
  REQUIRE(plug.load_state(patch_text(kAuditPatch)));
  plug.activate();
  const pmo_live_probe_t* probe = plug.probe();
  auto* editor = static_cast<pmo::ui::PatchEditor*>(probe->editor(plug.p));
  Buffers buf(128);
  auto run = [&](size_t blocks) {
    for (size_t i = 0; i < blocks; ++i) {
      EventList none;
      process(plug, 16, 0, none, buf, 0.1f);
    }
  };
  run(8);
  bool exposed = false;
  std::atomic<int> go{0};
  std::atomic<int> done{0};
  std::atomic<bool> quit{false};
  std::thread audio([&] {
    int seen = 0;
    while (!quit.load(std::memory_order_acquire)) {
      const int g = go.load(std::memory_order_acquire);
      if (g == seen) continue;
      seen = g;
      for (int k = 0; k < (g % 97) * 4; ++k) std::atomic_signal_fence(std::memory_order_seq_cst);
      EventList slot;
      slot.slot_value(0, 0, 0.25 + 0.5 * double((g * 37) % 101) / 101.0);
      process(plug, 16, 0, slot, buf, 0.1f);
      done.store(g, std::memory_order_release);
    }
  });
  for (int i = 1; i <= 1000; ++i) {
    CAPTURE(i);
    const double value = 0.25 + 0.5 * double((i * 37) % 101) / 101.0;
    go.store(i, std::memory_order_release);
    if (exposed) editor->unexpose(3, "gain");
    else editor->expose(3, "gain");
    exposed = !exposed;
    while (done.load(std::memory_order_acquire) != i) std::this_thread::yield();
    timer_tick(plug);
    run(32);
    const double gain = double(pmo::param_from_slot(audit_vca_gain(), float(value)));
    double live = 0.0;
    REQUIRE(probe->engine_param(plug.p, 2, "gain", &live));
    CHECK(host_slot(plug, 0) == doctest::Approx(value).epsilon(1e-5));
    CHECK(editor->find_module(2)->params.at("gain") == doctest::Approx(gain).epsilon(1e-4));
    CHECK(live == doctest::Approx(gain).epsilon(1e-4));
  }
  quit.store(true, std::memory_order_release);
  audio.join();
}

TEST_CASE("shell: host automation that lands during a schedule compile survives in Slot, Patch and Engine") {
  pmo::ensure_builtin_modules();
  if (pmo::Registry::global().find("compile_hook") == nullptr)
    pmo::Registry::global().add(pmo::entry_of<CompileHook>());
  const std::string with_hook = patch_text(kCompileHookPatch);
  const std::string without_hook = patch_text(kNoCompileHookPatch);
  Plugin plug;
  REQUIRE(plug.load_state(with_hook));
  plug.activate();
  REQUIRE(plug.load_state(without_hook));
  const pmo_live_probe_t* probe = plug.probe();
  REQUIRE(probe->editor != nullptr);
  auto* editor = static_cast<pmo::ui::PatchEditor*>(probe->editor(plug.p));
  Buffers buf(1024);
  compile_hook_armed.store(true);
  compile_hook_entered.store(false);
  compile_hook_release.store(false);
  std::thread audio([&] {
    for (int i = 0; i < 2000000 && !compile_hook_entered.load(); ++i) std::this_thread::yield();
    if (!compile_hook_entered.load()) {
      compile_hook_release.store(true);
      return;
    }
    EventList slot;
    slot.slot_value(0, 0, gain_slot(-0.5));
    process(plug, 16, 0, slot, buf, 0.25f);
    compile_hook_release.store(true);
  });
  REQUIRE(plug.load_state(with_hook));
  audio.join();
  REQUIRE(compile_hook_entered.load());
  timer_tick(plug);
  size_t at = 0;
  for (int i = 0; i < 48; ++i) {
    EventList none;
    process(plug, 16, at, none, buf, 0.25f);
    at += 16;
  }
  double live = 0.0;
  REQUIRE(probe->engine_param(plug.p, 2, "gain", &live));
  CHECK(live == doctest::Approx(-0.5).epsilon(1e-5));
  CHECK(editor->find_module(2)->params.at("gain") == doctest::Approx(-0.5));
  CHECK(host_slot(plug, 0) == doctest::Approx(gain_slot(-0.5)).epsilon(1e-5));
}

TEST_CASE("shell: exposing another control before the timer keeps host automation in Slot, Patch and Engine") {
  Plugin plug;
  REQUIRE(plug.load_state(patch_text(kAuditPatch)));
  plug.activate();
  const pmo_live_probe_t* probe = plug.probe();
  REQUIRE(probe->editor != nullptr);
  auto* editor = static_cast<pmo::ui::PatchEditor*>(probe->editor(plug.p));
  Buffers buf(512);
  size_t at = 0;
  auto run = [&](size_t blocks) {
    for (size_t i = 0; i < blocks; ++i) {
      EventList none;
      process(plug, 16, at, none, buf, 0.25f);
      at += 16;
    }
  };
  {
    EventList slot;
    slot.slot_value(0, 0, gain_slot(-0.5));
    process(plug, 16, at, slot, buf, 0.25f);
    at += 16;
  }
  REQUIRE(editor->expose(3, "gain") >= 0);
  run(24);
  double live = 0.0;
  REQUIRE(probe->engine_param(plug.p, 2, "gain", &live));
  CHECK(live == doctest::Approx(-0.5).epsilon(1e-5));
  CHECK(editor->find_module(2)->params.at("gain") == doctest::Approx(-0.5));
  CHECK(host_slot(plug, 0) == doctest::Approx(gain_slot(-0.5)).epsilon(1e-5));
}

TEST_CASE("shell: a load keeps host automation only on the same Slot binding") {
  pmo::ensure_builtin_modules();
  if (pmo::Registry::global().find("compile_hook") == nullptr)
    pmo::Registry::global().add(pmo::entry_of<CompileHook>());
  const std::string with_hook = patch_text(kCompileHookPatch);
  const std::string without_hook = patch_text(kNoCompileHookPatch);
  auto hook_patch = [](uint32_t module, const char* param, double gain) {
    nlohmann::json doc = nlohmann::json::parse(kCompileHookPatch);
    for (auto& m : doc.at("modules"))
      if (m.at("id") == 2) m["params"]["gain"] = gain;
    doc.at("exposed").at(0)["module"] = module;
    doc.at("exposed").at(0)["param"] = param;
    return patch_text(doc.dump().c_str());
  };
  {
    Plugin plug;
    REQUIRE(plug.load_state(with_hook));
    plug.activate();
    REQUIRE(plug.load_state(without_hook));
    const pmo_live_probe_t* probe = plug.probe();
    auto* editor = static_cast<pmo::ui::PatchEditor*>(probe->editor(plug.p));
    Buffers buf(1024);
    compile_hook_armed.store(true);
    compile_hook_entered.store(false);
    compile_hook_release.store(false);
    std::thread audio([&] {
      for (int i = 0; i < 2000000 && !compile_hook_entered.load(); ++i) std::this_thread::yield();
      if (!compile_hook_entered.load()) {
        compile_hook_release.store(true);
        return;
      }
      EventList slot;
      slot.slot_value(0, 0, gain_slot(-0.5));
      process(plug, 16, 0, slot, buf, 0.25f);
      compile_hook_release.store(true);
    });
    REQUIRE(plug.load_state(hook_patch(2, "gain", 0.5)));
    audio.join();
    REQUIRE(compile_hook_entered.load());
    for (int i = 0; i < 32; ++i) {
      EventList none;
      process(plug, 16, 0, none, buf, 0.25f);
    }
    double live = 0.0;
    REQUIRE(probe->engine_param(plug.p, 2, "gain", &live));
    CHECK(live == doctest::Approx(-0.5).epsilon(1e-5));
    CHECK(editor->find_module(2)->params.at("gain") == doctest::Approx(-0.5));
    CHECK(host_slot(plug, 0) == doctest::Approx(gain_slot(-0.5)).epsilon(1e-5));
  }
  {
    Plugin plug;
    REQUIRE(plug.load_state(with_hook));
    plug.activate();
    REQUIRE(plug.load_state(without_hook));
    const pmo_live_probe_t* probe = plug.probe();
    auto* editor = static_cast<pmo::ui::PatchEditor*>(probe->editor(plug.p));
    Buffers buf(1024);
    compile_hook_armed.store(true);
    compile_hook_entered.store(false);
    compile_hook_release.store(false);
    std::thread audio([&] {
      for (int i = 0; i < 2000000 && !compile_hook_entered.load(); ++i) std::this_thread::yield();
      if (!compile_hook_entered.load()) {
        compile_hook_release.store(true);
        return;
      }
      EventList slot;
      slot.slot_value(0, 0, gain_slot(-0.5));
      process(plug, 16, 0, slot, buf, 0.25f);
      compile_hook_release.store(true);
    });
    REQUIRE(plug.load_state(hook_patch(3, "gain", 1.0)));
    audio.join();
    REQUIRE(compile_hook_entered.load());
    for (int i = 0; i < 32; ++i) {
      EventList none;
      process(plug, 16, 0, none, buf, 0.25f);
    }
    double live = 0.0;
    REQUIRE(probe->engine_param(plug.p, 3, "gain", &live));
    CHECK(live == doctest::Approx(0.0).epsilon(1e-5));
    CHECK(editor->find_module(3)->params.at("gain") == doctest::Approx(0.0));
    CHECK(host_slot(plug, 0) ==
          doctest::Approx(double(pmo::slot_from_param(audit_audio_out_gain(), 0.0f))).epsilon(1e-5));
  }
}

TEST_CASE("shell: an ordinary structure edit keeps the live automated Parameter value") {
  Plugin plug;
  REQUIRE(plug.load_state(patch_text(kAuditPatch)));
  plug.activate();
  const pmo_live_probe_t* probe = plug.probe();
  auto* editor = static_cast<pmo::ui::PatchEditor*>(probe->editor(plug.p));
  pmo::ui::PatchHistory history(*editor);
  Buffers buf(2048);
  size_t at = 0;
  auto run = [&](size_t blocks) {
    for (size_t i = 0; i < blocks; ++i) {
      EventList none;
      process(plug, 16, at, none, buf, 0.25f);
      at += 16;
    }
  };
  {
    EventList slot;
    slot.slot_value(0, 0, gain_slot(-0.5));
    process(plug, 16, at, slot, buf, 0.25f);
    at += 16;
  }
  timer_tick(plug);
  run(24);
  history.group("ADD MODULE", [&] { REQUIRE(editor->add_module("vca", 460.0, 320.0) != 0); });
  run(32);
  double live = 0.0;
  REQUIRE(probe->engine_param(plug.p, 2, "gain", &live));
  CHECK(live == doctest::Approx(-0.5).epsilon(1e-5));
  CHECK(host_slot(plug, 0) == doctest::Approx(gain_slot(-0.5)).epsilon(1e-5));
  const auto saved = nlohmann::json::parse(plug.save_state());
  for (const auto& m : saved.at("modules"))
    if (m.at("id") == 2) CHECK(m.at("params").at("gain") == doctest::Approx(-0.5));
  CHECK(buf.out_l[at - 1] == doctest::Approx(-0.125f).epsilon(1e-5));
}

namespace {

void run_edit_fuzz(uint32_t seed, int steps, int burst) {
  const std::string initial = patch_text(audit_patch_text(0.5, 0.5, "INITIAL", false).c_str());
  const std::string open_a = patch_text(audit_patch_text(0.8, 0.3, "OPEN A", false).c_str());
  const std::string open_b = patch_text(audit_patch_text(-0.25, 0.75, "OPEN B", true).c_str());
  const std::string state_c = patch_text(audit_patch_text(0.9, 0.6, "STATE C", true).c_str());
  const pmo::Registry& registry = pmo::Registry::global();

  {
    std::mt19937 rng(seed);
    auto pick = [&](size_t n) { return n == 0 ? size_t(0) : size_t(rng() % n); };
    auto uniform = [&](double lo, double hi) { return lo + (hi - lo) * (double(rng() % 10000u) / 10000.0); };
    Plugin plug;
    REQUIRE(plug.load_state(initial));
    plug.activate();
    const pmo_live_probe_t* probe = plug.probe();
    REQUIRE(probe->editor != nullptr);
    REQUIRE(probe->engine_param != nullptr);
    auto* editor = static_cast<pmo::ui::PatchEditor*>(probe->editor(plug.p));
    pmo::ui::PatchHistory history(*editor);
    const auto* params = plug.ext<clap_plugin_params_t>(CLAP_EXT_PARAMS);
    REQUIRE(params != nullptr);
    Buffers buf(16);
    auto run_blocks = [&](size_t blocks) {
      for (size_t i = 0; i < blocks; ++i) {
        EventList none;
        process(plug, 16, 0, none, buf, 0.1f);
      }
    };
    auto settle = [&] {
      timer_tick(plug);
      run_blocks(40);
      timer_tick(plug);
      run_blocks(16);
      timer_tick(plug);
    };
    auto check = [&](int step, int op) {
      CAPTURE(seed);
      CAPTURE(step);
      CAPTURE(op);
      const std::string saved = plug.save_state();
      CHECK(editor->save() == saved);
      const auto doc = nlohmann::json::parse(saved);
      std::array<double, 64> expected_slots{};
      for (const auto& exposed : doc.at("exposed")) {
        const uint32_t module_id = exposed.at("module").get<uint32_t>();
        const std::string param = exposed.at("param").get<std::string>();
        const int slot = exposed.at("slot").get<int>();
        if (slot < 0 || slot >= 64) continue;
        const pmo::ModuleInfo* info = editor->info_of(module_id);
        if (info == nullptr) continue;
        const int index = pmo::index_of(info->params, param);
        if (index < 0) continue;
        double value = info->params[size_t(index)].def;
        for (const auto& module : doc.at("modules"))
          if (module.at("id") == module_id && module.contains("params") && module.at("params").contains(param))
            value = module.at("params").at(param).get<double>();
        expected_slots[size_t(slot)] =
            double(pmo::slot_from_param(info->params[size_t(index)], float(value)));
      }
      for (int slot = 0; slot < 64; ++slot) {
        double raw = -1.0;
        REQUIRE(params->get_value(plug.p, kSlotBase + uint32_t(slot), &raw));
        if (std::abs(raw - expected_slots[size_t(slot)]) > 1e-5) {
          CAPTURE(slot);
          CAPTURE(raw);
          CAPTURE(expected_slots[size_t(slot)]);
          CHECK(raw == doctest::Approx(expected_slots[size_t(slot)]).epsilon(1e-5));
        }
      }
      for (const auto& module : doc.at("modules")) {
        const uint32_t id = module.at("id").get<uint32_t>();
        const std::string type = module.at("type").get<std::string>();
        const pmo::RegistryEntry* entry = registry.find(type);
        if (entry == nullptr) continue;
        if (!module.contains("params")) continue;
        for (const auto& [param, json_value] : module.at("params").items()) {
          const int index = pmo::index_of(entry->info->params, param);
          if (index < 0) continue;
          const double expected = json_value.get<double>();
          double live = 0.0;
          if (!probe->engine_param(plug.p, id, param.c_str(), &live)) {
            CAPTURE(id);
            CAPTURE(param);
            CHECK_MESSAGE(false, "Engine has no value for Parameter");
            continue;
          }
          const double want = double(float(expected));
          if (std::abs(live - want) > 1e-4 * std::max(1.0, std::abs(want))) {
            CAPTURE(id);
            CAPTURE(param);
            CAPTURE(live);
            CAPTURE(want);
            CHECK(live == doctest::Approx(want).epsilon(1e-4));
          }
        }
      }
    };

    settle();
    check(-1, 0);
    for (int step = 0; step < steps; ++step) {
      const int op = int(pick(12));
      CAPTURE(seed);
      CAPTURE(step);
      CAPTURE(op);
      switch (op) {
        case 0:
        case 1: {
          std::vector<std::pair<uint32_t, const pmo::ParamInfo*>> choices;
          for (const pmo::PatchModule& m : editor->patch().modules) {
            const pmo::ModuleInfo* info = editor->info_of(m.id);
            if (info == nullptr) continue;
            for (const pmo::ParamInfo& p : info->params)
              if (p.unit != pmo::Unit::Choice && !p.structural)
                choices.push_back({m.id, &p});
          }
          if (!choices.empty()) {
            const auto [id, p] = choices[pick(choices.size())];
            const double value = std::round(uniform(double(p->min), double(p->max)) * 1000.0) / 1000.0;
            history.group("EDIT PARAM", [&] { editor->set_param(id, p->id, value); });
          }
          break;
        }
        case 2: {
          std::vector<uint32_t> ids;
          for (uint32_t id : {2u, 4u})
            if (editor->find_module(id) != nullptr && pmo::can_bypass(editor->find_module(id)->type))
              ids.push_back(id);
          if (!ids.empty()) {
            const uint32_t id = ids[pick(ids.size())];
            const bool next = !editor->find_module(id)->bypass.value_or(false);
            history.group("EDIT BYPASS", [&] { editor->set_bypass(id, next); });
          }
          break;
        }
        case 3: {
          const auto& modules = editor->patch().modules;
          if (!modules.empty()) {
            const uint32_t id = modules[pick(modules.size())].id;
            history.group("MOVE MODULE", [&] {
              editor->move_module(id, double(int(uniform(40.0, 600.0))), double(int(uniform(60.0, 420.0))));
            });
          }
          break;
        }
        case 4: {
          const size_t count = editor->patch().cables.size();
          if (count > 0) {
            const size_t index = pick(count);
            const double amount = std::round(uniform(-2.0, 2.0) * 20.0) / 20.0;
            history.group("EDIT CABLE AMOUNT", [&] { editor->set_cable_amount(index, amount); });
          }
          break;
        }
        case 5: {
          history.group("ADD CABLE", [&] { editor->add_cable(1, "left", 2, "in", ""); });
          break;
        }
        case 6: {
          const int slot = int(pick(2));
          EventList slot_event;
          slot_event.slot_value(0, slot, uniform(0.05, 0.95));
          process(plug, burst > 1 ? uint32_t(1 + pick(16)) : 16u, 0, slot_event, buf, 0.1f);
          break;
        }
        case 7: {
          if (history.can_undo()) CHECK(history.undo());
          break;
        }
        case 8: {
          if (history.can_redo()) CHECK(history.redo());
          break;
        }
        case 9: {
          const std::string& text = pick(2) == 0 ? open_a : open_b;
          bool loaded = false;
          history.group("OPEN FILE", [&] { loaded = editor->load(text).ok; });
          CHECK(loaded);
          break;
        }
        case 10: {
          const std::string& text = pick(2) == 0 ? state_c : open_a;
          REQUIRE(plug.load_state(text));
          break;
        }
        default: {
          const auto& modules = editor->patch().modules;
          if (!modules.empty()) {
            const pmo::PatchModule& m = modules[pick(modules.size())];
            const pmo::ModuleInfo* info = editor->info_of(m.id);
            if (info != nullptr) {
              for (const pmo::ParamInfo& p : info->params)
                if (p.unit != pmo::Unit::Choice && !p.structural) {
                  const double value = std::round(uniform(double(p.min), double(p.max)) * 1000.0) / 1000.0;
                  history.group("EDIT PARAM", [&] { editor->set_param(m.id, p.id, value); });
                  break;
                }
            }
          }
          break;
        }
      }
      if (step % burst != burst - 1) continue;
      settle();
      check(step, op);
    }
  }
}

}

TEST_CASE("shell: fixed-seed random edits, automation, undo, redo, open, state load and bypass keep Engine, Patch, saved state and Slots in agreement") {
  for (uint32_t seed : {uint32_t(0x54454101u), uint32_t(0x54454102u)}) run_edit_fuzz(seed, 40, 1);
}

TEST_CASE("shell: bursts of 1 to 8 edits with no settling in between keep Engine, Patch, saved state and Slots in agreement") {
  for (uint32_t seed = 9000; seed < 9080; ++seed) run_edit_fuzz(seed, 64, 1 + int(seed % 8));
}

namespace {

struct OrderRig {
  std::string base = patch_text(kAuditPatch);
  Plugin plug;
  pmo::ui::PatchEditor* editor = nullptr;
  Buffers buf{16};

  explicit OrderRig(uint32_t lead_frames) {
    REQUIRE(plug.load_state(base));
    plug.activate();
    editor = static_cast<pmo::ui::PatchEditor*>(plug.probe()->editor(plug.p));
    run(20);
    timer_tick(plug);
    if (lead_frames > 0) {
      EventList none;
      process(plug, lead_frames, 0, none, buf, 0.1f);
    }
  }
  void run(int blocks) {
    for (int i = 0; i < blocks; ++i) {
      EventList none;
      process(plug, 16, 0, none, buf, 0.1f);
    }
  }
  void settle() {
    run(40);
    timer_tick(plug);
    run(40);
    timer_tick(plug);
  }
  double engine() {
    double live = 0.0;
    REQUIRE(plug.probe()->engine_param(plug.p, 2, "gain", &live));
    return live;
  }
  double patch() { return editor->find_module(2)->params.at("gain"); }
  void check(double gain) {
    CHECK(engine() == doctest::Approx(gain).epsilon(1e-5));
    CHECK(patch() == doctest::Approx(gain).epsilon(1e-5));
    CHECK(host_slot(plug, 0) == doctest::Approx(double(pmo::slot_from_param(audit_vca_gain(), float(gain)))).epsilon(1e-5));
  }
};

void restore(OrderRig& rig, pmo::ui::PatchHistory& history, int mode) {
  if (mode == 0) {
    REQUIRE(rig.editor->set_param(2, "gain", 0.25));
    REQUIRE(rig.plug.load_state(rig.base));
  } else if (mode == 1) {
    REQUIRE(rig.editor->set_param(2, "gain", 0.25));
    REQUIRE(rig.editor->load(rig.base).ok);
  } else {
    history.group("BOTH", [&] {
      REQUIRE(rig.editor->set_bypass(2, true));
      REQUIRE(rig.editor->set_param(2, "gain", 0.25));
    });
    REQUIRE(history.undo());
    if (mode == 3) {
      REQUIRE(history.redo());
      REQUIRE(history.undo());
    }
  }
}

}

TEST_CASE("shell: a knob turn made before a restore never applies after it") {
  for (uint32_t lead : {0u, 5u})
    for (int mode = 0; mode < 4; ++mode) {
      CAPTURE(lead);
      CAPTURE(mode);
      OrderRig rig(lead);
      pmo::ui::PatchHistory history(*rig.editor);
      restore(rig, history, mode);
      rig.settle();
      rig.check(1.0);
    }
}

TEST_CASE("shell: a knob turn made after a restore always applies") {
  for (uint32_t lead : {0u, 5u})
    for (int mode = 0; mode < 4; ++mode) {
      CAPTURE(lead);
      CAPTURE(mode);
      OrderRig rig(lead);
      pmo::ui::PatchHistory history(*rig.editor);
      restore(rig, history, mode);
      REQUIRE(rig.editor->set_param(2, "gain", -0.5));
      rig.settle();
      rig.check(-0.5);
    }
}

TEST_CASE("shell: host automation in the block that brings a restored Patch wins") {
  for (uint32_t lead : {0u, 5u})
    for (uint32_t time : {0u, 3u, 15u})
      for (int mode = 0; mode < 4; ++mode) {
        CAPTURE(lead);
        CAPTURE(time);
        CAPTURE(mode);
        OrderRig rig(lead);
        pmo::ui::PatchHistory history(*rig.editor);
        restore(rig, history, mode);
        EventList slot;
        slot.slot_value(time, 0, gain_slot(-0.5));
        process(rig.plug, 16, 0, slot, rig.buf, 0.1f);
        rig.settle();
        rig.check(-0.5);
      }
}

TEST_CASE("shell: a knob turn made after host automation in one Engine block wins") {
  OrderRig rig(5);
  REQUIRE(rig.editor->set_bypass(2, true));
  REQUIRE(rig.editor->set_bypass(2, false));
  EventList slot;
  slot.slot_value(0, 0, gain_slot(-0.5));
  process(rig.plug, 2, 0, slot, rig.buf, 0.1f);
  timer_tick(rig.plug);
  REQUIRE(rig.editor->set_param(2, "gain", 0.75));
  rig.settle();
  rig.check(0.75);
}

TEST_CASE("shell: a full edit queue keeps the newest value of every Parameter while the host is not processing") {
  for (int mode = 0; mode < 3; ++mode) {
    CAPTURE(mode);
    Plugin plug;
    REQUIRE(plug.load_state(patch_text(audit_patch_text(0.5, 0.5, "FULL", false).c_str())));
    plug.activate();
    auto* editor = static_cast<pmo::ui::PatchEditor*>(plug.probe()->editor(plug.p));
    Buffers buf(16);
    auto run = [&](int blocks) {
      for (int i = 0; i < blocks; ++i) {
        EventList none;
        process(plug, 16, 0, none, buf, 0.1f);
      }
    };
    run(8);
    for (int i = 0; i < 5000; ++i) {
      REQUIRE(editor->set_param(2, "gain", double(i % 100) / 100.0));
      if (i % 50 == 0) REQUIRE(editor->set_param(4, "drive", double(i % 700) / 100.0));
      if (i % 1000 == 0) timer_tick(plug);
    }
    REQUIRE(editor->set_param(4, "drive", 9.0));
    REQUIRE(editor->set_param(2, "gain", -0.75));
    if (mode == 1) REQUIRE(editor->set_bypass(4, true));
    if (mode == 2) {
      REQUIRE(plug.load_state(patch_text(audit_patch_text(0.8, 0.3, "AFTER", false).c_str())));
      REQUIRE(editor->set_param(4, "drive", 7.0));
    }
    for (int i = 0; i < 4; ++i) {
      run(20);
      timer_tick(plug);
    }
    run(40);
    double gain = 0.0;
    double drive = 0.0;
    REQUIRE(plug.probe()->engine_param(plug.p, 2, "gain", &gain));
    REQUIRE(plug.probe()->engine_param(plug.p, 4, "drive", &drive));
    CHECK(gain == doctest::Approx(mode == 2 ? 0.8 : -0.75).epsilon(1e-5));
    CHECK(drive == doctest::Approx(mode == 2 ? 7.0 : 9.0).epsilon(1e-5));
    CHECK(host_slot(plug, 0) ==
          doctest::Approx(double(pmo::slot_from_param(audit_vca_gain(), float(gain)))).epsilon(1e-5));
  }
}

TEST_CASE("shell: knob turns and restores made while the audio thread runs end in agreement") {
  OrderRig rig(0);
  pmo::ui::PatchHistory history(*rig.editor);
  std::atomic<bool> stop{false};
  std::thread audio([&] {
    uint32_t frames = 1;
    while (!stop.load(std::memory_order_acquire)) {
      EventList none;
      process(rig.plug, frames, 0, none, rig.buf, 0.1f);
      frames = 1 + frames % 16;
    }
  });
  for (int i = 0; i < 300; ++i) {
    for (int k = 0; k < 20; ++k) rig.editor->set_param(2, "gain", double(k) / 20.0);
    if (i % 3 == 0) rig.plug.load_state(rig.base);
    if (i % 3 == 1) {
      history.group("BOTH", [&] {
        rig.editor->set_bypass(2, true);
        rig.editor->set_param(2, "gain", 0.25);
      });
      history.undo();
    }
    if (i % 7 == 0) rig.editor->set_param(2, "gain", -0.5);
    timer_tick(rig.plug);
  }
  stop.store(true, std::memory_order_release);
  audio.join();
  rig.settle();
  rig.check(rig.patch());
}

namespace {

struct ChoiceHook {
  enum In { kIn };
  enum Out { kOut };
  static constexpr pmo::PortInfo inlets[] = {{"in", "In"}};
  static constexpr pmo::PortInfo outlets[] = {{"out", "Out"}};
  static constexpr const char* const kOptions[] = {"A", "B"};
  static constexpr std::array<pmo::ParamInfo, 1> params{
      pmo::ParamInfo{"kind", "Kind", 0.0f, 1.0f, 0.0f, pmo::Unit::Choice, kOptions, pmo::Curve::linear(), true}};
  static constexpr pmo::ModuleInfo info = {"choice_hook", "Choice Hook", inlets, outlets, params, "Test", ""};
  CompileHook hook;
  void prepare(const pmo::Setup& setup) { hook.prepare(setup); }
  void reset() {}
  void process(const pmo::LaneIo& io) { hook.process(io); }
};

void ensure_hooks() {
  pmo::ensure_builtin_modules();
  if (pmo::Registry::global().find("compile_hook") == nullptr)
    pmo::Registry::global().add(pmo::entry_of<CompileHook>());
  if (pmo::Registry::global().find("choice_hook") == nullptr)
    pmo::Registry::global().add(pmo::entry_of<ChoiceHook>());
}

void automate(OrderRig& rig, int slot, double value) {
  EventList events;
  events.slot_value(0, uint32_t(slot), value);
  process(rig.plug, 16, 0, events, rig.buf, 0.1f);
}

template <class Act>
void automate_during_compile(OrderRig& rig, double value, Act&& act) {
  compile_hook_entered.store(false);
  compile_hook_release.store(false);
  compile_hook_armed.store(true);
  std::atomic<bool> finished{false};
  std::thread audio([&] {
    while (!compile_hook_entered.load() && !finished.load()) std::this_thread::yield();
    if (compile_hook_entered.load()) automate(rig, 0, value);
    compile_hook_release.store(true);
  });
  act();
  finished.store(true);
  audio.join();
  compile_hook_armed.store(false);
  REQUIRE(compile_hook_entered.load());
}

template <class Act>
void race_automation(const std::string& name, bool bound, Act&& act) {
  using Clock = std::chrono::steady_clock;
  OrderRig rig(0);
  std::atomic<double> typical{1e-4};
  std::atomic<int> go{0};
  std::atomic<int> done{0};
  std::atomic<bool> quit{false};
  auto seconds_since = [](Clock::time_point from) {
    return std::chrono::duration<double>(Clock::now() - from).count();
  };
  std::thread audio([&] {
    int seen = 0;
    while (!quit.load()) {
      const int now = go.load();
      if (now == seen) continue;
      seen = now;
      const auto start = Clock::now();
      const double wait = typical.load() * 1.3 * double(now % 503) / 503.0;
      while (seconds_since(start) < wait) {
      }
      automate(rig, 0, 0.25 + 0.5 * double((now * 37) % 101) / 101.0);
      done.store(now);
    }
  });
  int rounds = 0;
  int disagreements = 0;
  const auto begin = Clock::now();
  while (rounds < 1000 && seconds_since(begin) < 1.6) {
    ++rounds;
    const auto start = Clock::now();
    go.store(rounds);
    act(rig, rounds);
    typical.store(0.9 * typical.load() + 0.1 * seconds_since(start));
    while (done.load() != rounds) std::this_thread::yield();
    rig.plug.p->on_main_thread(rig.plug.p);
    rig.settle();
    const double engine = double(pmo::slot_from_param(audit_vca_gain(), float(rig.engine())));
    const double patch = double(pmo::slot_from_param(audit_vca_gain(), float(rig.patch())));
    const double slot = bound ? host_slot(rig.plug, 0) : patch;
    if (std::abs(engine - slot) > 1e-4 || std::abs(patch - slot) > 1e-4) ++disagreements;
  }
  quit.store(true);
  audio.join();
  CAPTURE(name);
  CAPTURE(rounds);
  CHECK(rounds > 0);
  CHECK(disagreements == 0);
}

}

TEST_CASE("shell: automation during the compile of an added Cable reaches Slot, Patch and Engine") {
  ensure_hooks();
  OrderRig rig(0);
  const uint32_t hook = rig.editor->add_module("compile_hook", 10, 10);
  rig.settle();
  automate(rig, 0, 0.6);
  rig.settle();
  automate_during_compile(rig, gain_slot(-0.5), [&] { rig.editor->add_cable(hook, "out", 3, "right", ""); });
  rig.settle();
  rig.check(-0.5);
}

TEST_CASE("shell: automation during the compile of a load or an undo reaches Slot, Patch and Engine") {
  ensure_hooks();
  for (bool undo : {false, true}) {
    CAPTURE(undo);
    OrderRig rig(0);
    pmo::ui::PatchHistory history(*rig.editor);
    uint32_t hook = 0;
    history.group("ADD", [&] {
      hook = rig.editor->add_module("compile_hook", 10, 10);
      rig.editor->add_cable(hook, "out", 3, "right", "");
    });
    rig.settle();
    const std::string with_hook = rig.plug.save_state();
    history.group("DELETE", [&] { rig.editor->delete_module(hook); });
    rig.settle();
    automate(rig, 0, 0.6);
    rig.settle();
    automate_during_compile(rig, gain_slot(-0.5), [&] {
      if (undo)
        CHECK(history.undo());
      else
        CHECK(rig.plug.load_state(with_hook));
    });
    rig.settle();
    rig.check(-0.5);
  }
}

TEST_CASE("shell: automation during a compile on the main thread callback reaches Slot, Patch and Engine") {
  ensure_hooks();
  OrderRig rig(0);
  const uint32_t hook = rig.editor->add_module("choice_hook", 10, 10);
  rig.editor->add_cable(hook, "out", 3, "right", "");
  const int choice_slot = rig.editor->expose(hook, "kind");
  REQUIRE(choice_slot > 0);
  rig.settle();
  automate(rig, 0, 0.6);
  rig.settle();
  automate(rig, choice_slot, 1.0);
  automate(rig, 0, 0.7);
  automate_during_compile(rig, gain_slot(-0.5), [&] { rig.plug.p->on_main_thread(rig.plug.p); });
  rig.settle();
  rig.check(-0.5);
}

TEST_CASE("shell: automation of an unbound Slot survives a structural edit and a reload") {
  OrderRig rig(0);
  automate(rig, 5, 0.7);
  rig.editor->add_module("vca", 1, 1);
  rig.settle();
  CHECK(host_slot(rig.plug, 5) == doctest::Approx(0.7));
  const std::string saved = rig.plug.save_state();
  REQUIRE(rig.plug.load_state(rig.base));
  REQUIRE(rig.plug.load_state(saved));
  CHECK(host_slot(rig.plug, 5) == doctest::Approx(0.7));
}

TEST_CASE("shell: automation racing edits, loads and undo ends with Slot, Patch and Engine in agreement") {
  race_automation("cable amount", true,
                  [](OrderRig& rig, int i) { rig.editor->set_cable_amount(0, i % 2 != 0 ? 0.5 : 0.7); });
  race_automation("add module", true, [](OrderRig& rig, int) { rig.editor->add_module("vca", 1, 1); });
  race_automation("load", true, [](OrderRig& rig, int) { rig.plug.load_state(rig.base); });
  std::unique_ptr<pmo::ui::PatchHistory> history;
  race_automation("undo and redo", true, [&](OrderRig& rig, int i) {
    if (!history) {
      history = std::make_unique<pmo::ui::PatchHistory>(*rig.editor);
      history->group("X", [&] { rig.editor->expose(3, "gain"); });
    } else if (i % 2 != 0) {
      history->redo();
    } else {
      history->undo();
    }
  });
  race_automation("unexpose", false, [](OrderRig& rig, int i) {
    if (i % 2 != 0)
      rig.editor->unexpose(2, "gain");
    else
      rig.editor->expose(2, "gain");
  });
}

namespace {

std::string shape_gain_patch(int polyphony, int block_size, const char* rate_class, double gain) {
  nlohmann::json doc = nlohmann::json::parse(R"({
    "format": 1,
    "settings": {"seed": 1, "safety_limiter": false},
    "modules": [
      {"id": 1, "type": "audio_in"},
      {"id": 2, "type": "vca"},
      {"id": 3, "type": "audio_out", "params": {"gain": 0.0}}
    ],
    "cables": [
      {"from": {"module": 1, "outlet": "left"}, "to": {"module": 2, "inlet": "in"}},
      {"from": {"module": 2, "outlet": "out"}, "to": {"module": 3, "inlet": "left"}},
      {"from": {"module": 2, "outlet": "out"}, "to": {"module": 3, "inlet": "right"}}
    ],
    "exposed": []
  })");
  doc["settings"]["polyphony"] = polyphony;
  doc["settings"]["block_size"] = block_size;
  doc["settings"]["rate_class"] = rate_class;
  doc["modules"][1]["params"] = {{"gain", gain}};
  return patch_text(doc.dump().c_str());
}

}

TEST_CASE("shell: state loads across a pending shape change track the active shape") {
  struct ShapeCase {
    const char* name;
    int polyphony;
    int block_size;
    const char* rate_class;
  };
  const ShapeCase cases[] = {
      {"polyphony", 4, 16, "normal"},
      {"block_size", 2, 32, "normal"},
      {"rate_class", 2, 16, "eco"},
  };
  for (const ShapeCase& c : cases) {
    CAPTURE(c.name);
    {
      Plugin plug;
      REQUIRE(plug.load_state(shape_gain_patch(2, 16, "normal", 1.0)));
      plug.activate(48000.0, 16);
      const int before = plug.host.restarts;
      const int vc_before = plug.host.voice_changes;
      const int expected_vc = c.polyphony != 2 ? vc_before + 1 : vc_before;
      REQUIRE(plug.load_state(shape_gain_patch(c.polyphony, c.block_size, c.rate_class, 0.5)));
      CHECK(plug.host.restarts == before + 1);
      CHECK(plug.host.voice_changes == expected_vc);
      const int after_first = plug.host.restarts;
      REQUIRE(plug.load_state(shape_gain_patch(c.polyphony, c.block_size, c.rate_class, 0.25)));
      CHECK(plug.host.restarts == after_first + 1);
      CHECK(plug.host.voice_changes == expected_vc);
      plug.p->stop_processing(plug.p);
      plug.p->deactivate(plug.p);
      plug.active = false;
      plug.activate(48000.0, 16);
      Buffers buf(16);
      for (int i = 0; i < 64; ++i) {
        EventList none;
        process(plug, 16, 0, none, buf, 1.0f);
      }
      CHECK(buf.out_l[15] == doctest::Approx(0.25f).epsilon(1e-4));
    }
    {
      Plugin plug;
      REQUIRE(plug.load_state(shape_gain_patch(2, 16, "normal", 1.0)));
      plug.activate(48000.0, 16);
      const int before = plug.host.restarts;
      const int vc_before = plug.host.voice_changes;
      const int expected_vc_first = c.polyphony != 2 ? vc_before + 1 : vc_before;
      const int expected_vc_second = c.polyphony != 2 ? expected_vc_first + 1 : vc_before;
      REQUIRE(plug.load_state(shape_gain_patch(c.polyphony, c.block_size, c.rate_class, 0.5)));
      CHECK(plug.host.restarts == before + 1);
      CHECK(plug.host.voice_changes == expected_vc_first);
      const int after_first = plug.host.restarts;
      REQUIRE(plug.load_state(shape_gain_patch(2, 16, "normal", 0.25)));
      CHECK(plug.host.restarts == after_first);
      CHECK(plug.host.voice_changes == expected_vc_second);
      Buffers buf(16);
      for (int i = 0; i < 64; ++i) {
        EventList none;
        process(plug, 16, 0, none, buf, 1.0f);
      }
      CHECK(buf.out_l[15] == doctest::Approx(0.25f).epsilon(1e-4));
    }
  }
  {
    Plugin plug;
    REQUIRE(plug.load_state(shape_gain_patch(2, 16, "normal", 1.0)));
    plug.activate(48000.0, 16);
    auto* editor = static_cast<pmo::ui::PatchEditor*>(plug.probe()->editor(plug.p));
    REQUIRE(editor != nullptr);
    pmo::ui::PatchHistory history(*editor);
    const int vc0 = plug.host.voice_changes;
    auto edit_settings = [&](auto&& change) {
      history.group("SETTINGS", [&] {
        pmo::Patch next = editor->patch();
        change(next.settings);
        editor->replace_patch(next, false);
      });
    };
    edit_settings([](pmo::PatchSettings& s) { s.polyphony = 4; });
    CHECK(plug.host.voice_changes == vc0 + 1);
    edit_settings([](pmo::PatchSettings& s) { s.polyphony = 4; });
    CHECK(plug.host.voice_changes == vc0 + 1);
    edit_settings([](pmo::PatchSettings& s) { s.block_size = 32; });
    CHECK(plug.host.voice_changes == vc0 + 1);
    edit_settings([](pmo::PatchSettings& s) { s.rate_class = pmo::RateClass::Eco; });
    CHECK(plug.host.voice_changes == vc0 + 1);
    REQUIRE(history.undo());
    CHECK(plug.host.voice_changes == vc0 + 1);
    REQUIRE(history.undo());
    CHECK(plug.host.voice_changes == vc0 + 1);
    REQUIRE(history.undo());
    CHECK(plug.host.voice_changes == vc0 + 2);
    REQUIRE(history.redo());
    CHECK(plug.host.voice_changes == vc0 + 3);
    REQUIRE(history.redo());
    CHECK(plug.host.voice_changes == vc0 + 3);
    REQUIRE(history.redo());
    CHECK(plug.host.voice_changes == vc0 + 3);
  }
}

TEST_CASE("shell: a state with forbidden Bypass on Audio Out is refused while inactive and active") {
  auto forbidden_patch = [](int polyphony) {
    nlohmann::json doc = nlohmann::json::parse(kAuditPatch);
    doc["settings"]["polyphony"] = polyphony;
    for (auto& m : doc.at("modules"))
      if (m.at("id") == 3) m["bypass"] = true;
    return doc.dump();
  };
  const std::string base = patch_text(kAuditPatch);
  {
    Plugin plug;
    REQUIRE(plug.load_state(base));
    const std::string before = plug.save_state();
    CHECK_FALSE(plug.load_state(forbidden_patch(4)));
    CHECK(plug.save_state() == before);
  }
  {
    Plugin plug;
    REQUIRE(plug.load_state(base));
    plug.activate(48000.0, 16);
    const std::string before = plug.save_state();
    const int restarts_before = plug.host.restarts;
    CHECK_FALSE(plug.load_state(forbidden_patch(4)));
    CHECK(plug.save_state() == before);
    CHECK(plug.host.restarts == restarts_before);
    CHECK_FALSE(plug.load_state(forbidden_patch(2)));
    CHECK(plug.save_state() == before);
    CHECK(plug.host.restarts == restarts_before);
    Buffers buf(16);
    for (int i = 0; i < 32; ++i) {
      EventList none;
      process(plug, 16, 0, none, buf, 0.25f);
    }
    CHECK(buf.out_l[15] == doctest::Approx(0.25f).epsilon(1e-4));
  }
}

TEST_CASE("shell: undo and redo only move the Control Slots changed by the undone edit") {
  Plugin plug;
  REQUIRE(plug.load_state(patch_text(audit_patch_text(1.0, 0.5, "UNDO", false).c_str())));
  plug.activate();
  const pmo_live_probe_t* probe = plug.probe();
  auto* editor = static_cast<pmo::ui::PatchEditor*>(probe->editor(plug.p));
  pmo::ui::PatchHistory history(*editor);
  Buffers buf(16);
  auto run = [&](int blocks) {
    for (int i = 0; i < blocks; ++i) {
      EventList none;
      process(plug, 16, 0, none, buf, 0.1f);
    }
  };
  auto automate_slot = [&](int slot, double value) {
    EventList ev;
    ev.slot_value(0, slot, value);
    process(plug, 16, 0, ev, buf, 0.1f);
  };
  run(16);

  history.group("DRIVE", [&] { REQUIRE(editor->set_param(4, "drive", 7.0)); });
  automate_slot(0, gain_slot(-0.5));
  REQUIRE(history.undo());
  run(48);
  double live_gain = 0.0;
  REQUIRE(probe->engine_param(plug.p, 2, "gain", &live_gain));
  CHECK(editor->find_module(4)->params.at("drive") == doctest::Approx(4.0));
  CHECK(host_slot(plug, 0) == doctest::Approx(gain_slot(-0.5)).epsilon(1e-5));
  CHECK(live_gain == doctest::Approx(-0.5).epsilon(1e-5));
  REQUIRE(history.redo());
  run(48);
  REQUIRE(probe->engine_param(plug.p, 2, "gain", &live_gain));
  CHECK(editor->find_module(4)->params.at("drive") == doctest::Approx(7.0));
  CHECK(host_slot(plug, 0) == doctest::Approx(gain_slot(-0.5)).epsilon(1e-5));
  CHECK(live_gain == doctest::Approx(-0.5).epsilon(1e-5));

  history.group("MOVE", [&] { editor->move_module(4, 300.0, 200.0); });
  automate_slot(0, gain_slot(0.25));
  REQUIRE(history.undo());
  run(48);
  REQUIRE(probe->engine_param(plug.p, 2, "gain", &live_gain));
  CHECK(host_slot(plug, 0) == doctest::Approx(gain_slot(0.25)).epsilon(1e-5));
  CHECK(live_gain == doctest::Approx(0.25).epsilon(1e-5));

  history.group("LEVEL", [&] { REQUIRE(editor->set_param(4, "level", 0.9)); });
  automate_slot(0, gain_slot(0.75));
  REQUIRE(history.undo());
  run(48);
  REQUIRE(probe->engine_param(plug.p, 2, "gain", &live_gain));
  CHECK(host_slot(plug, 0) == doctest::Approx(gain_slot(0.75)).epsilon(1e-5));
  CHECK(live_gain == doctest::Approx(0.75).epsilon(1e-5));
  CHECK(editor->find_module(4)->params.at("level") == doctest::Approx(0.5));
}

TEST_CASE("shell: undo keeps later host automation, but a preset load and its undo keep each Patch's own values") {
  Plugin plug;
  REQUIRE(plug.load_state(patch_text(audit_patch_text(1.0, 0.5, "FIRST", false).c_str())));
  plug.activate();
  auto* editor = static_cast<pmo::ui::PatchEditor*>(plug.probe()->editor(plug.p));
  pmo::ui::PatchHistory history(*editor);
  Buffers buf(16);
  auto automate_gain = [&](double gain) {
    EventList ev;
    ev.slot_value(0, 0, gain_slot(gain));
    process(plug, 16, 0, ev, buf, 0.1f);
    plug.save_state();
  };
  history.group("DRIVE", [&] { REQUIRE(editor->set_param(4, "drive", 7.0)); });
  automate_gain(-0.5);
  history.group("LEVEL", [&] { REQUIRE(editor->set_param(4, "level", 0.9)); });
  automate_gain(0.25);
  const std::string second = patch_text(audit_patch_text(0.75, 0.5, "SECOND", false).c_str());
  REQUIRE(history.load("LOAD", [&] { return editor->load(second).ok; }));
  automate_gain(-0.75);
  REQUIRE(history.undo());
  CHECK(host_slot(plug, 0) == doctest::Approx(gain_slot(0.25)).epsilon(1e-5));
  automate_gain(0.6);
  REQUIRE(history.undo());
  CHECK(editor->find_module(4)->params.at("level") == doctest::Approx(0.5));
  CHECK(host_slot(plug, 0) == doctest::Approx(gain_slot(0.6)).epsilon(1e-5));
  REQUIRE(history.undo());
  CHECK(editor->find_module(4)->params.at("drive") == doctest::Approx(4.0));
  CHECK(host_slot(plug, 0) == doctest::Approx(gain_slot(0.6)).epsilon(1e-5));
  CHECK_FALSE(history.can_undo());
  REQUIRE(history.redo());
  REQUIRE(history.redo());
  CHECK(host_slot(plug, 0) == doctest::Approx(gain_slot(0.6)).epsilon(1e-5));
  REQUIRE(history.redo());
  CHECK(host_slot(plug, 0) == doctest::Approx(gain_slot(-0.75)).epsilon(1e-5));
}

TEST_CASE("shell: preset load, undo and exposed edits tell the host to rescan parameter values") {
  Plugin plug;
  REQUIRE(plug.load_state(patch_text(audit_patch_text(1.0, 0.5, "A", false).c_str())));
  plug.activate();
  const pmo_live_probe_t* probe = plug.probe();
  auto* editor = static_cast<pmo::ui::PatchEditor*>(probe->editor(plug.p));
  pmo::ui::PatchHistory history(*editor);
  double seen_slot_0 = -1.0;
  plug.host.on_rescan = [&] { seen_slot_0 = host_slot(plug, 0); };

  const std::string preset_b = patch_text(audit_patch_text(0.25, 0.5, "B", false).c_str());
  plug.host.param_rescans = 0;
  plug.host.last_rescan_flags = 0;
  seen_slot_0 = -1.0;
  REQUIRE(history.load("LOAD B", [&] { return editor->load(preset_b).ok; }));
  CHECK(plug.host.param_rescans > 0);
  CHECK((plug.host.last_rescan_flags & CLAP_PARAM_RESCAN_VALUES) != 0);
  CHECK(seen_slot_0 == doctest::Approx(gain_slot(0.25)).epsilon(1e-5));

  plug.host.param_rescans = 0;
  plug.host.last_rescan_flags = 0;
  seen_slot_0 = -1.0;
  REQUIRE(history.undo());
  CHECK(plug.host.param_rescans > 0);
  CHECK((plug.host.last_rescan_flags & CLAP_PARAM_RESCAN_VALUES) != 0);
  CHECK(seen_slot_0 == doctest::Approx(gain_slot(1.0)).epsilon(1e-5));

  plug.host.param_rescans = 0;
  plug.host.last_rescan_flags = 0;
  seen_slot_0 = -1.0;
  REQUIRE(editor->set_param(2, "gain", 0.5));
  CHECK(plug.host.param_rescans > 0);
  CHECK((plug.host.last_rescan_flags & CLAP_PARAM_RESCAN_VALUES) != 0);
  CHECK(seen_slot_0 == doctest::Approx(gain_slot(0.5)).epsilon(1e-5));
}

TEST_CASE("shell: session save keeps the loaded file fingerprint instead of re-reading disk") {
  const std::filesystem::path dir =
      std::filesystem::temp_directory_path() / "pmo_session_fingerprint_test";
  std::filesystem::create_directories(dir);
  const std::filesystem::path patch_path = dir / "saved.json";
  const std::string original = "{\"format\":1}\n";
  const std::string external = "{\"format\":1,\"name\":\"EXTERNAL\"}\n";
  {
    std::ofstream out(patch_path, std::ios::binary | std::ios::trunc);
    out << original;
  }
  pmo::ui::FileState file;
  file.known = true;
  file.path = patch_path;
  file.content = pmo::ui::content_mark(original);
  {
    std::ofstream out(patch_path, std::ios::binary | std::ios::trunc);
    out << external;
  }
  REQUIRE(pmo::gui::save_session(original, file, false));
  const pmo::ui::FileState restored = pmo::gui::load_session(original, original, false);
  CHECK_FALSE(restored.notice.empty());
  CHECK(restored.saved_text.empty());
  REQUIRE(pmo::gui::save_session(original, restored, false));
  const pmo::ui::FileState again = pmo::gui::load_session(original, original, false);
  CHECK_FALSE(again.notice.empty());
  pmo::ui::FileState odd = file;
  odd.path = dir / "not utf8 \xff.json";
  REQUIRE(pmo::gui::save_session(original, odd, true));
  CHECK_FALSE(pmo::gui::load_session(original, original, false).notice.empty());
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}
