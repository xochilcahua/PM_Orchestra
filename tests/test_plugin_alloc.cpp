// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <clap/clap.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>

#include "engine/t57.h"
#include "../shell/gui/pmo_live_probe.h"

namespace {
std::atomic<long> g_news{0};
std::atomic<long> g_deletes{0};
void* take(std::size_t n, std::size_t align) {
  g_news.fetch_add(1, std::memory_order_relaxed);
  if (n == 0) n = 1;
  void* p = align <= alignof(std::max_align_t) ? std::malloc(n)
                                              : std::aligned_alloc(align, (n + align - 1) / align * align);
  if (!p) throw std::bad_alloc();
  return p;
}
}

void* operator new(std::size_t n) { return take(n, 1); }
void* operator new[](std::size_t n) { return take(n, 1); }
void* operator new(std::size_t n, std::align_val_t a) { return take(n, std::size_t(a)); }
void* operator new[](std::size_t n, std::align_val_t a) { return take(n, std::size_t(a)); }
void operator delete(void* p) noexcept { g_deletes.fetch_add(1, std::memory_order_relaxed); std::free(p); }
void operator delete[](void* p) noexcept { g_deletes.fetch_add(1, std::memory_order_relaxed); std::free(p); }
void operator delete(void* p, std::size_t) noexcept { g_deletes.fetch_add(1, std::memory_order_relaxed); std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { g_deletes.fetch_add(1, std::memory_order_relaxed); std::free(p); }
void operator delete(void* p, std::align_val_t) noexcept { g_deletes.fetch_add(1, std::memory_order_relaxed); std::free(p); }
void operator delete[](void* p, std::align_val_t) noexcept { g_deletes.fetch_add(1, std::memory_order_relaxed); std::free(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { g_deletes.fetch_add(1, std::memory_order_relaxed); std::free(p); }
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept { g_deletes.fetch_add(1, std::memory_order_relaxed); std::free(p); }

extern "C" {
bool clap_init(const char* plugin_path);
void clap_deinit(void);
const void* clap_get_factory(const char* factory_id);
}

namespace {

const void* host_extension(const clap_host_t*, const char*) { return nullptr; }
void host_restart(const clap_host_t*) {}
void host_noop(const clap_host_t*) {}
bool out_push(const clap_output_events_t*, const clap_event_header_t*) { return true; }

struct SingleEvent {
  const clap_event_header_t* header = nullptr;
};

uint32_t single_size(const clap_input_events_t* l) {
  return static_cast<const SingleEvent*>(l->ctx)->header != nullptr ? 1u : 0u;
}
const clap_event_header_t* single_get(const clap_input_events_t* l, uint32_t) {
  return static_cast<const SingleEvent*>(l->ctx)->header;
}

struct StateIn {
  const std::string* text = nullptr;
  size_t pos = 0;
};
int64_t state_read(const clap_istream_t* s, void* buf, uint64_t size) {
  auto* in = static_cast<StateIn*>(s->ctx);
  const size_t left = in->text->size() - in->pos;
  if (left == 0 || size == 0) return 0;
  const size_t n = std::min<size_t>(left, size_t(size));
  std::memcpy(buf, in->text->data() + in->pos, n);
  in->pos += n;
  return int64_t(n);
}

const char* kPatch = R"({
  "format": 1,
  "settings": {"polyphony": 8, "block_size": 16, "seed": 3, "safety_limiter": true},
  "modules": [
    {"id": 1, "type": "note_in"},
    {"id": 2, "type": "analog_osc"},
    {"id": 3, "type": "vca"},
    {"id": 4, "type": "voice_mix", "params": {"max_tail": 0.01}},
    {"id": 5, "type": "audio_out"}
  ],
  "cables": [
    {"from": {"module": 1, "outlet": "pitch"}, "to": {"module": 2, "inlet": "pitch"}},
    {"from": {"module": 2, "outlet": "out"}, "to": {"module": 3, "inlet": "in"}},
    {"from": {"module": 1, "outlet": "gate"}, "to": {"module": 3, "param": "gain"}},
    {"from": {"module": 3, "outlet": "out"}, "to": {"module": 4, "inlet": "left"}},
    {"from": {"module": 3, "outlet": "out"}, "to": {"module": 4, "inlet": "right"}},
    {"from": {"module": 4, "outlet": "left"}, "to": {"module": 5, "inlet": "left"}},
    {"from": {"module": 4, "outlet": "right"}, "to": {"module": 5, "inlet": "right"}}
  ],
  "exposed": [{"module": 3, "param": "gain", "slot": 0}]
})";

}

TEST_CASE("plugin: process and reset allocate nothing") {
  REQUIRE(clap_init("pmo-test"));
  const auto* factory =
      static_cast<const clap_plugin_factory_t*>(clap_get_factory(CLAP_PLUGIN_FACTORY_ID));
  REQUIRE(factory != nullptr);
  clap_host_t host{};
  host.clap_version = CLAP_VERSION_INIT;
  host.host_data = nullptr;
  host.name = "pmo-test";
  host.vendor = "PM Orchestra";
  host.url = "";
  host.version = "0";
  host.get_extension = host_extension;
  host.request_restart = host_restart;
  host.request_process = host_noop;
  host.request_callback = host_noop;
  const auto* desc = factory->get_plugin_descriptor(factory, 0);
  REQUIRE(desc != nullptr);
  const clap_plugin_t* plugin = factory->create_plugin(factory, &host, desc->id);
  REQUIRE(plugin != nullptr);
  REQUIRE(plugin->init(plugin));
  const auto* state = static_cast<const clap_plugin_state_t*>(plugin->get_extension(plugin, CLAP_EXT_STATE));
  REQUIRE(state != nullptr);
  const std::string state_text = kPatch;
  StateIn state_in{&state_text, 0};
  clap_istream_t stream{&state_in, state_read};
  REQUIRE(state->load(plugin, &stream));
  REQUIRE(plugin->activate(plugin, 48000.0, 1, 64));
  REQUIRE(plugin->start_processing(plugin));

  std::array<uint8_t, 128> note_on{};
  std::array<uint8_t, 128> expr{};
  std::array<uint8_t, 128> mod{};
  std::array<uint8_t, 128> value{};
  std::array<uint8_t, 128> midi{};
  std::array<uint8_t, 128> choke{};
  auto init_note = [&](std::array<uint8_t, 128>& raw, uint16_t type, int key, int id) {
    raw.fill(0);
    auto* e = reinterpret_cast<clap_event_note_t*>(raw.data());
    e->header.size = sizeof(*e);
    e->header.time = 0;
    e->header.space_id = CLAP_CORE_EVENT_SPACE_ID;
    e->header.type = type;
    e->note_id = id;
    e->port_index = 0;
    e->channel = 0;
    e->key = int16_t(key);
    e->velocity = 0.8;
  };
  init_note(note_on, CLAP_EVENT_NOTE_ON, 60, 1);
  init_note(choke, CLAP_EVENT_NOTE_CHOKE, 60, 1);
  {
    expr.fill(0);
    auto* e = reinterpret_cast<clap_event_note_expression_t*>(expr.data());
    e->header.size = sizeof(*e);
    e->header.space_id = CLAP_CORE_EVENT_SPACE_ID;
    e->header.type = CLAP_EVENT_NOTE_EXPRESSION;
    e->expression_id = CLAP_NOTE_EXPRESSION_TUNING;
    e->note_id = 1;
    e->port_index = 0;
    e->channel = 0;
    e->key = 60;
    e->value = 0.5;
  }
  {
    mod.fill(0);
    auto* e = reinterpret_cast<clap_event_param_mod_t*>(mod.data());
    e->header.size = sizeof(*e);
    e->header.space_id = CLAP_CORE_EVENT_SPACE_ID;
    e->header.type = CLAP_EVENT_PARAM_MOD;
    e->param_id = 1;
    e->note_id = 1;
    e->port_index = 0;
    e->channel = 0;
    e->key = 60;
    e->amount = 0.1;
  }
  {
    value.fill(0);
    auto* e = reinterpret_cast<clap_event_param_value_t*>(value.data());
    e->header.size = sizeof(*e);
    e->header.space_id = CLAP_CORE_EVENT_SPACE_ID;
    e->header.type = CLAP_EVENT_PARAM_VALUE;
    e->param_id = 1;
    e->note_id = -1;
    e->port_index = -1;
    e->channel = -1;
    e->key = -1;
    e->value = 0.4;
  }
  {
    midi.fill(0);
    auto* e = reinterpret_cast<clap_event_midi_t*>(midi.data());
    e->header.size = sizeof(*e);
    e->header.space_id = CLAP_CORE_EVENT_SPACE_ID;
    e->header.type = CLAP_EVENT_MIDI;
    e->port_index = 0;
    e->data[0] = 0xE0;
    e->data[1] = 0x7F;
    e->data[2] = 0x7F;
  }
  std::array<float, 64> audio{};
  float* out_ch[2] = {audio.data(), audio.data()};
  float* in_ch[2] = {audio.data(), audio.data()};
  clap_audio_buffer_t in_buf{};
  in_buf.data32 = in_ch;
  in_buf.channel_count = 2;
  clap_audio_buffer_t out_buf{};
  out_buf.data32 = out_ch;
  out_buf.channel_count = 2;
  clap_output_events_t out_events{nullptr, out_push};
  SingleEvent single{};
  clap_input_events_t input{&single, single_size, single_get};
  clap_process_t process{};
  process.frames_count = 64;
  process.audio_inputs = &in_buf;
  process.audio_inputs_count = 1;
  process.audio_outputs = &out_buf;
  process.audio_outputs_count = 1;
  process.in_events = &input;
  process.out_events = &out_events;
  const clap_event_header_t* script[] = {
      reinterpret_cast<const clap_event_header_t*>(note_on.data()),
      reinterpret_cast<const clap_event_header_t*>(expr.data()),
      reinterpret_cast<const clap_event_header_t*>(mod.data()),
      reinterpret_cast<const clap_event_header_t*>(value.data()),
      reinterpret_cast<const clap_event_header_t*>(midi.data()),
      reinterpret_cast<const clap_event_header_t*>(choke.data()),
  };
  const auto* probe = static_cast<const pmo_live_probe_t*>(
      plugin->get_extension(plugin, PMO_LIVE_PROBE_EXT));
  REQUIRE(probe != nullptr);
  REQUIRE(probe->set_controller != nullptr);
  REQUIRE(probe->release_controller != nullptr);
  REQUIRE(probe->controller_position != nullptr);
  const long before = g_news.load();
  for (int i = 0; i < 180; ++i) {
    if (i % 7 == 0) probe->set_controller(plugin, i % 3, 0.25f * float(i % 5));
    if (i % 11 == 0) probe->release_controller(plugin, 0);
    (void)probe->controller_position(plugin, i % 3);
    single.header = (i % 15 == 0) ? nullptr : script[size_t(i % 6)];
    process.steady_time = int64_t(i) * 64;
    REQUIRE(plugin->process(plugin, &process) != CLAP_PROCESS_ERROR);
    if (i % 60 == 59) plugin->reset(plugin);
  }
  CHECK(g_news.load() - before == 0);
  plugin->stop_processing(plugin);
  plugin->deactivate(plugin);
  plugin->destroy(plugin);
  clap_deinit();
}

TEST_CASE("plugin: structural Choice automation, prepare swap and fade allocate and free nothing on the audio thread") {
  t57::prepares.store(0);
  t57::live.store(0);
  t57::last_prepared.store(-1);
  REQUIRE(clap_init("pmo-test"));
  const auto* factory =
      static_cast<const clap_plugin_factory_t*>(clap_get_factory(CLAP_PLUGIN_FACTORY_ID));
  REQUIRE(factory != nullptr);
  clap_host_t host{};
  host.clap_version = CLAP_VERSION_INIT;
  host.host_data = nullptr;
  host.name = "pmo-test";
  host.vendor = "PM Orchestra";
  host.url = "";
  host.version = "0";
  host.get_extension = host_extension;
  host.request_restart = host_restart;
  host.request_process = host_noop;
  host.request_callback = host_noop;
  const auto* desc = factory->get_plugin_descriptor(factory, 0);
  REQUIRE(desc != nullptr);
  const clap_plugin_t* plugin = factory->create_plugin(factory, &host, desc->id);
  REQUIRE(plugin != nullptr);
  REQUIRE(plugin->init(plugin));
  const auto* state = static_cast<const clap_plugin_state_t*>(plugin->get_extension(plugin, CLAP_EXT_STATE));
  REQUIRE(state != nullptr);
  const std::string state_text = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 3, "safety_limiter": false},
    "modules": [
      {"id": 2, "type": "t57_probe", "params": {"mode": 0}},
      {"id": 3, "type": "audio_out"}
    ],
    "cables": [
      {"from": {"module": 2, "outlet": "state"}, "to": {"module": 3, "inlet": "left"}},
      {"from": {"module": 2, "outlet": "state"}, "to": {"module": 3, "inlet": "right"}}
    ],
    "exposed": [{"module": 2, "param": "mode", "slot": 0}]
  })";
  StateIn state_in{&state_text, 0};
  clap_istream_t stream{&state_in, state_read};
  REQUIRE(state->load(plugin, &stream));
  REQUIRE(plugin->activate(plugin, 48000.0, 1, 64));
  REQUIRE(plugin->start_processing(plugin));

  std::array<uint8_t, 128> value_raw{};
  {
    auto* e = reinterpret_cast<clap_event_param_value_t*>(value_raw.data());
    e->header.size = sizeof(*e);
    e->header.time = 0;
    e->header.space_id = CLAP_CORE_EVENT_SPACE_ID;
    e->header.type = CLAP_EVENT_PARAM_VALUE;
    e->param_id = 1;
    e->note_id = -1;
    e->port_index = -1;
    e->channel = -1;
    e->key = -1;
    e->value = 0.5;
  }
  std::array<float, 64> audio{};
  float* out_ch[2] = {audio.data(), audio.data()};
  float* in_ch[2] = {audio.data(), audio.data()};
  clap_audio_buffer_t in_buf{};
  in_buf.data32 = in_ch;
  in_buf.channel_count = 2;
  clap_audio_buffer_t out_buf{};
  out_buf.data32 = out_ch;
  out_buf.channel_count = 2;
  clap_output_events_t out_events{nullptr, out_push};
  SingleEvent single{};
  clap_input_events_t input{&single, single_size, single_get};
  clap_process_t process{};
  process.frames_count = 64;
  process.audio_inputs = &in_buf;
  process.audio_inputs_count = 1;
  process.audio_outputs = &out_buf;
  process.audio_outputs_count = 1;
  process.in_events = &input;
  process.out_events = &out_events;
  const clap_event_header_t* value = reinterpret_cast<const clap_event_header_t*>(value_raw.data());
  auto run = [&](const clap_event_header_t* event) {
    single.header = event;
    process.steady_time += 64;
    REQUIRE(plugin->process(plugin, &process) != CLAP_PROCESS_ERROR);
  };
  run(nullptr);
  {
    const long news = g_news.load();
    const long deletes = g_deletes.load();
    run(value);
    CHECK(g_news.load() - news == 0);
    CHECK(g_deletes.load() - deletes == 0);
  }
  plugin->on_main_thread(plugin);
  CHECK(t57::last_prepared.load() == 1);
  {
    const long news = g_news.load();
    const long deletes = g_deletes.load();
    for (int i = 0; i < 10; ++i) run(nullptr);
    CHECK(g_news.load() - news == 0);
    CHECK(g_deletes.load() - deletes == 0);
  }
  CHECK(std::abs(double(audio[63]) - 1.0) < 1e-4);
  plugin->on_main_thread(plugin);
  plugin->stop_processing(plugin);
  plugin->deactivate(plugin);
  plugin->destroy(plugin);
  CHECK(t57::live.load() == 0);
  clap_deinit();
}
