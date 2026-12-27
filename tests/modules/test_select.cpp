// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/testing/module_rig.h>

#include <cmath>
#include <string>
#include <vector>

#include "block_checks.h"
#include "module_checks.h"
#include "select/select.h"

using namespace pmot::block_checks;
using namespace pmot::module_checks;
using pmo::select_block::Select;
using pmo::select_block::SelectScalar;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;

struct Ids {
  int in[8] = {
      find_inlet<Select>("in1"), find_inlet<Select>("in2"),
      find_inlet<Select>("in3"), find_inlet<Select>("in4"),
      find_inlet<Select>("in5"), find_inlet<Select>("in6"),
      find_inlet<Select>("in7"), find_inlet<Select>("in8"),
  };
  int out = find_outlet<Select>("out");
  int select = find_param<Select>("select");
  int model = find_param<Select>("model");
};

template <class M = Select>
RigResult run_select(const Ids& ids, const LaneSignals (&ins)[8], const LaneSignals& select,
                     const LaneSignals& model, int lanes, int block = kBlock) {
  ModuleRig rig =
      ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block, .sample_rate = kSr, .seed = 107});
  for (int k = 0; k < 8; ++k) rig.set_inlet(ids.in[k], ins[k]);
  rig.set_param(ids.select, select);
  rig.set_param(ids.model, model);
  return rig.run(int(ins[0][0].size()));
}

double ref_select(int model, const LaneSignals (&ins)[8], size_t lane, size_t frame, float sel) {
  double s = double(sel);
  if (s < 1.0) s = 1.0;
  if (s > 8.0) s = 8.0;
  if (model == 0) {
    int idx = int(std::floor(s + 0.5)) - 1;
    if (idx < 0) idx = 0;
    if (idx > 7) idx = 7;
    return double(finite_ref_f(ins[idx][lane][frame]));
  }
  const int lo = int(std::floor(s)) - 1;
  const int i0 = lo < 0 ? 0 : (lo > 7 ? 7 : lo);
  const int i1 = i0 < 7 ? i0 + 1 : 7;
  const double f = s - double(i0 + 1);
  const double a = double(finite_ref_f(ins[i0][lane][frame]));
  const double b = double(finite_ref_f(ins[i1][lane][frame]));
  return finite_ref(a + f * (b - a));
}

}

TEST_CASE("select: ports, group, Parameter ranges, defaults, Curves and Choices match spec") {
  const Ids ids;
  CHECK(std::string(Select::info.type) == "select");
  CHECK(std::string(Select::info.group) == "Logic");
  CHECK(Select::info.inlets.size() == 8);
  CHECK(Select::info.outlets.size() == 1);
  CHECK(Select::info.params.size() == 2);
  for (int k = 0; k < 8; ++k)
    CHECK(std::string(Select::info.inlets[size_t(ids.in[k])].label) == std::to_string(k + 1));
  CHECK(std::string(Select::info.outlets[size_t(ids.out)].label) == "Out");

  const auto& sel = Select::info.params[size_t(ids.select)];
  CHECK(std::string(sel.label) == "Select");
  CHECK(sel.min == 1.0f);
  CHECK(sel.max == 8.0f);
  CHECK(sel.def == 1.0f);
  CHECK(sel.unit == pmo::Unit::Plain);
  CHECK(sel.curve == pmo::Curve::linear());

  const auto& model = Select::info.params[size_t(ids.model)];
  check_choice_options(model, {"Step", "Blend"});
  CHECK(std::string(model.label) == "Between");
  CHECK(model.def == 0.0f);
}

TEST_CASE("select: Step rounds halves upwards and Blend mixes nearest two linearly") {
  const Ids ids;
  constexpr int kFrames = 16;
  const LaneSignals ins[8] = {
      const_lanes(1, kFrames, 10.0f), const_lanes(1, kFrames, 20.0f),
      const_lanes(1, kFrames, 30.0f), const_lanes(1, kFrames, 40.0f),
      const_lanes(1, kFrames, 50.0f), const_lanes(1, kFrames, 60.0f),
      const_lanes(1, kFrames, 70.0f), const_lanes(1, kFrames, 80.0f),
  };
  const float below_1_5 = std::nextafter(1.5f, 1.0f);
  const float below_7_5 = std::nextafter(7.5f, 7.0f);
  const std::vector<float> sels = {1.0f, below_1_5, 1.5f, 2.0f, 2.25f, 3.0f, 4.0f, 5.0f,
                                   6.0f, 7.0f, below_7_5, 7.5f, 7.9f, 8.0f, 4.75f, 1.25f};
  const std::vector<float> step_exp = {10.0f, 10.0f, 20.0f, 20.0f, 20.0f, 30.0f, 40.0f, 50.0f,
                                       60.0f, 70.0f, 70.0f, 80.0f, 80.0f, 80.0f, 50.0f, 10.0f};
  const RigResult rs = run_select(ids, ins, {sels}, const_lanes(1, kFrames, 0.0f), 1);
  const RigResult rb = run_select(ids, ins, {sels}, const_lanes(1, kFrames, 1.0f), 1);
  for (int i = 0; i < kFrames; ++i) {
    CAPTURE(i);
    CHECK(pmot::bits(rs.outlets[size_t(ids.out)][0][size_t(i)]) == pmot::bits(step_exp[size_t(i)]));
    require_close_abs(rb.outlets[size_t(ids.out)][0][size_t(i)], ref_select(1, ins, 0, size_t(i), sels[size_t(i)]), 1e-4);
  }
  require_close_abs(rb.outlets[size_t(ids.out)][0][4], 22.5, 1e-5);
  CHECK(pmot::bits(rb.outlets[size_t(ids.out)][0][0]) == pmot::bits(10.0f));
  CHECK(pmot::bits(rb.outlets[size_t(ids.out)][0][13]) == pmot::bits(80.0f));
}

TEST_CASE("select: audio-rate movement of Select matches reference for Step and Blend") {
  const Ids ids;
  constexpr int kFrames = 256;
  const LaneSignals ins[8] = {
      sine_lanes(1, kFrames, 110.0, kSr, 1.0), sine_lanes(1, kFrames, 220.0, kSr, 2.0),
      sine_lanes(1, kFrames, 330.0, kSr, 3.0), sine_lanes(1, kFrames, 440.0, kSr, 4.0),
      sine_lanes(1, kFrames, 550.0, kSr, 5.0), sine_lanes(1, kFrames, 660.0, kSr, 6.0),
      sine_lanes(1, kFrames, 770.0, kSr, 7.0), sine_lanes(1, kFrames, 880.0, kSr, 8.0),
  };
  const LaneSignals sel = sweep_lanes(1, kFrames, 1.0f, 8.0f);
  for (int m : {0, 1}) {
    const RigResult r = run_select(ids, ins, sel, const_lanes(1, kFrames, float(m)), 1);
    require_finite_bounded(r, 8.01);
    for (int i = 0; i < kFrames; ++i) {
      const double exp = ref_select(m, ins, 0, size_t(i), sel[0][size_t(i)]);
      CAPTURE(m);
      CAPTURE(i);
      if (m == 0)
        CHECK(pmot::bits(r.outlets[size_t(ids.out)][0][size_t(i)]) == pmot::bits(float(exp)));
      else
        require_close_abs(r.outlets[size_t(ids.out)][0][size_t(i)], exp, 1e-5);
    }
  }
}

TEST_CASE("select: bad samples on every Inlet stay finite within 1e6 and do not poison other Inlets") {
  const Ids ids;
  constexpr int kFrames = 64;
  for (int m : {0, 1}) {
    for (int k = 0; k < 8; ++k) {
      for (float bad : bad_inlet_values()) {
        LaneSignals ins[8];
        for (int j = 0; j < 8; ++j) ins[j] = const_lanes(1, kFrames, float(j + 1));
        for (int i = 0; i < 16; ++i) ins[k][0][size_t(i)] = bad;
        const RigResult r_sel = run_select(ids, ins, const_lanes(1, kFrames, float(k + 1)),
                                           const_lanes(1, kFrames, float(m)), 1);
        require_finite_bounded(r_sel);
        for (int i = 16; i < kFrames; ++i) {
          CAPTURE(m);
          CAPTURE(k);
          CAPTURE(i);
          CHECK(r_sel.outlets[size_t(ids.out)][0][size_t(i)] == float(k + 1));
        }

        const int other = k == 0 ? 1 : k - 1;
        const RigResult r_other = run_select(ids, ins, const_lanes(1, kFrames, float(other + 1)),
                                             const_lanes(1, kFrames, float(m)), 1);
        require_finite_bounded(r_other);
        for (int i = 0; i < kFrames; ++i) {
          CAPTURE(m);
          CAPTURE(k);
          CAPTURE(i);
          CHECK(r_other.outlets[size_t(ids.out)][0][size_t(i)] == float(other + 1));
        }
      }
    }
  }
}

TEST_CASE("select: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  const Ids ids;
  constexpr int kFrames = 1024;
  for (int lanes : {1, 4, 5, 16}) {
    const LaneSignals ins[8] = {
        random_lane_signals(lanes, kFrames, -10.0f, 10.0f, 8301),
        random_lane_signals(lanes, kFrames, -10.0f, 10.0f, 8302),
        random_lane_signals(lanes, kFrames, -10.0f, 10.0f, 8303),
        random_lane_signals(lanes, kFrames, -10.0f, 10.0f, 8304),
        random_lane_signals(lanes, kFrames, -10.0f, 10.0f, 8305),
        random_lane_signals(lanes, kFrames, -10.0f, 10.0f, 8306),
        random_lane_signals(lanes, kFrames, -10.0f, 10.0f, 8307),
        random_lane_signals(lanes, kFrames, -10.0f, 10.0f, 8308),
    };
    const LaneSignals sel = random_lane_signals(lanes, kFrames, 1.0f, 8.0f, 8309);
    std::vector<float> models(size_t(lanes), 0.0f);
    for (int l = 0; l < lanes; ++l) models[size_t(l)] = float(l % 2);
    const RigResult rs = run_select<SelectScalar>(ids, ins, sel, const_per_lane(models, kFrames), lanes);
    const RigResult rv = run_select<Select>(ids, ins, sel, const_per_lane(models, kFrames), lanes);
    CAPTURE(lanes);
    require_bit_exact_all(rs, rv);
  }
}

TEST_CASE("select: block sizes 1 and 64 give bit-identical output") {
  const Ids ids;
  constexpr int kFrames = 512;
  const LaneSignals ins[8] = {
      random_lane_signals(4, kFrames, -5.0f, 5.0f, 8401),
      random_lane_signals(4, kFrames, -5.0f, 5.0f, 8402),
      random_lane_signals(4, kFrames, -5.0f, 5.0f, 8403),
      random_lane_signals(4, kFrames, -5.0f, 5.0f, 8404),
      random_lane_signals(4, kFrames, -5.0f, 5.0f, 8405),
      random_lane_signals(4, kFrames, -5.0f, 5.0f, 8406),
      random_lane_signals(4, kFrames, -5.0f, 5.0f, 8407),
      random_lane_signals(4, kFrames, -5.0f, 5.0f, 8408),
  };
  const LaneSignals sel = random_lane_signals(4, kFrames, 1.0f, 8.0f, 8409);
  const LaneSignals model = const_per_lane({0, 1, 0, 1}, kFrames);
  const RigResult r1 = run_select(ids, ins, sel, model, 4, 1);
  const RigResult r64 = run_select(ids, ins, sel, model, 4, 64);
  require_bit_exact_all(r1, r64);
}

TEST_CASE("select: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<Select>();
}

TEST_CASE("select: CPU bench at 48 kHz, block 16, 16 Lanes is within budget") {
  const Ids ids;
  constexpr int kFrames = 48000;
  ModuleRig rig = ModuleRig::of<Select>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  for (int k = 0; k < 8; ++k) rig.set_inlet(ids.in[k], sine_lanes(16, kFrames, 110.0 * (k + 1), kSr));
  rig.set_param(ids.select, sweep_lanes(16, kFrames, 1.0f, 8.0f));
  rig.set_param(ids.model, const_lanes(16, kFrames, 1.0f));
  check_bench_budget(rig, 1.0, "select");
}
