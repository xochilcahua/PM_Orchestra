// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/testing/module_rig.h>

#include <cmath>
#include <vector>

#include "block_checks.h"
#include "compare/compare.h"
#include "module_checks.h"

using namespace pmot::block_checks;
using namespace pmot::module_checks;
using pmo::compare::Compare;
using pmo::compare::CompareScalar;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;

struct Ids {
  int in_a = find_inlet<Compare>("a");
  int in_b = find_inlet<Compare>("b");
  int out = find_outlet<Compare>("out");
  int out_not = find_outlet<Compare>("not");
  int model = find_param<Compare>("model");
  int value = find_param<Compare>("value");
  int width = find_param<Compare>("width");
};

template <class M = Compare>
RigResult run_compare(const Ids& ids, const LaneSignals& a, const LaneSignals& b,
                      const LaneSignals& model, const LaneSignals& value,
                      const LaneSignals& width, int lanes, int block = kBlock,
                      bool connect_b = true) {
  ModuleRig rig =
      ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block, .sample_rate = kSr, .seed = 33});
  rig.set_inlet(ids.in_a, a);
  if (connect_b) rig.set_inlet(ids.in_b, b);
  rig.set_param(ids.model, model);
  rig.set_param(ids.value, value);
  rig.set_param(ids.width, width);
  return rig.run(int(a[0].size()));
}

void check_binary_opposite(const Ids& ids, const RigResult& r) {
  const auto& o = r.outlets[size_t(ids.out)];
  const auto& n = r.outlets[size_t(ids.out_not)];
  REQUIRE(o.size() == n.size());
  for (size_t l = 0; l < o.size(); ++l) {
    REQUIRE(o[l].size() == n[l].size());
    for (size_t i = 0; i < o[l].size(); ++i) {
      const float ov = o[l][i];
      const float nv = n[l][i];
      const bool ok_o = pmot::bits(ov) == pmot::bits(0.0f) || pmot::bits(ov) == pmot::bits(1.0f);
      const bool ok_n = pmot::bits(nv) == pmot::bits(0.0f) || pmot::bits(nv) == pmot::bits(1.0f);
      CAPTURE(l);
      CAPTURE(i);
      CHECK(ok_o);
      CHECK(ok_n);
      CHECK(ov + nv == 1.0f);
    }
  }
}

std::vector<float> ref_compare(int model, const std::vector<float>& raw_a,
                               const std::vector<float>& raw_b, const std::vector<float>& value,
                               const std::vector<float>& width) {
  std::vector<float> out(raw_a.size());
  bool high = false;
  for (size_t i = 0; i < raw_a.size(); ++i) {
    const double a = double(finite_ref_f(raw_a[i]));
    const double b = finite_ref(double(finite_ref_f(raw_b[i])) + double(value[i]));
    const double w = double(width[i]);
    if (model == 0) {
      high = high ? (a > b - w) : (a > b);
    } else if (model == 1) {
      high = high ? (a < b + w) : (a < b);
    } else {
      high = std::fabs(a - b) <= w;
    }
    out[i] = high ? 1.0f : 0.0f;
  }
  return out;
}

}

TEST_CASE("compare: ports, group, Parameter ranges, defaults, Curves and Choices match spec") {
  const Ids ids;
  CHECK(std::string(Compare::info.type) == "compare");
  CHECK(std::string(Compare::info.group) == "Logic");
  CHECK(Compare::info.inlets.size() == 2);
  CHECK(Compare::info.outlets.size() == 2);
  CHECK(Compare::info.params.size() == 3);
  CHECK(std::string(Compare::info.inlets[size_t(ids.in_a)].label) == "A");
  CHECK(std::string(Compare::info.inlets[size_t(ids.in_b)].label) == "B");
  CHECK(std::string(Compare::info.outlets[size_t(ids.out)].label) == "Out");
  CHECK(std::string(Compare::info.outlets[size_t(ids.out_not)].label) == "Not");

  const auto& model = Compare::info.params[size_t(ids.model)];
  check_choice_options(model, {"Greater", "Less", "Inside"});
  CHECK(model.def == 0.0f);

  const auto& value = Compare::info.params[size_t(ids.value)];
  CHECK(value.min == -100.0f);
  CHECK(value.max == 100.0f);
  CHECK(value.def == 0.0f);
  CHECK(value.curve == pmo::Curve::two_sided(1.0f));

  const auto& width = Compare::info.params[size_t(ids.width)];
  CHECK(width.min == 0.0f);
  CHECK(width.max == 10.0f);
  CHECK(width.def == 0.0f);
  CHECK(width.curve == pmo::Curve::middle(0.5f));
}

TEST_CASE("compare: Greater, Less and Inside with width 0 and exact equality") {
  const Ids ids;
  constexpr int kFrames = 16;
  const std::vector<float> a = {-2.0f, -1.0f, 0.0f, 1.0f, 2.0f, 5.0f, 5.0f, 5.0f,
                                5.0f, -5.0f, -5.0f, -5.0f, 0.0f, 0.0001f, -0.0001f, 3.0f};
  const std::vector<float> b = {-1.0f, -1.0f, 0.0f, 0.0f, 2.0f, 4.0f, 5.0f, 6.0f,
                                5.0f, -4.0f, -5.0f, -6.0f, 0.0f, 0.0f, 0.0f, 3.0f};
  const std::vector<float> zero(kFrames, 0.0f);
  for (int m = 0; m < 3; ++m) {
    const RigResult r = run_compare(ids, {a}, {b}, const_lanes(1, kFrames, float(m)),
                                    {zero}, {zero}, 1);
    check_binary_opposite(ids, r);
    const std::vector<float> exp = ref_compare(m, a, b, zero, zero);
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(m);
      CAPTURE(i);
      CHECK(pmot::bits(r.outlets[size_t(ids.out)][0][size_t(i)]) == pmot::bits(exp[size_t(i)]));
    }
  }
}

TEST_CASE("compare: hysteresis for Greater and Less, exact boundary for Inside and reset low") {
  const Ids ids;
  constexpr int kFrames = 16;

  SUBCASE("Greater hysteresis with width 2 around B = 5") {
    const std::vector<float> a = {5.0f, 4.5f, 5.0f, 5.01f, 5.0f, 4.0f, 3.01f, 3.0f,
                                  3.5f, 5.0f, 5.01f, 2.99f, 4.5f, 5.0f, 6.0f, 3.0f};
    const std::vector<float> b(kFrames, 2.0f);
    const std::vector<float> v(kFrames, 3.0f);
    const std::vector<float> w(kFrames, 2.0f);
    const std::vector<float> exp = {0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0};
    const RigResult r = run_compare(ids, {a}, {b}, const_lanes(1, kFrames, 0.0f), {v}, {w}, 1);
    check_binary_opposite(ids, r);
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(i);
      CHECK(pmot::bits(r.outlets[size_t(ids.out)][0][size_t(i)]) == pmot::bits(exp[size_t(i)]));
    }
  }

  SUBCASE("Less hysteresis with width 2 around B = 5") {
    const std::vector<float> a = {5.0f, 5.5f, 5.0f, 4.99f, 5.0f, 6.0f, 6.99f, 7.0f,
                                  6.5f, 5.0f, 4.99f, 7.01f, 5.5f, 5.0f, 4.0f, 7.0f};
    const std::vector<float> b(kFrames, 5.0f);
    const std::vector<float> v(kFrames, 0.0f);
    const std::vector<float> w(kFrames, 2.0f);
    const std::vector<float> exp = {0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0};
    const RigResult r = run_compare(ids, {a}, {b}, const_lanes(1, kFrames, 1.0f), {v}, {w}, 1, kBlock, true);
    check_binary_opposite(ids, r);
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(i);
      CHECK(pmot::bits(r.outlets[size_t(ids.out)][0][size_t(i)]) == pmot::bits(exp[size_t(i)]));
    }
  }

  SUBCASE("Inside boundary |A - B| <= width with knob alone") {
    const std::vector<float> a = {5.0f, 3.0f, 7.0f, 2.99f, 7.01f, 4.0f, 6.0f, 10.0f,
                                  0.0f, 3.0f, 7.0f, 5.0f, 2.0f, 8.0f, 4.9f, 5.1f};
    const std::vector<float> dummy_b(kFrames, 0.0f);
    const std::vector<float> v(kFrames, 5.0f);
    const std::vector<float> w(kFrames, 2.0f);
    const std::vector<float> exp = {1, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 1, 0, 0, 1, 1};
    const RigResult r = run_compare(ids, {a}, {dummy_b}, const_lanes(1, kFrames, 2.0f), {v}, {w}, 1, kBlock, false);
    check_binary_opposite(ids, r);
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(i);
      CHECK(pmot::bits(r.outlets[size_t(ids.out)][0][size_t(i)]) == pmot::bits(exp[size_t(i)]));
    }
  }
}

TEST_CASE("compare: Greater, Less and Inside share one state across Model changes") {
  const Ids ids;
  constexpr int kFrames = 64;
  LaneSignals a = const_lanes(1, kFrames, 0.0f);
  LaneSignals b = const_lanes(1, kFrames, 0.0f);
  LaneSignals model = const_lanes(1, kFrames, 0.0f);
  LaneSignals value = const_lanes(1, kFrames, 0.0f);
  LaneSignals width = const_lanes(1, kFrames, 1.0f);

  for (int i = 0; i < 16; ++i) {
    model[0][size_t(i)] = 0.0f;
    a[0][size_t(i)] = i == 0 ? 1.0f : 0.0f;
  }
  for (int i = 16; i < 32; ++i) {
    model[0][size_t(i)] = 1.0f;
    a[0][size_t(i)] = 0.0f;
  }
  for (int i = 32; i < 48; ++i) {
    model[0][size_t(i)] = 2.0f;
    a[0][size_t(i)] = 5.0f;
  }
  for (int i = 48; i < 64; ++i) {
    model[0][size_t(i)] = 0.0f;
    a[0][size_t(i)] = 0.0f;
  }
  const RigResult r = run_compare(ids, a, b, model, value, width, 1);
  check_binary_opposite(ids, r);
  CHECK(r.outlets[size_t(ids.out)][0][15] == 1.0f);
  CHECK(r.outlets[size_t(ids.out)][0][16] == 1.0f);
  CHECK(r.outlets[size_t(ids.out)][0][31] == 1.0f);
  CHECK(r.outlets[size_t(ids.out)][0][32] == 0.0f);
  CHECK(r.outlets[size_t(ids.out)][0][48] == 0.0f);

  LaneSignals model2 = const_lanes(1, 32, 2.0f);
  LaneSignals a2 = const_lanes(1, 32, 0.0f);
  for (int i = 16; i < 32; ++i) model2[0][size_t(i)] = 0.0f;
  const RigResult r2 = run_compare(ids, a2, const_lanes(1, 32, 0.0f), model2,
                                   const_lanes(1, 32, 0.0f), const_lanes(1, 32, 1.0f), 1);
  CHECK(r2.outlets[size_t(ids.out)][0][15] == 1.0f);
  CHECK(r2.outlets[size_t(ids.out)][0][16] == 1.0f);
}

TEST_CASE("compare: audio-rate movement of Value and Width follows every frame") {
  const Ids ids;
  constexpr int kFrames = 256;
  const LaneSignals a = sine_lanes(1, kFrames, 440.0, kSr, 2.0);
  const LaneSignals b = const_lanes(1, kFrames, 0.0f);
  const LaneSignals val = sine_lanes(1, kFrames, 730.0, kSr, 1.5);
  const LaneSignals wid = sweep_lanes(1, kFrames, 0.0f, 1.5f);
  for (int m = 0; m < 3; ++m) {
    const RigResult r = run_compare(ids, a, b, const_lanes(1, kFrames, float(m)), val, wid, 1);
    check_binary_opposite(ids, r);
    const std::vector<float> exp = ref_compare(m, a[0], b[0], val[0], wid[0]);
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(m);
      CAPTURE(i);
      CHECK(pmot::bits(r.outlets[size_t(ids.out)][0][size_t(i)]) == pmot::bits(exp[size_t(i)]));
    }
  }
}

TEST_CASE("compare: bad samples on either Inlet stay finite, binary and recover cleanly") {
  const Ids ids;
  constexpr int kFrames = 64;
  for (int m = 0; m < 3; ++m) {
    for (int which = 0; which < 2; ++which) {
      for (float bad : bad_inlet_values()) {
        LaneSignals a = const_lanes(1, kFrames, 1.0f);
        LaneSignals b = const_lanes(1, kFrames, 0.0f);
        for (int i = 0; i < 16; ++i) {
          if (which == 0)
            a[0][size_t(i)] = bad;
          else
            b[0][size_t(i)] = bad;
        }
        const RigResult r = run_compare(ids, a, b, const_lanes(1, kFrames, float(m)),
                                        const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, 0.0f), 1);
        require_finite_bounded(r, 1.0);
        check_binary_opposite(ids, r);
        const float expected = (m == 0) ? 1.0f : 0.0f;
        for (int i = 16; i < kFrames; ++i) {
          CAPTURE(m);
          CAPTURE(which);
          CAPTURE(i);
          CHECK(r.outlets[size_t(ids.out)][0][size_t(i)] == expected);
        }
      }
    }
  }
  const RigResult b_clamp = run_compare(ids, const_lanes(1, 16, 999950.0f),
                                        const_lanes(1, 16, 1.0e30f),
                                        const_lanes(1, 16, 0.0f),
                                        const_lanes(1, 16, -100.0f),
                                        const_lanes(1, 16, 0.0f), 1);
  CHECK(b_clamp.outlets[size_t(ids.out)][0][0] == 1.0f);
}

TEST_CASE("compare: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  const Ids ids;
  constexpr int kFrames = 1024;
  for (int lanes : {1, 4, 5, 16}) {
    const LaneSignals a = random_lane_signals(lanes, kFrames, -5.0f, 5.0f, 2101);
    const LaneSignals b = random_lane_signals(lanes, kFrames, -5.0f, 5.0f, 2102);
    const LaneSignals value = random_lane_signals(lanes, kFrames, -2.0f, 2.0f, 2103);
    const LaneSignals width = random_lane_signals(lanes, kFrames, 0.0f, 2.0f, 2104);
    std::vector<float> models(size_t(lanes), 0.0f);
    for (int l = 0; l < lanes; ++l) models[size_t(l)] = float(l % 3);
    const LaneSignals model = const_per_lane(models, kFrames);
    const RigResult rs = run_compare<CompareScalar>(ids, a, b, model, value, width, lanes);
    const RigResult rv = run_compare<Compare>(ids, a, b, model, value, width, lanes);
    CAPTURE(lanes);
    require_bit_exact_all(rs, rv);
  }
}

TEST_CASE("compare: block sizes 1 and 64 give bit-identical output") {
  const Ids ids;
  constexpr int kFrames = 512;
  const LaneSignals a = random_lane_signals(3, kFrames, -4.0f, 4.0f, 2201);
  const LaneSignals b = random_lane_signals(3, kFrames, -4.0f, 4.0f, 2202);
  const LaneSignals value = random_lane_signals(3, kFrames, -1.0f, 1.0f, 2203);
  const LaneSignals width = random_lane_signals(3, kFrames, 0.0f, 1.5f, 2204);
  const LaneSignals model = const_per_lane({0, 1, 2}, kFrames);
  const RigResult r1 = run_compare(ids, a, b, model, value, width, 3, 1);
  const RigResult r64 = run_compare(ids, a, b, model, value, width, 3, 64);
  require_bit_exact_all(r1, r64);
}

TEST_CASE("compare: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<Compare>();
}

TEST_CASE("compare: CPU bench at 48 kHz, block 16, 16 Lanes is within budget") {
  const Ids ids;
  constexpr int kFrames = 48000;
  ModuleRig rig = ModuleRig::of<Compare>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  rig.set_inlet(ids.in_a, sine_lanes(16, kFrames, 440.0, kSr));
  rig.set_inlet(ids.in_b, const_lanes(16, kFrames, 0.0f));
  rig.set_param(ids.model, const_lanes(16, kFrames, 0.0f));
  rig.set_param(ids.value, const_lanes(16, kFrames, 0.0f));
  rig.set_param(ids.width, const_lanes(16, kFrames, 0.25f));
  check_bench_budget(rig, 1.0, "compare");
}
