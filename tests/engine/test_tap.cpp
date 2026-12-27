// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "engine/t13.h"
#include "engine/tap_reader.h"
#include "support/bits.h"

#include <pmo/engine.h>
#include <pmo/registry.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <new>
#include <thread>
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

using namespace t13;

namespace {

pmo::Event note_on(int frame, int key, int note_id, int channel = 0, float velocity = 0.8f) {
  pmo::Event e{};
  e.kind = pmo::Event::NoteOn;
  e.frame = frame;
  e.port = 0;
  e.channel = channel;
  e.key = key;
  e.note_id = note_id;
  e.velocity = velocity;
  return e;
}

pmo::Event note_off(int frame, int key, int note_id, int channel = 0) {
  pmo::Event e{};
  e.kind = pmo::Event::NoteOff;
  e.frame = frame;
  e.port = 0;
  e.channel = channel;
  e.key = key;
  e.note_id = note_id;
  return e;
}

Stereo process_buf(pmo::Engine& engine, const std::vector<float>& in_l,
                   const std::vector<float>& in_r, std::span<const pmo::Event> events = {}) {
  const int frames = int(in_l.size());
  Stereo out{std::vector<float>(size_t(frames), 0.0f), std::vector<float>(size_t(frames), 0.0f)};
  const float* in[2] = {in_l.data(), in_r.data()};
  float* to[2] = {out.l.data(), out.r.data()};
  const pmo::Transport transport{};
  engine.process(in, to, frames, transport, events);
  return out;
}

Stereo process_const(pmo::Engine& engine, int frames, float left, float right,
                     std::span<const pmo::Event> events = {}) {
  return process_buf(engine, std::vector<float>(size_t(frames), left),
                     std::vector<float>(size_t(frames), right), events);
}

void set_bypass_field(pmo::Patch& patch, uint32_t id, bool value) {
  for (pmo::PatchModule& module : patch.modules)
    if (module.id == id) module.bypass = value;
}

pmo::Patch scope_meter_patch(int block = 16, const char* rate_class = "normal") {
  return Build(block, false)
      .set("rate_class", rate_class)
      .mod(1, "audio_in")
      .mod(2, "scope")
      .mod(3, "meter")
      .mod(4, "audio_out")
      .cable(1, "left", 2, "in")
      .cable(2, "out", 4, "left")
      .cable(1, "right", 3, "in")
      .cable(3, "out", 4, "right")
      .patch();
}

}

TEST_CASE("tap: nothing written while not watched") {
  const pmo::Patch p = scope_meter_patch(16);
  auto engine = make_engine(p, 48000.0);
  auto hub = tap_test::hub_of(*engine);
  REQUIRE(hub != nullptr);
  tap_test::SlotPtr scope = tap_test::find_scope(*hub, 2);
  tap_test::SlotPtr meter = tap_test::find_meter(*hub, 3);
  REQUIRE(scope != nullptr);
  REQUIRE(meter != nullptr);
  tap_test::set_watched(*scope, false);
  tap_test::set_watched(*meter, false);

  for (int b = 0; b < 1000; ++b) process_const(*engine, 16, 0.75f, -0.5f);

  CHECK(tap_test::scope_write_pos(*scope) == 0);
  const tap_test::MeterReading mr = tap_test::read_meter(*meter, false);
  CHECK(mr.ok);
  CHECK(mr.frames == 0);
  CHECK(mr.peak == 0.0f);
  CHECK(mr.bad_count == 0);
}

TEST_CASE("tap: Scope ring capacity matches rate class") {
  struct Case {
    const char* rate_class;
    size_t expected_cap;
  };
  const Case cases[] = {{"eco", 32768}, {"normal", 65536}, {"high", 131072}};
  for (const Case& c : cases) {
    const pmo::Patch p = scope_meter_patch(16, c.rate_class);
    auto engine = make_engine(p, 48000.0);
    auto hub = tap_test::hub_of(*engine);
    REQUIRE(hub != nullptr);
    tap_test::SlotPtr scope = tap_test::find_scope(*hub, 2);
    REQUIRE(scope != nullptr);
    CAPTURE(c.rate_class);
    CHECK(tap_test::scope_capacity(*scope) == c.expected_cap);
  }
}

TEST_CASE("tap: slow Scope reader drops oldest and newest samples win") {
  const pmo::Patch p = scope_meter_patch(16);
  auto engine = make_engine(p, 48000.0);
  auto hub = tap_test::hub_of(*engine);
  REQUIRE(hub != nullptr);
  tap_test::SlotPtr scope = tap_test::find_scope(*hub, 2);
  REQUIRE(scope != nullptr);
  REQUIRE(tap_test::scope_capacity(*scope) == 65536);
  tap_test::set_watched(*scope, true);

  constexpr int kTotal = 80000;
  std::vector<float> seq(static_cast<size_t>(kTotal), 0.0f);
  for (int i = 0; i < kTotal; ++i) seq[size_t(i)] = float(i + 1);
  process_buf(*engine, seq, std::vector<float>(size_t(kTotal), 0.0f));

  CHECK(tap_test::scope_write_pos(*scope) == uint64_t(kTotal));
  uint64_t last_read = 0;
  const tap_test::ScopeRead rd = tap_test::read_scope(*scope, last_read);
  REQUIRE(rd.ok);
  REQUIRE(!rd.torn);
  CHECK(rd.samples.size() == 65280);
  CHECK(rd.start == uint64_t(kTotal - 65280));
  CHECK(rd.end == uint64_t(kTotal));
  CHECK(last_read == uint64_t(kTotal));
  for (size_t i = 0; i < rd.samples.size(); ++i) {
    const float expected = float(rd.start + uint64_t(i) + 1);
    if (rd.samples[i] != expected) {
      CAPTURE(i);
      CHECK(rd.samples[i] == expected);
      break;
    }
  }
}

TEST_CASE("tap: Scope preserves NaN and Inf bits in ring and passes through to downstream") {
  const pmo::Patch p = Build(16, false)
                           .mod(1, "audio_in")
                           .mod(10, "t13_inject", {{"at", 2}, {"count", 1}, {"kind", 0}})
                           .mod(11, "t13_inject", {{"at", 3}, {"count", 1}, {"kind", 1}})
                           .mod(12, "t13_inject", {{"at", 10}, {"count", 1}, {"kind", 0}})
                           .mod(2, "scope")
                           .mod(13, "t13_nonfinite")
                           .mod(4, "audio_out")
                           .cable(1, "left", 10, "in")
                           .cable(10, "out", 11, "in")
                           .cable(11, "out", 12, "in")
                           .cable(12, "out", 2, "in")
                           .cable(2, "out", 4, "left")
                           .cable(2, "out", 13, "in")
                           .cable(13, "out", 4, "right")
                           .patch();
  auto engine = make_engine(p, 48000.0);
  auto hub = tap_test::hub_of(*engine);
  REQUIRE(hub != nullptr);
  tap_test::SlotPtr scope = tap_test::find_scope(*hub, 2);
  REQUIRE(scope != nullptr);
  tap_test::set_watched(*scope, true);

  const int lat = engine->latency();
  std::vector<float> in(size_t(64 + lat), 0.0f);
  in[0] = 0.25f;
  in[1] = -0.5f;
  const Stereo out = process_buf(*engine, in, std::vector<float>(size_t(64 + lat), 0.0f));

  uint64_t last_read = 0;
  const tap_test::ScopeRead rd = tap_test::read_scope(*scope, last_read);
  REQUIRE(rd.ok);
  REQUIRE(rd.samples.size() >= 64);
  CHECK(pmot::bits(rd.samples[0]) == pmot::bits(0.25f));
  CHECK(pmot::bits(rd.samples[1]) == pmot::bits(-0.5f));
  CHECK(std::isnan(rd.samples[2]));
  CHECK(pmot::bits(rd.samples[3]) == pmot::bits(std::numeric_limits<float>::infinity()));
  CHECK(std::isnan(rd.samples[10]));
  CHECK(out.r[size_t(lat + 2)] == 1.0f);
  CHECK(out.r[size_t(lat + 3)] == 1.0f);
  CHECK(out.r[size_t(lat + 10)] == 1.0f);
  for (float v : out.l) CHECK(std::isfinite(v));
}

TEST_CASE("tap: Scope Hold On still passes live signal to outlet and ring") {
  const pmo::Patch p = Build(16, false)
                           .mod(1, "audio_in")
                           .mod(2, "scope", {{"hold", 1}})
                           .mod(3, "audio_out")
                           .cable(1, "left", 2, "in")
                           .cable(2, "out", 3, "left")
                           .cable(2, "out", 3, "right")
                           .patch();
  auto engine = make_engine(p, 48000.0);
  auto hub = tap_test::hub_of(*engine);
  REQUIRE(hub != nullptr);
  tap_test::SlotPtr scope = tap_test::find_scope(*hub, 2);
  REQUIRE(scope != nullptr);
  tap_test::set_watched(*scope, true);

  const int lat = engine->latency();
  std::vector<float> in(64, 0.2f);
  for (int i = 32; i < 64; ++i) in[size_t(i)] = 0.9f;
  const Stereo out = process_buf(*engine, in, std::vector<float>(64, 0.0f));
  const Stereo tail = process_const(*engine, lat, 0.9f, 0.0f);
  CHECK(out.l[size_t(lat + 16)] == 0.2f);
  CHECK(out.l[size_t(lat + 32)] == 0.9f);
  CHECK(tail.l[0] == 0.9f);

  uint64_t last_read = 0;
  const tap_test::ScopeRead rd = tap_test::read_scope(*scope, last_read);
  REQUIRE(rd.ok);
  REQUIRE(rd.samples.size() >= 64);
  CHECK(rd.samples[16] == 0.2f);
  CHECK(rd.samples[48] == 0.9f);
}

TEST_CASE("tap: bypassed Scope and Meter pass audio bit-for-bit and skip tap writes") {
  pmo::Patch p = scope_meter_patch(16);
  set_bypass_field(p, 2, true);
  set_bypass_field(p, 3, true);
  auto engine = make_engine(p, 48000.0);
  auto hub = tap_test::hub_of(*engine);
  REQUIRE(hub != nullptr);
  if (tap_test::SlotPtr scope = tap_test::find_scope(*hub, 2)) tap_test::set_watched(*scope, true);
  if (tap_test::SlotPtr meter = tap_test::find_meter(*hub, 3)) tap_test::set_watched(*meter, true);

  const int lat = engine->latency();
  const Stereo out = process_const(*engine, lat + 64, 0.7f, -0.4f);
  for (int i = lat; i < lat + 64; ++i) {
    CHECK(pmot::bits(out.l[size_t(i)]) == pmot::bits(0.7f));
    CHECK(pmot::bits(out.r[size_t(i)]) == pmot::bits(-0.4f));
  }
  if (tap_test::SlotPtr scope = tap_test::find_scope(*hub, 2))
    CHECK(tap_test::scope_write_pos(*scope) == 0);
  if (tap_test::SlotPtr meter = tap_test::find_meter(*hub, 3)) {
    const tap_test::MeterReading mr = tap_test::read_meter(*meter, false);
    CHECK(mr.frames == 0);
  }
}

TEST_CASE("tap: Meter exact worked examples and ack_seq windowing") {
  const pmo::Patch p = scope_meter_patch(16);
  auto engine = make_engine(p, 48000.0);
  auto hub = tap_test::hub_of(*engine);
  REQUIRE(hub != nullptr);
  tap_test::SlotPtr meter = tap_test::find_meter(*hub, 3);
  REQUIRE(meter != nullptr);
  tap_test::set_watched(*meter, true);

  SUBCASE("silence: 480 samples of 0.0") {
    process_const(*engine, 480, 0.0f, 0.0f);
    const tap_test::MeterReading r = tap_test::read_meter(*meter, true);
    REQUIRE(r.ok);
    CHECK(r.frames == 480);
    CHECK(r.peak == 0.0f);
    CHECK(r.rms == 0.0f);
    CHECK(r.last == 0.0f);
    CHECK(r.bad_count == 0);
  }

  SUBCASE("full-scale DC: 480 samples of 1.0") {
    process_const(*engine, 480, 0.0f, 1.0f);
    const tap_test::MeterReading r = tap_test::read_meter(*meter, true);
    REQUIRE(r.ok);
    CHECK(r.frames == 480);
    CHECK(r.peak == 1.0f);
    CHECK(std::fabs(double(r.rms) - 1.0) < 1e-6);
    CHECK(r.last == 1.0f);
    CHECK(r.bad_count == 0);
  }

  SUBCASE("sine amp 1 at 100 Hz: 4800 samples") {
    std::vector<float> sine(4800, 0.0f);
    for (int i = 0; i < 4800; ++i)
      sine[size_t(i)] = float(std::sin(2.0 * kPi * 100.0 * double(i) / 48000.0));
    process_buf(*engine, std::vector<float>(4800, 0.0f), sine);
    const tap_test::MeterReading r = tap_test::read_meter(*meter, true);
    REQUIRE(r.ok);
    CHECK(r.frames == 4800);
    CHECK(std::fabs(double(r.peak) - 1.0) < 1e-4);
    CHECK(std::fabs(double(r.rms) - std::sqrt(0.5)) < 1e-4);
    CHECK(r.bad_count == 0);
  }

  SUBCASE("half-scale negative: 480 samples of -0.5") {
    process_const(*engine, 480, 0.0f, -0.5f);
    const tap_test::MeterReading r = tap_test::read_meter(*meter, true);
    REQUIRE(r.ok);
    CHECK(r.frames == 480);
    CHECK(r.peak == 0.5f);
    CHECK(std::fabs(double(r.rms) - 0.5) < 1e-6);
    CHECK(r.last == -0.5f);
    CHECK(r.bad_count == 0);
  }

  SUBCASE("clipping: 1 sample of 2.0") {
    std::vector<float> clip(16, 0.0f);
    clip[5] = 2.0f;
    process_buf(*engine, std::vector<float>(16, 0.0f), clip);
    const tap_test::MeterReading r = tap_test::read_meter(*meter, true);
    REQUIRE(r.ok);
    CHECK(r.peak == 2.0f);
    CHECK(r.frames == 16);
  }

  SUBCASE("non-finite: [0.5, NaN, inf, -0.25]") {
    const pmo::Patch p1 = Build(1, false)
                              .mod(1, "audio_in")
                              .mod(10, "t13_inject", {{"at", 1}, {"count", 1}, {"kind", 0}})
                              .mod(11, "t13_inject", {{"at", 2}, {"count", 1}, {"kind", 1}})
                              .mod(3, "meter")
                              .mod(4, "audio_out")
                              .cable(1, "right", 10, "in")
                              .cable(10, "out", 11, "in")
                              .cable(11, "out", 3, "in")
                              .cable(3, "out", 4, "right")
                              .patch();
    auto e1 = make_engine(p1, 48000.0);
    auto h1 = tap_test::hub_of(*e1);
    REQUIRE(h1 != nullptr);
    tap_test::SlotPtr m1 = tap_test::find_meter(*h1, 3);
    REQUIRE(m1 != nullptr);
    tap_test::set_watched(*m1, true);
    const std::vector<float> seq = {0.5f, 0.0f, 0.0f, -0.25f};
    const Stereo out = process_buf(*e1, std::vector<float>(4, 0.0f), seq);
    for (float v : out.r) CHECK(std::isfinite(v));
    const tap_test::MeterReading r = tap_test::read_meter(*m1, true);
    REQUIRE(r.ok);
    CHECK(r.peak == 0.5f);
    CHECK(r.last == -0.25f);
    CHECK(r.bad_count == 2);
    CHECK(r.frames == 2);
    const double expected_rms = std::sqrt((0.5 * 0.5 + 0.25 * 0.25) / 2.0);
    CHECK(std::fabs(double(r.rms) - expected_rms) < 1e-6);
  }

  SUBCASE("peaks accumulate until ack_seq advances, then clear") {
    process_const(*engine, 16, 0.0f, 0.9f);
    process_const(*engine, 16, 0.0f, 0.1f);
    const tap_test::MeterReading r1 = tap_test::read_meter(*meter, false);
    REQUIRE(r1.ok);
    CHECK(r1.peak == 0.9f);
    CHECK(r1.frames == 32);
    const tap_test::MeterReading r2 = tap_test::read_meter(*meter, true);
    REQUIRE(r2.ok);
    CHECK(r2.peak == 0.9f);
    process_const(*engine, 16, 0.0f, 0.2f);
    const tap_test::MeterReading r3 = tap_test::read_meter(*meter, true);
    REQUIRE(r3.ok);
    CHECK(r3.peak == 0.2f);
    CHECK(r3.frames == 16);
    CHECK(r3.last == 0.2f);
  }
}

TEST_CASE("tap: Voice selection Newest, Sum, Voice 1-4 as Voices start, steal and end") {
  const pmo::Patch p =
      Build(16, false)
          .set("polyphony", 4)
          .mod(1, "note_in")
          .mod(2, "scope", {{"voice", 0}})
          .mod(3, "scope", {{"voice", 1}})
          .mod(4, "scope", {{"voice", 2}})
          .mod(5, "scope", {{"voice", 3}})
          .mod(6, "scope", {{"voice", 4}})
          .mod(7, "scope", {{"voice", 5}})
          .mod(8, "meter", {{"voice", 0}})
          .mod(9, "voice_mix", {{"max_tail", 0.01}})
          .mod(10, "audio_out")
          .cable(1, "pitch", 2, "in")
          .cable(1, "pitch", 3, "in")
          .cable(1, "pitch", 4, "in")
          .cable(1, "pitch", 5, "in")
          .cable(1, "pitch", 6, "in")
          .cable(1, "pitch", 7, "in")
          .cable(1, "pitch", 8, "in")
          .cable(1, "gate", 9, "left")
          .cable(2, "out", 9, "right")
          .cable(3, "out", 9, "right", 0.0)
          .cable(4, "out", 9, "right", 0.0)
          .cable(5, "out", 9, "right", 0.0)
          .cable(6, "out", 9, "right", 0.0)
          .cable(7, "out", 9, "right", 0.0)
          .cable(8, "out", 9, "right", 0.0)
          .cable(9, "left", 10, "left")
          .cable(9, "right", 10, "right")
          .patch();

  auto engine = make_engine(p, 48000.0);
  auto hub = tap_test::hub_of(*engine);
  REQUIRE(hub != nullptr);
  tap_test::SlotPtr slots[6] = {};
  uint64_t cursors[6] = {};
  for (int i = 0; i < 6; ++i) {
    slots[i] = tap_test::find_scope(*hub, uint32_t(2 + i));
    REQUIRE(slots[i] != nullptr);
    tap_test::set_watched(*slots[i], true);
  }
  tap_test::SlotPtr meter_newest = tap_test::find_meter(*hub, 8);
  REQUIRE(meter_newest != nullptr);
  tap_test::set_watched(*meter_newest, true);

  auto last_sample = [&](int idx) -> float {
    const tap_test::ScopeRead rd = tap_test::read_scope(*slots[idx], cursors[idx]);
    REQUIRE(rd.ok);
    REQUIRE(!rd.samples.empty());
    return rd.samples.back();
  };

  process_const(*engine, 32, 0.0f, 0.0f);
  for (int i = 0; i < 6; ++i) CHECK(last_sample(i) == 0.0f);
  {
    const tap_test::MeterReading mr = tap_test::read_meter(*meter_newest, true);
    REQUIRE(mr.ok);
    CHECK(mr.last == 0.0f);
  }

  {
    const pmo::Event ev[] = {note_on(0, 60, 1)};
    process_const(*engine, 32, 0.0f, 0.0f, ev);
    CHECK(last_sample(0) == 60.0f);
    CHECK(last_sample(1) == 60.0f);
    CHECK(last_sample(2) == 60.0f);
    CHECK(last_sample(3) == 0.0f);
    const tap_test::MeterReading mr = tap_test::read_meter(*meter_newest, true);
    REQUIRE(mr.ok);
    CHECK(mr.last == 60.0f);
  }

  {
    const pmo::Event ev[] = {note_on(0, 64, 2)};
    process_const(*engine, 32, 0.0f, 0.0f, ev);
    CHECK(last_sample(0) == 64.0f);
    CHECK(last_sample(1) == 124.0f);
    CHECK(last_sample(2) == 60.0f);
    CHECK(last_sample(3) == 64.0f);
    CHECK(last_sample(4) == 0.0f);
    const tap_test::MeterReading mr = tap_test::read_meter(*meter_newest, true);
    REQUIRE(mr.ok);
    CHECK(mr.last == 64.0f);
  }

  {
    const pmo::Event ev[] = {note_on(0, 67, 3), note_on(0, 72, 4)};
    process_const(*engine, 32, 0.0f, 0.0f, ev);
    CHECK(last_sample(0) == 72.0f);
    CHECK(last_sample(1) == 263.0f);
    CHECK(last_sample(2) == 60.0f);
    CHECK(last_sample(3) == 64.0f);
    CHECK(last_sample(4) == 67.0f);
    CHECK(last_sample(5) == 72.0f);
  }

  {
    const pmo::Event ev[] = {note_on(0, 76, 5)};
    process_const(*engine, 32, 0.0f, 0.0f, ev);
    CHECK(last_sample(0) == 76.0f);
    CHECK(last_sample(1) == 279.0f);
    CHECK(last_sample(2) == 76.0f);
    CHECK(last_sample(3) == 64.0f);
    CHECK(last_sample(4) == 67.0f);
    CHECK(last_sample(5) == 72.0f);
  }

  {
    const pmo::Event ev[] = {note_off(0, 76, 5)};
    process_const(*engine, 32, 0.0f, 0.0f, ev);
    process_const(*engine, 1024, 0.0f, 0.0f);
    CHECK(last_sample(0) == 72.0f);
    CHECK(last_sample(1) == 203.0f);
    CHECK(last_sample(2) == 0.0f);
    CHECK(last_sample(3) == 64.0f);
    CHECK(last_sample(4) == 67.0f);
    CHECK(last_sample(5) == 72.0f);
  }
}

TEST_CASE("tap: once-per-Patch Scope and Meter tap Lane 0 for every Voice choice") {
  const pmo::Patch p = Build(16, false)
                           .mod(1, "t13_const", {{"value", 0.375}})
                           .mod(2, "scope", {{"voice", 5}})
                           .mod(3, "meter", {{"voice", 3}})
                           .mod(4, "audio_out")
                           .cable(1, "out", 2, "in")
                           .cable(1, "out", 3, "in")
                           .cable(2, "out", 4, "left")
                           .cable(3, "out", 4, "right")
                           .patch();
  auto engine = make_engine(p, 48000.0);
  auto hub = tap_test::hub_of(*engine);
  REQUIRE(hub != nullptr);
  tap_test::SlotPtr scope = tap_test::find_scope(*hub, 2);
  tap_test::SlotPtr meter = tap_test::find_meter(*hub, 3);
  REQUIRE(scope != nullptr);
  REQUIRE(meter != nullptr);
  tap_test::set_watched(*scope, true);
  tap_test::set_watched(*meter, true);

  process_const(*engine, 64, 0.0f, 0.0f);
  uint64_t cursor = 0;
  const tap_test::ScopeRead sr = tap_test::read_scope(*scope, cursor);
  REQUIRE(sr.ok);
  REQUIRE(sr.samples.size() == 64);
  CHECK(sr.samples.back() == 0.375f);
  const tap_test::MeterReading mr = tap_test::read_meter(*meter, true);
  REQUIRE(mr.ok);
  CHECK(mr.peak == 0.375f);
  CHECK(mr.last == 0.375f);
}

TEST_CASE("tap: no torn reads with concurrent writer and reader threads for one second") {
  const pmo::Patch p = scope_meter_patch(16);
  auto engine = make_engine(p, 48000.0);
  auto hub = tap_test::hub_of(*engine);
  REQUIRE(hub != nullptr);
  tap_test::SlotPtr scope = tap_test::find_scope(*hub, 2);
  tap_test::SlotPtr meter = tap_test::find_meter(*hub, 3);
  REQUIRE(scope != nullptr);
  REQUIRE(meter != nullptr);
  tap_test::set_watched(*scope, true);
  tap_test::set_watched(*meter, true);

  std::atomic<bool> stop{false};
  std::atomic<uint64_t> scope_reads{0};
  std::atomic<uint64_t> meter_reads{0};
  std::atomic<uint64_t> scope_corrupt{0};
  std::atomic<uint64_t> meter_corrupt{0};

  constexpr int kMod = 1000003;
  constexpr int kBlk = 16;

  std::thread reader([&] {
    uint64_t last_read = 0;
    while (!stop.load(std::memory_order_relaxed)) {
      const tap_test::ScopeRead sr = tap_test::read_scope(*scope, last_read);
      if (sr.ok && sr.samples.size() >= 2) {
        scope_reads.fetch_add(1, std::memory_order_relaxed);
        for (size_t i = 1; i < sr.samples.size(); ++i) {
          const float prev = sr.samples[i - 1];
          const float expected = prev == float(kMod) ? 1.0f : prev + 1.0f;
          if (sr.samples[i] != expected) {
            scope_corrupt.fetch_add(1, std::memory_order_relaxed);
            break;
          }
        }
      }
      const tap_test::MeterReading mr = tap_test::read_meter(*meter, true);
      if (mr.ok && mr.frames > 0) {
        meter_reads.fetch_add(1, std::memory_order_relaxed);
        const uint64_t blocks = mr.frames / uint32_t(kBlk);
        const uint64_t k = uint64_t(std::llround(double(mr.last)));
        bool bad = (mr.frames % uint32_t(kBlk) != 0) || (mr.peak != mr.last) || (k < blocks) ||
                   (mr.bad_count != 0);
        if (!bad) {
          const auto sum_sq_1_to = [](uint64_t n) -> double {
            return double(n) * double(n + 1) * double(2 * n + 1) / 6.0;
          };
          const double expected_sum_sq =
              double(kBlk) * (sum_sq_1_to(k) - sum_sq_1_to(k - blocks));
          if (std::fabs(mr.sum_sq - expected_sum_sq) > 1e-3 * std::max(1.0, expected_sum_sq))
            bad = true;
        }
        if (bad) meter_corrupt.fetch_add(1, std::memory_order_relaxed);
      }
    }
  });

  std::vector<float> in_l(static_cast<size_t>(kBlk), 0.0f);
  std::vector<float> in_r(static_cast<size_t>(kBlk), 0.0f);
  std::vector<float> out_l(static_cast<size_t>(kBlk), 0.0f);
  std::vector<float> out_r(static_cast<size_t>(kBlk), 0.0f);
  const float* in_ptrs[2] = {in_l.data(), in_r.data()};
  float* out_ptrs[2] = {out_l.data(), out_r.data()};
  const pmo::Transport transport{};

  uint64_t frame_counter = 0;
  uint64_t block_counter = 0;
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(1);
  while (std::chrono::steady_clock::now() < deadline) {
    ++block_counter;
    const float blk_val = float(block_counter);
    for (int i = 0; i < kBlk; ++i) {
      in_l[size_t(i)] = float((frame_counter % uint64_t(kMod)) + 1);
      in_r[size_t(i)] = blk_val;
      ++frame_counter;
    }
    engine->process(in_ptrs, out_ptrs, kBlk, transport, {});
  }

  stop.store(true, std::memory_order_relaxed);
  reader.join();

  CHECK(scope_reads.load() > 0);
  CHECK(meter_reads.load() > 0);
  CHECK(scope_corrupt.load() == 0);
  CHECK(meter_corrupt.load() == 0);
}

TEST_CASE("tap: Compiled Schedule swap while reading preserves slots and stays clean") {
  pmo::Patch p = scope_meter_patch(16);
  pmo::NodeCache cache;
  pmo::CompileResult first = pmo::compile(p, pmo::Registry::global(), 48000.0, &cache);
  REQUIRE_MESSAGE(first.schedule != nullptr, first.error);
  auto engine = std::make_unique<pmo::Engine>(std::move(first.schedule));
  auto hub = tap_test::hub_of(*engine);
  REQUIRE(hub != nullptr);
  tap_test::SlotPtr scope = tap_test::find_scope(*hub, 2);
  tap_test::SlotPtr meter = tap_test::find_meter(*hub, 3);
  REQUIRE(scope != nullptr);
  REQUIRE(meter != nullptr);
  const uint64_t gen_scope = tap_test::generation(*scope);
  const uint64_t gen_meter = tap_test::generation(*meter);
  tap_test::set_watched(*scope, true);
  tap_test::set_watched(*meter, true);

  std::atomic<bool> stop{false};
  std::atomic<uint64_t> reads{0};
  std::atomic<uint64_t> corrupt{0};

  std::thread reader([&] {
    uint64_t last_read = 0;
    while (!stop.load(std::memory_order_relaxed)) {
      const tap_test::ScopeRead sr = tap_test::read_scope(*scope, last_read);
      if (sr.ok && !sr.samples.empty()) {
        reads.fetch_add(1, std::memory_order_relaxed);
        for (float v : sr.samples) {
          if (v != 0.5f) {
            corrupt.fetch_add(1, std::memory_order_relaxed);
            break;
          }
        }
      }
      const tap_test::MeterReading mr = tap_test::read_meter(*meter, true);
      if (mr.ok && mr.frames > 0) {
        if (mr.peak != 0.25f) corrupt.fetch_add(1, std::memory_order_relaxed);
      }
    }
  });

  for (int s = 0; s < 20; ++s) {
    for (pmo::PatchModule& m : p.modules)
      if (m.id == 2) m.params["scale"] = 1.0 + double(s) * 0.1;
    pmo::CompileResult next = tap_test::compile_for_hub(p, 48000.0, &cache, hub);
    REQUIRE_MESSAGE(next.schedule != nullptr, next.error);
    REQUIRE(engine->post_schedule(std::move(next.schedule)));
    for (int b = 0; b < 32; ++b) process_const(*engine, 16, 0.5f, 0.25f);
    while (engine->poll_replaced()) {
    }
  }

  stop.store(true, std::memory_order_relaxed);
  reader.join();

  CHECK(reads.load() > 0);
  CHECK(corrupt.load() == 0);
  CHECK(tap_test::find_scope(*hub, 2) == scope);
  CHECK(tap_test::find_meter(*hub, 3) == meter);
  CHECK(tap_test::generation(*scope) == gen_scope);
  CHECK(tap_test::generation(*meter) == gen_meter);
}

TEST_CASE("tap: live swap with 64 active Scopes finds the added Scope") {
  for (bool reader_holds_old : {false, true}) {
    CAPTURE(reader_holds_old);
    Build builder(16, false);
    builder.mod(1000, "audio_in").mod(1001, "audio_out");
    for (int i = 1; i <= 64; ++i) {
      builder.mod(uint32_t(i), "scope");
      builder.cable(1000, "left", uint32_t(i), "in");
      builder.cable(uint32_t(i), "out", 1001, i <= 32 ? "left" : "right");
    }
    const pmo::Patch initial = builder.patch();
    pmo::PatchEditor editor(initial, pmo::Registry::global(), 48000.0);
    pmo::CompileResult first = editor.build();
    REQUIRE_MESSAGE(first.schedule != nullptr, first.error);
    auto engine = std::make_unique<pmo::Engine>(std::move(first.schedule));
    auto hub = tap_test::hub_of(*engine);
    REQUIRE(hub != nullptr);
    for (int i = 1; i <= 64; ++i) {
      CAPTURE(i);
      REQUIRE(tap_test::find_scope(*hub, uint32_t(i)) != nullptr);
    }
    tap_test::SlotPtr held;
    if (reader_holds_old) {
      held = tap_test::find_scope(*hub, 1);
      REQUIRE(held != nullptr);
    }

    REQUIRE(editor.delete_module(1));
    pmo::PatchModule added;
    added.id = 65;
    added.type = "scope";
    REQUIRE(editor.add_module(added));
    auto add_cable = [&](uint32_t from, const char* outlet, uint32_t to, const char* inlet) {
      pmo::PatchCable c;
      c.from.module = from;
      c.from.outlet = outlet;
      c.to.module = to;
      c.to.inlet = inlet;
      REQUIRE(editor.add_cable(c));
    };
    add_cable(1000, "left", 65, "in");
    add_cable(65, "out", 1001, "left");
    REQUIRE(editor.flush(*engine));
    for (int b = 0; b < 4; ++b) process_const(*engine, 16, 0.25f, 0.25f);
    if (reader_holds_old) {
      while (engine->poll_replaced() != nullptr) {
      }
    }

    tap_test::SlotPtr added_slot = tap_test::find_scope(*hub, 65);
    REQUIRE(added_slot != nullptr);
    tap_test::set_watched(*added_slot, true);
    process_const(*engine, 16, 0.25f, 0.25f);
    uint64_t cursor = 0;
    const tap_test::ScopeRead rd = tap_test::read_scope(*added_slot, cursor);
    REQUIRE(rd.ok);
    REQUIRE(!rd.samples.empty());
    CHECK(rd.samples.back() == 0.25f);
    if (reader_holds_old) CHECK(held != nullptr);
  }
}

TEST_CASE("tap: deleting and undoing Scope and Meter releases and restores slots") {
  const pmo::Patch initial = scope_meter_patch(16);
  pmo::PatchEditor editor(initial, pmo::Registry::global(), 48000.0);
  pmo::CompileResult first = editor.build();
  REQUIRE_MESSAGE(first.schedule != nullptr, first.error);
  auto engine = std::make_unique<pmo::Engine>(std::move(first.schedule));
  auto hub = tap_test::hub_of(*engine);
  REQUIRE(hub != nullptr);
  REQUIRE(tap_test::find_scope(*hub, 2) != nullptr);
  REQUIRE(tap_test::find_meter(*hub, 3) != nullptr);

  REQUIRE(editor.delete_module(2));
  REQUIRE(editor.delete_module(3));
  REQUIRE(editor.flush(*engine));
  process_const(*engine, 32, 0.5f, 0.5f);
  editor.idle(*engine);
  CHECK(tap_test::find_scope(*hub, 2) == nullptr);
  CHECK(tap_test::find_meter(*hub, 3) == nullptr);

  pmo::PatchModule scope_mod;
  scope_mod.id = 2;
  scope_mod.type = "scope";
  pmo::PatchModule meter_mod;
  meter_mod.id = 3;
  meter_mod.type = "meter";
  REQUIRE(editor.add_module(scope_mod));
  REQUIRE(editor.add_module(meter_mod));
  auto add_cable = [&](uint32_t from, const char* outlet, uint32_t to, const char* inlet) {
    pmo::PatchCable c;
    c.from.module = from;
    c.from.outlet = outlet;
    c.to.module = to;
    c.to.inlet = inlet;
    REQUIRE(editor.add_cable(c));
  };
  add_cable(1, "left", 2, "in");
  add_cable(2, "out", 4, "left");
  add_cable(1, "right", 3, "in");
  add_cable(3, "out", 4, "right");
  REQUIRE(editor.flush(*engine));
  process_const(*engine, 32, 0.6f, -0.3f);
  editor.idle(*engine);

  tap_test::SlotPtr scope = tap_test::find_scope(*hub, 2);
  tap_test::SlotPtr meter = tap_test::find_meter(*hub, 3);
  REQUIRE(scope != nullptr);
  REQUIRE(meter != nullptr);
  tap_test::set_watched(*scope, true);
  tap_test::set_watched(*meter, true);
  process_const(*engine, 32, 0.6f, -0.3f);

  uint64_t cursor = 0;
  const tap_test::ScopeRead sr = tap_test::read_scope(*scope, cursor);
  REQUIRE(sr.ok);
  REQUIRE(sr.samples.size() == 32);
  CHECK(sr.samples.back() == 0.6f);
  const tap_test::MeterReading mr = tap_test::read_meter(*meter, true);
  REQUIRE(mr.ok);
  CHECK(mr.peak == 0.3f);
  CHECK(mr.last == -0.3f);
}

TEST_CASE("tap: Patch without Meter renders bit-identically to Patch with Meter in an unconnected corner") {
  const pmo::Patch base = Build(16, false)
                              .set("seed", 19)
                              .mod(1, "t13_noise", {{"level", 0.5}})
                              .mod(2, "audio_out")
                              .cable(1, "out", 2, "left")
                              .cable(1, "out", 2, "right")
                              .patch();

  const pmo::Patch uncabled_meter = Build(16, false)
                                        .set("seed", 19)
                                        .mod(1, "t13_noise", {{"level", 0.5}})
                                        .mod(2, "audio_out")
                                        .mod(90, "meter")
                                        .cable(1, "out", 2, "left")
                                        .cable(1, "out", 2, "right")
                                        .patch();

  const pmo::Patch corner_meter = Build(16, false)
                                      .set("seed", 19)
                                      .mod(1, "t13_noise", {{"level", 0.5}})
                                      .mod(2, "audio_out")
                                      .mod(91, "t13_const", {{"value", 0.8}})
                                      .mod(92, "meter")
                                      .cable(1, "out", 2, "left")
                                      .cable(1, "out", 2, "right")
                                      .cable(91, "out", 92, "in")
                                      .patch();

  const Stereo a = render(base, 512);
  const Stereo b = render(uncabled_meter, 512);

  auto engine_c = make_engine(corner_meter, 48000.0);
  auto hub_c = tap_test::hub_of(*engine_c);
  REQUIRE(hub_c != nullptr);
  tap_test::SlotPtr meter_c = tap_test::find_meter(*hub_c, 92);
  REQUIRE(meter_c != nullptr);
  tap_test::set_watched(*meter_c, true);
  const Stereo c = run(*engine_c, 512);

  REQUIRE(a.l.size() == 512);
  for (size_t i = 0; i < a.l.size(); ++i) {
    CAPTURE(i);
    CHECK(pmot::bits(a.l[i]) == pmot::bits(b.l[i]));
    CHECK(pmot::bits(a.r[i]) == pmot::bits(b.r[i]));
    CHECK(pmot::bits(a.l[i]) == pmot::bits(c.l[i]));
    CHECK(pmot::bits(a.r[i]) == pmot::bits(c.r[i]));
  }
  const tap_test::MeterReading mr = tap_test::read_meter(*meter_c, true);
  REQUIRE(mr.ok);
  CHECK(mr.peak == 0.8f);
}

TEST_CASE("tap: block sizes 1 and 64 produce exact Scope and Meter readings") {
  for (int block : {1, 64}) {
    CAPTURE(block);
    const pmo::Patch p = scope_meter_patch(block);
    auto engine = make_engine(p, 48000.0);
    auto hub = tap_test::hub_of(*engine);
    REQUIRE(hub != nullptr);
    tap_test::SlotPtr scope = tap_test::find_scope(*hub, 2);
    tap_test::SlotPtr meter = tap_test::find_meter(*hub, 3);
    REQUIRE(scope != nullptr);
    REQUIRE(meter != nullptr);
    tap_test::set_watched(*scope, true);
    tap_test::set_watched(*meter, true);

    std::vector<float> in_l(256, 0.0f);
    std::vector<float> in_r(256, 0.0f);
    for (int i = 0; i < 256; ++i) {
      in_l[size_t(i)] = float(i) * 0.01f;
      in_r[size_t(i)] = (i == 100) ? -0.75f : 0.25f;
    }
    process_buf(*engine, in_l, in_r);

    uint64_t cursor = 0;
    const tap_test::ScopeRead sr = tap_test::read_scope(*scope, cursor);
    REQUIRE(sr.ok);
    REQUIRE(sr.samples.size() == 256);
    for (int i = 0; i < 256; ++i) CHECK(pmot::bits(sr.samples[size_t(i)]) == pmot::bits(in_l[size_t(i)]));

    const tap_test::MeterReading mr = tap_test::read_meter(*meter, true);
    REQUIRE(mr.ok);
    CHECK(mr.frames == 256);
    CHECK(mr.peak == 0.75f);
    CHECK(mr.last == 0.25f);
    CHECK(mr.bad_count == 0);
  }
}

TEST_CASE("tap: audio thread allocates and frees nothing for watched and unwatched Scope and Meter") {
  {
    g_audio_allocs.store(0, std::memory_order_relaxed);
    g_on_audio_thread = true;
    void* probe = ::operator new(16);
    g_on_audio_thread = false;
    ::operator delete(probe);
    CHECK(g_audio_allocs.load(std::memory_order_relaxed) > 0);
  }

  for (int block : {1, 64}) {
    for (bool watched : {false, true}) {
      CAPTURE(block);
      CAPTURE(watched);
      const pmo::Patch p = scope_meter_patch(block);
      auto engine = make_engine(p, 48000.0);
      auto hub = tap_test::hub_of(*engine);
      REQUIRE(hub != nullptr);
      tap_test::SlotPtr scope = tap_test::find_scope(*hub, 2);
      tap_test::SlotPtr meter = tap_test::find_meter(*hub, 3);
      REQUIRE(scope != nullptr);
      REQUIRE(meter != nullptr);
      tap_test::set_watched(*scope, watched);
      tap_test::set_watched(*meter, watched);

      std::vector<float> in(256, 0.3f);
      std::vector<float> out_l(256, 0.0f);
      std::vector<float> out_r(256, 0.0f);
      const float* in_ptrs[2] = {in.data(), in.data()};
      float* out_ptrs[2] = {out_l.data(), out_r.data()};
      const pmo::Transport transport{};

      g_audio_allocs.store(0, std::memory_order_relaxed);
      g_audio_frees.store(0, std::memory_order_relaxed);
      g_on_audio_thread = true;
      for (int k = 0; k < 20; ++k) engine->process(in_ptrs, out_ptrs, 256, transport, {});
      g_on_audio_thread = false;

      CHECK(g_audio_allocs.load(std::memory_order_relaxed) == 0);
      CHECK(g_audio_frees.load(std::memory_order_relaxed) == 0);
    }
  }
}
