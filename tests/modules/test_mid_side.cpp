// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/testing/module_rig.h>

#include <cmath>
#include <vector>

#include "block_checks.h"
#include "mid_side/mid_side.h"
#include "module_checks.h"

using namespace pmot::block_checks;
using namespace pmot::module_checks;
using pmo::mid_side_block::MidSide;
using pmo::mid_side_block::MidSideScalar;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;

struct Ids {
  int a = find_inlet<MidSide>("a");
  int b = find_inlet<MidSide>("b");
  int out_a = find_outlet<MidSide>("out_a");
  int out_b = find_outlet<MidSide>("out_b");
  int model = find_param<MidSide>("model");
  int width = find_param<MidSide>("width");
};

template <class M = MidSide>
RigResult run_mid_side(const Ids& ids, const LaneSignals& a, const LaneSignals& b,
                       const LaneSignals& model, const LaneSignals& width, int lanes,
                       int block = kBlock) {
  ModuleRig rig =
      ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block, .sample_rate = kSr, .seed = 208});
  rig.set_inlet(ids.a, a);
  rig.set_inlet(ids.b, b);
  rig.set_param(ids.model, model);
  rig.set_param(ids.width, width);
  return rig.run(int(a[0].size()));
}

void ref_mid_side(int model, float raw_a, float raw_b, float width, double& oa, double& ob) {
  const double a = double(finite_ref_f(raw_a));
  const double b = double(finite_ref_f(raw_b));
  const double w = double(width);
  if (model == 0) {
    oa = finite_ref((a + b) * 0.5);
    ob = finite_ref(((a - b) * 0.5) * w);
  } else {
    oa = finite_ref(a + b * w);
    ob = finite_ref(a - b * w);
  }
}

}

TEST_CASE("mid_side: ports, group, Parameter ranges, defaults, Curves and Choices match spec") {
  const Ids ids;
  CHECK(std::string(MidSide::info.type) == "mid_side");
  CHECK(std::string(MidSide::info.group) == "Voices and I/O");
  CHECK(MidSide::info.inlets.size() == 2);
  CHECK(MidSide::info.outlets.size() == 2);
  CHECK(MidSide::info.params.size() == 2);
  CHECK(std::string(MidSide::info.inlets[size_t(ids.a)].label) == "Left / Mid");
  CHECK(std::string(MidSide::info.inlets[size_t(ids.b)].label) == "Right / Side");
  CHECK(std::string(MidSide::info.outlets[size_t(ids.out_a)].label) == "Mid / Left");
  CHECK(std::string(MidSide::info.outlets[size_t(ids.out_b)].label) == "Side / Right");

  const auto& model = MidSide::info.params[size_t(ids.model)];
  check_choice_options(model, {"To Mid/Side", "To Left/Right"});
  CHECK(model.def == 0.0f);

  const auto& width = MidSide::info.params[size_t(ids.width)];
  CHECK(std::string(width.label) == "Width");
  CHECK(width.min == 0.0f);
  CHECK(width.max == 2.0f);
  CHECK(width.def == 1.0f);
  CHECK(width.curve == pmo::Curve::linear());
}

TEST_CASE("mid_side: encode and decode formulas, Width edges and exact round trip") {
  const Ids ids;
  constexpr int kFrames = 16;
  const std::vector<float> a_vals = {1.0f, 1.0f, 2.0f, -3.0f, 0.0f, 0.5f, -1.5f, 4.0f,
                                     -4.0f, 10.0f, 0.25f, -0.75f, 1e6f, -1e6f, 0.0f, 3.0f};
  const std::vector<float> b_vals = {1.0f, -1.0f, -2.0f, 5.0f, 0.0f, -0.5f, 2.5f, 1.0f,
                                     -2.0f, -10.0f, 0.75f, 0.25f, 1e6f, -1e6f, 1.0f, -3.0f};
  for (int m : {0, 1}) {
    for (float w : {0.0f, 0.5f, 1.0f, 2.0f}) {
      const RigResult r = run_mid_side(ids, {a_vals}, {b_vals}, const_lanes(1, kFrames, float(m)),
                                       const_lanes(1, kFrames, w), 1);
      require_finite_bounded(r);
      for (int i = 0; i < kFrames; ++i) {
        double ea = 0.0, eb = 0.0;
        ref_mid_side(m, a_vals[size_t(i)], b_vals[size_t(i)], w, ea, eb);
        CAPTURE(m);
        CAPTURE(w);
        CAPTURE(i);
        require_close_abs(r.outlets[size_t(ids.out_a)][0][size_t(i)], ea, 1e-5);
        require_close_abs(r.outlets[size_t(ids.out_b)][0][size_t(i)], eb, 1e-5);
      }
    }
  }

  constexpr int kRtFrames = 256;
  const LaneSignals l_in = random_lane_signals(1, kRtFrames, -5.0f, 5.0f, 10701);
  const LaneSignals r_in = random_lane_signals(1, kRtFrames, -5.0f, 5.0f, 10702);
  const RigResult ms = run_mid_side(ids, l_in, r_in, const_lanes(1, kRtFrames, 0.0f),
                                    const_lanes(1, kRtFrames, 1.0f), 1);
  const RigResult lr =
      run_mid_side(ids, ms.outlets[size_t(ids.out_a)], ms.outlets[size_t(ids.out_b)],
                   const_lanes(1, kRtFrames, 1.0f), const_lanes(1, kRtFrames, 1.0f), 1);
  for (int i = 0; i < kRtFrames; ++i) {
    CAPTURE(i);
    require_close_abs(lr.outlets[size_t(ids.out_a)][0][size_t(i)], double(l_in[0][size_t(i)]), 1e-5);
    require_close_abs(lr.outlets[size_t(ids.out_b)][0][size_t(i)], double(r_in[0][size_t(i)]), 1e-5);
  }

  const RigResult ms_half = run_mid_side(ids, l_in, r_in, const_lanes(1, kRtFrames, 0.0f),
                                         const_lanes(1, kRtFrames, 0.5f), 1);
  const RigResult lr_two =
      run_mid_side(ids, ms_half.outlets[size_t(ids.out_a)], ms_half.outlets[size_t(ids.out_b)],
                   const_lanes(1, kRtFrames, 1.0f), const_lanes(1, kRtFrames, 2.0f), 1);
  for (int i = 0; i < kRtFrames; ++i) {
    CAPTURE(i);
    require_close_abs(lr_two.outlets[size_t(ids.out_a)][0][size_t(i)], double(l_in[0][size_t(i)]),
                      1e-5);
    require_close_abs(lr_two.outlets[size_t(ids.out_b)][0][size_t(i)], double(r_in[0][size_t(i)]),
                      1e-5);
  }

  const RigResult back = run_mid_side(ids, lr.outlets[size_t(ids.out_a)],
                                      lr.outlets[size_t(ids.out_b)],
                                      const_lanes(1, kRtFrames, 0.0f),
                                      const_lanes(1, kRtFrames, 1.0f), 1);
  for (int i = 0; i < kRtFrames; ++i) {
    CAPTURE(i);
    require_close_abs(back.outlets[size_t(ids.out_a)][0][size_t(i)],
                      double(ms.outlets[size_t(ids.out_a)][0][size_t(i)]), 1e-5);
    require_close_abs(back.outlets[size_t(ids.out_b)][0][size_t(i)],
                      double(ms.outlets[size_t(ids.out_b)][0][size_t(i)]), 1e-5);
  }
}

TEST_CASE("mid_side: audio-rate movement of Width matches reference") {
  const Ids ids;
  constexpr int kFrames = 256;
  const LaneSignals a = sine_lanes(1, kFrames, 220.0, kSr, 2.0);
  const LaneSignals b = sine_lanes(1, kFrames, 330.0, kSr, 1.5);
  const LaneSignals width = sweep_lanes(1, kFrames, 0.0f, 2.0f);
  for (int m : {0, 1}) {
    const RigResult r = run_mid_side(ids, a, b, const_lanes(1, kFrames, float(m)), width, 1);
    for (int i = 0; i < kFrames; ++i) {
      double ea = 0.0, eb = 0.0;
      ref_mid_side(m, a[0][size_t(i)], b[0][size_t(i)], width[0][size_t(i)], ea, eb);
      CAPTURE(m);
      CAPTURE(i);
      require_close_abs(r.outlets[size_t(ids.out_a)][0][size_t(i)], ea, 1e-5);
      require_close_abs(r.outlets[size_t(ids.out_b)][0][size_t(i)], eb, 1e-5);
    }
  }
}

TEST_CASE("mid_side: bad samples on either Inlet stay finite within 1e6 and recover") {
  const Ids ids;
  constexpr int kFrames = 64;
  for (int m : {0, 1}) {
    for (int which = 0; which < 2; ++which) {
      for (float bad : bad_inlet_values()) {
        LaneSignals a = const_lanes(1, kFrames, 2.0f);
        LaneSignals b = const_lanes(1, kFrames, -1.0f);
        for (int i = 0; i < 16; ++i) {
          if (which == 0)
            a[0][size_t(i)] = bad;
          else
            b[0][size_t(i)] = bad;
        }
        const RigResult r = run_mid_side(ids, a, b, const_lanes(1, kFrames, float(m)),
                                         const_lanes(1, kFrames, 1.0f), 1);
        require_finite_bounded(r);
        double ea = 0.0, eb = 0.0;
        ref_mid_side(m, 2.0f, -1.0f, 1.0f, ea, eb);
        for (int i = 16; i < kFrames; ++i) {
          CAPTURE(m);
          CAPTURE(which);
          CAPTURE(i);
          require_close_abs(r.outlets[size_t(ids.out_a)][0][size_t(i)], ea, 1e-5);
          require_close_abs(r.outlets[size_t(ids.out_b)][0][size_t(i)], eb, 1e-5);
        }
      }
    }
  }
}

TEST_CASE("mid_side: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  const Ids ids;
  constexpr int kFrames = 1024;
  for (int lanes : {1, 4, 5, 16}) {
    const LaneSignals a = random_lane_signals(lanes, kFrames, -5.0f, 5.0f, 10801);
    const LaneSignals b = random_lane_signals(lanes, kFrames, -5.0f, 5.0f, 10802);
    const LaneSignals width = random_lane_signals(lanes, kFrames, 0.0f, 2.0f, 10803);
    std::vector<float> models(size_t(lanes), 0.0f);
    for (int l = 0; l < lanes; ++l) models[size_t(l)] = float(l % 2);
    const RigResult rs =
        run_mid_side<MidSideScalar>(ids, a, b, const_per_lane(models, kFrames), width, lanes);
    const RigResult rv =
        run_mid_side<MidSide>(ids, a, b, const_per_lane(models, kFrames), width, lanes);
    CAPTURE(lanes);
    require_bit_exact_all(rs, rv);
  }
}

TEST_CASE("mid_side: block sizes 1 and 64 give bit-identical output") {
  const Ids ids;
  constexpr int kFrames = 512;
  const LaneSignals a = random_lane_signals(4, kFrames, -4.0f, 4.0f, 10901);
  const LaneSignals b = random_lane_signals(4, kFrames, -4.0f, 4.0f, 10902);
  const LaneSignals width = random_lane_signals(4, kFrames, 0.0f, 2.0f, 10903);
  const LaneSignals model = const_per_lane({0, 1, 0, 1}, kFrames);
  const RigResult r1 = run_mid_side(ids, a, b, model, width, 4, 1);
  const RigResult r64 = run_mid_side(ids, a, b, model, width, 4, 64);
  require_bit_exact_all(r1, r64);
}

TEST_CASE("mid_side: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<MidSide>();
}

TEST_CASE("mid_side: CPU bench at 48 kHz, block 16, 16 Lanes is within budget") {
  const Ids ids;
  constexpr int kFrames = 48000;
  ModuleRig rig =
      ModuleRig::of<MidSide>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  rig.set_inlet(ids.a, sine_lanes(16, kFrames, 220.0, kSr));
  rig.set_inlet(ids.b, sine_lanes(16, kFrames, 330.0, kSr));
  rig.set_param(ids.model, const_lanes(16, kFrames, 0.0f));
  rig.set_param(ids.width, const_lanes(16, kFrames, 1.0f));
  check_bench_budget(rig, 1.0, "mid_side");
}
