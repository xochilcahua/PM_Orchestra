// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <cmath>
#include <vector>

#include "block_checks.h"
#include "module_checks.h"
#include "range/range.h"

using namespace pmot::block_checks;
using namespace pmot::module_checks;
using pmo::range::Range;
using pmo::range::RangeScalar;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;

struct Ids {
  int in = find_inlet<Range>("in");
  int out = find_outlet<Range>("out");
  int model = find_param<Range>("model");
  int in_low = find_param<Range>("in_low");
  int in_high = find_param<Range>("in_high");
  int out_low = find_param<Range>("out_low");
  int out_high = find_param<Range>("out_high");
};

template <class M = Range>
RigResult run_range(const Ids& ids, const LaneSignals& in, const LaneSignals& model,
                    const LaneSignals& in_lo, const LaneSignals& in_hi,
                    const LaneSignals& out_lo, const LaneSignals& out_hi,
                    int lanes, int block = kBlock) {
  ModuleRig rig =
      ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block, .sample_rate = kSr, .seed = 22});
  rig.set_inlet(ids.in, in);
  rig.set_param(ids.model, model);
  rig.set_param(ids.in_low, in_lo);
  rig.set_param(ids.in_high, in_hi);
  rig.set_param(ids.out_low, out_lo);
  rig.set_param(ids.out_high, out_hi);
  return rig.run(int(in[0].size()));
}

double ref_range(int model, float raw_in, float in_lo, float in_hi, float out_lo, float out_hi) {
  const double x = double(finite_ref_f(raw_in));
  const double il = double(in_lo);
  const double ih = double(in_hi);
  const double ol = double(out_lo);
  const double oh = double(out_hi);
  double t = (ih == il) ? 0.0 : (x - il) / (ih - il);
  switch (model) {
    case 0:
      break;
    case 1:
      t = std::clamp(t, 0.0, 1.0);
      break;
    case 2:
      t = t - std::floor(t);
      break;
    case 3: {
      const double u = t - 2.0 * std::floor(t / 2.0);
      t = u > 1.0 ? 2.0 - u : u;
      break;
    }
    default:
      t = 0.0;
      break;
  }
  return finite_ref(ol + t * (oh - ol));
}

}

TEST_CASE("range: ports, group, Parameter ranges, defaults, Curves and Choices match spec") {
  const Ids ids;
  CHECK(std::string(Range::info.type) == "range");
  CHECK(std::string(Range::info.group) == "Math");
  CHECK(Range::info.inlets.size() == 1);
  CHECK(Range::info.outlets.size() == 1);
  CHECK(Range::info.params.size() == 5);
  CHECK(std::string(Range::info.inlets[size_t(ids.in)].label) == "In");
  CHECK(std::string(Range::info.outlets[size_t(ids.out)].label) == "Out");

  const auto& model = Range::info.params[size_t(ids.model)];
  check_choice_options(model, {"Pass", "Clip", "Wrap", "Fold"});
  CHECK(std::string(model.label) == "Outside");
  CHECK(model.def == 1.0f);

  auto check_end = [](const pmo::ParamInfo& p, const char* label, float def) {
    CHECK(std::string(p.label) == label);
    CHECK(p.min == -100.0f);
    CHECK(p.max == 100.0f);
    CHECK(p.def == def);
    CHECK(p.curve == pmo::Curve::two_sided(1.0f));
  };
  check_end(Range::info.params[size_t(ids.in_low)], "In Low", -1.0f);
  check_end(Range::info.params[size_t(ids.in_high)], "In High", 1.0f);
  check_end(Range::info.params[size_t(ids.out_low)], "Out Low", 0.0f);
  check_end(Range::info.params[size_t(ids.out_high)], "Out High", 1.0f);
}

TEST_CASE("range: Pass, Clip, Wrap and Fold match double-precision reference across normal and reversed ends") {
  const Ids ids;
  constexpr int kFrames = 16;
  const std::vector<float> in_vals = {
      -5.0f, -3.5f, -3.0f, -2.5f, -2.0f, -1.5f, -1.0f, -0.5f,
      0.0f, 0.5f, 1.0f, 1.5f, 2.0f, 2.5f, 3.5f, 5.0f};
  struct Ends {
    float il, ih, ol, oh;
  };
  const std::vector<Ends> cases = {
      {-1.0f, 1.0f, 0.0f, 1.0f},
      {1.0f, -1.0f, 0.0f, 1.0f},
      {-1.0f, 1.0f, 10.0f, -5.0f},
      {4.0f, -2.0f, 20.0f, -10.0f},
  };
  for (int m = 0; m < 4; ++m) {
    for (const Ends& e : cases) {
      const RigResult r = run_range(ids, {in_vals}, const_lanes(1, kFrames, float(m)),
                                    const_lanes(1, kFrames, e.il), const_lanes(1, kFrames, e.ih),
                                    const_lanes(1, kFrames, e.ol), const_lanes(1, kFrames, e.oh), 1);
      for (int i = 0; i < kFrames; ++i) {
        const float act = r.outlets[size_t(ids.out)][0][size_t(i)];
        const double exp = ref_range(m, in_vals[size_t(i)], e.il, e.ih, e.ol, e.oh);
        CAPTURE(m);
        CAPTURE(i);
        CAPTURE(e.il);
        CAPTURE(e.ih);
        CAPTURE(e.ol);
        CAPTURE(e.oh);
        require_close_abs(act, exp, 1e-5);
      }
    }
  }
}

TEST_CASE("range: Clip returns exact out_low and out_high at and beyond both ends") {
  const Ids ids;
  constexpr int kFrames = 16;
  const std::vector<float> in_vals = {-100.0f, -10.0f, -2.0f, -1.0f, 1.0f, 2.0f, 10.0f, 100.0f,
                                      -100.0f, -1.0f, 1.0f, 100.0f, -3.0f, 3.0f, -1.0f, 1.0f};
  for (const float ol : {-12.5f, 0.0f, 33.25f}) {
    for (const float oh : {-3.5f, 1.0f, 77.75f}) {
      const RigResult normal = run_range(ids, {in_vals}, const_lanes(1, kFrames, 1.0f),
                                         const_lanes(1, kFrames, -1.0f), const_lanes(1, kFrames, 1.0f),
                                         const_lanes(1, kFrames, ol), const_lanes(1, kFrames, oh), 1);
      const RigResult rev = run_range(ids, {in_vals}, const_lanes(1, kFrames, 1.0f),
                                      const_lanes(1, kFrames, 1.0f), const_lanes(1, kFrames, -1.0f),
                                      const_lanes(1, kFrames, ol), const_lanes(1, kFrames, oh), 1);
      for (int i : {0, 1, 2, 3}) {
        CHECK(pmot::bits(normal.outlets[size_t(ids.out)][0][size_t(i)]) == pmot::bits(ol));
        CHECK(pmot::bits(rev.outlets[size_t(ids.out)][0][size_t(i)]) == pmot::bits(oh));
      }
      for (int i : {4, 5, 6, 7}) {
        CHECK(pmot::bits(normal.outlets[size_t(ids.out)][0][size_t(i)]) == pmot::bits(oh));
        CHECK(pmot::bits(rev.outlets[size_t(ids.out)][0][size_t(i)]) == pmot::bits(ol));
      }
    }
  }
}

TEST_CASE("range: equal input ends produce out_low and equal output ends produce that value") {
  const Ids ids;
  constexpr int kFrames = 16;
  const LaneSignals in = random_lane_signals(1, kFrames, -50.0f, 50.0f, 88);
  for (int m = 0; m < 4; ++m) {
    const RigResult eq_in = run_range(ids, in, const_lanes(1, kFrames, float(m)),
                                      const_lanes(1, kFrames, 3.5f), const_lanes(1, kFrames, 3.5f),
                                      const_lanes(1, kFrames, -7.25f), const_lanes(1, kFrames, 9.5f), 1);
    const RigResult eq_out = run_range(ids, in, const_lanes(1, kFrames, float(m)),
                                       const_lanes(1, kFrames, -2.0f), const_lanes(1, kFrames, 2.0f),
                                       const_lanes(1, kFrames, 4.75f), const_lanes(1, kFrames, 4.75f), 1);
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(m);
      CAPTURE(i);
      CHECK(pmot::bits(eq_in.outlets[size_t(ids.out)][0][size_t(i)]) == pmot::bits(-7.25f));
      CHECK(eq_out.outlets[size_t(ids.out)][0][size_t(i)] == 4.75f);
    }
  }
}

TEST_CASE("range: Wrap and Fold exact boundary points and Pass output clamp") {
  const Ids ids;
  constexpr int kFrames = 16;
  const std::vector<float> t_vals = {0.0f, 0.25f, 0.5f, 0.75f, 1.0f, 1.25f, 1.5f, 1.75f,
                                     2.0f, 2.5f, -0.25f, -0.5f, -1.0f, -1.25f, -1.5f, -2.0f};
  const std::vector<float> wrap_exp = {0.0f, 0.25f, 0.5f, 0.75f, 0.0f, 0.25f, 0.5f, 0.75f,
                                       0.0f, 0.5f, 0.75f, 0.5f, 0.0f, 0.75f, 0.5f, 0.0f};
  const std::vector<float> fold_exp = {0.0f, 0.25f, 0.5f, 0.75f, 1.0f, 0.75f, 0.5f, 0.25f,
                                       0.0f, 0.5f, 0.25f, 0.5f, 1.0f, 0.75f, 0.5f, 0.0f};
  const RigResult rw = run_range(ids, {t_vals}, const_lanes(1, kFrames, 2.0f),
                                 const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, 1.0f),
                                 const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, 1.0f), 1);
  const RigResult rf = run_range(ids, {t_vals}, const_lanes(1, kFrames, 3.0f),
                                 const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, 1.0f),
                                 const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, 1.0f), 1);
  for (int i = 0; i < kFrames; ++i) {
    CAPTURE(i);
    CHECK(rw.outlets[size_t(ids.out)][0][size_t(i)] == wrap_exp[size_t(i)]);
    CHECK(rf.outlets[size_t(ids.out)][0][size_t(i)] == fold_exp[size_t(i)]);
  }
  const RigResult rp_hi = run_range(ids, const_lanes(1, kFrames, 1.0e6f), const_lanes(1, kFrames, 0.0f),
                                    const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, 1.0f),
                                    const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, 100.0f), 1);
  CHECK(rp_hi.outlets[size_t(ids.out)][0][0] == 1.0e6f);
  const RigResult rp_lo = run_range(ids, const_lanes(1, kFrames, -1.0e6f), const_lanes(1, kFrames, 0.0f),
                                    const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, 1.0f),
                                    const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, 100.0f), 1);
  CHECK(rp_lo.outlets[size_t(ids.out)][0][0] == -1.0e6f);
}

TEST_CASE("range: audio-rate movement of all four end Parameters is followed every frame") {
  const Ids ids;
  constexpr int kFrames = 256;
  const LaneSignals in = sine_lanes(1, kFrames, 370.0, kSr, 4.0);
  const LaneSignals il = sine_lanes(1, kFrames, 190.0, kSr, 2.0);
  const LaneSignals ih = sweep_lanes(1, kFrames, -3.0f, 5.0f);
  const LaneSignals ol = sine_lanes(1, kFrames, 510.0, kSr, 8.0);
  const LaneSignals oh = sweep_lanes(1, kFrames, -10.0f, 12.0f);
  for (int m = 0; m < 4; ++m) {
    const RigResult r = run_range(ids, in, const_lanes(1, kFrames, float(m)), il, ih, ol, oh, 1);
    require_finite_bounded(r);
    for (int i = 0; i < kFrames; ++i) {
      if (std::fabs(double(ih[0][size_t(i)]) - double(il[0][size_t(i)])) < 1e-3) continue;
      const double exp = ref_range(m, in[0][size_t(i)], il[0][size_t(i)], ih[0][size_t(i)],
                                   ol[0][size_t(i)], oh[0][size_t(i)]);
      CAPTURE(m);
      CAPTURE(i);
      require_close_rel(r.outlets[size_t(ids.out)][0][size_t(i)], exp, 1e-4, 1e-4);
    }
  }
}

TEST_CASE("range: bad samples on Inlet stay finite within 1e6 and recover immediately") {
  const Ids ids;
  constexpr int kFrames = 64;
  for (int m = 0; m < 4; ++m) {
    for (float bad : bad_inlet_values()) {
      LaneSignals in = const_lanes(1, kFrames, 0.5f);
      for (int i = 0; i < 16; ++i) in[0][size_t(i)] = bad;
      const RigResult r = run_range(ids, in, const_lanes(1, kFrames, float(m)),
                                    const_lanes(1, kFrames, -1.0f), const_lanes(1, kFrames, 1.0f),
                                    const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, 10.0f), 1);
      require_finite_bounded(r);
      for (int i = 16; i < kFrames; ++i) {
        CAPTURE(m);
        CAPTURE(i);
        require_close_abs(r.outlets[size_t(ids.out)][0][size_t(i)], 7.5, 1e-5);
      }
    }
  }
}

TEST_CASE("range: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  const Ids ids;
  constexpr int kFrames = 1024;
  for (int lanes : {1, 4, 5, 16}) {
    const LaneSignals in = random_lane_signals(lanes, kFrames, -12.0f, 12.0f, 1101);
    const LaneSignals il = random_lane_signals(lanes, kFrames, -5.0f, 5.0f, 1102);
    const LaneSignals ih = random_lane_signals(lanes, kFrames, -5.0f, 5.0f, 1103);
    const LaneSignals ol = random_lane_signals(lanes, kFrames, -20.0f, 20.0f, 1104);
    const LaneSignals oh = random_lane_signals(lanes, kFrames, -20.0f, 20.0f, 1105);
    std::vector<float> models(size_t(lanes), 0.0f);
    for (int l = 0; l < lanes; ++l) models[size_t(l)] = float(l % 4);
    const LaneSignals model = const_per_lane(models, kFrames);
    const RigResult rs = run_range<RangeScalar>(ids, in, model, il, ih, ol, oh, lanes);
    const RigResult rv = run_range<Range>(ids, in, model, il, ih, ol, oh, lanes);
    CAPTURE(lanes);
    require_bit_exact_all(rs, rv);
  }
}

TEST_CASE("range: block sizes 1 and 64 give bit-identical output") {
  const Ids ids;
  constexpr int kFrames = 512;
  const LaneSignals in = random_lane_signals(4, kFrames, -10.0f, 10.0f, 1201);
  const LaneSignals il = random_lane_signals(4, kFrames, -4.0f, 4.0f, 1202);
  const LaneSignals ih = random_lane_signals(4, kFrames, -4.0f, 4.0f, 1203);
  const LaneSignals ol = random_lane_signals(4, kFrames, -10.0f, 10.0f, 1204);
  const LaneSignals oh = random_lane_signals(4, kFrames, -10.0f, 10.0f, 1205);
  const LaneSignals model = const_per_lane({0, 1, 2, 3}, kFrames);
  const RigResult r1 = run_range(ids, in, model, il, ih, ol, oh, 4, 1);
  const RigResult r64 = run_range(ids, in, model, il, ih, ol, oh, 4, 64);
  require_bit_exact_all(r1, r64);
}

TEST_CASE("range: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<Range>();
}

TEST_CASE("range: CPU bench at 48 kHz, block 16, 16 Lanes is within budget") {
  const Ids ids;
  constexpr int kFrames = 48000;
  ModuleRig rig = ModuleRig::of<Range>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  rig.set_inlet(ids.in, sine_lanes(16, kFrames, 220.0, kSr, 2.0));
  rig.set_param(ids.model, const_lanes(16, kFrames, 3.0f));
  rig.set_param(ids.in_low, const_lanes(16, kFrames, -1.0f));
  rig.set_param(ids.in_high, const_lanes(16, kFrames, 1.0f));
  rig.set_param(ids.out_low, const_lanes(16, kFrames, -1.0f));
  rig.set_param(ids.out_high, const_lanes(16, kFrames, 1.0f));
  check_bench_budget(rig, 1.0, "range");
}
