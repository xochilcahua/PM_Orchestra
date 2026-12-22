// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/testing/module_rig.h>

#include <utility>
#include <vector>

#include "module/t9_modules.h"
#include "support/bits.h"

using namespace t9;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {
constexpr int kFrames = 768;
constexpr int kGateLanes = 8;

struct LaneCase {
  std::vector<std::pair<int, int>> high;
  std::vector<int> rise, fall;
};

std::vector<LaneCase> cases(int B) {
  const int k = 2 * B + 1, t = 6 * B + 3;
  return {
      {{{0, 2 * B}}, {0}, {2 * B}},
      {{{4 * B - 1, 7 * B - 1}}, {4 * B - 1}, {7 * B - 1}},
      {{{k, k + 1}, {k + 2, k + 3}}, {k, k + 2}, {k + 1, k + 3}},
      {{{5 * B - 1, 5 * B}}, {5 * B - 1}, {5 * B}},
      {{{B, t}, {t + 1, t + B + 6}}, {B, t + 1}, {t, t + B + 6}},
      {{{B + 2, 8 * B}, {8 * B + 1, 9 * B + 4}}, {B + 2, 8 * B + 1}, {8 * B, 9 * B + 4}},
      {{{3 * B + 1, 3 * B + 5}}, {3 * B + 1}, {3 * B + 5}},
      {{}, {}, {}},
  };
}

LaneSignals gate_signals(const std::vector<LaneCase>& cs) {
  LaneSignals g(kGateLanes, std::vector<float>(kFrames, 0.0f));
  for (int l = 0; l < kGateLanes; ++l)
    for (auto [from, to] : cs[l].high)
      for (int i = from; i < to; ++i) g[l][i] = 1.0f;
  for (float& x : g[6]) x = x > 0.0f ? 0.50000006f : 0.5f;
  pmot::XorShift r(99);
  for (float& x : g[7]) x = r.signed_unit();
  return g;
}

std::vector<int> positions(const std::vector<float>& marks) {
  std::vector<int> p;
  for (int i = 0; i < int(marks.size()); ++i) {
    REQUIRE((marks[i] == 0.0f || marks[i] == 1.0f));
    if (marks[i] == 1.0f) p.push_back(i);
  }
  return p;
}

template <class M>
void check_gate() {
  for (int block : {1, 2, 4, 8, 16, 32, 64}) {
    std::vector<LaneCase> want = cases(block);
    const LaneSignals gate = gate_signals(want);
    bool high = false;
    for (int i = 0; i < kFrames; ++i) {
      const bool h = gate[7][i] > 0.5f;
      if (h && !high) want[7].rise.push_back(i);
      if (!h && high) want[7].fall.push_back(i);
      high = h;
    }
    REQUIRE(want[7].rise.size() > 100);

    ModuleRig rig = ModuleRig::of<M>(RigConfig{.lanes = kGateLanes, .block = block});
    rig.set_inlet(GateProbeInfo::kGate, gate);
    const RigResult r = rig.run(kFrames);
    REQUIRE(r.outlets.size() == 2);
    for (int l = 0; l < kGateLanes; ++l) {
      CAPTURE(block);
      CAPTURE(l);
      CHECK(positions(r.outlets[GateProbeInfo::kRise][l]) == want[l].rise);
      CHECK(positions(r.outlets[GateProbeInfo::kFall][l]) == want[l].fall);
    }
  }
}
}

TEST_CASE("module_api_gate: scalar form finds every edge in every Lane") { check_gate<GateProbeScalar>(); }
TEST_CASE("module_api_gate: SIMD form finds every edge in every Lane") { check_gate<GateProbeSimd>(); }
