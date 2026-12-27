// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/testing/module_rig.h>

#include <cmath>
#include <vector>

#include "block_checks.h"
#include "hold/hold.h"
#include "module_checks.h"

using namespace pmot::block_checks;
using namespace pmot::module_checks;
using pmo::hold::Hold;
using pmo::hold::HoldScalar;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;

struct Ids {
  int in = find_inlet<Hold>("in");
  int trig = find_inlet<Hold>("trigger");
  int out = find_outlet<Hold>("out");
  int model = find_param<Hold>("model");
};

template <class M = Hold>
RigResult run_hold(const Ids& ids, const LaneSignals& in, const LaneSignals& trig,
                   const LaneSignals& model, int lanes, int block = kBlock) {
  ModuleRig rig =
      ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block, .sample_rate = kSr, .seed = 44});
  rig.set_inlet(ids.in, in);
  rig.set_inlet(ids.trig, trig);
  rig.set_param(ids.model, model);
  return rig.run(int(in[0].size()));
}

std::vector<float> ref_hold(int model, const std::vector<float>& raw_in,
                            const std::vector<float>& raw_trig) {
  std::vector<float> out(raw_in.size());
  float held = 0.0f;
  bool was_high = false;
  for (size_t i = 0; i < raw_in.size(); ++i) {
    const float x = finite_ref_f(raw_in[i]);
    const float t = finite_ref_f(raw_trig[i]);
    const bool high = t > 0.5f;
    if (model == 0) {
      if (high && !was_high) held = x;
    } else {
      if (high) held = x;
    }
    was_high = high;
    out[i] = held;
  }
  return out;
}

}

TEST_CASE("hold: ports, group, Parameter ranges, defaults and Choices match spec") {
  const Ids ids;
  CHECK(std::string(Hold::info.type) == "hold");
  CHECK(std::string(Hold::info.group) == "Modulation");
  CHECK(Hold::info.inlets.size() == 2);
  CHECK(Hold::info.outlets.size() == 1);
  CHECK(Hold::info.params.size() == 1);
  CHECK(std::string(Hold::info.inlets[size_t(ids.in)].label) == "In");
  CHECK(std::string(Hold::info.inlets[size_t(ids.trig)].label) == "Trigger");
  CHECK(std::string(Hold::info.outlets[size_t(ids.out)].label) == "Out");

  const auto& model = Hold::info.params[size_t(ids.model)];
  check_choice_options(model, {"Sample", "Track"});
  CHECK(model.def == 0.0f);
}

TEST_CASE("hold: Sample latches on Rise, Track follows while high, reset value is 0") {
  const Ids ids;
  constexpr int kFrames = 16;
  const std::vector<float> in = {1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f, 8.0f,
                                 -1.0f, -2.0f, -3.0f, -4.0f, 9.5f, 10.5f, 11.5f, 12.5f};
  const std::vector<float> trig = {0.0f, 0.5f, 0.500001f, 1.0f, 1.0f, 0.5f, 0.0f, 0.8f,
                                   0.9f, 0.2f, 0.500001f, 0.5f, 0.6f, 0.7f, 0.0f, 0.0f};
  for (int m : {0, 1}) {
    const RigResult r = run_hold(ids, {in}, {trig}, const_lanes(1, kFrames, float(m)), 1);
    const std::vector<float> exp = ref_hold(m, in, trig);
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(m);
      CAPTURE(i);
      CHECK(pmot::bits(r.outlets[size_t(ids.out)][0][size_t(i)]) == pmot::bits(exp[size_t(i)]));
    }
  }
}

TEST_CASE("hold: Trigger already high at frame 0 is a Rise and takes effect immediately") {
  const Ids ids;
  constexpr int kFrames = 16;
  const std::vector<float> in = {4.25f, 9.0f, -3.0f, 7.0f, 1.0f, 2.0f, 3.0f, 4.0f,
                                 5.0f, 6.0f, 7.0f, 8.0f, 9.0f, 10.0f, 11.0f, 12.0f};
  const std::vector<float> trig = {1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
                                   1.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
  for (int m : {0, 1}) {
    const RigResult r = run_hold(ids, {in}, {trig}, const_lanes(1, kFrames, float(m)), 1);
    const std::vector<float> exp = ref_hold(m, in, trig);
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(m);
      CAPTURE(i);
      CHECK(pmot::bits(r.outlets[size_t(ids.out)][0][size_t(i)]) == pmot::bits(exp[size_t(i)]));
    }
  }
}

TEST_CASE("hold: audio-rate Trigger alternating every frame matches reference") {
  const Ids ids;
  constexpr int kFrames = 256;
  const LaneSignals in = sine_lanes(1, kFrames, 440.0, kSr, 5.0);
  LaneSignals trig(1, std::vector<float>(size_t(kFrames)));
  for (int i = 0; i < kFrames; ++i) trig[0][size_t(i)] = (i % 2 == 0) ? 1.0f : 0.0f;
  for (int m : {0, 1}) {
    const RigResult r = run_hold(ids, in, trig, const_lanes(1, kFrames, float(m)), 1);
    const std::vector<float> exp = ref_hold(m, in[0], trig[0]);
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(m);
      CAPTURE(i);
      CHECK(pmot::bits(r.outlets[size_t(ids.out)][0][size_t(i)]) == pmot::bits(exp[size_t(i)]));
    }
  }
}

TEST_CASE("hold: bad samples on In and Trigger stay finite within 1e6 and recover cleanly") {
  const Ids ids;
  constexpr int kFrames = 64;
  for (int m : {0, 1}) {
    for (float bad : bad_inlet_values()) {
      LaneSignals in = const_lanes(1, kFrames, 2.5f);
      LaneSignals trig = const_lanes(1, kFrames, 0.0f);
      for (int i = 0; i < 16; ++i) {
        in[0][size_t(i)] = bad;
        trig[0][size_t(i)] = (i % 2 == 0) ? 1.0f : 0.0f;
      }
      trig[0][32] = 1.0f;
      in[0][32] = -6.75f;
      const RigResult r_in = run_hold(ids, in, trig, const_lanes(1, kFrames, float(m)), 1);
      require_finite_bounded(r_in);
      for (int i = 32; i < kFrames; ++i) {
        CAPTURE(m);
        CAPTURE(i);
        CHECK(r_in.outlets[size_t(ids.out)][0][size_t(i)] == -6.75f);
      }

      LaneSignals in_low = const_lanes(1, kFrames, 4.5f);
      LaneSignals trig_low = const_lanes(1, kFrames, 0.0f);
      trig_low[0][0] = 1.0f;
      for (int i = 4; i < 16; ++i) in_low[0][size_t(i)] = bad;
      const RigResult r_low = run_hold(ids, in_low, trig_low, const_lanes(1, kFrames, float(m)), 1);
      require_finite_bounded(r_low);
      for (int i = 4; i < kFrames; ++i) {
        CAPTURE(m);
        CAPTURE(i);
        CHECK(r_low.outlets[size_t(ids.out)][0][size_t(i)] == 4.5f);
      }

      LaneSignals in2 = const_lanes(1, kFrames, 3.25f);
      LaneSignals trig2 = const_lanes(1, kFrames, 0.0f);
      for (int i = 0; i < 16; ++i) trig2[0][size_t(i)] = bad;
      trig2[0][32] = 1.0f;
      in2[0][32] = 8.5f;
      const RigResult r_trig = run_hold(ids, in2, trig2, const_lanes(1, kFrames, float(m)), 1);
      require_finite_bounded(r_trig);
      CHECK(r_trig.outlets[size_t(ids.out)][0][32] == 8.5f);
    }
  }
}

TEST_CASE("hold: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  const Ids ids;
  constexpr int kFrames = 1024;
  for (int lanes : {1, 4, 5, 16}) {
    const LaneSignals in = random_lane_signals(lanes, kFrames, -10.0f, 10.0f, 3101);
    const LaneSignals trig = random_lane_signals(lanes, kFrames, 0.0f, 1.0f, 3102);
    std::vector<float> models(size_t(lanes), 0.0f);
    for (int l = 0; l < lanes; ++l) models[size_t(l)] = float(l % 2);
    const LaneSignals model = const_per_lane(models, kFrames);
    const RigResult rs = run_hold<HoldScalar>(ids, in, trig, model, lanes);
    const RigResult rv = run_hold<Hold>(ids, in, trig, model, lanes);
    CAPTURE(lanes);
    require_bit_exact_all(rs, rv);
  }
}

TEST_CASE("hold: block sizes 1 and 64 give bit-identical output") {
  const Ids ids;
  constexpr int kFrames = 512;
  const LaneSignals in = random_lane_signals(4, kFrames, -10.0f, 10.0f, 3201);
  const LaneSignals trig = random_lane_signals(4, kFrames, 0.0f, 1.0f, 3202);
  const LaneSignals model = const_per_lane({0, 1, 0, 1}, kFrames);
  const RigResult r1 = run_hold(ids, in, trig, model, 4, 1);
  const RigResult r64 = run_hold(ids, in, trig, model, 4, 64);
  require_bit_exact_all(r1, r64);
}

TEST_CASE("hold: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<Hold>();
}

TEST_CASE("hold: CPU bench at 48 kHz, block 16, 16 Lanes is within budget") {
  const Ids ids;
  constexpr int kFrames = 48000;
  ModuleRig rig = ModuleRig::of<Hold>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  rig.set_inlet(ids.in, sine_lanes(16, kFrames, 440.0, kSr));
  rig.set_inlet(ids.trig, sine_lanes(16, kFrames, 37.0, kSr));
  rig.set_param(ids.model, const_lanes(16, kFrames, 0.0f));
  check_bench_budget(rig, 1.0, "hold");
}
