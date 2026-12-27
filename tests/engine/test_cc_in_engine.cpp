// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "engine/t13.h"
#include "engine/tap_reader.h"
#include "support/bits.h"

#include <clap/clap.h>
#include <clapwrapper/wrapper_host.h>
#include <pmo/dsp/pan.h>
#include <pmo/engine.h>
#include <pmo/registry.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
#include <string>
#include <vector>

namespace {

std::atomic<long> g_audio_allocs{0};
std::atomic<long> g_audio_frees{0};
thread_local bool g_on_audio_thread = false;

void* counted_alloc(std::size_t n) {
  if (g_on_audio_thread) g_audio_allocs.fetch_add(1, std::memory_order_relaxed);
  const std::size_t size = n == 0 ? 1 : n;
  void* p = std::malloc(size);
  if (p == nullptr) throw std::bad_alloc();
  return p;
}

void* counted_alloc(std::size_t n, std::size_t align) {
  if (n == 0) n = 1;
  const std::size_t a = align < sizeof(void*) ? sizeof(void*) : align;
  if (a <= alignof(std::max_align_t)) return counted_alloc(n);
  if (g_on_audio_thread) g_audio_allocs.fetch_add(1, std::memory_order_relaxed);
  const std::size_t rounded = (n + a - 1) / a * a;
  void* p = std::aligned_alloc(a, rounded);
  if (p == nullptr) throw std::bad_alloc();
  return p;
}

void counted_free(void* p) {
  if (g_on_audio_thread) g_audio_frees.fetch_add(1, std::memory_order_relaxed);
  std::free(p);
}

}

void* operator new(std::size_t n) { return counted_alloc(n); }
void* operator new[](std::size_t n) { return counted_alloc(n); }
void* operator new(std::size_t n, std::align_val_t a) { return counted_alloc(n, std::size_t(a)); }
void* operator new[](std::size_t n, std::align_val_t a) { return counted_alloc(n, std::size_t(a)); }
void operator delete(void* p) noexcept { counted_free(p); }
void operator delete[](void* p) noexcept { counted_free(p); }
void operator delete(void* p, std::size_t) noexcept { counted_free(p); }
void operator delete[](void* p, std::size_t) noexcept { counted_free(p); }
void operator delete(void* p, std::align_val_t) noexcept { counted_free(p); }
void operator delete[](void* p, std::align_val_t) noexcept { counted_free(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { counted_free(p); }
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept { counted_free(p); }

extern "C" {
bool clap_init(const char* plugin_path);
void clap_deinit(void);
const void* clap_get_factory(const char* factory_id);
}

using namespace t13;

namespace {

pmo::Event cc_event(int frame, int channel, int cc, float value) {
  pmo::Event e{};
  e.kind = pmo::Event::ControlChange;
  e.frame = frame;
  e.port = 0;
  e.channel = channel;
  e.index = cc;
  e.value = value;
  return e;
}

pmo::Event note_on(int frame, int key, int note_id, int channel = 0) {
  pmo::Event e{};
  e.kind = pmo::Event::NoteOn;
  e.frame = frame;
  e.port = 0;
  e.channel = channel;
  e.key = key;
  e.note_id = note_id;
  e.velocity = 1.0f;
  return e;
}

pmo::Patch single_cc_patch(int cc, int channel, int resolution, double smooth, int block = 16) {
  return Build(block, false)
      .mod(1, "cc_in", {{"cc", cc}, {"channel", channel}, {"resolution", resolution}, {"smooth", smooth}})
      .mod(2, "audio_out")
      .cable(1, "out", 2, "left")
      .cable(1, "out", 2, "right")
      .patch();
}

std::vector<float> render_cc(const pmo::Patch& p, int frames, std::vector<pmo::Event> events = {},
                             int block = 16) {
  auto engine = make_engine(p, 48000.0);
  const int lat = engine->latency();
  const Stereo out = run(*engine, size_t(frames + lat),
                         Options{.rate = 48000.0, .events = std::move(events), .sizes = fixed(block)});
  return std::vector<float>(out.l.begin() + lat, out.l.end());
}

const char* mpe_wrapper_flavor(const clap_host_t*) { return CLAP_WRAPPER_HOST_FLAVOR_AUV2; }
const char* mpe_wrapper_name(const clap_host_t*) { return "pmo-test"; }
const clap_wrapper_host_information_t kMpeWrapperInfo = {mpe_wrapper_flavor, mpe_wrapper_name};

const void* host_extension(const clap_host_t*, const char* id) {
  if (id != nullptr && std::strcmp(id, CLAP_WRAPPER_HOST_INFORMATION) == 0)
    return &kMpeWrapperInfo;
  return nullptr;
}
void host_noop(const clap_host_t*) {}
bool out_push(const clap_output_events_t*, const clap_event_header_t*) { return true; }

struct MidiEventList {
  std::vector<clap_event_midi_t> events;
};

uint32_t midi_list_size(const clap_input_events_t* l) {
  return uint32_t(static_cast<const MidiEventList*>(l->ctx)->events.size());
}

const clap_event_header_t* midi_list_get(const clap_input_events_t* l, uint32_t index) {
  return &static_cast<const MidiEventList*>(l->ctx)->events[index].header;
}

clap_event_midi_t make_midi_cc(uint32_t time, int channel, int cc, int val) {
  clap_event_midi_t e{};
  e.header.size = sizeof(e);
  e.header.time = time;
  e.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
  e.header.type = CLAP_EVENT_MIDI;
  e.port_index = 0;
  e.data[0] = uint8_t(0xB0 | (channel & 0x0F));
  e.data[1] = uint8_t(cc & 0x7F);
  e.data[2] = uint8_t(val & 0x7F);
  return e;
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

}

TEST_CASE("cc_in engine: worked examples 1-7 and 9-10") {
  SUBCASE("example 1: cc=1, ch=All, 7-bit, smooth=0 before any message gives 0.0") {
    const auto out = render_cc(single_cc_patch(1, 0, 0, 0.0), 64);
    for (float v : out) CHECK(v == 0.0f);
  }

  SUBCASE("example 2: cc=11, ch=All, 7-bit, smooth=0 before any message gives 1.0") {
    const auto out = render_cc(single_cc_patch(11, 0, 0, 0.0), 64);
    for (float v : out) CHECK(v == 1.0f);
  }

  SUBCASE("example 3: cc=1, ch=All, 7-bit, smooth=0, CC1=127 on ch 1 gives 1.0") {
    const auto out = render_cc(single_cc_patch(1, 0, 0, 0.0), 64, {cc_event(0, 0, 1, 127.0f)});
    for (float v : out) CHECK(v == 1.0f);
  }

  SUBCASE("example 4: cc=1, ch=All, 7-bit, smooth=0, CC1=64 on ch 1 gives 64/127") {
    const auto out = render_cc(single_cc_patch(1, 0, 0, 0.0), 64, {cc_event(0, 0, 1, 64.0f)});
    const double want = 64.0 / 127.0;
    for (float v : out) CHECK(std::fabs(double(v) - want) < 1e-6);
  }

  SUBCASE("example 5: cc=1, ch=2, 7-bit, smooth=0, CC1=127 on ch 1 stays 0.0") {
    const auto out = render_cc(single_cc_patch(1, 2, 0, 0.0), 64, {cc_event(0, 0, 1, 127.0f)});
    for (float v : out) CHECK(v == 0.0f);
  }

  SUBCASE("example 6: cc=1, ch=All, 14-bit, smooth=0, CC1=64 then CC33=0 gives 8192/16383") {
    const auto out = render_cc(single_cc_patch(1, 0, 1, 0.0), 64,
                               {cc_event(0, 0, 1, 64.0f), cc_event(0, 0, 33, 0.0f)});
    const double want = 8192.0 / 16383.0;
    for (float v : out) CHECK(std::fabs(double(v) - want) < 1e-6);
  }

  SUBCASE("example 7: cc=1, ch=All, 14-bit, smooth=0, CC1=127 then CC33=127 gives 1.0") {
    const auto out = render_cc(single_cc_patch(1, 0, 1, 0.0), 64,
                               {cc_event(0, 0, 1, 127.0f), cc_event(0, 0, 33, 127.0f)});
    for (float v : out) CHECK(v == 1.0f);
  }

  SUBCASE("example 9: cc=11, ch=1, 7-bit, smooth=0, CC11=0 then CC121=0 returns to 1.0") {
    const auto out = render_cc(single_cc_patch(11, 1, 0, 0.0), 96,
                               {cc_event(0, 0, 11, 0.0f), cc_event(32, 0, 121, 0.0f)});
    CHECK(out[16] == 0.0f);
    CHECK(out[32] == 1.0f);
    CHECK(out[95] == 1.0f);
  }

  SUBCASE("example 10: cc=1, ch=1, 7-bit, smooth=0.005, CC1=127 at frame 0") {
    const auto out =
        render_cc(single_cc_patch(1, 1, 0, 0.005), 320, {cc_event(0, 0, 1, 127.0f)});
    CHECK(std::fabs(double(out[0]) - 1.0 / 240.0) < 1e-6);
    CHECK(std::fabs(double(out[119]) - 0.5) < 1e-6);
    CHECK(std::fabs(double(out[239]) - 1.0) < 1e-6);
    CHECK(out[240] == 1.0f);
  }
}

TEST_CASE("cc_in engine: 14-bit RP-019 MSB clears LSB, LSB updates, CC 32..127 fall back to 7-bit") {
  SUBCASE("MSB clears paired LSB until next LSB arrives") {
    const auto out = render_cc(single_cc_patch(1, 1, 1, 0.0), 128,
                               {cc_event(0, 0, 1, 64.0f), cc_event(0, 0, 33, 127.0f),
                                cc_event(32, 0, 1, 32.0f), cc_event(64, 0, 33, 64.0f)});
    CHECK(std::fabs(double(out[16]) - double(64 * 128 + 127) / 16383.0) < 1e-6);
    CHECK(std::fabs(double(out[48]) - double(32 * 128) / 16383.0) < 1e-6);
    CHECK(std::fabs(double(out[80]) - double(32 * 128 + 64) / 16383.0) < 1e-6);
  }

  SUBCASE("CC 32..127 in 14-bit mode uses 7-bit value/127") {
    const auto out = render_cc(single_cc_patch(74, 1, 1, 0.0), 64, {cc_event(0, 0, 74, 64.0f)});
    CHECK(std::fabs(double(out[32]) - 64.0 / 127.0) < 1e-6);
  }
}

TEST_CASE("cc_in engine: channel All tracks latest channel while fixed channels stay isolated") {
  const pmo::Patch p = Build(16, false)
                           .mod(1, "cc_in", {{"cc", 1}, {"channel", 0}, {"smooth", 0.0}})
                           .mod(2, "cc_in", {{"cc", 1}, {"channel", 3}, {"smooth", 0.0}})
                           .mod(3, "audio_out")
                           .cable(1, "out", 3, "left")
                           .cable(2, "out", 3, "right")
                           .patch();
  auto engine = make_engine(p, 48000.0);
  const int lat = engine->latency();
  const Stereo out = run(
      *engine, size_t(128 + lat),
      Options{.rate = 48000.0,
              .events = {cc_event(0, 2, 1, 100.0f), cc_event(48, 7, 1, 50.0f)},
              .sizes = fixed(16)});
  CHECK(std::fabs(double(out.l[size_t(lat + 16)]) - 100.0 / 127.0) < 1e-6);
  CHECK(std::fabs(double(out.r[size_t(lat + 16)]) - 100.0 / 127.0) < 1e-6);
  CHECK(std::fabs(double(out.l[size_t(lat + 64)]) - 50.0 / 127.0) < 1e-6);
  CHECK(std::fabs(double(out.r[size_t(lat + 64)]) - 100.0 / 127.0) < 1e-6);
}

TEST_CASE("cc_in engine: CC 121 resets 0..119 on target channel only, CC 120..127 never latch") {
  SUBCASE("CC 121 resets target channel without touching other channels") {
    const pmo::Patch p = Build(16, false)
                             .mod(1, "cc_in", {{"cc", 74}, {"channel", 1}, {"smooth", 0.0}})
                             .mod(2, "cc_in", {{"cc", 74}, {"channel", 2}, {"smooth", 0.0}})
                             .mod(3, "audio_out")
                             .cable(1, "out", 3, "left")
                             .cable(2, "out", 3, "right")
                             .patch();
    auto engine = make_engine(p, 48000.0);
    const int lat = engine->latency();
    const Stereo out = run(*engine, size_t(128 + lat),
                           Options{.rate = 48000.0,
                                   .events = {cc_event(0, 0, 74, 127.0f), cc_event(0, 1, 74, 127.0f),
                                              cc_event(48, 0, 121, 0.0f)},
                                   .sizes = fixed(16)});
    CHECK(out.l[size_t(lat + 16)] == 1.0f);
    CHECK(out.r[size_t(lat + 16)] == 1.0f);
    CHECK(out.l[size_t(lat + 64)] == 0.0f);
    CHECK(out.r[size_t(lat + 64)] == 1.0f);
  }

  SUBCASE("CC 120..127 never latch") {
    for (int cc : {120, 121, 123, 127}) {
      CAPTURE(cc);
      const auto out = render_cc(single_cc_patch(cc, 1, 0, 0.0), 64, {cc_event(0, 0, cc, 127.0f)});
      for (float v : out) CHECK(v == 0.0f);
    }
  }
}

TEST_CASE("cc_in engine: Lane reset starts at stored CC without ramping from 0") {
  const pmo::Patch p = Build(16, false)
                           .set("polyphony", 4)
                           .mod(1, "note_in")
                           .mod(2, "cc_in", {{"cc", 1}, {"channel", 1}, {"smooth", 0.05}})
                           .mod(3, "vca")
                           .mod(4, "voice_mix", {{"max_tail", 0.01}})
                           .mod(5, "audio_out")
                           .cable(2, "out", 3, "in")
                           .mod_cable(1, "gate", 3, "gain")
                           .cable(3, "out", 4, "left")
                           .cable(3, "out", 4, "right")
                           .cable(4, "left", 5, "left")
                           .cable(4, "right", 5, "right")
                           .patch();
  auto engine = make_engine(p, 48000.0);
  const int lat = engine->latency();
  const Stereo out = run(*engine, size_t(128 + lat),
                         Options{.rate = 48000.0,
                                 .events = {cc_event(0, 0, 1, 127.0f), note_on(32, 60, 1, 0)},
                                 .sizes = fixed(16)});
  float pan_l = 0.0f;
  float pan_r = 0.0f;
  pmo::dsp::equal_power_pan(0.0f, pan_l, pan_r);
  CHECK(std::fabs(double(out.l[size_t(lat + 32)]) - double(pan_l)) < 1e-6);
  CHECK(pmot::bits(out.l[size_t(lat + 32)]) == pmot::bits(out.l[size_t(lat + 33)]));
}

TEST_CASE("cc_in engine: audio-rate cc switching retargets ramp to new CC value") {
  const pmo::Patch p = Build(16, false)
                           .mod(1, "t13_const", {{"value", 0.0}})
                           .mod(2, "cc_in", {{"cc", 1}, {"channel", 1}, {"smooth", 0.0}})
                           .mod(3, "audio_out")
                           .mod_cable(1, "out", 2, "cc", 1.0)
                           .cable(2, "out", 3, "left")
                           .cable(2, "out", 3, "right")
                           .patch();
  auto engine = make_engine(p, 48000.0);
  const int lat = engine->latency();
  const Stereo out = run(*engine, size_t(360 + lat),
                         Options{.rate = 48000.0,
                                 .events = {cc_event(0, 0, 1, 32.0f), cc_event(0, 0, 2, 96.0f),
                                            param_event(32, 1, 0, 1.0f)},
                                 .sizes = fixed(16)});
  CHECK(std::fabs(double(out.l[size_t(lat + 16)]) - 32.0 / 127.0) < 1e-5);
  CHECK(std::fabs(double(out.l[size_t(lat + 120)]) - 32.0 / 127.0) < 1e-5);
  CHECK(std::fabs(double(out.l[size_t(lat + 300)]) - 96.0 / 127.0) < 1e-5);
}

TEST_CASE("cc_in engine: non-finite Event::ControlChange is ignored and bypass outputs silence") {
  SUBCASE("NaN and Inf ignored") {
    const auto out = render_cc(
        single_cc_patch(1, 1, 0, 0.0), 96,
        {cc_event(0, 0, 1, 64.0f), cc_event(16, 0, 1, std::numeric_limits<float>::quiet_NaN()),
         cc_event(32, 0, 1, std::numeric_limits<float>::infinity()),
         cc_event(48, 0, 1, -std::numeric_limits<float>::infinity())});
    const double want = 64.0 / 127.0;
    for (float v : out) {
      CHECK(std::isfinite(v));
      CHECK(std::fabs(double(v) - want) < 1e-6);
    }
  }

  SUBCASE("bypass outputs silence even for CC 11") {
    pmo::Patch p = single_cc_patch(11, 1, 0, 0.0);
    p.modules[0].bypass = true;
    const auto out = render_cc(p, 64, {cc_event(0, 0, 11, 127.0f)});
    for (float v : out) CHECK(v == 0.0f);
  }
}

TEST_CASE("cc_in engine: block sizes 1 and 64 are bit-identical") {
  const auto r1 =
      render_cc(single_cc_patch(1, 1, 0, 0.005, 1), 320, {cc_event(0, 0, 1, 127.0f)}, 1);
  const auto r64 =
      render_cc(single_cc_patch(1, 1, 0, 0.005, 64), 320, {cc_event(0, 0, 1, 127.0f)}, 64);
  REQUIRE(r1.size() == r64.size());
  for (size_t i = 0; i < r1.size(); ++i) {
    CAPTURE(i);
    CHECK(pmot::bits(r1[i]) == pmot::bits(r64[i]));
  }
}

TEST_CASE("cc_in engine: worked example 8 MPE Manager ch 1 writes Member channels via CLAP shell") {
  REQUIRE(clap_init("pmo-test"));
  const auto* factory =
      static_cast<const clap_plugin_factory_t*>(clap_get_factory(CLAP_PLUGIN_FACTORY_ID));
  REQUIRE(factory != nullptr);
  clap_host_t host{};
  host.clap_version = CLAP_VERSION_INIT;
  host.name = "pmo-test";
  host.vendor = "PM Orchestra";
  host.url = "";
  host.version = "0";
  host.get_extension = host_extension;
  host.request_restart = host_noop;
  host.request_process = host_noop;
  host.request_callback = host_noop;
  const auto* desc = factory->get_plugin_descriptor(factory, 0);
  REQUIRE(desc != nullptr);
  const clap_plugin_t* plugin = factory->create_plugin(factory, &host, desc->id);
  REQUIRE(plugin != nullptr);
  REQUIRE(plugin->init(plugin));
  const auto* state =
      static_cast<const clap_plugin_state_t*>(plugin->get_extension(plugin, CLAP_EXT_STATE));
  REQUIRE(state != nullptr);

  const std::string patch_text = R"({
    "format": 1,
    "settings": {"polyphony": 4, "block_size": 16, "seed": 1, "safety_limiter": false},
    "modules": [
      {"id": 1, "type": "cc_in", "params": {"cc": 74, "channel": 3, "resolution": 0, "smooth": 0.0}},
      {"id": 2, "type": "cc_in", "params": {"cc": 74, "channel": 10, "resolution": 0, "smooth": 0.0}},
      {"id": 3, "type": "audio_out"}
    ],
    "cables": [
      {"from": {"module": 1, "outlet": "out"}, "to": {"module": 3, "inlet": "left"}},
      {"from": {"module": 2, "outlet": "out"}, "to": {"module": 3, "inlet": "right"}}
    ]
  })";
  StateIn state_in{&patch_text, 0};
  clap_istream_t stream{&state_in, state_read};
  REQUIRE(state->load(plugin, &stream));
  REQUIRE(plugin->activate(plugin, 48000.0, 1, 64));
  REQUIRE(plugin->start_processing(plugin));

  std::array<float, 64> in_l{};
  std::array<float, 64> in_r{};
  std::array<float, 64> out_l{};
  std::array<float, 64> out_r{};
  float* in_ch[2] = {in_l.data(), in_r.data()};
  float* out_ch[2] = {out_l.data(), out_r.data()};
  clap_audio_buffer_t in_buf{};
  in_buf.data32 = in_ch;
  in_buf.channel_count = 2;
  clap_audio_buffer_t out_buf{};
  out_buf.data32 = out_ch;
  out_buf.channel_count = 2;
  clap_output_events_t out_events{nullptr, out_push};

  MidiEventList list{};
  list.events.push_back(make_midi_cc(0, 0, 101, 0));
  list.events.push_back(make_midi_cc(0, 0, 100, 6));
  list.events.push_back(make_midi_cc(0, 0, 6, 4));
  list.events.push_back(make_midi_cc(0, 0, 74, 127));
  clap_input_events_t input{&list, midi_list_size, midi_list_get};

  clap_process_t pr{};
  pr.frames_count = 64;
  pr.audio_inputs = &in_buf;
  pr.audio_inputs_count = 1;
  pr.audio_outputs = &out_buf;
  pr.audio_outputs_count = 1;
  pr.in_events = &input;
  pr.out_events = &out_events;
  REQUIRE(plugin->process(plugin, &pr) != CLAP_PROCESS_ERROR);
  list.events.clear();
  pr.steady_time = 64;
  REQUIRE(plugin->process(plugin, &pr) != CLAP_PROCESS_ERROR);

  CHECK(out_l[63] == 1.0f);
  CHECK(out_r[63] == 0.0f);

  plugin->stop_processing(plugin);
  plugin->deactivate(plugin);
  plugin->destroy(plugin);
  clap_deinit();
}

TEST_CASE("cc_in engine: 300 controller events in one block stay ordered") {
  SUBCASE("single controller output never runs backwards and ends at last value") {
    const pmo::Patch p = single_cc_patch(1, 1, 0, 0.0, 64);
    std::vector<pmo::Event> events;
    events.reserve(300);
    for (int i = 0; i < 300; ++i) {
      const int frame = 1 + (i * 62) / 299;
      const float value = float((i * 127) / 299);
      events.push_back(cc_event(frame, 0, 1, value));
    }
    const auto out = render_cc(p, 192, std::move(events), 64);
    for (size_t i = 1; i < out.size(); ++i) {
      CAPTURE(i);
      CHECK(out[i] >= out[i - 1]);
    }
    CHECK(out.back() == 1.0f);
  }

  SUBCASE("several controllers each end at their own last value") {
    Build builder(64, false);
    builder.mod(5, "audio_out");
    for (int k = 0; k < 4; ++k) {
      builder.mod(uint32_t(1 + k), "cc_in",
                  {{"cc", 1 + k}, {"channel", 1}, {"resolution", 0}, {"smooth", 0.0}});
      builder.mod(uint32_t(11 + k), "scope");
      builder.cable(uint32_t(1 + k), "out", uint32_t(11 + k), "in");
    }
    builder.cable(11, "out", 5, "left").cable(12, "out", 5, "right");
    builder.cable(13, "out", 5, "left").cable(14, "out", 5, "right");
    const pmo::Patch p = builder.patch();
    auto engine = make_engine(p, 48000.0);
    auto hub = tap_test::hub_of(*engine);
    REQUIRE(hub != nullptr);
    std::array<tap_test::SlotPtr, 4> slots{};
    for (int k = 0; k < 4; ++k) {
      slots[size_t(k)] = tap_test::find_scope(*hub, uint32_t(11 + k));
      REQUIRE(slots[size_t(k)] != nullptr);
      tap_test::set_watched(*slots[size_t(k)], true);
    }
    std::vector<pmo::Event> events;
    events.reserve(300);
    float last[4] = {};
    for (int i = 0; i < 300; ++i) {
      const int k = i % 4;
      const int frame = 1 + (i * 62) / 299;
      last[k] = float(((i / 4) * (k + 1)) % 128);
      events.push_back(cc_event(frame, 0, 1 + k, last[k]));
    }
    const int lat = engine->latency();
    run(*engine, size_t(128 + lat),
        Options{.rate = 48000.0, .events = std::move(events), .sizes = fixed(64)});
    for (int k = 0; k < 4; ++k) {
      uint64_t cursor = 0;
      const tap_test::ScopeRead rd = tap_test::read_scope(*slots[size_t(k)], cursor);
      REQUIRE(rd.ok);
      REQUIRE(!rd.samples.empty());
      const double want = double(last[k]) / 127.0;
      CAPTURE(k);
      CAPTURE(want);
      CHECK(std::fabs(double(rd.samples.back()) - want) < 1e-6);
    }
  }
}

TEST_CASE("cc_in engine: live bypass crossfades from live CC value") {
  const pmo::Patch p = single_cc_patch(1, 1, 0, 0.0, 16);
  pmo::PatchEditor editor(p, pmo::Registry::global(), 48000.0);
  pmo::CompileResult first = editor.build();
  REQUIRE_MESSAGE(first.schedule != nullptr, first.error);
  auto engine = std::make_unique<pmo::Engine>(std::move(first.schedule));
  const Stereo warm =
      run(*engine, 192, Options{.rate = 48000.0,
                                .events = {cc_event(0, 0, 1, 127.0f)},
                                .sizes = fixed(16)});
  REQUIRE(warm.l.back() == 1.0f);
  REQUIRE(editor.set_bypass(1, true));
  REQUIRE(editor.flush(*engine));
  const Stereo out = run(*engine, 512, Options{.rate = 48000.0, .sizes = fixed(16)});
  double max_step = 0.0;
  float prev = warm.l.back();
  for (float v : out.l) {
    max_step = std::max(max_step, std::fabs(double(v) - double(prev)));
    prev = v;
  }
  const double limit = 2.0 / (0.005 * 48000.0);
  CAPTURE(max_step);
  CAPTURE(limit);
  CHECK(max_step <= limit);
  CHECK(out.l.back() == 0.0f);
  CHECK(out.r.back() == 0.0f);
}

TEST_CASE("cc_in engine: MIDI CC 121 resets only its own channel for Channel All") {
  REQUIRE(clap_init("pmo-test"));
  const auto* factory =
      static_cast<const clap_plugin_factory_t*>(clap_get_factory(CLAP_PLUGIN_FACTORY_ID));
  REQUIRE(factory != nullptr);
  clap_host_t host{};
  host.clap_version = CLAP_VERSION_INIT;
  host.name = "pmo-test";
  host.vendor = "PM Orchestra";
  host.url = "";
  host.version = "0";
  host.get_extension = host_extension;
  host.request_restart = host_noop;
  host.request_process = host_noop;
  host.request_callback = host_noop;
  const auto* desc = factory->get_plugin_descriptor(factory, 0);
  REQUIRE(desc != nullptr);
  const clap_plugin_t* plugin = factory->create_plugin(factory, &host, desc->id);
  REQUIRE(plugin != nullptr);
  REQUIRE(plugin->init(plugin));
  const auto* state =
      static_cast<const clap_plugin_state_t*>(plugin->get_extension(plugin, CLAP_EXT_STATE));
  REQUIRE(state != nullptr);

  const std::string patch_text = R"({
    "format": 1,
    "settings": {"polyphony": 1, "block_size": 64, "seed": 1, "safety_limiter": false},
    "modules": [
      {"id": 1, "type": "cc_in", "params": {"cc": 1, "channel": 0, "resolution": 0, "smooth": 0.0}},
      {"id": 2, "type": "audio_out"}
    ],
    "cables": [
      {"from": {"module": 1, "outlet": "out"}, "to": {"module": 2, "inlet": "left"}},
      {"from": {"module": 1, "outlet": "out"}, "to": {"module": 2, "inlet": "right"}}
    ]
  })";
  StateIn state_in{&patch_text, 0};
  clap_istream_t stream{&state_in, state_read};
  REQUIRE(state->load(plugin, &stream));
  REQUIRE(plugin->activate(plugin, 48000.0, 1, 64));
  REQUIRE(plugin->start_processing(plugin));

  std::array<float, 64> in_l{};
  std::array<float, 64> in_r{};
  std::array<float, 64> out_l{};
  std::array<float, 64> out_r{};
  float* in_ch[2] = {in_l.data(), in_r.data()};
  float* out_ch[2] = {out_l.data(), out_r.data()};
  clap_audio_buffer_t in_buf{};
  in_buf.data32 = in_ch;
  in_buf.channel_count = 2;
  clap_audio_buffer_t out_buf{};
  out_buf.data32 = out_ch;
  out_buf.channel_count = 2;
  clap_output_events_t out_events{nullptr, out_push};

  MidiEventList list{};
  clap_input_events_t input{&list, midi_list_size, midi_list_get};
  clap_process_t pr{};
  pr.frames_count = 64;
  pr.audio_inputs = &in_buf;
  pr.audio_inputs_count = 1;
  pr.audio_outputs = &out_buf;
  pr.audio_outputs_count = 1;
  pr.in_events = &input;
  pr.out_events = &out_events;

  auto process_block = [&]() {
    out_l.fill(0.0f);
    out_r.fill(0.0f);
    pr.steady_time += 64;
    REQUIRE(plugin->process(plugin, &pr) != CLAP_PROCESS_ERROR);
  };
  auto send_cc = [&](int channel, int cc, int val) {
    list.events.clear();
    list.events.push_back(make_midi_cc(0, channel, cc, val));
    process_block();
    list.events.clear();
    process_block();
    process_block();
  };

  send_cc(1, 1, 100);
  const double want = 100.0 / 127.0;
  CHECK(std::fabs(double(out_l[63]) - want) < 1e-6);
  CHECK(std::fabs(double(out_r[63]) - want) < 1e-6);
  send_cc(2, 121, 0);
  CHECK(std::fabs(double(out_l[63]) - want) < 1e-6);
  CHECK(std::fabs(double(out_r[63]) - want) < 1e-6);
  send_cc(1, 121, 0);
  CHECK(out_l[63] == 0.0f);
  CHECK(out_r[63] == 0.0f);

  plugin->stop_processing(plugin);
  plugin->deactivate(plugin);
  plugin->destroy(plugin);
  clap_deinit();
}

TEST_CASE("cc_in engine: Parameter events change cc, channel, resolution and smooth in a running block") {
  constexpr int kBlock = 16;

  SUBCASE("cc Parameter event switches controller at the event frame") {
    const int old_raw = 25;
    const int new_raw = 100;
    const double old_value = double(old_raw) / 127.0;
    const double new_value = double(new_raw) / 127.0;
    const int change_frame = 37;
    const auto out = render_cc(
        single_cc_patch(1, 1, 0, 0.0, kBlock), 96,
        {cc_event(0, 0, 1, float(old_raw)), cc_event(0, 0, 74, float(new_raw)),
         param_event(change_frame, 1, 0, 74.0f)},
        kBlock);
    for (int i = 0; i < 96; ++i) {
      CAPTURE(i);
      const double want = i < change_frame ? old_value : new_value;
      CHECK(std::fabs(double(out[size_t(i)]) - want) < 1e-6);
    }
  }

  SUBCASE("channel Parameter event switches MIDI channel at the block boundary") {
    const int ch1_raw = 30;
    const int ch2_raw = 110;
    const double old_value = double(ch1_raw) / 127.0;
    const double new_value = double(ch2_raw) / 127.0;
    for (int at : {32, 37}) {
      CAPTURE(at);
      const int change_frame = (at + kBlock - 1) / kBlock * kBlock;
      const auto out = render_cc(
          single_cc_patch(1, 1, 0, 0.0, kBlock), 96,
          {cc_event(0, 0, 1, float(ch1_raw)), cc_event(0, 1, 1, float(ch2_raw)),
           param_event(at, 1, 1, 2.0f)},
          kBlock);
      for (int i = 0; i < 96; ++i) {
        CAPTURE(i);
        const double want = i < change_frame ? old_value : new_value;
        CHECK(std::fabs(double(out[size_t(i)]) - want) < 1e-6);
      }
    }
  }

  SUBCASE("resolution Parameter event switches 7-bit to 14-bit at the block boundary") {
    const int msb = 64;
    const int lsb = 127;
    const double old_value = double(msb) / 127.0;
    const double new_value = double(msb * 128 + lsb) / 16383.0;
    for (int at : {32, 37}) {
      CAPTURE(at);
      const int change_frame = (at + kBlock - 1) / kBlock * kBlock;
      const auto out = render_cc(
          single_cc_patch(1, 1, 0, 0.0, kBlock), 96,
          {cc_event(0, 0, 1, float(msb)), cc_event(0, 0, 33, float(lsb)),
           param_event(at, 1, 2, 1.0f)},
          kBlock);
      for (int i = 0; i < 96; ++i) {
        CAPTURE(i);
        const double want = i < change_frame ? old_value : new_value;
        CHECK(std::fabs(double(out[size_t(i)]) - want) < 1e-6);
      }
    }
  }

  SUBCASE("smooth Parameter event enables and disables smoothing for later CC changes") {
    const int raw = 100;
    const double target = double(raw) / 127.0;
    const int cc_frame = 272;
    const int ramp_frames = 240;

    const auto smoothed = render_cc(
        single_cc_patch(1, 1, 0, 0.0, kBlock), 560,
        {param_event(16, 1, 3, 0.005f), cc_event(cc_frame, 0, 1, float(raw))}, kBlock);
    for (int i = 0; i < cc_frame; ++i) {
      CAPTURE(i);
      CHECK(smoothed[size_t(i)] == 0.0f);
    }
    CHECK(std::fabs(double(smoothed[size_t(cc_frame)]) - target / double(ramp_frames)) < 1e-6);
    CHECK(std::fabs(double(smoothed[size_t(cc_frame + 119)]) - target * 120.0 / double(ramp_frames)) < 1e-6);
    CHECK(std::fabs(double(smoothed[size_t(cc_frame + ramp_frames - 1)]) - target) < 1e-6);
    CHECK(std::fabs(double(smoothed[size_t(cc_frame + ramp_frames)]) - target) < 1e-6);

    const auto instant = render_cc(
        single_cc_patch(1, 1, 0, 0.005, kBlock), 320,
        {param_event(16, 1, 3, 0.0f), cc_event(cc_frame, 0, 1, float(raw))}, kBlock);
    for (int i = 0; i < 320; ++i) {
      CAPTURE(i);
      const double want = i < cc_frame ? 0.0 : target;
      CHECK(std::fabs(double(instant[size_t(i)]) - want) < 1e-6);
    }
  }
}

TEST_CASE("cc_in engine: audio thread allocates and frees nothing") {
  const pmo::Patch p = single_cc_patch(1, 0, 1, 0.005, 16);
  auto engine = make_engine(p, 48000.0);
  std::vector<float> in(256, 0.0f);
  std::vector<float> out_l(256, 0.0f);
  std::vector<float> out_r(256, 0.0f);
  const float* in_ptrs[2] = {in.data(), in.data()};
  float* out_ptrs[2] = {out_l.data(), out_r.data()};
  const pmo::Transport transport{};
  std::vector<pmo::Event> events = {
      cc_event(0, 0, 1, 64.0f),
      cc_event(4, 0, 33, 32.0f),
      cc_event(16, 1, 11, 100.0f),
      cc_event(32, 0, 121, 0.0f),
  };

  g_audio_allocs.store(0, std::memory_order_relaxed);
  g_audio_frees.store(0, std::memory_order_relaxed);
  g_on_audio_thread = true;
  for (int k = 0; k < 20; ++k) engine->process(in_ptrs, out_ptrs, 256, transport, events);
  g_on_audio_thread = false;

  CHECK(g_audio_allocs.load(std::memory_order_relaxed) == 0);
  CHECK(g_audio_frees.load(std::memory_order_relaxed) == 0);
}

TEST_CASE("cc_in engine: MIDI CC 1 is queued once per channel and does not overflow at 136 events") {
  REQUIRE(clap_init("pmo-test"));
  const auto* factory =
      static_cast<const clap_plugin_factory_t*>(clap_get_factory(CLAP_PLUGIN_FACTORY_ID));
  REQUIRE(factory != nullptr);
  clap_host_t host{};
  host.clap_version = CLAP_VERSION_INIT;
  host.name = "pmo-test";
  host.vendor = "PM Orchestra";
  host.url = "";
  host.version = "0";
  host.get_extension = host_extension;
  host.request_restart = host_noop;
  host.request_process = host_noop;
  host.request_callback = host_noop;
  const auto* desc = factory->get_plugin_descriptor(factory, 0);
  REQUIRE(desc != nullptr);
  const clap_plugin_t* plugin = factory->create_plugin(factory, &host, desc->id);
  REQUIRE(plugin != nullptr);
  REQUIRE(plugin->init(plugin));
  const auto* state =
      static_cast<const clap_plugin_state_t*>(plugin->get_extension(plugin, CLAP_EXT_STATE));
  REQUIRE(state != nullptr);

  const std::string patch_text = R"({
    "format": 1,
    "settings": {"polyphony": 1, "block_size": 64, "seed": 1, "safety_limiter": false},
    "modules": [
      {"id": 1, "type": "cc_in", "params": {"cc": 1, "channel": 2, "resolution": 0, "smooth": 0.0}},
      {"id": 2, "type": "audio_out"}
    ],
    "cables": [
      {"from": {"module": 1, "outlet": "out"}, "to": {"module": 2, "inlet": "left"}},
      {"from": {"module": 1, "outlet": "out"}, "to": {"module": 2, "inlet": "right"}}
    ]
  })";
  StateIn state_in{&patch_text, 0};
  clap_istream_t stream{&state_in, state_read};
  REQUIRE(state->load(plugin, &stream));
  REQUIRE(plugin->activate(plugin, 48000.0, 1, 64));
  REQUIRE(plugin->start_processing(plugin));

  std::array<float, 64> in_l{};
  std::array<float, 64> in_r{};
  std::array<float, 64> out_l{};
  std::array<float, 64> out_r{};
  float* in_ch[2] = {in_l.data(), in_r.data()};
  float* out_ch[2] = {out_l.data(), out_r.data()};
  clap_audio_buffer_t in_buf{};
  in_buf.data32 = in_ch;
  in_buf.channel_count = 2;
  clap_audio_buffer_t out_buf{};
  out_buf.data32 = out_ch;
  out_buf.channel_count = 2;
  clap_output_events_t out_events{nullptr, out_push};

  MidiEventList list{};
  for (int i = 0; i < 135; ++i) list.events.push_back(make_midi_cc(0, 1, 1, 0));
  list.events.push_back(make_midi_cc(16, 1, 1, 127));
  clap_input_events_t input{&list, midi_list_size, midi_list_get};

  clap_process_t pr{};
  pr.frames_count = 64;
  pr.audio_inputs = &in_buf;
  pr.audio_inputs_count = 1;
  pr.audio_outputs = &out_buf;
  pr.audio_outputs_count = 1;
  pr.in_events = &input;
  pr.out_events = &out_events;
  REQUIRE(plugin->process(plugin, &pr) != CLAP_PROCESS_ERROR);
  list.events.clear();
  pr.steady_time = 64;
  REQUIRE(plugin->process(plugin, &pr) != CLAP_PROCESS_ERROR);

  CHECK(out_l[15] == 0.0f);
  CHECK(out_l[16] == 1.0f);

  plugin->stop_processing(plugin);
  plugin->deactivate(plugin);
  plugin->destroy(plugin);
  clap_deinit();
}
