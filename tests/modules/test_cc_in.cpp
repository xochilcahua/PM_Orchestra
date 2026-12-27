// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/testing/module_rig.h>

#include <string>
#include <vector>

#include "block_checks.h"
#include "cc_in/cc_in.h"
#include "module_checks.h"

using namespace pmot::block_checks;
using namespace pmot::module_checks;
using pmo::cc_in_block::CcIn;
using pmo::cc_in_block::CcInScalar;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;

struct Ids {
  int out = find_outlet<CcIn>("out");
  int cc = find_param<CcIn>("cc");
  int channel = find_param<CcIn>("channel");
  int resolution = find_param<CcIn>("resolution");
  int smooth = find_param<CcIn>("smooth");
};

template <class M = CcIn>
RigResult run_cc_in(const Ids& ids, const LaneSignals& cc, const LaneSignals& channel,
                    const LaneSignals& resolution, const LaneSignals& smooth, int lanes,
                    int block = kBlock, float sr = kSr) {
  ModuleRig rig =
      ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block, .sample_rate = sr, .seed = 401});
  rig.set_param(ids.cc, cc);
  rig.set_param(ids.channel, channel);
  rig.set_param(ids.resolution, resolution);
  rig.set_param(ids.smooth, smooth);
  return rig.run(int(cc[0].size()));
}

}

TEST_CASE("cc_in: ports, group, Parameter ranges, options and defaults match spec") {
  const Ids ids;
  CHECK(std::string(CcIn::info.type) == "cc_in");
  CHECK(std::string(CcIn::info.group) == "MIDI");
  CHECK(CcIn::info.inlets.size() == 0);
  CHECK(CcIn::info.outlets.size() == 1);
  CHECK(CcIn::info.params.size() == 4);
  CHECK(std::string(CcIn::info.outlets[size_t(ids.out)].label) == "Out");

  const auto& cc = CcIn::info.params[size_t(ids.cc)];
  CHECK(std::string(cc.label) == "CC");
  CHECK(cc.min == 0.0f);
  CHECK(cc.max == 127.0f);
  CHECK(cc.def == 1.0f);
  CHECK(cc.unit == pmo::Unit::Plain);
  CHECK(cc.jump);

  const auto& channel = CcIn::info.params[size_t(ids.channel)];
  CHECK(std::string(channel.label) == "Channel");
  CHECK(channel.def == 0.0f);
  check_choice_options(channel, {"All", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11",
                                 "12", "13", "14", "15", "16"});

  const auto& resolution = CcIn::info.params[size_t(ids.resolution)];
  CHECK(std::string(resolution.label) == "Resolution");
  CHECK(resolution.def == 0.0f);
  check_choice_options(resolution, {"7-bit", "14-bit"});

  const auto& smooth = CcIn::info.params[size_t(ids.smooth)];
  CHECK(std::string(smooth.label) == "Smooth");
  CHECK(smooth.min == 0.0f);
  CHECK(smooth.max == 1.0f);
  CHECK(smooth.def == 0.005f);
  CHECK(smooth.unit == pmo::Unit::Seconds);
}

TEST_CASE("cc_in: standalone process writes rest value 1.0 for CC 11 and 0.0 for other CCs") {
  const Ids ids;
  constexpr int kFrames = 128;
  for (int cc_num : {0, 1, 7, 10, 11, 12, 64, 74, 127}) {
    const RigResult r = run_cc_in(ids, const_lanes(1, kFrames, float(cc_num)),
                                  const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, 0.0f),
                                  const_lanes(1, kFrames, 0.0f), 1);
    const float expected = cc_num == 11 ? 1.0f : 0.0f;
    CAPTURE(cc_num);
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(i);
      CHECK(r.outlets[size_t(ids.out)][0][size_t(i)] == expected);
    }
  }
}

TEST_CASE("cc_in: audio-rate CC sweep stays finite and within [0, 1]") {
  const Ids ids;
  constexpr int kFrames = 512;
  const LaneSignals cc = sweep_lanes(1, kFrames, 0.0f, 127.0f);
  const RigResult r = run_cc_in(ids, cc, const_lanes(1, kFrames, 0.0f),
                                const_lanes(1, kFrames, 0.0f),
                                const_lanes(1, kFrames, 0.005f), 1);
  require_finite_bounded(r, 1.0);
  for (int i = 0; i < kFrames; ++i) {
    const float v = r.outlets[size_t(ids.out)][0][size_t(i)];
    CHECK(v >= 0.0f);
    CHECK(v <= 1.0f);
  }
}

TEST_CASE("cc_in: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  const Ids ids;
  constexpr int kFrames = 256;
  for (int lanes : {1, 4, 5, 16}) {
    const LaneSignals cc = random_lane_signals(lanes, kFrames, 0.0f, 127.0f, 7101);
    const LaneSignals ch = const_lanes(lanes, kFrames, 0.0f);
    const LaneSignals res = const_lanes(lanes, kFrames, 0.0f);
    const LaneSignals sm = random_lane_signals(lanes, kFrames, 0.0f, 1.0f, 7102);
    const RigResult rs = run_cc_in<CcInScalar>(ids, cc, ch, res, sm, lanes);
    const RigResult rv = run_cc_in<CcIn>(ids, cc, ch, res, sm, lanes);
    CAPTURE(lanes);
    require_bit_exact_all(rs, rv);
  }
}

TEST_CASE("cc_in: block sizes 1 and 64 give bit-identical output") {
  const Ids ids;
  constexpr int kFrames = 512;
  const LaneSignals cc = random_lane_signals(4, kFrames, 0.0f, 127.0f, 7201);
  const LaneSignals ch = const_lanes(4, kFrames, 0.0f);
  const LaneSignals res = const_lanes(4, kFrames, 0.0f);
  const LaneSignals sm = const_lanes(4, kFrames, 0.005f);
  const RigResult r1 = run_cc_in(ids, cc, ch, res, sm, 4, 1);
  const RigResult r64 = run_cc_in(ids, cc, ch, res, sm, 4, 64);
  require_bit_exact_all(r1, r64);
}

TEST_CASE("cc_in: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<CcIn>();
}

TEST_CASE("cc_in: CPU bench at 48 kHz, block 16, 16 Lanes is within budget") {
  const Ids ids;
  constexpr int kFrames = 48000;
  ModuleRig rig = ModuleRig::of<CcIn>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  rig.set_param(ids.cc, const_lanes(16, kFrames, 1.0f));
  rig.set_param(ids.channel, const_lanes(16, kFrames, 0.0f));
  rig.set_param(ids.resolution, const_lanes(16, kFrames, 0.0f));
  rig.set_param(ids.smooth, const_lanes(16, kFrames, 0.005f));
  check_bench_budget(rig, 1.0, "cc_in");
}
