// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/rng.h>
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <vector>

#include "block_checks.h"
#include "chance/chance.h"
#include "module_checks.h"

using namespace pmot::block_checks;
using namespace pmot::module_checks;
using pmo::chance::Chance;
using pmo::chance::ChanceScalar;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;

struct Ids {
  int in = find_inlet<Chance>("in");
  int out = find_outlet<Chance>("out");
  int other = find_outlet<Chance>("other");
  int chance = find_param<Chance>("chance");
};

template <class M = Chance>
RigResult run_chance(const Ids& ids, const LaneSignals& in, const LaneSignals& chance, int lanes,
                     int block = kBlock, uint64_t seed = 110) {
  ModuleRig rig =
      ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block, .sample_rate = kSr, .seed = seed});
  rig.set_inlet(ids.in, in);
  rig.set_param(ids.chance, chance);
  return rig.run(int(in[0].size()));
}

void ref_chance(const std::vector<float>& raw_in, const std::vector<float>& chance,
                uint64_t seed, uint32_t lane,
                std::vector<float>& exp_out, std::vector<float>& exp_other) {
  const size_t n = raw_in.size();
  exp_out.assign(n, 0.0f);
  exp_other.assign(n, 0.0f);
  pmo::Rng rng(seed, 0, lane);
  bool was_high = false;
  bool pass = false;
  for (size_t i = 0; i < n; ++i) {
    const float u = rng.uniform();
    const float x = finite_ref_f(raw_in[i]);
    const bool high = x > 0.5f;
    if (high && !was_high) pass = u < chance[i];
    was_high = high;
    if (high) {
      exp_out[i] = pass ? x : 0.0f;
      exp_other[i] = pass ? 0.0f : x;
    }
  }
}

void check_gates_never_split_and_keep_height(const Ids& ids, const LaneSignals& in,
                                             const RigResult& r) {
  for (size_t l = 0; l < in.size(); ++l) {
    bool in_gate = false;
    bool gate_passed = false;
    for (size_t i = 0; i < in[l].size(); ++i) {
      const float x = finite_ref_f(in[l][i]);
      const float ov = r.outlets[size_t(ids.out)][l][i];
      const float ot = r.outlets[size_t(ids.other)][l][i];
      CAPTURE(l);
      CAPTURE(i);
      if (x > 0.5f) {
        if (!in_gate) {
          in_gate = true;
          gate_passed = (pmot::bits(ov) == pmot::bits(x) && pmot::bits(ot) == pmot::bits(0.0f));
          const bool gate_other =
              (pmot::bits(ot) == pmot::bits(x) && pmot::bits(ov) == pmot::bits(0.0f));
          REQUIRE((gate_passed || gate_other));
        } else if (gate_passed) {
          CHECK(pmot::bits(ov) == pmot::bits(x));
          CHECK(pmot::bits(ot) == pmot::bits(0.0f));
        } else {
          CHECK(pmot::bits(ot) == pmot::bits(x));
          CHECK(pmot::bits(ov) == pmot::bits(0.0f));
        }
      } else {
        in_gate = false;
        CHECK(pmot::bits(ov) == pmot::bits(0.0f));
        CHECK(pmot::bits(ot) == pmot::bits(0.0f));
      }
    }
  }
}

}

TEST_CASE("chance: ports, group, Parameter ranges, defaults and Curves match spec") {
  const Ids ids;
  CHECK(std::string(Chance::info.type) == "chance");
  CHECK(std::string(Chance::info.group) == "Logic");
  CHECK(Chance::info.inlets.size() == 1);
  CHECK(Chance::info.outlets.size() == 2);
  CHECK(Chance::info.params.size() == 1);
  CHECK(std::string(Chance::info.inlets[size_t(ids.in)].label) == "In");
  CHECK(std::string(Chance::info.outlets[size_t(ids.out)].label) == "Pass");
  CHECK(std::string(Chance::info.outlets[size_t(ids.other)].label) == "Other");

  const auto& p = Chance::info.params[size_t(ids.chance)];
  CHECK(std::string(p.label) == "Chance");
  CHECK(p.min == 0.0f);
  CHECK(p.max == 1.0f);
  CHECK(p.def == 0.5f);
  CHECK(p.unit == pmo::Unit::Plain);
  CHECK(p.curve == pmo::Curve::linear());
}

TEST_CASE("chance: exact per-frame RNG cadence matches Rng reference and keeps Gates intact") {
  const Ids ids;
  constexpr int kFrames = 1024;
  LaneSignals in(4, std::vector<float>(size_t(kFrames), 0.0f));
  for (int l = 0; l < 4; ++l) {
    for (int i = 0; i < kFrames; ++i) {
      const int phase = (i + l * 3) % 16;
      if (phase < 10) in[size_t(l)][size_t(i)] = 0.6f + 0.3f * float(phase) / 9.0f;
    }
  }
  const LaneSignals chance = sweep_lanes(4, kFrames, 0.0f, 1.0f);
  const RigResult r = run_chance(ids, in, chance, 4, kBlock, 777);
  check_gates_never_split_and_keep_height(ids, in, r);
  for (int l = 0; l < 4; ++l) {
    std::vector<float> eo, eot;
    ref_chance(in[size_t(l)], chance[size_t(l)], 777, uint32_t(l), eo, eot);
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(l);
      CAPTURE(i);
      CHECK(pmot::bits(r.outlets[size_t(ids.out)][size_t(l)][size_t(i)]) == pmot::bits(eo[size_t(i)]));
      CHECK(pmot::bits(r.outlets[size_t(ids.other)][size_t(l)][size_t(i)]) == pmot::bits(eot[size_t(i)]));
    }
  }
}

TEST_CASE("chance: over 100000 Gates the pass share is within 1 percent, 0 never passes, 1 always passes") {
  const Ids ids;
  constexpr int kGates = 100000;
  constexpr int kFrames = kGates * 2;
  LaneSignals in(1, std::vector<float>(size_t(kFrames), 0.0f));
  for (int g = 0; g < kGates; ++g) in[0][size_t(g * 2)] = 1.0f;
  for (float p : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f}) {
    const RigResult r = run_chance(ids, in, const_lanes(1, kFrames, p), 1, 64, 4242);
    int passed = 0;
    int other = 0;
    for (int g = 0; g < kGates; ++g) {
      const size_t i = size_t(g * 2);
      const float ov = r.outlets[size_t(ids.out)][0][i];
      const float ot = r.outlets[size_t(ids.other)][0][i];
      if (ov == 1.0f && ot == 0.0f) ++passed;
      else if (ov == 0.0f && ot == 1.0f) ++other;
      else FAIL("Gate neither passed nor routed to Other");
      CHECK(r.outlets[size_t(ids.out)][0][i + 1] == 0.0f);
      CHECK(r.outlets[size_t(ids.other)][0][i + 1] == 0.0f);
    }
    CAPTURE(p);
    CAPTURE(passed);
    CHECK(passed + other == kGates);
    if (p == 0.0f)
      CHECK(passed == 0);
    else if (p == 1.0f)
      CHECK(passed == kGates);
    else
      CHECK(std::fabs(double(passed) / double(kGates) - double(p)) <= 0.01);
  }
}

TEST_CASE("chance: bad samples on Inlet stay finite within 1e6 and recover cleanly") {
  const Ids ids;
  constexpr int kFrames = 128;
  for (float bad : bad_inlet_values()) {
    LaneSignals in = const_lanes(1, kFrames, 0.0f);
    for (int i = 0; i < 16; ++i) in[0][size_t(i)] = bad;
    for (int i = 32; i < 48; ++i) in[0][size_t(i)] = 2.5f;
    const RigResult r = run_chance(ids, in, const_lanes(1, kFrames, 0.5f), 1, kBlock, 333);
    require_finite_bounded(r);
    check_gates_never_split_and_keep_height(ids, in, r);
  }
}

TEST_CASE("chance: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  const Ids ids;
  constexpr int kFrames = 1024;
  for (int lanes : {1, 4, 5, 16}) {
    const LaneSignals in = random_lane_signals(lanes, kFrames, 0.0f, 1.5f, 8901);
    const LaneSignals chance = random_lane_signals(lanes, kFrames, 0.0f, 1.0f, 8902);
    const RigResult rs = run_chance<ChanceScalar>(ids, in, chance, lanes, kBlock, 555);
    const RigResult rv = run_chance<Chance>(ids, in, chance, lanes, kBlock, 555);
    CAPTURE(lanes);
    require_bit_exact_all(rs, rv);
  }
}

TEST_CASE("chance: block sizes 1 and 64 give bit-identical output") {
  const Ids ids;
  constexpr int kFrames = 512;
  const LaneSignals in = random_lane_signals(4, kFrames, 0.0f, 1.5f, 9001);
  const LaneSignals chance = random_lane_signals(4, kFrames, 0.0f, 1.0f, 9002);
  const RigResult r1 = run_chance(ids, in, chance, 4, 1, 666);
  const RigResult r64 = run_chance(ids, in, chance, 4, 64, 666);
  require_bit_exact_all(r1, r64);
}

TEST_CASE("chance: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<Chance>();
}

TEST_CASE("chance: CPU bench at 48 kHz, block 16, 16 Lanes is within budget") {
  const Ids ids;
  constexpr int kFrames = 48000;
  ModuleRig rig = ModuleRig::of<Chance>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  rig.set_inlet(ids.in, sine_lanes(16, kFrames, 100.0, kSr, 1.0));
  rig.set_param(ids.chance, const_lanes(16, kFrames, 0.5f));
  check_bench_budget(rig, 1.0, "chance");
}
