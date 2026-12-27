// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/math.h>
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <vector>

#include "block_checks.h"
#include "math/math.h"
#include "module_checks.h"

using namespace pmot::block_checks;
using namespace pmot::module_checks;
using pmo::math_block::Math;
using pmo::math_block::MathScalar;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;

struct Ids {
  int in_a = find_inlet<Math>("a");
  int in_b = find_inlet<Math>("b");
  int out = find_outlet<Math>("out");
  int model = find_param<Math>("model");
  int value = find_param<Math>("value");
};

template <class M = Math>
RigResult run_math(const Ids& ids, const LaneSignals& a, const LaneSignals& b,
                   const LaneSignals& model, const LaneSignals& value, int lanes, int block = kBlock,
                   bool connect_b = true) {
  ModuleRig rig =
      ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block, .sample_rate = kSr, .seed = 11});
  rig.set_inlet(ids.in_a, a);
  if (connect_b) rig.set_inlet(ids.in_b, b);
  rig.set_param(ids.model, model);
  rig.set_param(ids.value, value);
  return rig.run(int(a[0].size()));
}

double ref_op(int model, float raw_a, float raw_b, float value) {
  const double a = double(finite_ref_f(raw_a));
  const double b = finite_ref(double(finite_ref_f(raw_b)) + double(value));
  switch (model) {
    case 0:
      return finite_ref(a - b);
    case 1:
      return finite_ref(a * b);
    case 2:
      return b == 0.0 ? 0.0 : finite_ref(a / b);
    case 3:
      return finite_ref(a < b ? a : b);
    case 4:
      return finite_ref(a > b ? a : b);
    case 5: {
      if (b == 0.0) return 1.0;
      if (a == 0.0) return 0.0;
      const double sign = a < 0.0 ? -1.0 : 1.0;
      return finite_ref(sign * std::pow(std::fabs(a), b));
    }
    case 6: {
      if (b == 0.0) return 0.0;
      const double r = a - b * std::floor(a / b);
      if (b > 0.0 && (r < 0.0 || r >= b)) return 0.0;
      if (b < 0.0 && (r > 0.0 || r <= b)) return 0.0;
      return finite_ref(r);
    }
    default:
      return 0.0;
  }
}

}

TEST_CASE("math: ports, group, Parameter ranges, defaults, Curves and Choices match spec") {
  const Ids ids;
  CHECK(std::string(Math::info.type) == "math");
  CHECK(std::string(Math::info.group) == "Math");
  CHECK(Math::info.inlets.size() == 2);
  CHECK(Math::info.outlets.size() == 1);
  CHECK(Math::info.params.size() == 2);
  CHECK(std::string(Math::info.inlets[size_t(ids.in_a)].label) == "A");
  CHECK(std::string(Math::info.inlets[size_t(ids.in_b)].label) == "B");
  CHECK(std::string(Math::info.outlets[size_t(ids.out)].label) == "Out");

  const auto& model = Math::info.params[size_t(ids.model)];
  check_choice_options(model, {"Subtract", "Multiply", "Divide", "Minimum", "Maximum", "Power", "Remainder"});
  CHECK(model.def == 1.0f);

  const auto& value = Math::info.params[size_t(ids.value)];
  CHECK(value.min == -100.0f);
  CHECK(value.max == 100.0f);
  CHECK(value.def == 0.0f);
  CHECK(value.curve == pmo::Curve::two_sided(1.0f));
}

TEST_CASE("math: every Model matches double-precision arithmetic on typical values and Value offset") {
  const Ids ids;
  const std::vector<float> a_vals = {0.0f, 1.0f, -1.0f, 2.5f, -2.5f, 7.0f, -7.0f, 10.0f, -10.0f, 0.25f, -0.5f, 3.0f, -3.0f, 12.5f, -12.5f, 0.1f};
  const std::vector<float> b_vals = {0.5f, -0.5f, 2.0f, -2.0f, 3.0f, -3.0f, 1.5f, -1.5f, 0.25f, -0.25f, 4.0f, -4.0f, 0.75f, -0.75f, 5.0f, -5.0f};
  constexpr int kFrames = 16;
  const LaneSignals a = {a_vals};
  const LaneSignals b = {b_vals};
  for (int m = 0; m < 7; ++m) {
    for (float v : {0.0f, 1.5f, -2.0f}) {
      const RigResult r = run_math(ids, a, b, const_lanes(1, kFrames, float(m)), const_lanes(1, kFrames, v), 1);
      for (int i = 0; i < kFrames; ++i) {
        const double exp = ref_op(m, a_vals[size_t(i)], b_vals[size_t(i)], v);
        const float act = r.outlets[size_t(ids.out)][0][size_t(i)];
        CAPTURE(m);
        CAPTURE(v);
        CAPTURE(i);
        if (m == 5) {
          const float fa = finite_ref_f(a_vals[size_t(i)]);
          const float fb = finite_ref_f(finite_ref_f(b_vals[size_t(i)]) + v);
          if (fb == 0.0f) {
            CHECK(pmot::bits(act) == pmot::bits(1.0f));
          } else if (fa == 0.0f) {
            CHECK(act == 0.0f);
          } else {
            const float sign = fa < 0.0f ? -1.0f : 1.0f;
            const float pmo_exp = finite_ref_f(sign * pmo::math::exp2(fb * pmo::math::log2(std::fabs(fa))));
            require_within_ulps(act, pmo_exp, 1);
            require_close_rel(act, exp, 2e-5, 1e-6);
          }
        } else if (m == 6) {
          require_close_abs(act, exp, 1e-4);
        } else {
          require_close_rel(act, exp, 1e-6, 1e-6);
        }
      }
    }
  }
}

TEST_CASE("math: B uses only Value when Inlet b is unconnected") {
  const Ids ids;
  constexpr int kFrames = 16;
  const std::vector<float> a_vals = {-4.0f, -2.0f, -1.0f, 0.0f, 1.0f, 2.0f, 3.5f, 4.0f, 5.0f, 6.0f, 7.0f, 8.0f, 9.0f, 10.0f, -3.5f, -7.0f};
  const LaneSignals dummy_b = const_lanes(1, kFrames, 0.0f);
  for (int m = 0; m < 7; ++m) {
    const float val = 2.0f;
    const RigResult r =
        run_math(ids, {a_vals}, dummy_b, const_lanes(1, kFrames, float(m)), const_lanes(1, kFrames, val), 1, kBlock, false);
    for (int i = 0; i < kFrames; ++i) {
      const float act = r.outlets[size_t(ids.out)][0][size_t(i)];
      const double exp = ref_op(m, a_vals[size_t(i)], 0.0f, val);
      CAPTURE(m);
      CAPTURE(i);
      if (m == 5)
        require_close_rel(act, exp, 2e-5, 1e-6);
      else
        require_close_rel(act, exp, 1e-6, 1e-6);
    }
  }
}

TEST_CASE("math: edge cases for equal inputs, zero divisor, negative bases, signed remainder and clamping") {
  const Ids ids;
  constexpr int kFrames = 16;

  SUBCASE("equal inputs across all Models") {
    const std::vector<float> vals = {-10.0f, -3.0f, -1.0f, -0.5f, 0.0f, 0.5f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, -2.0f, -4.0f, 0.25f, -0.25f, 10.0f};
    for (int m = 0; m < 7; ++m) {
      const RigResult r = run_math(ids, {vals}, {vals}, const_lanes(1, kFrames, float(m)), const_lanes(1, kFrames, 0.0f), 1);
      for (int i = 0; i < kFrames; ++i) {
        const float act = r.outlets[size_t(ids.out)][0][size_t(i)];
        const float x = vals[size_t(i)];
        CAPTURE(m);
        CAPTURE(i);
        CAPTURE(x);
        if (m == 0) CHECK(act == 0.0f);
        if (m == 1) require_close_rel(act, double(x) * double(x), 1e-6, 0.0);
        if (m == 2) CHECK(act == (x == 0.0f ? 0.0f : 1.0f));
        if (m == 3) CHECK(pmot::bits(act) == pmot::bits(x));
        if (m == 4) CHECK(pmot::bits(act) == pmot::bits(x));
        if (m == 6) CHECK(act == 0.0f);
      }
    }
  }

  SUBCASE("Divide and Remainder return 0 when B is 0 via inlet or cancelling Value") {
    std::vector<float> a(kFrames, 7.5f), b(kFrames, 0.0f), v(kFrames, 0.0f);
    for (int i = 0; i < kFrames; ++i) {
      if (i % 2 == 1) {
        b[size_t(i)] = -5.0f;
        v[size_t(i)] = 5.0f;
      }
    }
    for (int m : {2, 6}) {
      const RigResult r = run_math(ids, {a}, {b}, const_lanes(1, kFrames, float(m)), {v}, 1);
      for (int i = 0; i < kFrames; ++i) CHECK(r.outlets[size_t(ids.out)][0][size_t(i)] == 0.0f);
    }
  }

  SUBCASE("Power rules: B=0 gives 1, A=0 gives 0, negative base preserves sign") {
    const std::vector<float> a = {0.0f, 5.0f, -5.0f, 0.0f, 0.0f, -2.0f, -2.0f, -4.0f, -9.0f, 2.0f, -100.0f, 100.0f, 1e-6f, -1e-6f, 2.0f, -2.0f};
    const std::vector<float> b = {0.0f, 0.0f, 0.0f, 3.0f, -3.0f, 2.0f, 3.0f, 0.5f, 0.5f, -1.0f, 100.0f, 100.0f, 100.0f, 100.0f, 1.0f, 1.0f};
    const std::vector<double> expected = {1.0, 1.0, 1.0, 0.0, 0.0, -4.0, -8.0, -2.0, -3.0, 0.5, -1.0e6, 1.0e6, 0.0, 0.0, 2.0, -2.0};
    const RigResult r = run_math(ids, {a}, {b}, const_lanes(1, kFrames, 5.0f), const_lanes(1, kFrames, 0.0f), 1);
    require_finite_bounded(r);
    for (int i = 0; i < kFrames; ++i) {
      const float act = r.outlets[size_t(ids.out)][0][size_t(i)];
      CAPTURE(i);
      if (i <= 4) {
        CHECK(pmot::bits(act) == pmot::bits(float(expected[size_t(i)])));
      } else if (i == 10 || i == 11) {
        CHECK(act == float(expected[size_t(i)]));
      } else if (i == 12 || i == 13) {
        CHECK(std::fabs(double(act)) < 1e-30);
      } else {
        require_close_rel(act, expected[size_t(i)], 2e-5, 1e-6);
      }
    }
  }

  SUBCASE("Remainder keeps sign of B and zeroes out rounding-boundary results") {
    const std::vector<float> a = {7.0f, -7.0f, 7.0f, -7.0f, 6.0f, -6.0f, 6.0f, -6.0f, -1e-20f, 1e-20f, -1e-9f, 1e-9f, 1e6f, -1e6f, 1e6f, -1e6f};
    const std::vector<float> b = {3.0f, 3.0f, -3.0f, -3.0f, 3.0f, 3.0f, -3.0f, -3.0f, 1.0f, -1.0f, 1.0f, -1.0f, 0.3f, 0.3f, 1e-20f, -1e-20f};
    const RigResult r = run_math(ids, {a}, {b}, const_lanes(1, kFrames, 6.0f), const_lanes(1, kFrames, 0.0f), 1);
    require_finite_bounded(r);
    const std::vector<float> exact = {1.0f, 2.0f, -2.0f, -1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    for (size_t i = 0; i < exact.size(); ++i) {
      CAPTURE(i);
      CHECK(r.outlets[size_t(ids.out)][0][i] == exact[i]);
    }
    for (size_t i = exact.size(); i < size_t(kFrames); ++i) {
      const float act = r.outlets[size_t(ids.out)][0][i];
      const float bv = b[i];
      CAPTURE(i);
      CAPTURE(act);
      CAPTURE(bv);
      if (bv > 0.0f) CHECK((act >= 0.0f && act < bv));
      if (bv < 0.0f) CHECK((act <= 0.0f && act > bv));
    }
  }

  SUBCASE("output and intermediate B are clamped to +-1e6") {
    const std::vector<float> a = {1e5f, -1e5f, 1e5f, 1e6f, -1e6f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    const std::vector<float> b = {1e5f, 1e5f, 1e-5f, 1e6f, -1e6f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    const RigResult mul = run_math(ids, {a}, {b}, const_lanes(1, kFrames, 1.0f), const_lanes(1, kFrames, 0.0f), 1);
    CHECK(mul.outlets[size_t(ids.out)][0][0] == 1.0e6f);
    CHECK(mul.outlets[size_t(ids.out)][0][1] == -1.0e6f);
    const RigResult div = run_math(ids, {a}, {b}, const_lanes(1, kFrames, 2.0f), const_lanes(1, kFrames, 0.0f), 1);
    CHECK(div.outlets[size_t(ids.out)][0][2] == 1.0e6f);
    const RigResult b_clamp = run_math(ids, const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, 1.0e30f),
                                       const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, 100.0f), 1);
    CHECK(b_clamp.outlets[size_t(ids.out)][0][0] == -1.0e6f);
    const RigResult b_clamp_neg = run_math(ids, const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, -1.0e30f),
                                           const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, -100.0f), 1);
    CHECK(b_clamp_neg.outlets[size_t(ids.out)][0][0] == 1.0e6f);
  }
}

TEST_CASE("math: audio-rate movement of Value follows every frame") {
  const Ids ids;
  constexpr int kFrames = 256;
  const LaneSignals a = sine_lanes(1, kFrames, 440.0, kSr, 4.0);
  const LaneSignals b = const_lanes(1, kFrames, 0.0f);
  const LaneSignals val = sine_lanes(1, kFrames, 1000.0, kSr, 10.0);
  for (int m : {0, 1, 2, 3, 4, 5, 6}) {
    const RigResult r = run_math(ids, a, b, const_lanes(1, kFrames, float(m)), val, 1);
    require_finite_bounded(r);
    for (int i = 0; i < kFrames; ++i) {
      if ((m == 2 || m == 6) && std::fabs(double(val[0][size_t(i)])) < 1e-4) continue;
      if (m == 5 && std::fabs(double(a[0][size_t(i)])) < 0.05) continue;
      const double exp = ref_op(m, a[0][size_t(i)], b[0][size_t(i)], val[0][size_t(i)]);
      CAPTURE(m);
      CAPTURE(i);
      if (m == 5)
        require_close_rel(r.outlets[size_t(ids.out)][0][size_t(i)], exp, 5e-4, 1e-4);
      else if (m == 6)
        require_close_abs(r.outlets[size_t(ids.out)][0][size_t(i)], exp, 1e-3);
      else
        require_close_rel(r.outlets[size_t(ids.out)][0][size_t(i)], exp, 1e-5, 1e-5);
    }
  }
}

TEST_CASE("math: bad samples on either Inlet stay finite within 1e6 and recover immediately") {
  const Ids ids;
  const std::vector<float> bads = bad_inlet_values();
  constexpr int kFrames = 64;
  for (int m = 0; m < 7; ++m) {
    for (int which = 0; which < 2; ++which) {
      for (float bad : bads) {
        LaneSignals a = const_lanes(1, kFrames, 3.0f);
        LaneSignals b = const_lanes(1, kFrames, 2.0f);
        for (int i = 0; i < 16; ++i) {
          if (which == 0)
            a[0][size_t(i)] = bad;
          else
            b[0][size_t(i)] = bad;
        }
        const RigResult r = run_math(ids, a, b, const_lanes(1, kFrames, float(m)), const_lanes(1, kFrames, 0.0f), 1);
        require_finite_bounded(r);
        const double exp = ref_op(m, 3.0f, 2.0f, 0.0f);
        for (int i = 16; i < kFrames; ++i) {
          CAPTURE(m);
          CAPTURE(which);
          CAPTURE(i);
          require_close_rel(r.outlets[size_t(ids.out)][0][size_t(i)], exp, 2e-5, 1e-6);
        }
      }
    }
  }
}

TEST_CASE("math: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  const Ids ids;
  constexpr int kFrames = 1024;
  for (int lanes : {1, 4, 5, 16}) {
    const LaneSignals a = random_lane_signals(lanes, kFrames, -20.0f, 20.0f, 101);
    const LaneSignals b = random_lane_signals(lanes, kFrames, -10.0f, 10.0f, 202);
    const LaneSignals value = random_lane_signals(lanes, kFrames, -5.0f, 5.0f, 303);
    std::vector<float> models(size_t(lanes), 0.0f);
    for (int l = 0; l < lanes; ++l) models[size_t(l)] = float(l % 7);
    const LaneSignals model = const_per_lane(models, kFrames);
    const RigResult rs = run_math<MathScalar>(ids, a, b, model, value, lanes);
    const RigResult rv = run_math<Math>(ids, a, b, model, value, lanes);
    CAPTURE(lanes);
    require_bit_exact_all(rs, rv);
  }
}

TEST_CASE("math: block sizes 1 and 64 give bit-identical output") {
  const Ids ids;
  constexpr int kFrames = 512;
  const LaneSignals a = random_lane_signals(7, kFrames, -15.0f, 15.0f, 404);
  const LaneSignals b = random_lane_signals(7, kFrames, -10.0f, 10.0f, 505);
  const LaneSignals value = random_lane_signals(7, kFrames, -5.0f, 5.0f, 606);
  const LaneSignals model = const_per_lane({0, 1, 2, 3, 4, 5, 6}, kFrames);
  const RigResult r1 = run_math(ids, a, b, model, value, 7, 1);
  const RigResult r64 = run_math(ids, a, b, model, value, 7, 64);
  require_bit_exact_all(r1, r64);
}

TEST_CASE("math: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<Math>();
}

TEST_CASE("math: CPU bench at 48 kHz, block 16, 16 Lanes is within budget") {
  const Ids ids;
  constexpr int kFrames = 48000;
  ModuleRig rig = ModuleRig::of<Math>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  rig.set_inlet(ids.in_a, sine_lanes(16, kFrames, 440.0, kSr));
  rig.set_inlet(ids.in_b, sine_lanes(16, kFrames, 110.0, kSr));
  rig.set_param(ids.model, const_lanes(16, kFrames, 1.0f));
  rig.set_param(ids.value, const_lanes(16, kFrames, 0.25f));
  check_bench_budget(rig, 1.0, "math");
}
