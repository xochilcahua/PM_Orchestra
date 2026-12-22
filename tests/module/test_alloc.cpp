// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/module.h>
#include <pmo/module_instance.h>
#include <pmo/rng.h>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <memory>
#include <new>
#include <vector>

#include "module/t9_modules.h"

namespace {
std::atomic<long> g_news{0};

void* take(std::size_t n, std::size_t align) {
  g_news.fetch_add(1, std::memory_order_relaxed);
  if (n == 0) n = 1;
  void* p = nullptr;
  if (align <= alignof(std::max_align_t)) p = std::malloc(n);
  else p = std::aligned_alloc(align, (n + align - 1) / align * align);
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

namespace t9 {
struct Leaky {
  enum Out { kOut };
  static constexpr std::span<const pmo::PortInfo> inlets{};
  static constexpr pmo::PortInfo outlets[] = {{"out", "Out"}};
  static constexpr std::span<const pmo::ParamInfo> params{};
  static constexpr pmo::ModuleInfo info = {"t9_leaky", "Leaky", inlets, outlets, params};
  void prepare(const pmo::Setup&) {}
  void reset() {}
  void process(const pmo::LaneIo& io) {
    kept_.reset(new float[16]);
    for (int i = 0; i < io.frames; ++i) io.out(kOut)[i] = 0.0f;
  }
  std::unique_ptr<float[]> kept_;
};
}

namespace {

using namespace pmo;

template <class M>
long allocations(int lanes, int block) {
  RegistryEntry e = entry_of<M>();
  std::unique_ptr<ModuleInstance> m = e.make(lanes);
  m->prepare(Setup{48000.0f, block});

  const ModuleInfo& info = M::info;
  const int groups = (lanes + kLanes - 1) / kLanes;
  const size_t n_in = info.inlets.size(), n_par = info.params.size(), n_out = info.outlets.size();
  std::vector<std::vector<f4>> in(n_in + 1, std::vector<f4>(block, f4(0.25f)));
  std::vector<std::vector<f4>> par(n_par + 1, std::vector<f4>(block, f4(0.5f)));
  std::vector<std::vector<f4>> out(n_out + 1, std::vector<f4>(block));
  std::vector<const f4*> ins, ps;
  std::vector<f4*> outs;
  for (size_t i = 0; i < n_in; ++i) ins.push_back(in[i].data());
  for (size_t i = 0; i < n_par; ++i) ps.push_back(par[i].data());
  for (size_t i = 0; i < n_out; ++i) outs.push_back(out[i].data());
  std::unique_ptr<bool[]> connected(new bool[n_in + 1]());
  for (size_t i = 0; i < n_in; ++i) connected[i] = true;
  std::vector<LaneBits> steady(n_par + 1, kAllLanes);
  Rng rngs[kLanes];
  Transport transport;

  GroupSignals s;
  s.frames = block;
  s.inlets = ins.data();
  s.connected = connected.get();
  s.params = ps.data();
  s.steady = steady.data();
  s.outlets = outs.data();
  s.rngs = rngs;
  s.transport = &transport;

  const long before = g_news.load();
  for (int round = 0; round < 8; ++round) {
    for (int g = 0; g < groups; ++g) {
      const int exist = std::min(kLanes, lanes - g * kLanes);
      const LaneBits active = LaneBits((round % 2 ? kAllLanes : 0b0101) & ((1 << exist) - 1));
      if (round % 3 == 0) m->reset(g, active);
      m->process(g, active, s);
      (void)m->max_silent_frames(g * kLanes);
    }
  }
  return g_news.load() - before;
}

}

TEST_CASE("module_api_alloc: the counter sees an allocation in process()") {
  CHECK(allocations<t9::Leaky>(4, 16) > 0);
}

TEST_CASE("module_api_alloc: process() allocates nothing, scalar and SIMD") {
  for (int lanes : {1, 4, 6}) {
    for (int block : {1, 16, 64}) {
      CAPTURE(lanes);
      CAPTURE(block);
      CHECK(allocations<t9::OnePoleScalar>(lanes, block) == 0);
      CHECK(allocations<t9::OnePoleSimd>(lanes, block) == 0);
      CHECK(allocations<t9::NoiseScalar>(lanes, block) == 0);
      CHECK(allocations<t9::NoiseSimd>(lanes, block) == 0);
      CHECK(allocations<t9::IoProbeScalar>(lanes, block) == 0);
      CHECK(allocations<t9::IoProbeSimd>(lanes, block) == 0);
      CHECK(allocations<t9::GateProbeScalar>(lanes, block) == 0);
      CHECK(allocations<t9::GateProbeSimd>(lanes, block) == 0);
      CHECK(allocations<t9::Tail>(lanes, block) == 0);
    }
  }
}
