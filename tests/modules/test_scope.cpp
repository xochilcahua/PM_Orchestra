// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/testing/module_rig.h>

#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "block_checks.h"
#include "module_checks.h"
#include "scope/scope.h"
#include "support/bits.h"

using namespace pmot::block_checks;
using namespace pmot::module_checks;
using pmo::scope_block::Scope;
using pmo::scope_block::ScopeScalar;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;

struct Ids {
  int in = find_inlet<Scope>("in");
  int out = find_outlet<Scope>("out");
  int voice = find_param<Scope>("voice");
  int time = find_param<Scope>("time");
  int trigger = find_param<Scope>("trigger");
  int level = find_param<Scope>("level");
  int scale = find_param<Scope>("scale");
  int hold = find_param<Scope>("hold");
};

template <class M = Scope>
RigResult run_scope(const Ids& ids, const LaneSignals& in, const LaneSignals& voice,
                    const LaneSignals& time, const LaneSignals& trigger, const LaneSignals& level,
                    const LaneSignals& scale, const LaneSignals& hold, int lanes,
                    int block = kBlock, float sr = kSr) {
  ModuleRig rig =
      ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block, .sample_rate = sr, .seed = 402});
  rig.set_inlet(ids.in, in);
  rig.set_param(ids.voice, voice);
  rig.set_param(ids.time, time);
  rig.set_param(ids.trigger, trigger);
  rig.set_param(ids.level, level);
  rig.set_param(ids.scale, scale);
  rig.set_param(ids.hold, hold);
  return rig.run(int(in[0].size()));
}

void require_raw_bits_equal(const LaneSignals& actual, const LaneSignals& expected) {
  REQUIRE(actual.size() == expected.size());
  for (size_t l = 0; l < actual.size(); ++l) {
    REQUIRE(actual[l].size() == expected[l].size());
    for (size_t i = 0; i < actual[l].size(); ++i) {
      CAPTURE(l);
      CAPTURE(i);
      CHECK(pmot::bits(actual[l][i]) == pmot::bits(expected[l][i]));
    }
  }
}

}

TEST_CASE("scope: ports, group, Parameter ranges, options and defaults match spec") {
  const Ids ids;
  CHECK(std::string(Scope::info.type) == "scope");
  CHECK(std::string(Scope::info.group) == "Looking");
  CHECK(Scope::info.inlets.size() == 1);
  CHECK(Scope::info.outlets.size() == 1);
  CHECK(Scope::info.params.size() == 6);
  CHECK(std::string(Scope::info.inlets[size_t(ids.in)].label) == "In");
  CHECK(std::string(Scope::info.outlets[size_t(ids.out)].label) == "Out");

  const auto& voice = Scope::info.params[size_t(ids.voice)];
  CHECK(std::string(voice.label) == "Show");
  CHECK(voice.def == 0.0f);
  check_choice_options(voice, {"Newest", "Sum", "Voice 1", "Voice 2", "Voice 3", "Voice 4"});

  const auto& time = Scope::info.params[size_t(ids.time)];
  CHECK(std::string(time.label) == "Time");
  CHECK(time.min == 0.001f);
  CHECK(time.max == 1.0f);
  CHECK(time.def == 0.02f);
  CHECK(time.unit == pmo::Unit::Seconds);

  const auto& trigger = Scope::info.params[size_t(ids.trigger)];
  CHECK(std::string(trigger.label) == "Trigger");
  CHECK(trigger.def == 3.0f);
  check_choice_options(trigger, {"Free", "Rise", "Fall", "Auto"});

  const auto& level = Scope::info.params[size_t(ids.level)];
  CHECK(std::string(level.label) == "Level");
  CHECK(level.min == -10.0f);
  CHECK(level.max == 10.0f);
  CHECK(level.def == 0.0f);
  CHECK(level.unit == pmo::Unit::Plain);

  const auto& scale = Scope::info.params[size_t(ids.scale)];
  CHECK(std::string(scale.label) == "Scale");
  CHECK(scale.min == 0.01f);
  CHECK(scale.max == 100.0f);
  CHECK(scale.def == 1.0f);
  CHECK(scale.unit == pmo::Unit::Plain);

  const auto& hold = Scope::info.params[size_t(ids.hold)];
  CHECK(std::string(hold.label) == "Hold");
  CHECK(hold.def == 0.0f);
  check_choice_options(hold, {"Off", "On"});
}

TEST_CASE("scope: passes input bit-for-bit including NaN, infinities, -0.0 and extreme values") {
  const Ids ids;
  constexpr int kFrames = 64;
  LaneSignals in(1, std::vector<float>(size_t(kFrames), 0.0f));
  in[0][0] = 0.25f;
  in[0][1] = -0.5f;
  in[0][2] = std::numeric_limits<float>::quiet_NaN();
  in[0][3] = std::numeric_limits<float>::infinity();
  in[0][4] = -std::numeric_limits<float>::infinity();
  in[0][5] = -0.0f;
  in[0][6] = pmot::from_bits(0x7FC01234u);
  in[0][7] = pmot::from_bits(0xFFC05678u);
  in[0][8] = 1.0e30f;
  in[0][9] = -1.0e30f;
  for (int i = 10; i < kFrames; ++i) in[0][size_t(i)] = float(i - 32) * 0.125f;

  const RigResult r = run_scope(ids, in, const_lanes(1, kFrames, 0.0f),
                                const_lanes(1, kFrames, 0.02f), const_lanes(1, kFrames, 3.0f),
                                const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, 1.0f),
                                const_lanes(1, kFrames, 0.0f), 1);
  require_raw_bits_equal(r.outlets[size_t(ids.out)], in);
}

TEST_CASE("scope: Parameter movement and Hold On never alter pass-through output") {
  const Ids ids;
  constexpr int kFrames = 256;
  const LaneSignals in = random_lane_signals(1, kFrames, -2.0f, 2.0f, 7301);
  const RigResult r = run_scope(ids, in, const_lanes(1, kFrames, 2.0f),
                                sweep_lanes(1, kFrames, 0.001f, 1.0f),
                                const_lanes(1, kFrames, 1.0f),
                                sweep_lanes(1, kFrames, -10.0f, 10.0f),
                                sweep_lanes(1, kFrames, 0.01f, 100.0f),
                                const_lanes(1, kFrames, 1.0f), 1);
  require_raw_bits_equal(r.outlets[size_t(ids.out)], in);
}

TEST_CASE("scope: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  const Ids ids;
  constexpr int kFrames = 256;
  for (int lanes : {1, 4, 5, 16}) {
    LaneSignals in = random_lane_signals(lanes, kFrames, -5.0f, 5.0f, 7401);
    in[0][3] = std::numeric_limits<float>::quiet_NaN();
    in[size_t(lanes - 1)][7] = std::numeric_limits<float>::infinity();
    const LaneSignals voice = const_lanes(lanes, kFrames, 0.0f);
    const LaneSignals time = const_lanes(lanes, kFrames, 0.02f);
    const LaneSignals trig = const_lanes(lanes, kFrames, 3.0f);
    const LaneSignals level = const_lanes(lanes, kFrames, 0.0f);
    const LaneSignals scale = const_lanes(lanes, kFrames, 1.0f);
    const LaneSignals hold = const_lanes(lanes, kFrames, 0.0f);
    const RigResult rs =
        run_scope<ScopeScalar>(ids, in, voice, time, trig, level, scale, hold, lanes);
    const RigResult rv = run_scope<Scope>(ids, in, voice, time, trig, level, scale, hold, lanes);
    CAPTURE(lanes);
    require_raw_bits_equal(rs.outlets[size_t(ids.out)], in);
    require_raw_bits_equal(rv.outlets[size_t(ids.out)], in);
  }
}

TEST_CASE("scope: block sizes 1 and 64 give bit-identical output") {
  const Ids ids;
  constexpr int kFrames = 512;
  LaneSignals in = random_lane_signals(4, kFrames, -2.0f, 2.0f, 7501);
  in[1][5] = std::numeric_limits<float>::quiet_NaN();
  in[2][19] = -std::numeric_limits<float>::infinity();
  const LaneSignals voice = const_lanes(4, kFrames, 0.0f);
  const LaneSignals time = const_lanes(4, kFrames, 0.02f);
  const LaneSignals trig = const_lanes(4, kFrames, 3.0f);
  const LaneSignals level = const_lanes(4, kFrames, 0.0f);
  const LaneSignals scale = const_lanes(4, kFrames, 1.0f);
  const LaneSignals hold = const_lanes(4, kFrames, 0.0f);
  const RigResult r1 = run_scope(ids, in, voice, time, trig, level, scale, hold, 4, 1);
  const RigResult r64 = run_scope(ids, in, voice, time, trig, level, scale, hold, 4, 64);
  require_raw_bits_equal(r1.outlets[size_t(ids.out)], in);
  require_raw_bits_equal(r64.outlets[size_t(ids.out)], in);
}

TEST_CASE("scope: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<Scope>();
}

TEST_CASE("scope: CPU bench at 48 kHz, block 16, 16 Lanes is within budget") {
  const Ids ids;
  constexpr int kFrames = 48000;
  ModuleRig rig = ModuleRig::of<Scope>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  rig.set_inlet(ids.in, sine_lanes(16, kFrames, 220.0, kSr, 0.5));
  rig.set_param(ids.voice, const_lanes(16, kFrames, 0.0f));
  rig.set_param(ids.time, const_lanes(16, kFrames, 0.02f));
  rig.set_param(ids.trigger, const_lanes(16, kFrames, 3.0f));
  rig.set_param(ids.level, const_lanes(16, kFrames, 0.0f));
  rig.set_param(ids.scale, const_lanes(16, kFrames, 1.0f));
  rig.set_param(ids.hold, const_lanes(16, kFrames, 0.0f));
  check_bench_budget(rig, 1.0, "scope");
}
