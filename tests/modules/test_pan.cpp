// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/dsp/pan.h>
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <vector>

#include "block_checks.h"
#include "module_checks.h"
#include "pan/pan.h"

using namespace pmot::block_checks;
using namespace pmot::module_checks;
using pmo::pan_block::Pan;
using pmo::pan_block::PanScalar;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;
constexpr double kPi = 3.1415926535897932384626433832795;

struct Ids {
  int in = find_inlet<Pan>("in");
  int left = find_outlet<Pan>("left");
  int right = find_outlet<Pan>("right");
  int pan = find_param<Pan>("pan");
  int model = find_param<Pan>("model");
};

template <class M = Pan>
RigResult run_pan(const Ids& ids, const LaneSignals& in, const LaneSignals& pan,
                  const LaneSignals& model, int lanes, int block = kBlock) {
  ModuleRig rig =
      ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block, .sample_rate = kSr, .seed = 207});
  rig.set_inlet(ids.in, in);
  rig.set_param(ids.pan, pan);
  rig.set_param(ids.model, model);
  return rig.run(int(in[0].size()));
}

void ref_pan(int model, float raw_in, float pan, double& out_l, double& out_r) {
  const double x = double(finite_ref_f(raw_in));
  const double p = double(pan);
  if (model == 0) {
    if (p <= -1.0) {
      out_l = x;
      out_r = 0.0;
    } else if (p >= 1.0) {
      out_l = 0.0;
      out_r = x;
    } else {
      const double a = (p + 1.0) * (kPi * 0.25);
      out_l = finite_ref(x * std::cos(a));
      out_r = finite_ref(x * std::sin(a));
    }
  } else {
    out_l = finite_ref(x * (1.0 - p) * 0.5);
    out_r = finite_ref(x * (1.0 + p) * 0.5);
  }
}

}

TEST_CASE("pan: ports, group, Parameter ranges, defaults, Curves and Choices match spec") {
  const Ids ids;
  CHECK(std::string(Pan::info.type) == "pan");
  CHECK(std::string(Pan::info.group) == "Voices and I/O");
  CHECK(Pan::info.inlets.size() == 1);
  CHECK(Pan::info.outlets.size() == 2);
  CHECK(Pan::info.params.size() == 2);
  CHECK(std::string(Pan::info.inlets[size_t(ids.in)].label) == "In");
  CHECK(std::string(Pan::info.outlets[size_t(ids.left)].label) == "Left");
  CHECK(std::string(Pan::info.outlets[size_t(ids.right)].label) == "Right");

  const auto& pan = Pan::info.params[size_t(ids.pan)];
  CHECK(std::string(pan.label) == "Pan");
  CHECK(pan.min == -1.0f);
  CHECK(pan.max == 1.0f);
  CHECK(pan.def == 0.0f);
  CHECK(pan.curve == pmo::Curve::linear());

  const auto& model = Pan::info.params[size_t(ids.model)];
  check_choice_options(model, {"Equal Power", "Linear"});
  CHECK(std::string(model.label) == "Law");
  CHECK(model.def == 0.0f);
}

TEST_CASE("pan: Equal Power and Linear match double-precision laws and centre/hard-pan edges") {
  const Ids ids;
  constexpr int kFrames = 256;
  const LaneSignals in = const_lanes(1, kFrames, 2.0f);
  LaneSignals pan(1, std::vector<float>(size_t(kFrames), 0.0f));
  for (int i = 0; i < kFrames; ++i) pan[0][size_t(i)] = -1.0f + 2.0f * float(i) / float(kFrames - 1);

  for (int m : {0, 1}) {
    const RigResult r = run_pan(ids, in, pan, const_lanes(1, kFrames, float(m)), 1);
    const auto& ol = r.outlets[size_t(ids.left)][0];
    const auto& or_ = r.outlets[size_t(ids.right)][0];
    CHECK(pmot::bits(ol[0]) == pmot::bits(2.0f));
    CHECK(or_[0] == 0.0f);
    CHECK(ol[size_t(kFrames - 1)] == 0.0f);
    CHECK(pmot::bits(or_[size_t(kFrames - 1)]) == pmot::bits(2.0f));
    for (int i = 0; i < kFrames; ++i) {
      double el = 0.0, er = 0.0;
      ref_pan(m, 2.0f, pan[0][size_t(i)], el, er);
      CAPTURE(m);
      CAPTURE(i);
      require_close_abs(ol[size_t(i)], el, 1e-5);
      require_close_abs(or_[size_t(i)], er, 1e-5);
      if (m == 0)
        require_close_abs(float(double(ol[size_t(i)]) * double(ol[size_t(i)]) +
                                double(or_[size_t(i)]) * double(or_[size_t(i)])),
                          4.0, 1e-4);
      else
        require_close_abs(float(double(ol[size_t(i)]) + double(or_[size_t(i)])), 2.0, 1e-5);
    }
  }

  const RigResult c_eq = run_pan(ids, const_lanes(1, 16, 1.0f), const_lanes(1, 16, 0.0f),
                                 const_lanes(1, 16, 0.0f), 1);
  const double db = 20.0 * std::log10(double(c_eq.outlets[size_t(ids.left)][0][0]));
  CHECK(std::fabs(db + 3.010299956639812) <= 0.01);
  CHECK(std::fabs(c_eq.outlets[size_t(ids.left)][0][0] - c_eq.outlets[size_t(ids.right)][0][0]) <= 1.2e-7f);

  float gl = 0.0f, gr = 0.0f;
  pmo::dsp::equal_power_pan(0.0f, gl, gr);
  CHECK(pmot::bits(c_eq.outlets[size_t(ids.left)][0][0]) == pmot::bits(gl));
  CHECK(pmot::bits(c_eq.outlets[size_t(ids.right)][0][0]) == pmot::bits(gr));

  const RigResult c_lin = run_pan(ids, const_lanes(1, 16, 1.0f), const_lanes(1, 16, 0.0f),
                                  const_lanes(1, 16, 1.0f), 1);
  CHECK(pmot::bits(c_lin.outlets[size_t(ids.left)][0][0]) == pmot::bits(0.5f));
  CHECK(pmot::bits(c_lin.outlets[size_t(ids.right)][0][0]) == pmot::bits(0.5f));
}

TEST_CASE("pan: audio-rate movement of Pan matches reference") {
  const Ids ids;
  constexpr int kFrames = 256;
  const LaneSignals in = sine_lanes(1, kFrames, 370.0, kSr, 1.5);
  const LaneSignals pan = sweep_lanes(1, kFrames, -1.0f, 1.0f);
  for (int m : {0, 1}) {
    const RigResult r = run_pan(ids, in, pan, const_lanes(1, kFrames, float(m)), 1);
    for (int i = 0; i < kFrames; ++i) {
      double el = 0.0, er = 0.0;
      ref_pan(m, in[0][size_t(i)], pan[0][size_t(i)], el, er);
      CAPTURE(m);
      CAPTURE(i);
      require_close_abs(r.outlets[size_t(ids.left)][0][size_t(i)], el, 1e-5);
      require_close_abs(r.outlets[size_t(ids.right)][0][size_t(i)], er, 1e-5);
    }
  }
}

TEST_CASE("pan: bad samples on Inlet stay finite within 1e6 and recover") {
  const Ids ids;
  constexpr int kFrames = 64;
  for (int m : {0, 1}) {
    for (float bad : bad_inlet_values()) {
      LaneSignals in = const_lanes(1, kFrames, 2.0f);
      for (int i = 0; i < 16; ++i) in[0][size_t(i)] = bad;
      const RigResult r = run_pan(ids, in, const_lanes(1, kFrames, 0.25f),
                                  const_lanes(1, kFrames, float(m)), 1);
      require_finite_bounded(r);
      double el = 0.0, er = 0.0;
      ref_pan(m, 2.0f, 0.25f, el, er);
      for (int i = 16; i < kFrames; ++i) {
        CAPTURE(m);
        CAPTURE(i);
        require_close_abs(r.outlets[size_t(ids.left)][0][size_t(i)], el, 1e-5);
        require_close_abs(r.outlets[size_t(ids.right)][0][size_t(i)], er, 1e-5);
      }
    }
  }
}

TEST_CASE("pan: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  const Ids ids;
  constexpr int kFrames = 1024;
  for (int lanes : {1, 4, 5, 16}) {
    const LaneSignals in = random_lane_signals(lanes, kFrames, -2.0f, 2.0f, 10501);
    const LaneSignals pan = random_lane_signals(lanes, kFrames, -1.0f, 1.0f, 10502);
    std::vector<float> models(size_t(lanes), 0.0f);
    for (int l = 0; l < lanes; ++l) models[size_t(l)] = float(l % 2);
    const RigResult rs = run_pan<PanScalar>(ids, in, pan, const_per_lane(models, kFrames), lanes);
    const RigResult rv = run_pan<Pan>(ids, in, pan, const_per_lane(models, kFrames), lanes);
    CAPTURE(lanes);
    require_bit_exact_all(rs, rv);
  }
}

TEST_CASE("pan: block sizes 1 and 64 give bit-identical output") {
  const Ids ids;
  constexpr int kFrames = 512;
  const LaneSignals in = random_lane_signals(4, kFrames, -2.0f, 2.0f, 10601);
  const LaneSignals pan = random_lane_signals(4, kFrames, -1.0f, 1.0f, 10602);
  const LaneSignals model = const_per_lane({0, 1, 0, 1}, kFrames);
  const RigResult r1 = run_pan(ids, in, pan, model, 4, 1);
  const RigResult r64 = run_pan(ids, in, pan, model, 4, 64);
  require_bit_exact_all(r1, r64);
}

TEST_CASE("pan: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<Pan>();
}

TEST_CASE("pan: CPU bench at 48 kHz, block 16, 16 Lanes is within budget") {
  const Ids ids;
  constexpr int kFrames = 48000;
  ModuleRig rig = ModuleRig::of<Pan>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  rig.set_inlet(ids.in, sine_lanes(16, kFrames, 220.0, kSr));
  rig.set_param(ids.pan, sweep_lanes(16, kFrames, -1.0f, 1.0f));
  rig.set_param(ids.model, const_lanes(16, kFrames, 0.0f));
  check_bench_budget(rig, 1.0, "pan");
}
