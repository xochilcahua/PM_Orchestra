// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/testing/module_rig.h>

#include <cmath>
#include <string>
#include <vector>

#include "block_checks.h"
#include "module_checks.h"
#include "rhythm/rhythm.h"

using namespace pmot::block_checks;
using namespace pmot::module_checks;
using pmo::rhythm_block::Rhythm;
using pmo::rhythm_block::RhythmScalar;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;

struct Ids {
  int clock = find_inlet<Rhythm>("clock");
  int reset = find_inlet<Rhythm>("reset");
  int out = find_outlet<Rhythm>("out");
  int rest = find_outlet<Rhythm>("rest");
  int phase = find_outlet<Rhythm>("phase");
  int steps = find_param<Rhythm>("steps");
  int hits = find_param<Rhythm>("hits");
  int rotate = find_param<Rhythm>("rotate");
};

int pulse_len(float sr) {
  const int n = int(std::floor(double(sr) * 0.001 + 0.5));
  return n > 1 ? n : 1;
}

template <class M = Rhythm>
RigResult run_rhythm(const Ids& ids, const LaneSignals& clock, const LaneSignals& reset,
                     const LaneSignals& steps, const LaneSignals& hits, const LaneSignals& rotate,
                     int lanes, int block = kBlock, float sr = kSr) {
  ModuleRig rig =
      ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block, .sample_rate = sr, .seed = 306});
  rig.set_inlet(ids.clock, clock);
  rig.set_inlet(ids.reset, reset);
  rig.set_param(ids.steps, steps);
  rig.set_param(ids.hits, hits);
  rig.set_param(ids.rotate, rotate);
  return rig.run(int(clock[0].size()));
}

void check_pattern(const Ids& ids, int steps, int hits, int rotate,
                   const std::vector<int>& expected) {
  REQUIRE(int(expected.size()) == steps);
  constexpr float kTestSr = 400.0f;
  constexpr int kFrames = 64;
  LaneSignals clk(1, std::vector<float>(size_t(kFrames), 0.0f));
  for (int s = 0; s < steps; ++s) clk[0][size_t(s * 2)] = 1.0f;
  const RigResult r = run_rhythm(ids, clk, const_lanes(1, kFrames, 0.0f),
                                 const_lanes(1, kFrames, float(steps)),
                                 const_lanes(1, kFrames, float(hits)),
                                 const_lanes(1, kFrames, float(rotate)), 1, kBlock, kTestSr);
  const auto& out = r.outlets[size_t(ids.out)][0];
  const auto& rest = r.outlets[size_t(ids.rest)][0];
  const auto& ph = r.outlets[size_t(ids.phase)][0];
  for (int s = 0; s < steps; ++s) {
    const size_t f = size_t(s * 2);
    CAPTURE(steps);
    CAPTURE(hits);
    CAPTURE(rotate);
    CAPTURE(s);
    CHECK(out[f] == float(expected[size_t(s)]));
    CHECK(rest[f] == float(1 - expected[size_t(s)]));
    require_close_abs(ph[f], double(s) / double(steps), 1e-6);
    CHECK(ph[f] >= 0.0f);
    CHECK(ph[f] < 1.0f);
  }
}

}

TEST_CASE("rhythm: ports, group, Parameter ranges and defaults match spec") {
  const Ids ids;
  CHECK(std::string(Rhythm::info.type) == "rhythm");
  CHECK(std::string(Rhythm::info.group) == "Clock");
  CHECK(Rhythm::info.inlets.size() == 2);
  CHECK(Rhythm::info.outlets.size() == 3);
  CHECK(Rhythm::info.params.size() == 3);
  CHECK(std::string(Rhythm::info.inlets[size_t(ids.clock)].label) == "Clock");
  CHECK(std::string(Rhythm::info.inlets[size_t(ids.reset)].label) == "Reset");
  CHECK(std::string(Rhythm::info.outlets[size_t(ids.out)].label) == "Hit");
  CHECK(std::string(Rhythm::info.outlets[size_t(ids.rest)].label) == "Rest");
  CHECK(std::string(Rhythm::info.outlets[size_t(ids.phase)].label) == "Position");

  const auto& steps = Rhythm::info.params[size_t(ids.steps)];
  CHECK(std::string(steps.label) == "Steps");
  CHECK(steps.min == 1.0f);
  CHECK(steps.max == 32.0f);
  CHECK(steps.def == 16.0f);

  const auto& hits = Rhythm::info.params[size_t(ids.hits)];
  CHECK(std::string(hits.label) == "Hits");
  CHECK(hits.min == 0.0f);
  CHECK(hits.max == 32.0f);
  CHECK(hits.def == 5.0f);

  const auto& rotate = Rhythm::info.params[size_t(ids.rotate)];
  CHECK(std::string(rotate.label) == "Rotate");
  CHECK(rotate.min == 0.0f);
  CHECK(rotate.max == 31.0f);
  CHECK(rotate.def == 0.0f);
}

TEST_CASE("rhythm: known Euclidean patterns 3 in 8, 5 in 8, 5 in 16, 7 in 16 and rotation") {
  const Ids ids;
  check_pattern(ids, 8, 3, 0, {1, 0, 0, 1, 0, 0, 1, 0});
  check_pattern(ids, 8, 5, 0, {1, 0, 1, 0, 1, 1, 0, 1});
  check_pattern(ids, 16, 5, 0, {1, 0, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0});
  check_pattern(ids, 16, 7, 0, {1, 0, 0, 1, 0, 1, 0, 1, 0, 0, 1, 0, 1, 0, 1, 0});
  check_pattern(ids, 8, 3, 1, {0, 0, 1, 0, 0, 1, 0, 1});
  check_pattern(ids, 8, 3, 3, {1, 0, 0, 1, 0, 1, 0, 0});
}

TEST_CASE("rhythm: brute force over all Steps 1..32 and Hits 0..32") {
  const Ids ids;
  constexpr float kTestSr = 400.0f;
  constexpr int kFrames = 64;
  LaneSignals clk(1, std::vector<float>(size_t(kFrames), 0.0f));
  for (int s = 0; s < 32; ++s) clk[0][size_t(s * 2)] = 1.0f;
  const LaneSignals rst = const_lanes(1, kFrames, 0.0f);
  const LaneSignals rot = const_lanes(1, kFrames, 0.0f);

  for (int steps = 1; steps <= 32; ++steps) {
    const LaneSignals steps_sig = const_lanes(1, kFrames, float(steps));
    for (int hits = 0; hits <= 32; ++hits) {
      const RigResult r = run_rhythm(ids, clk, rst, steps_sig,
                                     const_lanes(1, kFrames, float(hits)), rot, 1, kBlock, kTestSr);
      const auto& out = r.outlets[size_t(ids.out)][0];
      const auto& rest = r.outlets[size_t(ids.rest)][0];
      const auto& ph = r.outlets[size_t(ids.phase)][0];
      const int eff_hits = hits > steps ? steps : hits;
      int hit_count = 0;
      int rest_count = 0;
      for (int s = 0; s < steps; ++s) {
        const size_t f = size_t(s * 2);
        const int exp_hit = ((s * eff_hits) % steps) < eff_hits ? 1 : 0;
        if (out[f] != float(exp_hit) || rest[f] != float(1 - exp_hit)) {
          CAPTURE(steps);
          CAPTURE(hits);
          CAPTURE(s);
          CHECK(out[f] == float(exp_hit));
          CHECK(rest[f] == float(1 - exp_hit));
        }
        require_close_abs(ph[f], double(s) / double(steps), 1e-6);
        hit_count += out[f] == 1.0f ? 1 : 0;
        rest_count += rest[f] == 1.0f ? 1 : 0;
      }
      CAPTURE(steps);
      CAPTURE(hits);
      CHECK(hit_count == eff_hits);
      CHECK(rest_count == steps - eff_hits);
    }
  }
}

TEST_CASE("rhythm: phase before first Rise, Reset with Clock, rounding and Steps shrink") {
  const Ids ids;
  constexpr float kTestSr = 400.0f;
  constexpr int kFrames = 64;

  SUBCASE("phase is 0 before first Rise, Reset+Clock gives step 0") {
    LaneSignals clk = const_lanes(1, kFrames, 0.0f);
    LaneSignals rst = const_lanes(1, kFrames, 0.0f);
    clk[0][4] = 1.0f;
    clk[0][6] = 1.0f;
    clk[0][8] = 1.0f;
    clk[0][10] = 1.0f;
    rst[0][10] = 1.0f;
    const RigResult r = run_rhythm(ids, clk, rst, const_lanes(1, kFrames, 8.0f),
                                   const_lanes(1, kFrames, 3.0f), const_lanes(1, kFrames, 0.0f),
                                   1, kBlock, kTestSr);
    const auto& out = r.outlets[size_t(ids.out)][0];
    const auto& rest = r.outlets[size_t(ids.rest)][0];
    const auto& ph = r.outlets[size_t(ids.phase)][0];
    for (int i = 0; i < 4; ++i) {
      CHECK(out[size_t(i)] == 0.0f);
      CHECK(rest[size_t(i)] == 0.0f);
      CHECK(ph[size_t(i)] == 0.0f);
    }
    CHECK(ph[4] == 0.0f);
    CHECK(out[4] == 1.0f);
    require_close_abs(ph[6], 1.0 / 8.0, 1e-6);
    CHECK(out[6] == 0.0f);
    CHECK(rest[6] == 1.0f);
    CHECK(ph[10] == 0.0f);
    CHECK(out[10] == 1.0f);
  }

  SUBCASE("rounding halves upwards for Steps, Hits and Rotate") {
    LaneSignals clk = const_lanes(1, kFrames, 0.0f);
    for (int s = 0; s < 8; ++s) clk[0][size_t(s * 2)] = 1.0f;
    const RigResult r = run_rhythm(ids, clk, const_lanes(1, kFrames, 0.0f),
                                   const_lanes(1, kFrames, 7.5f), const_lanes(1, kFrames, 2.5f),
                                   const_lanes(1, kFrames, 0.5f), 1, kBlock, kTestSr);
    const std::vector<int> exp = {0, 0, 1, 0, 0, 1, 0, 1};
    for (int s = 0; s < 8; ++s) {
      CAPTURE(s);
      CHECK(r.outlets[size_t(ids.out)][0][size_t(s * 2)] == float(exp[size_t(s)]));
    }
  }

  SUBCASE("shrinking Steps makes position modulo new Steps first, next Rise goes one further") {
    LaneSignals clk = const_lanes(1, kFrames, 0.0f);
    for (int s = 0; s < 6; ++s) clk[0][size_t(s * 2)] = 1.0f;
    clk[0][20] = 1.0f;
    LaneSignals steps = const_lanes(1, kFrames, 8.0f);
    for (int i = 18; i < kFrames; ++i) steps[0][size_t(i)] = 3.0f;
    const RigResult r = run_rhythm(ids, clk, const_lanes(1, kFrames, 0.0f), steps,
                                   const_lanes(1, kFrames, 1.0f), const_lanes(1, kFrames, 0.0f),
                                   1, kBlock, kTestSr);
    require_close_abs(r.outlets[size_t(ids.phase)][0][10], 5.0 / 8.0, 1e-6);
    require_close_abs(r.outlets[size_t(ids.phase)][0][18], 2.0 / 3.0, 1e-6);
    require_close_abs(r.outlets[size_t(ids.phase)][0][19], 2.0 / 3.0, 1e-6);
    require_close_abs(r.outlets[size_t(ids.phase)][0][20], 0.0, 1e-6);
    CHECK(r.outlets[size_t(ids.out)][0][20] == 1.0f);
  }

  SUBCASE("pulse duration at 48 kHz is 1 ms") {
    const int plen = pulse_len(kSr);
    LaneSignals clk = const_lanes(1, 256, 0.0f);
    clk[0][50] = 1.0f;
    const RigResult r = run_rhythm(ids, clk, const_lanes(1, 256, 0.0f),
                                   const_lanes(1, 256, 8.0f), const_lanes(1, 256, 3.0f),
                                   const_lanes(1, 256, 0.0f), 1, kBlock, kSr);
    const auto& out = r.outlets[size_t(ids.out)][0];
    CHECK(out[49] == 0.0f);
    CHECK(out[50] == 1.0f);
    CHECK(out[size_t(50 + plen - 1)] == 1.0f);
    CHECK(out[size_t(50 + plen)] == 0.0f);
  }
}

TEST_CASE("rhythm: audio-rate movement of Steps, Hits and Rotate stays clean and bounded") {
  const Ids ids;
  constexpr int kFrames = 512;
  LaneSignals clk(1, std::vector<float>(size_t(kFrames), 0.0f));
  for (int i = 0; i < kFrames; i += 8) clk[0][size_t(i)] = 1.0f;
  const LaneSignals steps = sweep_lanes(1, kFrames, 1.0f, 32.0f);
  const LaneSignals hits = sweep_lanes(1, kFrames, 0.0f, 32.0f);
  const LaneSignals rot = sweep_lanes(1, kFrames, 0.0f, 31.0f);
  const RigResult r = run_rhythm(ids, clk, const_lanes(1, kFrames, 0.0f), steps, hits, rot, 1);
  require_finite_bounded(r, 1.0);
  for (int i = 0; i < kFrames; ++i) {
    CHECK(r.outlets[size_t(ids.phase)][0][size_t(i)] >= 0.0f);
    CHECK(r.outlets[size_t(ids.phase)][0][size_t(i)] < 1.0f);
  }
}

TEST_CASE("rhythm: bad samples on both Inlets stay finite within 1e6 and recover") {
  const Ids ids;
  constexpr int kFrames = 256;
  for (int which = 0; which < 2; ++which) {
    for (float bad : bad_inlet_values()) {
      LaneSignals clk = const_lanes(1, kFrames, 0.0f);
      LaneSignals rst = const_lanes(1, kFrames, 0.0f);
      for (int i = 0; i < 16; ++i) {
        if (which == 0) clk[0][size_t(i)] = bad;
        else rst[0][size_t(i)] = bad;
      }
      rst[0][100] = 1.0f;
      clk[0][100] = 1.0f;
      const RigResult r = run_rhythm(ids, clk, rst, const_lanes(1, kFrames, 8.0f),
                                     const_lanes(1, kFrames, 3.0f), const_lanes(1, kFrames, 0.0f),
                                     1);
      require_finite_bounded(r, 1.0);
      CHECK(r.outlets[size_t(ids.out)][0][100] == 1.0f);
      CHECK(r.outlets[size_t(ids.phase)][0][100] == 0.0f);
    }
  }
}

TEST_CASE("rhythm: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  const Ids ids;
  constexpr int kFrames = 1024;
  for (int lanes : {1, 4, 5, 16}) {
    const LaneSignals clk = random_lane_signals(lanes, kFrames, 0.0f, 1.0f, 5901);
    const LaneSignals rst = random_lane_signals(lanes, kFrames, 0.0f, 1.0f, 5902);
    const LaneSignals steps = random_lane_signals(lanes, kFrames, 1.0f, 32.0f, 5903);
    const LaneSignals hits = random_lane_signals(lanes, kFrames, 0.0f, 32.0f, 5904);
    const LaneSignals rot = random_lane_signals(lanes, kFrames, 0.0f, 31.0f, 5905);
    const RigResult rs = run_rhythm<RhythmScalar>(ids, clk, rst, steps, hits, rot, lanes);
    const RigResult rv = run_rhythm<Rhythm>(ids, clk, rst, steps, hits, rot, lanes);
    CAPTURE(lanes);
    require_bit_exact_all(rs, rv);
  }
}

TEST_CASE("rhythm: block sizes 1 to 64 give bit-identical scalar and SIMD output") {
  const Ids ids;
  constexpr int kFrames = 512;
  const LaneSignals clk = random_lane_signals(4, kFrames, 0.0f, 1.0f, 6001);
  const LaneSignals rst = random_lane_signals(4, kFrames, 0.0f, 1.0f, 6002);
  const LaneSignals steps = random_lane_signals(4, kFrames, 1.0f, 32.0f, 6003);
  const LaneSignals hits = random_lane_signals(4, kFrames, 0.0f, 32.0f, 6004);
  const LaneSignals rot = random_lane_signals(4, kFrames, 0.0f, 31.0f, 6005);
  const RigResult ref_scalar =
      run_rhythm<RhythmScalar>(ids, clk, rst, steps, hits, rot, 4, 64);
  const RigResult ref_simd = run_rhythm<Rhythm>(ids, clk, rst, steps, hits, rot, 4, 64);
  require_bit_exact_all(ref_scalar, ref_simd);
  for (int block : {1, 2, 4, 8, 16, 32, 64}) {
    CAPTURE(block);
    const RigResult scalar = run_rhythm<RhythmScalar>(ids, clk, rst, steps, hits, rot, 4, block);
    const RigResult simd = run_rhythm<Rhythm>(ids, clk, rst, steps, hits, rot, 4, block);
    require_bit_exact_all(ref_scalar, scalar);
    require_bit_exact_all(ref_simd, simd);
  }
}

TEST_CASE("rhythm: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<Rhythm>();
}

TEST_CASE("rhythm: CPU bench at 48 kHz, block 16, 16 Lanes is within budget") {
  const Ids ids;
  constexpr int kFrames = 48000;
  LaneSignals clk(16, std::vector<float>(size_t(kFrames), 0.0f));
  for (int l = 0; l < 16; ++l)
    for (int i = 0; i < kFrames; i += 2400) clk[size_t(l)][size_t(i)] = 1.0f;
  ModuleRig rig = ModuleRig::of<Rhythm>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  rig.set_inlet(ids.clock, clk);
  rig.set_inlet(ids.reset, const_lanes(16, kFrames, 0.0f));
  rig.set_param(ids.steps, const_lanes(16, kFrames, 16.0f));
  rig.set_param(ids.hits, const_lanes(16, kFrames, 5.0f));
  rig.set_param(ids.rotate, const_lanes(16, kFrames, 0.0f));
  check_bench_budget(rig, 1.0, "rhythm");
}
