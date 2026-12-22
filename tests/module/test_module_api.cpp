// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/lanes.h>
#include <pmo/module.h>

#include <span>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "module/t9_modules.h"

using namespace t9;

static_assert(pmo::ScalarModule<OnePoleScalar>);
static_assert(pmo::SimdModule<OnePoleSimd>);
static_assert(!pmo::SimdModule<OnePoleScalar>);
static_assert(!pmo::ScalarModule<OnePoleSimd>);
static_assert(pmo::ScalarModule<GateProbeScalar> && pmo::SimdModule<GateProbeSimd>);
static_assert(pmo::ScalarModule<TransportProbeScalar> && pmo::SimdModule<TransportProbeSimd>);
static_assert(pmo::ScalarModule<IoProbeScalar> && pmo::SimdModule<IoProbeSimd>);
static_assert(pmo::ScalarModule<NoiseScalar> && pmo::SimdModule<NoiseSimd>);
static_assert(pmo::ScalarModule<DataGainScalar> && pmo::SimdModule<DataGainSimd>);
static_assert(pmo::ScalarModule<Tail>);

static_assert(pmo::kLanes == 4);
static_assert(pmo::kMaxFrames == 64);
static_assert(std::is_same_v<decltype(std::declval<pmo::ParamInfo&>().min), float>);
static_assert(std::is_same_v<decltype(std::declval<pmo::ParamInfo&>().unit), pmo::Unit>);
static_assert(std::is_same_v<decltype(std::declval<pmo::ModuleInfo&>().inlets), std::span<const pmo::PortInfo>>);
static_assert(std::is_same_v<decltype(std::declval<pmo::ModuleInfo&>().outlets), std::span<const pmo::PortInfo>>);
static_assert(std::is_same_v<decltype(std::declval<pmo::ModuleInfo&>().params), std::span<const pmo::ParamInfo>>);
static_assert(std::is_same_v<decltype(std::declval<pmo::Setup&>().sample_rate), float>);
static_assert(std::is_same_v<decltype(std::declval<pmo::Setup&>().max_frames), int>);
static_assert(std::is_same_v<decltype(std::declval<pmo::LaneIo&>().frames), int>);
static_assert(std::is_same_v<decltype(std::declval<pmo::GroupIo&>().frames), int>);
static_assert(std::is_same_v<decltype(std::declval<const pmo::LaneIo&>().in(0)), const float*>);
static_assert(std::is_same_v<decltype(std::declval<const pmo::LaneIo&>().param(0)), const float*>);
static_assert(std::is_same_v<decltype(std::declval<const pmo::LaneIo&>().value(0)), float>);
static_assert(std::is_same_v<decltype(std::declval<const pmo::LaneIo&>().out(0)), float*>);
static_assert(std::is_same_v<decltype(std::declval<const pmo::LaneIo&>().connected(0)), bool>);
static_assert(std::is_same_v<decltype(std::declval<const pmo::LaneIo&>().steady(0)), bool>);
static_assert(std::is_same_v<decltype(std::declval<const pmo::LaneIo&>().rng()), pmo::Rng&>);
static_assert(std::is_same_v<decltype(std::declval<const pmo::GroupIo&>().in(0)), const pmo::f4*>);
static_assert(std::is_same_v<decltype(std::declval<const pmo::GroupIo&>().param(0)), const pmo::f4*>);
static_assert(std::is_same_v<decltype(std::declval<const pmo::GroupIo&>().value(0)), pmo::f4>);
static_assert(std::is_same_v<decltype(std::declval<const pmo::GroupIo&>().out(0)), pmo::f4*>);
static_assert(std::is_same_v<decltype(std::declval<const pmo::GroupIo&>().connected(0)), bool>);
static_assert(std::is_same_v<decltype(std::declval<const pmo::GroupIo&>().steady(0)), bool>);
static_assert(std::is_same_v<decltype(std::declval<const pmo::GroupIo&>().rng().uniform()), pmo::f4>);
static_assert(std::is_same_v<decltype(std::declval<const pmo::LaneIo&>().transport()), const pmo::Transport&>);
static_assert(std::is_same_v<decltype(std::declval<const pmo::GroupIo&>().transport()), const pmo::Transport&>);

TEST_CASE("module_api: Unit has the six documented values") {
  const pmo::Unit all[] = {pmo::Unit::Plain, pmo::Unit::Semitones, pmo::Unit::Decibels, pmo::Unit::Seconds,
                           pmo::Unit::Hertz, pmo::Unit::Choice};
  for (int i = 0; i < 6; ++i)
    for (int j = 0; j < 6; ++j) CHECK((all[i] == all[j]) == (i == j));
  CHECK(pmo::ParamInfo{}.unit == pmo::Unit::Plain);
}

TEST_CASE("module_api: ModuleInfo describes the Module") {
  const pmo::ModuleInfo& info = OnePoleScalar::info;
  CHECK(std::string_view(info.type) == "t9_one_pole_scalar");
  CHECK(std::string_view(info.label) == "One Pole (scalar)");
  REQUIRE(info.inlets.size() == 1);
  REQUIRE(info.outlets.size() == 1);
  REQUIRE(info.params.size() == 2);
  CHECK(std::string_view(info.inlets[0].id) == "in");
  CHECK(std::string_view(info.outlets[0].label) == "Out");
  CHECK(std::string_view(info.params[1].id) == "gain");
  CHECK(info.params[1].min == 0.0f);
  CHECK(info.params[1].max == 2.0f);
  CHECK(info.params[1].def == 1.0f);
  CHECK(TransportProbeScalar::info.inlets.empty());
  CHECK(TransportProbeScalar::info.params.empty());
}

TEST_CASE("module_api: Transport defaults") {
  const pmo::Transport t;
  CHECK(t.tempo == 120.0);
  CHECK(t.beat == 0.0);
  CHECK(t.playing == false);
}

namespace {
std::vector<int> scalar_edges(pmo::GateReader& r, const std::vector<float>& g) {
  std::vector<int> e;
  for (float x : g) {
    const pmo::Edge k = r.step(x);
    e.push_back(k == pmo::Edge::Rise ? 1 : k == pmo::Edge::Fall ? -1 : 0);
  }
  return e;
}
}

TEST_CASE("module_api: GateReader finds every edge to the sample; high means > 0.5") {
  pmo::GateReader r;
  CHECK_FALSE(r.high());
  const std::vector<float> g = {1.0f, 1.0f, 0.0f, 1.0f, 0.0f, 0.5f, 0.50000006f, 0.5f, -1.0f, 2.0f, 0.6f, 0.4f};
  const std::vector<int> want = {1, 0, -1, 1, -1, 0, 1, -1, 0, 1, 0, -1};
  CHECK(scalar_edges(r, g) == want);
  CHECK_FALSE(r.high());

  pmo::GateReader s;
  CHECK(scalar_edges(s, {0.0f, 1.0f}) == std::vector<int>{0, 1});
  CHECK(s.high());
  CHECK(scalar_edges(s, {1.0f, 1.0f}) == std::vector<int>{0, 0});
  CHECK(scalar_edges(s, {0.0f}) == std::vector<int>{-1});

  pmo::GateReader t;
  CHECK(scalar_edges(t, {1.0f}) == std::vector<int>{1});
  t.reset();
  CHECK_FALSE(t.high());
  CHECK(scalar_edges(t, {1.0f}) == std::vector<int>{1});
}

TEST_CASE("module_api: GateReader4 finds each Lane's edges independently") {
  pmo::GateReader4 r;
  CHECK(pmo::none(r.high()));
  const float g[6][4] = {{1, 0, 0, 0.5f},
                         {0, 1, 0, 0.6f},
                         {1, 0, 1, 0.6f},
                         {0, 1, 0, 0.5f},
                         {0, 0, 1, 0.4f},
                         {0, 0, 1, 0.9f}};
  const int want[6][4] = {{1, 0, 0, 0}, {-1, 1, 0, 1}, {1, -1, 1, 0}, {-1, 1, -1, -1}, {0, -1, 1, 0}, {0, 0, 0, 1}};
  for (int i = 0; i < 6; ++i) {
    const auto e = r.step(pmo::f4(g[i][0], g[i][1], g[i][2], g[i][3]));
    for (int l = 0; l < 4; ++l) {
      CAPTURE(i);
      CAPTURE(l);
      CHECK(!(e.rise[l] && e.fall[l]));
      const int got = e.rise[l] ? 1 : e.fall[l] ? -1 : 0;
      CHECK(got == want[i][l]);
    }
  }
  CHECK(r.high()[2]);
  CHECK(r.high()[3]);
  r.reset(pmo::m4(false, false, true, false));
  CHECK_FALSE(r.high()[2]);
  CHECK(r.high()[3]);
  const auto e = r.step(pmo::f4(1.0f));
  CHECK(e.rise[0]);
  CHECK(e.rise[1]);
  CHECK(e.rise[2]);
  CHECK_FALSE(e.rise[3]);
}
