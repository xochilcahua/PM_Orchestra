// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/testing/module_rig.h>

#include <cmath>
#include <string>
#include <vector>

#include "block_checks.h"
#include "module_checks.h"
#include "route/route.h"

using namespace pmot::block_checks;
using namespace pmot::module_checks;
using pmo::route::Route;
using pmo::route::RouteScalar;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;

struct Ids {
  int in = find_inlet<Route>("in");
  int out[8] = {
      find_outlet<Route>("out1"), find_outlet<Route>("out2"),
      find_outlet<Route>("out3"), find_outlet<Route>("out4"),
      find_outlet<Route>("out5"), find_outlet<Route>("out6"),
      find_outlet<Route>("out7"), find_outlet<Route>("out8"),
  };
  int select = find_param<Route>("select");
  int model = find_param<Route>("model");
};

template <class M = Route>
RigResult run_route(const Ids& ids, const LaneSignals& in, const LaneSignals& select,
                    const LaneSignals& model, int lanes, int block = kBlock) {
  ModuleRig rig =
      ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block, .sample_rate = kSr, .seed = 108});
  rig.set_inlet(ids.in, in);
  rig.set_param(ids.select, select);
  rig.set_param(ids.model, model);
  return rig.run(int(in[0].size()));
}

void ref_route(int model, float raw_in, float sel, double (&exp)[8]) {
  for (int k = 0; k < 8; ++k) exp[k] = 0.0;
  const double x = double(finite_ref_f(raw_in));
  double s = double(sel);
  if (s < 1.0) s = 1.0;
  if (s > 8.0) s = 8.0;
  if (model == 0) {
    int idx = int(std::floor(s + 0.5)) - 1;
    if (idx < 0) idx = 0;
    if (idx > 7) idx = 7;
    exp[idx] = x;
    return;
  }
  const int lo = int(std::floor(s)) - 1;
  const int i0 = lo < 0 ? 0 : (lo > 7 ? 7 : lo);
  const int i1 = i0 < 7 ? i0 + 1 : 7;
  const double f = s - double(i0 + 1);
  if (i0 == i1) {
    exp[i0] = x;
  } else {
    exp[i0] = finite_ref(x * (1.0 - f));
    exp[i1] = finite_ref(x * f);
  }
}

}

TEST_CASE("route: ports, group, Parameter ranges, defaults, Curves and Choices match spec") {
  const Ids ids;
  CHECK(std::string(Route::info.type) == "route");
  CHECK(std::string(Route::info.group) == "Logic");
  CHECK(Route::info.inlets.size() == 1);
  CHECK(Route::info.outlets.size() == 8);
  CHECK(Route::info.params.size() == 2);
  CHECK(std::string(Route::info.inlets[size_t(ids.in)].label) == "In");
  for (int k = 0; k < 8; ++k)
    CHECK(std::string(Route::info.outlets[size_t(ids.out[k])].label) == std::to_string(k + 1));

  const auto& sel = Route::info.params[size_t(ids.select)];
  CHECK(std::string(sel.label) == "Route");
  CHECK(sel.min == 1.0f);
  CHECK(sel.max == 8.0f);
  CHECK(sel.def == 1.0f);
  CHECK(sel.unit == pmo::Unit::Plain);
  CHECK(sel.curve == pmo::Curve::linear());

  const auto& model = Route::info.params[size_t(ids.model)];
  check_choice_options(model, {"Step", "Blend"});
  CHECK(std::string(model.label) == "Between");
  CHECK(model.def == 0.0f);
}

TEST_CASE("route: Step sends to nearest Outlet and Blend splits linearly so sum equals input") {
  const Ids ids;
  constexpr int kFrames = 16;
  const LaneSignals in = const_lanes(1, kFrames, 4.0f);
  const float below_1_5 = std::nextafter(1.5f, 1.0f);
  const float below_7_5 = std::nextafter(7.5f, 7.0f);
  const std::vector<float> sels = {1.0f, below_1_5, 1.5f, 2.0f, 2.25f, 3.0f, 4.0f, 5.0f,
                                   6.0f, 7.0f, below_7_5, 7.5f, 7.9f, 8.0f, 4.75f, 1.25f};
  for (int m : {0, 1}) {
    const RigResult r = run_route(ids, in, {sels}, const_lanes(1, kFrames, float(m)), 1);
    for (int i = 0; i < kFrames; ++i) {
      double exp[8];
      ref_route(m, in[0][size_t(i)], sels[size_t(i)], exp);
      double sum = 0.0;
      for (int k = 0; k < 8; ++k) {
        const float act = r.outlets[size_t(ids.out[k])][0][size_t(i)];
        sum += double(act);
        CAPTURE(m);
        CAPTURE(i);
        CAPTURE(k);
        if (m == 0)
          CHECK(pmot::bits(act) == pmot::bits(float(exp[k])));
        else
          require_close_abs(act, exp[k], 1e-5);
      }
      CAPTURE(m);
      CAPTURE(i);
      require_close_abs(float(sum), 4.0, 1e-5);
    }
  }
  const RigResult rb = run_route(ids, in, {sels}, const_lanes(1, kFrames, 1.0f), 1);
  require_close_abs(rb.outlets[size_t(ids.out[1])][0][4], 3.0, 1e-5);
  require_close_abs(rb.outlets[size_t(ids.out[2])][0][4], 1.0, 1e-5);
  CHECK(pmot::bits(rb.outlets[size_t(ids.out[7])][0][13]) == pmot::bits(4.0f));
}

TEST_CASE("route: audio-rate movement of Route matches reference and conserves sum") {
  const Ids ids;
  constexpr int kFrames = 256;
  const LaneSignals in = sine_lanes(1, kFrames, 370.0, kSr, 3.0);
  const LaneSignals sel = sweep_lanes(1, kFrames, 1.0f, 8.0f);
  for (int m : {0, 1}) {
    const RigResult r = run_route(ids, in, sel, const_lanes(1, kFrames, float(m)), 1);
    require_finite_bounded(r, 3.01);
    for (int i = 0; i < kFrames; ++i) {
      double exp[8];
      ref_route(m, in[0][size_t(i)], sel[0][size_t(i)], exp);
      double sum = 0.0;
      for (int k = 0; k < 8; ++k) {
        const float act = r.outlets[size_t(ids.out[k])][0][size_t(i)];
        sum += double(act);
        CAPTURE(m);
        CAPTURE(i);
        CAPTURE(k);
        if (m == 0)
          CHECK(pmot::bits(act) == pmot::bits(float(exp[k])));
        else
          require_close_abs(act, exp[k], 1e-5);
      }
      require_close_abs(float(sum), double(in[0][size_t(i)]), 1e-5);
    }
  }
}

TEST_CASE("route: bad samples on Inlet stay finite within 1e6 and recover immediately") {
  const Ids ids;
  constexpr int kFrames = 64;
  for (int m : {0, 1}) {
    for (float bad : bad_inlet_values()) {
      LaneSignals in = const_lanes(1, kFrames, 2.0f);
      for (int i = 0; i < 16; ++i) in[0][size_t(i)] = bad;
      const RigResult r = run_route(ids, in, const_lanes(1, kFrames, 3.5f),
                                    const_lanes(1, kFrames, float(m)), 1);
      require_finite_bounded(r);
      double exp[8];
      ref_route(m, 2.0f, 3.5f, exp);
      for (int i = 16; i < kFrames; ++i) {
        for (int k = 0; k < 8; ++k) {
          CAPTURE(m);
          CAPTURE(i);
          CAPTURE(k);
          CHECK(r.outlets[size_t(ids.out[k])][0][size_t(i)] == float(exp[k]));
        }
      }
    }
  }
}

TEST_CASE("route: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  const Ids ids;
  constexpr int kFrames = 1024;
  for (int lanes : {1, 4, 5, 16}) {
    const LaneSignals in = random_lane_signals(lanes, kFrames, -10.0f, 10.0f, 8501);
    const LaneSignals sel = random_lane_signals(lanes, kFrames, 1.0f, 8.0f, 8502);
    std::vector<float> models(size_t(lanes), 0.0f);
    for (int l = 0; l < lanes; ++l) models[size_t(l)] = float(l % 2);
    const RigResult rs = run_route<RouteScalar>(ids, in, sel, const_per_lane(models, kFrames), lanes);
    const RigResult rv = run_route<Route>(ids, in, sel, const_per_lane(models, kFrames), lanes);
    CAPTURE(lanes);
    require_bit_exact_all(rs, rv);
  }
}

TEST_CASE("route: block sizes 1 and 64 give bit-identical output") {
  const Ids ids;
  constexpr int kFrames = 512;
  const LaneSignals in = random_lane_signals(4, kFrames, -5.0f, 5.0f, 8601);
  const LaneSignals sel = random_lane_signals(4, kFrames, 1.0f, 8.0f, 8602);
  const LaneSignals model = const_per_lane({0, 1, 0, 1}, kFrames);
  const RigResult r1 = run_route(ids, in, sel, model, 4, 1);
  const RigResult r64 = run_route(ids, in, sel, model, 4, 64);
  require_bit_exact_all(r1, r64);
}

TEST_CASE("route: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<Route>();
}

TEST_CASE("route: CPU bench at 48 kHz, block 16, 16 Lanes is within budget") {
  const Ids ids;
  constexpr int kFrames = 48000;
  ModuleRig rig = ModuleRig::of<Route>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  rig.set_inlet(ids.in, sine_lanes(16, kFrames, 220.0, kSr));
  rig.set_param(ids.select, sweep_lanes(16, kFrames, 1.0f, 8.0f));
  rig.set_param(ids.model, const_lanes(16, kFrames, 1.0f));
  check_bench_budget(rig, 1.0, "route");
}
