// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/testing/module_rig.h>

#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "block_checks.h"
#include "meter/meter.h"
#include "module_checks.h"
#include "support/bits.h"

using namespace pmot::block_checks;
using namespace pmot::module_checks;
using pmo::meter_block::Meter;
using pmo::meter_block::MeterScalar;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;

struct Ids {
  int in = find_inlet<Meter>("in");
  int out = find_outlet<Meter>("out");
  int voice = find_param<Meter>("voice");
  int scale = find_param<Meter>("scale");
  int hold = find_param<Meter>("hold");
};

template <class M = Meter>
RigResult run_meter(const Ids& ids, const LaneSignals& in, const LaneSignals& voice,
                    const LaneSignals& scale, const LaneSignals& hold, int lanes,
                    int block = kBlock, float sr = kSr) {
  ModuleRig rig =
      ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block, .sample_rate = sr, .seed = 403});
  rig.set_inlet(ids.in, in);
  rig.set_param(ids.voice, voice);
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

TEST_CASE("meter: ports, group, Parameter ranges, options and defaults match spec") {
  const Ids ids;
  CHECK(std::string(Meter::info.type) == "meter");
  CHECK(std::string(Meter::info.group) == "Looking");
  CHECK(Meter::info.inlets.size() == 1);
  CHECK(Meter::info.outlets.size() == 1);
  CHECK(Meter::info.params.size() == 3);
  CHECK(std::string(Meter::info.inlets[size_t(ids.in)].label) == "In");
  CHECK(std::string(Meter::info.outlets[size_t(ids.out)].label) == "Out");

  const auto& voice = Meter::info.params[size_t(ids.voice)];
  CHECK(std::string(voice.label) == "Show");
  CHECK(voice.def == 0.0f);
  check_choice_options(voice, {"Newest", "Sum", "Voice 1", "Voice 2", "Voice 3", "Voice 4"});

  const auto& scale = Meter::info.params[size_t(ids.scale)];
  CHECK(std::string(scale.label) == "Scale");
  CHECK(scale.def == 0.0f);
  check_choice_options(scale, {"dB", "Plain"});

  const auto& hold = Meter::info.params[size_t(ids.hold)];
  CHECK(std::string(hold.label) == "Peak Hold");
  CHECK(hold.min == 0.0f);
  CHECK(hold.max == 10.0f);
  CHECK(hold.def == 1.0f);
  CHECK(hold.unit == pmo::Unit::Seconds);
}

TEST_CASE("meter: passes input bit-for-bit including NaN, infinities, -0.0 and extreme values") {
  const Ids ids;
  constexpr int kFrames = 64;
  LaneSignals in(1, std::vector<float>(size_t(kFrames), 0.0f));
  in[0][0] = -0.3f;
  in[0][1] = std::numeric_limits<float>::quiet_NaN();
  in[0][2] = 2.0f;
  in[0][3] = std::numeric_limits<float>::infinity();
  in[0][4] = -std::numeric_limits<float>::infinity();
  in[0][5] = -0.0f;
  in[0][6] = pmot::from_bits(0x7FC02345u);
  in[0][7] = 1.0e30f;
  for (int i = 8; i < kFrames; ++i) in[0][size_t(i)] = float(i - 32) * 0.0625f;

  const RigResult r = run_meter(ids, in, const_lanes(1, kFrames, 0.0f),
                                const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, 1.0f), 1);
  require_raw_bits_equal(r.outlets[size_t(ids.out)], in);
}

TEST_CASE("meter: Parameter movement never alters pass-through output") {
  const Ids ids;
  constexpr int kFrames = 256;
  const LaneSignals in = random_lane_signals(1, kFrames, -2.0f, 2.0f, 7601);
  const RigResult r = run_meter(ids, in, const_lanes(1, kFrames, 1.0f),
                                const_lanes(1, kFrames, 1.0f),
                                sweep_lanes(1, kFrames, 0.0f, 10.0f), 1);
  require_raw_bits_equal(r.outlets[size_t(ids.out)], in);
}

TEST_CASE("meter: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  const Ids ids;
  constexpr int kFrames = 256;
  for (int lanes : {1, 4, 5, 16}) {
    LaneSignals in = random_lane_signals(lanes, kFrames, -5.0f, 5.0f, 7701);
    in[0][2] = std::numeric_limits<float>::quiet_NaN();
    in[size_t(lanes - 1)][9] = -std::numeric_limits<float>::infinity();
    const LaneSignals voice = const_lanes(lanes, kFrames, 0.0f);
    const LaneSignals scale = const_lanes(lanes, kFrames, 0.0f);
    const LaneSignals hold = const_lanes(lanes, kFrames, 1.0f);
    const RigResult rs = run_meter<MeterScalar>(ids, in, voice, scale, hold, lanes);
    const RigResult rv = run_meter<Meter>(ids, in, voice, scale, hold, lanes);
    CAPTURE(lanes);
    require_raw_bits_equal(rs.outlets[size_t(ids.out)], in);
    require_raw_bits_equal(rv.outlets[size_t(ids.out)], in);
  }
}

TEST_CASE("meter: block sizes 1 and 64 give bit-identical output") {
  const Ids ids;
  constexpr int kFrames = 512;
  LaneSignals in = random_lane_signals(4, kFrames, -2.0f, 2.0f, 7801);
  in[0][4] = std::numeric_limits<float>::quiet_NaN();
  in[3][17] = std::numeric_limits<float>::infinity();
  const LaneSignals voice = const_lanes(4, kFrames, 0.0f);
  const LaneSignals scale = const_lanes(4, kFrames, 0.0f);
  const LaneSignals hold = const_lanes(4, kFrames, 1.0f);
  const RigResult r1 = run_meter(ids, in, voice, scale, hold, 4, 1);
  const RigResult r64 = run_meter(ids, in, voice, scale, hold, 4, 64);
  require_raw_bits_equal(r1.outlets[size_t(ids.out)], in);
  require_raw_bits_equal(r64.outlets[size_t(ids.out)], in);
}

TEST_CASE("meter: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<Meter>();
}

TEST_CASE("meter: CPU bench at 48 kHz, block 16, 16 Lanes is within budget") {
  const Ids ids;
  constexpr int kFrames = 48000;
  ModuleRig rig = ModuleRig::of<Meter>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  rig.set_inlet(ids.in, sine_lanes(16, kFrames, 220.0, kSr, 0.5));
  rig.set_param(ids.voice, const_lanes(16, kFrames, 0.0f));
  rig.set_param(ids.scale, const_lanes(16, kFrames, 0.0f));
  rig.set_param(ids.hold, const_lanes(16, kFrames, 1.0f));
  check_bench_budget(rig, 1.0, "meter");
}
