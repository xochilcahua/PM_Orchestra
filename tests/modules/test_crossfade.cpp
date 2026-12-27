// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/dsp/pan.h>
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <vector>

#include "block_checks.h"
#include "crossfade/crossfade.h"
#include "module_checks.h"

using namespace pmot::block_checks;
using namespace pmot::module_checks;
using pmo::crossfade_block::Crossfade;
using pmo::crossfade_block::CrossfadeScalar;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;
constexpr double kPi = 3.1415926535897932384626433832795;

struct Ids {
  int left_a = find_inlet<Crossfade>("left_a");
  int right_a = find_inlet<Crossfade>("right_a");
  int left_b = find_inlet<Crossfade>("left_b");
  int right_b = find_inlet<Crossfade>("right_b");
  int left = find_outlet<Crossfade>("left");
  int right = find_outlet<Crossfade>("right");
  int mix = find_param<Crossfade>("mix");
  int model = find_param<Crossfade>("model");
};

template <class M = Crossfade>
RigResult run_crossfade(const Ids& ids, const LaneSignals& la, const LaneSignals& ra,
                        const LaneSignals& lb, const LaneSignals& rb, const LaneSignals& mix,
                        const LaneSignals& model, int lanes, int block = kBlock) {
  ModuleRig rig =
      ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block, .sample_rate = kSr, .seed = 206});
  rig.set_inlet(ids.left_a, la);
  rig.set_inlet(ids.right_a, ra);
  rig.set_inlet(ids.left_b, lb);
  rig.set_inlet(ids.right_b, rb);
  rig.set_param(ids.mix, mix);
  rig.set_param(ids.model, model);
  return rig.run(int(la[0].size()));
}

void ref_crossfade(int model, float raw_a, float raw_b, float mix, double& out) {
  const double a = double(finite_ref_f(raw_a));
  const double b = double(finite_ref_f(raw_b));
  const double m = double(mix);
  if (m <= 0.0) {
    out = a;
    return;
  }
  if (m >= 1.0) {
    out = b;
    return;
  }
  if (model == 0) {
    const double angle = m * (kPi * 0.5);
    out = finite_ref(a * std::cos(angle) + b * std::sin(angle));
  } else {
    out = finite_ref(a * (1.0 - m) + b * m);
  }
}

}

TEST_CASE("crossfade: ports, group, Parameter ranges, defaults, Curves and Choices match spec") {
  const Ids ids;
  CHECK(std::string(Crossfade::info.type) == "crossfade");
  CHECK(std::string(Crossfade::info.group) == "Voices and I/O");
  CHECK(Crossfade::info.inlets.size() == 4);
  CHECK(Crossfade::info.outlets.size() == 2);
  CHECK(Crossfade::info.params.size() == 2);
  CHECK(std::string(Crossfade::info.inlets[size_t(ids.left_a)].label) == "Left A");
  CHECK(std::string(Crossfade::info.inlets[size_t(ids.right_a)].label) == "Right A");
  CHECK(std::string(Crossfade::info.inlets[size_t(ids.left_b)].label) == "Left B");
  CHECK(std::string(Crossfade::info.inlets[size_t(ids.right_b)].label) == "Right B");
  CHECK(std::string(Crossfade::info.outlets[size_t(ids.left)].label) == "Left");
  CHECK(std::string(Crossfade::info.outlets[size_t(ids.right)].label) == "Right");

  const auto& mix = Crossfade::info.params[size_t(ids.mix)];
  CHECK(std::string(mix.label) == "Mix");
  CHECK(mix.min == 0.0f);
  CHECK(mix.max == 1.0f);
  CHECK(mix.def == 0.5f);
  CHECK(mix.curve == pmo::Curve::linear());

  const auto& model = Crossfade::info.params[size_t(ids.model)];
  check_choice_options(model, {"Equal Power", "Linear"});
  CHECK(std::string(model.label) == "Curve");
  CHECK(model.def == 0.0f);
}

TEST_CASE("crossfade: endpoints are exact A and B, Equal Power matches equal_power_pan and Linear matches formula") {
  const Ids ids;
  constexpr int kFrames = 256;
  const LaneSignals la = const_lanes(1, kFrames, 2.5f);
  const LaneSignals ra = const_lanes(1, kFrames, -1.75f);
  const LaneSignals lb = const_lanes(1, kFrames, -3.25f);
  const LaneSignals rb = const_lanes(1, kFrames, 4.5f);
  LaneSignals mix(1, std::vector<float>(size_t(kFrames), 0.0f));
  for (int i = 0; i < kFrames; ++i) mix[0][size_t(i)] = float(i) / float(kFrames - 1);

  for (int m : {0, 1}) {
    const RigResult r = run_crossfade(ids, la, ra, lb, rb, mix, const_lanes(1, kFrames, float(m)), 1);
    const auto& ol = r.outlets[size_t(ids.left)][0];
    const auto& or_ = r.outlets[size_t(ids.right)][0];
    CHECK(pmot::bits(ol[0]) == pmot::bits(2.5f));
    CHECK(pmot::bits(or_[0]) == pmot::bits(-1.75f));
    CHECK(pmot::bits(ol[size_t(kFrames - 1)]) == pmot::bits(-3.25f));
    CHECK(pmot::bits(or_[size_t(kFrames - 1)]) == pmot::bits(4.5f));
    for (int i = 0; i < kFrames; ++i) {
      double el = 0.0, er = 0.0;
      ref_crossfade(m, 2.5f, -3.25f, mix[0][size_t(i)], el);
      ref_crossfade(m, -1.75f, 4.5f, mix[0][size_t(i)], er);
      CAPTURE(m);
      CAPTURE(i);
      require_close_abs(ol[size_t(i)], el, 1e-5);
      require_close_abs(or_[size_t(i)], er, 1e-5);
    }
  }

  const RigResult r_mid = run_crossfade(ids, const_lanes(1, 16, 1.0f), const_lanes(1, 16, 0.0f),
                                        const_lanes(1, 16, 0.0f), const_lanes(1, 16, 1.0f),
                                        const_lanes(1, 16, 0.5f), const_lanes(1, 16, 0.0f), 1);
  const double db_l = 20.0 * std::log10(double(r_mid.outlets[size_t(ids.left)][0][0]));
  const double db_r = 20.0 * std::log10(double(r_mid.outlets[size_t(ids.right)][0][0]));
  CHECK(std::fabs(db_l + 3.010299956639812) <= 0.01);
  CHECK(std::fabs(db_r + 3.010299956639812) <= 0.01);

  const RigResult r_pan = run_crossfade(ids, const_lanes(1, kFrames, 1.0f), const_lanes(1, kFrames, 0.0f),
                                        const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, 1.0f),
                                        mix, const_lanes(1, kFrames, 0.0f), 1);
  for (int i = 0; i < kFrames; ++i) {
    float ga = 0.0f, gb = 0.0f;
    pmo::dsp::equal_power_pan(mix[0][size_t(i)] * 2.0f - 1.0f, ga, gb);
    CAPTURE(i);
    CHECK(pmot::bits(r_pan.outlets[size_t(ids.left)][0][size_t(i)]) == pmot::bits(ga));
    CHECK(pmot::bits(r_pan.outlets[size_t(ids.right)][0][size_t(i)]) == pmot::bits(gb));
    require_close_abs(float(double(ga) * double(ga) + double(gb) * double(gb)), 1.0, 1e-5);
  }
}

TEST_CASE("crossfade: audio-rate movement of Mix matches reference") {
  const Ids ids;
  constexpr int kFrames = 256;
  const LaneSignals la = sine_lanes(1, kFrames, 220.0, kSr, 1.5);
  const LaneSignals ra = sine_lanes(1, kFrames, 330.0, kSr, 1.2);
  const LaneSignals lb = sine_lanes(1, kFrames, 440.0, kSr, 1.8);
  const LaneSignals rb = sine_lanes(1, kFrames, 550.0, kSr, 0.9);
  const LaneSignals mix = sweep_lanes(1, kFrames, 0.0f, 1.0f);
  for (int m : {0, 1}) {
    const RigResult r = run_crossfade(ids, la, ra, lb, rb, mix, const_lanes(1, kFrames, float(m)), 1);
    for (int i = 0; i < kFrames; ++i) {
      double el = 0.0, er = 0.0;
      ref_crossfade(m, la[0][size_t(i)], lb[0][size_t(i)], mix[0][size_t(i)], el);
      ref_crossfade(m, ra[0][size_t(i)], rb[0][size_t(i)], mix[0][size_t(i)], er);
      CAPTURE(m);
      CAPTURE(i);
      require_close_abs(r.outlets[size_t(ids.left)][0][size_t(i)], el, 1e-5);
      require_close_abs(r.outlets[size_t(ids.right)][0][size_t(i)], er, 1e-5);
    }
  }
}

TEST_CASE("crossfade: bad samples on every Inlet stay finite within 1e6 and recover") {
  const Ids ids;
  constexpr int kFrames = 64;
  for (int m : {0, 1}) {
    for (int which = 0; which < 4; ++which) {
      for (float bad : bad_inlet_values()) {
        LaneSignals la = const_lanes(1, kFrames, 1.0f);
        LaneSignals ra = const_lanes(1, kFrames, 2.0f);
        LaneSignals lb = const_lanes(1, kFrames, 3.0f);
        LaneSignals rb = const_lanes(1, kFrames, 4.0f);
        for (int i = 0; i < 16; ++i) {
          if (which == 0) la[0][size_t(i)] = bad;
          if (which == 1) ra[0][size_t(i)] = bad;
          if (which == 2) lb[0][size_t(i)] = bad;
          if (which == 3) rb[0][size_t(i)] = bad;
        }
        const RigResult r = run_crossfade(ids, la, ra, lb, rb, const_lanes(1, kFrames, 0.5f),
                                          const_lanes(1, kFrames, float(m)), 1);
        require_finite_bounded(r);
        double el = 0.0, er = 0.0;
        ref_crossfade(m, 1.0f, 3.0f, 0.5f, el);
        ref_crossfade(m, 2.0f, 4.0f, 0.5f, er);
        for (int i = 16; i < kFrames; ++i) {
          CAPTURE(m);
          CAPTURE(which);
          CAPTURE(i);
          require_close_abs(r.outlets[size_t(ids.left)][0][size_t(i)], el, 1e-5);
          require_close_abs(r.outlets[size_t(ids.right)][0][size_t(i)], er, 1e-5);
        }
      }
    }
  }
}

TEST_CASE("crossfade: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  const Ids ids;
  constexpr int kFrames = 1024;
  for (int lanes : {1, 4, 5, 16}) {
    const LaneSignals la = random_lane_signals(lanes, kFrames, -2.0f, 2.0f, 10301);
    const LaneSignals ra = random_lane_signals(lanes, kFrames, -2.0f, 2.0f, 10302);
    const LaneSignals lb = random_lane_signals(lanes, kFrames, -2.0f, 2.0f, 10303);
    const LaneSignals rb = random_lane_signals(lanes, kFrames, -2.0f, 2.0f, 10304);
    const LaneSignals mix = random_lane_signals(lanes, kFrames, 0.0f, 1.0f, 10305);
    std::vector<float> models(size_t(lanes), 0.0f);
    for (int l = 0; l < lanes; ++l) models[size_t(l)] = float(l % 2);
    const RigResult rs =
        run_crossfade<CrossfadeScalar>(ids, la, ra, lb, rb, mix, const_per_lane(models, kFrames), lanes);
    const RigResult rv =
        run_crossfade<Crossfade>(ids, la, ra, lb, rb, mix, const_per_lane(models, kFrames), lanes);
    CAPTURE(lanes);
    require_bit_exact_all(rs, rv);
  }
}

TEST_CASE("crossfade: block sizes 1 and 64 give bit-identical output") {
  const Ids ids;
  constexpr int kFrames = 512;
  const LaneSignals la = random_lane_signals(4, kFrames, -2.0f, 2.0f, 10401);
  const LaneSignals ra = random_lane_signals(4, kFrames, -2.0f, 2.0f, 10402);
  const LaneSignals lb = random_lane_signals(4, kFrames, -2.0f, 2.0f, 10403);
  const LaneSignals rb = random_lane_signals(4, kFrames, -2.0f, 2.0f, 10404);
  const LaneSignals mix = random_lane_signals(4, kFrames, 0.0f, 1.0f, 10405);
  const LaneSignals model = const_per_lane({0, 1, 0, 1}, kFrames);
  const RigResult r1 = run_crossfade(ids, la, ra, lb, rb, mix, model, 4, 1);
  const RigResult r64 = run_crossfade(ids, la, ra, lb, rb, mix, model, 4, 64);
  require_bit_exact_all(r1, r64);
}

TEST_CASE("crossfade: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<Crossfade>();
}

TEST_CASE("crossfade: CPU bench at 48 kHz, block 16, 16 Lanes is within budget") {
  const Ids ids;
  constexpr int kFrames = 48000;
  ModuleRig rig =
      ModuleRig::of<Crossfade>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  rig.set_inlet(ids.left_a, sine_lanes(16, kFrames, 220.0, kSr));
  rig.set_inlet(ids.right_a, sine_lanes(16, kFrames, 221.0, kSr));
  rig.set_inlet(ids.left_b, sine_lanes(16, kFrames, 440.0, kSr));
  rig.set_inlet(ids.right_b, sine_lanes(16, kFrames, 441.0, kSr));
  rig.set_param(ids.mix, sweep_lanes(16, kFrames, 0.0f, 1.0f));
  rig.set_param(ids.model, const_lanes(16, kFrames, 0.0f));
  check_bench_budget(rig, 1.0, "crossfade");
}
