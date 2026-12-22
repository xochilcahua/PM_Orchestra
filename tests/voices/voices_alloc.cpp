// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "helpers.h"

#include <atomic>
#include <new>

namespace {
std::atomic<long> g_news{0};
void* take(std::size_t n, std::size_t align) {
  g_news.fetch_add(1, std::memory_order_relaxed);
  if (n == 0) n = 1;
  void* p = align <= alignof(std::max_align_t) ? std::malloc(n) : std::aligned_alloc(align, (n + align - 1) / align * align);
  if (!p) throw std::bad_alloc();
  return p;
}
}
void* operator new(std::size_t n) { return take(n, 1); }
void* operator new[](std::size_t n) { return take(n, 1); }
void* operator new(std::size_t n, std::align_val_t a) { return take(n, std::size_t(a)); }
void* operator new[](std::size_t n, std::align_val_t a) { return take(n, std::size_t(a)); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }
void operator delete(void* p, std::align_val_t) noexcept { std::free(p); }
void operator delete[](void* p, std::align_val_t) noexcept { std::free(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept { std::free(p); }

using namespace voices_test;

TEST_CASE("voices: note events, Voice Guard and Voice lifetime allocate nothing in process") {
  Scratch tmp;
  Build b(16, false);
  b.set("polyphony", 8).set("seed", 4).mod(1, "note_in").mod(2, "t37_osc")
      .mod(3, "voice_mix", {{"max_tail", 0.05}}).mod(4, "audio_out")
      .cable(1, "pitch", 2, "pitch").cable(2, "out", 3, "left")
      .cable(3, "left", 4, "left").cable(3, "right", 4, "right");
  const pmo::Patch patch = b.patch();
  auto e = t13::make_engine(patch);
  std::vector<float> in(64), l(64), r(64);
  const float* const ins[2] = {in.data(), in.data()};
  float* const outs[2] = {l.data(), r.data()};
  pmo::Event on;
  on.kind = pmo::Event::NoteOn;
  on.frame = 0;
  on.key = 60;
  on.velocity = 0.8f;
  pmo::Event off = on;
  off.kind = pmo::Event::NoteOff;
  off.release_velocity = 0.5f;
  pmo::Event expr = on;
  expr.kind = pmo::Event::NoteExpression;
  expr.index = 1;
  expr.value = 0.5f;
  std::vector<pmo::Event> events;
  for (int i = 0; i < 30; ++i) {
    events.clear();
    if (i % 4 == 0) events.push_back(on);
    if (i % 4 == 1) events.push_back(expr);
    if (i % 4 == 2) events.push_back(off);
    const pmo::Transport tr{.tempo = 120.0, .beat = 0.0, .playing = true};
    const long before = g_news.load();
    e->process(ins, outs, 64, tr, events);
    CHECK(g_news.load() - before == 0);
  }
}

TEST_CASE("voices: glide events allocate nothing in process") {
  for (bool legato : {false, true}) {
    CAPTURE(legato);
    Build b(16, false);
    b.set("polyphony", 4)
        .set("mono", true)
        .set("legato", legato)
        .set("glide_time", 0.05)
        .set("seed", 4)
        .mod(1, "note_in")
        .mod(2, "t37_osc")
        .mod(3, "audio_out")
        .cable(1, "pitch", 2, "pitch")
        .cable(2, "out", 3, "left")
        .cable(2, "out", 3, "right");
    auto engine = t13::make_engine(b.patch());
    std::vector<float> in(16), l(16), r(16);
    const float* const ins[2] = {in.data(), in.data()};
    float* const outs[2] = {l.data(), r.data()};
    const pmo::Transport tr{};
    pmo::Event on;
    on.kind = pmo::Event::NoteOn;
    on.frame = 0;
    on.port = 0;
    on.channel = 0;
    on.key = 60;
    on.velocity = 0.8f;
    on.note_id = 1;
    engine->process(ins, outs, 16, tr, std::span<const pmo::Event>(&on, 1));
    for (int i = 0; i < 600; ++i) {
      pmo::Event e = on;
      e.key = 64 + (i % 3) * 2;
      e.note_id = i + 2;
      e.frame = i % 16;
      std::vector<pmo::Event> ev{e};
      if (i % 7 == 0) {
        pmo::Event off = on;
        off.kind = pmo::Event::NoteOff;
        off.frame = 0;
        off.key = 60;
        off.release_velocity = 0.5f;
        off.note_id = 1;
        ev.push_back(off);
      }
      const long before = g_news.load();
      engine->process(ins, outs, 16, tr, ev);
      CHECK(g_news.load() - before == 0);
    }
  }
}
