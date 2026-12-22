// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "engine/t13.h"

#include <atomic>
#include <new>

namespace {
std::atomic<long> g_news{0};
std::atomic<long> g_deletes{0};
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
void operator delete(void* p) noexcept { g_deletes.fetch_add(1, std::memory_order_relaxed); std::free(p); }
void operator delete[](void* p) noexcept { g_deletes.fetch_add(1, std::memory_order_relaxed); std::free(p); }
void operator delete(void* p, std::size_t) noexcept { g_deletes.fetch_add(1, std::memory_order_relaxed); std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { g_deletes.fetch_add(1, std::memory_order_relaxed); std::free(p); }
void operator delete(void* p, std::align_val_t) noexcept { g_deletes.fetch_add(1, std::memory_order_relaxed); std::free(p); }
void operator delete[](void* p, std::align_val_t) noexcept { g_deletes.fetch_add(1, std::memory_order_relaxed); std::free(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { g_deletes.fetch_add(1, std::memory_order_relaxed); std::free(p); }
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept { g_deletes.fetch_add(1, std::memory_order_relaxed); std::free(p); }

using namespace t13;

TEST_CASE("engine: the counter sees an allocation") {
  const long before = g_news.load();
  std::vector<float> v(size_t(100 + std::rand() % 2));
  CHECK(v.size() >= 100);
  CHECK(g_news.load() > before);
}

TEST_CASE("engine: process() allocates nothing in any rate class") {
  for (const char* rate_class : {"eco", "normal", "high"})
    for (double rate : {48000.0, 192000.0})
      for (int block : {1, 16, 64})
        for (bool limiter : {false, true}) {
          CAPTURE(rate_class);
          CAPTURE(rate);
          CAPTURE(block);
          const pmo::Patch p = Build(block, limiter).set("rate_class", rate_class).mod(1, "audio_in").mod(2, "t13_gain").mod(3, "t13_probe")
                                   .mod(4, "t13_simd_sum", {{"k", 0.5}}).mod(5, "audio_out").mod(6, "t13_noise").mod(7, "audio_out")
                                   .cable(1, "left", 2, "in").cable(1, "right", 2, "in").cable(2, "out", 3, "left").cable(3, "value", 4, "a")
                                   .cable(6, "out", 4, "a").cable(4, "out", 4, "b").cable(4, "out", 2, "in").mod_cable(6, "out", 3, "value", 0.1)
                                   .cable(4, "out", 5, "left").cable(6, "out", 7, "left").expose(3, "note", 2).expose(3, "model", 1).patch();
          auto e = make_engine(p, rate);
          std::vector<float> in(1024, 0.1f), l(1024), r(1024);
          const float* ins[2] = {in.data(), in.data()};
          float* outs[2] = {l.data(), r.data()};
          std::vector<pmo::Event> events;
          for (int i = 0; i < 200; ++i) {
            events.push_back(param_event(i * 5, 3, 0, float(i % 3) * 0.3f));
            events.push_back(slot_event(i * 5, 2, float(i % 5) * 0.2f));
            events.push_back(slot_event(i * 5 + 1, 1, float(i % 4) * 0.3f));
          }
          const pmo::Transport transport{.tempo = 120.0, .beat = 0.0, .playing = true};
          const long before = g_news.load();
          for (int k = 0; k < 20; ++k) e->process(ins, outs, 1024, transport, events);
          for (int k = 0; k < 50; ++k) e->process(ins, outs, 1 + k * 7 % 33, transport, {});
          CHECK(g_news.load() - before == 0);
        }
}

TEST_CASE("engine: a structural Choice request, re-prepare swap and fade allocate and free nothing on the audio thread") {
  pmo::Patch p = Build(16, false).mod(1, "t57_probe", {{"mode", 0}}).mod(2, "audio_out")
                     .cable(1, "state", 2, "left").cable(1, "out", 2, "right").patch();
  pmo::NodeCache cache;
  pmo::CompileResult first = pmo::compile(p, pmo::Registry::global(), 48000.0, &cache);
  REQUIRE_MESSAGE(first.schedule != nullptr, first.error);
  auto e = std::make_unique<pmo::Engine>(std::move(first.schedule));
  std::vector<float> in(512, 0.25f), l(512), r(512);
  const float* ins[2] = {in.data(), in.data()};
  float* outs[2] = {l.data(), r.data()};
  const pmo::Transport transport{.tempo = 120.0, .beat = 0.0, .playing = true};
  e->process(ins, outs, 64, transport, {});
  {
    std::vector<pmo::Event> post = {param_event(0, 1, 0, 2.0f)};
    const long news = g_news.load();
    const long deletes = g_deletes.load();
    e->process(ins, outs, 64, transport, post);
    CHECK(g_news.load() - news == 0);
    CHECK(g_deletes.load() - deletes == 0);
    CHECK(e->has_structural_request());
  }
  const std::vector<pmo::StructuralRequest> requests = e->take_structural_requests();
  REQUIRE(requests.size() == 1);
  for (pmo::PatchModule& m : p.modules)
    if (m.id == 1) m.params["mode"] = 2.0;
  pmo::CompileResult second = pmo::compile(p, pmo::Registry::global(), 48000.0, &cache);
  REQUIRE_MESSAGE(second.schedule != nullptr, second.error);
  REQUIRE(e->post_schedule(std::move(second.schedule)));
  const long news = g_news.load();
  const long deletes = g_deletes.load();
  e->process(ins, outs, 512, transport, {});
  CHECK(g_news.load() - news == 0);
  CHECK(g_deletes.load() - deletes == 0);
  while (std::unique_ptr<pmo::CompiledSchedule> old = e->poll_replaced()) {
  }
}
