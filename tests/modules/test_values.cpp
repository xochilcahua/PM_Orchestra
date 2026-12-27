// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/testing/module_rig.h>

#include <vector>

#include "block_checks.h"
#include "module_checks.h"
#include "values/values.h"

using namespace pmot::block_checks;
using namespace pmot::module_checks;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;
using pmo::values::Values;
using pmo::values::ValuesScalar;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;

struct Ids {
  int out[4] = {
      find_outlet<Values>("out1"),
      find_outlet<Values>("out2"),
      find_outlet<Values>("out3"),
      find_outlet<Values>("out4"),
  };
  int val[4] = {
      find_param<Values>("value1"),
      find_param<Values>("value2"),
      find_param<Values>("value3"),
      find_param<Values>("value4"),
  };
};

template <class M = Values>
RigResult run_values(const Ids& ids, const LaneSignals (&vals)[4], int lanes, int block = kBlock) {
  ModuleRig rig =
      ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block, .sample_rate = kSr, .seed = 103});
  for (int k = 0; k < 4; ++k) rig.set_param(ids.val[k], vals[k]);
  return rig.run(int(vals[0][0].size()));
}

}

TEST_CASE("values: ports, group, Parameter ranges, defaults and Curves match spec") {
  const Ids ids;
  CHECK(std::string(Values::info.type) == "values");
  CHECK(std::string(Values::info.group) == "Modulation");
  CHECK(Values::info.inlets.size() == 0);
  CHECK(Values::info.outlets.size() == 4);
  CHECK(Values::info.params.size() == 4);
  const char* out_labels[4] = {"1", "2", "3", "4"};
  const char* param_labels[4] = {"Value 1", "Value 2", "Value 3", "Value 4"};
  for (int k = 0; k < 4; ++k) {
    CHECK(std::string(Values::info.outlets[size_t(ids.out[k])].label) == out_labels[k]);
    const auto& p = Values::info.params[size_t(ids.val[k])];
    CHECK(std::string(p.label) == param_labels[k]);
    CHECK(p.min == -100.0f);
    CHECK(p.max == 100.0f);
    CHECK(p.def == 0.0f);
    CHECK(p.unit == pmo::Unit::Plain);
    CHECK(p.curve == pmo::Curve::two_sided(1.0f));
  }
}

TEST_CASE("values: defaults output exact 0 on all four Outlets") {
  const Ids ids;
  constexpr int kFrames = 64;
  ModuleRig rig = ModuleRig::of<Values>(RigConfig{.lanes = 4, .block = kBlock, .sample_rate = kSr});
  const RigResult r = rig.run(kFrames);
  require_finite_bounded(r);
  for (int k = 0; k < 4; ++k) {
    for (int l = 0; l < 4; ++l) {
      for (int i = 0; i < kFrames; ++i) {
        CAPTURE(k);
        CAPTURE(l);
        CAPTURE(i);
        CHECK(pmot::bits(r.outlets[size_t(ids.out[k])][size_t(l)][size_t(i)]) == pmot::bits(0.0f));
      }
    }
  }
}

TEST_CASE("values: each Outlet equals its Parameter across range extremes and audio-rate movement") {
  const Ids ids;
  constexpr int kFrames = 256;
  const LaneSignals vals[4] = {
      sine_lanes(1, kFrames, 220.0, kSr, 100.0),
      sweep_lanes(1, kFrames, -100.0f, 100.0f),
      const_lanes(1, kFrames, -100.0f),
      random_lane_signals(1, kFrames, -100.0f, 100.0f, 6501),
  };
  const RigResult r = run_values(ids, vals, 1);
  require_finite_bounded(r, 100.0);
  for (int k = 0; k < 4; ++k) {
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(k);
      CAPTURE(i);
      CHECK(pmot::bits(r.outlets[size_t(ids.out[k])][0][size_t(i)]) ==
            pmot::bits(vals[k][0][size_t(i)]));
    }
  }
}

TEST_CASE("values: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  const Ids ids;
  constexpr int kFrames = 1024;
  for (int lanes : {1, 4, 5, 16}) {
    const LaneSignals vals[4] = {
        random_lane_signals(lanes, kFrames, -100.0f, 100.0f, 6601),
        random_lane_signals(lanes, kFrames, -100.0f, 100.0f, 6602),
        random_lane_signals(lanes, kFrames, -100.0f, 100.0f, 6603),
        random_lane_signals(lanes, kFrames, -100.0f, 100.0f, 6604),
    };
    const RigResult rs = run_values<ValuesScalar>(ids, vals, lanes);
    const RigResult rv = run_values<Values>(ids, vals, lanes);
    CAPTURE(lanes);
    require_bit_exact_all(rs, rv);
  }
}

TEST_CASE("values: block sizes 1 and 64 give bit-identical output") {
  const Ids ids;
  constexpr int kFrames = 512;
  const LaneSignals vals[4] = {
      random_lane_signals(4, kFrames, -100.0f, 100.0f, 6701),
      random_lane_signals(4, kFrames, -100.0f, 100.0f, 6702),
      random_lane_signals(4, kFrames, -100.0f, 100.0f, 6703),
      random_lane_signals(4, kFrames, -100.0f, 100.0f, 6704),
  };
  const RigResult r1 = run_values(ids, vals, 4, 1);
  const RigResult r64 = run_values(ids, vals, 4, 64);
  require_bit_exact_all(r1, r64);
}

TEST_CASE("values: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<Values>();
}

TEST_CASE("values: CPU bench at 48 kHz, block 16, 16 Lanes is within budget") {
  const Ids ids;
  constexpr int kFrames = 48000;
  ModuleRig rig = ModuleRig::of<Values>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  rig.set_param(ids.val[0], const_lanes(16, kFrames, 1.0f));
  rig.set_param(ids.val[1], const_lanes(16, kFrames, -2.5f));
  rig.set_param(ids.val[2], const_lanes(16, kFrames, 12.0f));
  rig.set_param(ids.val[3], const_lanes(16, kFrames, -48.0f));
  check_bench_budget(rig, 1.0, "values");
}
