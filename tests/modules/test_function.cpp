// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/testing/module_rig.h>

#include <cmath>
#include <vector>

#include "block_checks.h"
#include "function/function.h"
#include "module_checks.h"

using namespace pmot::block_checks;
using namespace pmot::module_checks;
using pmo::function_block::Function;
using pmo::function_block::FunctionScalar;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;
constexpr double kPi = 3.1415926535897932384626433832795;

struct Ids {
  int in = find_inlet<Function>("in");
  int out = find_outlet<Function>("out");
  int model = find_param<Function>("model");
};

template <class M = Function>
RigResult run_function(const Ids& ids, const LaneSignals& in, const LaneSignals& model, int lanes,
                       int block = kBlock) {
  ModuleRig rig =
      ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block, .sample_rate = kSr, .seed = 101});
  rig.set_inlet(ids.in, in);
  rig.set_param(ids.model, model);
  return rig.run(int(in[0].size()));
}

double ref_function(int model, float raw_x) {
  const double x = double(finite_ref_f(raw_x));
  switch (model) {
    case 0:
      return finite_ref(std::fabs(x));
    case 1:
      if (x == 0.0) return 0.0;
      return finite_ref((x < 0.0 ? -1.0 : 1.0) * std::sqrt(std::fabs(x)));
    case 2:
      return x >= 20.0 ? 1.0e6 : finite_ref(std::exp2(x));
    case 3:
      return x <= 0.0 ? 0.0 : finite_ref(std::log2(x));
    case 4: {
      const double turn = x - std::floor(x + 0.5);
      return finite_ref(std::sin(2.0 * kPi * turn));
    }
    case 5: {
      const double turn = x - std::floor(x + 0.5);
      return finite_ref(std::cos(2.0 * kPi * turn));
    }
    case 6:
      return finite_ref(std::atan(x) * (2.0 / kPi));
    case 7:
      return finite_ref(std::tanh(x));
    case 8:
      return finite_ref(std::fabs(x) >= 8388608.0 ? x : std::floor(x + 0.5));
    case 9:
      return x > 0.0 ? 1.0 : (x < 0.0 ? -1.0 : 0.0);
    default:
      return 0.0;
  }
}

}

TEST_CASE("function: ports, group, Parameter ranges, defaults and Choices match spec") {
  const Ids ids;
  CHECK(std::string(Function::info.type) == "function");
  CHECK(std::string(Function::info.group) == "Math");
  CHECK(Function::info.inlets.size() == 1);
  CHECK(Function::info.outlets.size() == 1);
  CHECK(Function::info.params.size() == 1);
  CHECK(std::string(Function::info.inlets[size_t(ids.in)].label) == "In");
  CHECK(std::string(Function::info.outlets[size_t(ids.out)].label) == "Out");

  const auto& model = Function::info.params[size_t(ids.model)];
  check_choice_options(model, {"Absolute", "Square Root", "Exponential", "Logarithm", "Sine",
                               "Cosine", "Arctangent", "Tanh", "Round", "Sign"});
  CHECK(model.def == 0.0f);
}

TEST_CASE("function: every Model matches double-precision reference across representative inputs") {
  const Ids ids;
  const std::vector<float> vals = {
      -1000.0f, -16.0f, -4.0f, -2.5f, -1.5f, -1.0f, -0.5f, -0.25f,
      -0.01f, 0.0f, 0.01f, 0.25f, 0.5f, 1.5f, 4.0f, 16.0f,
      100.0f, 1000.0f, -100.0f, -0.75f, 0.75f, -10.0f, 10.0f, 2.0f,
      -2.0f, 8.0f, -8.0f, 19.0f, 20.0f, -126.0f, -200.0f, 1.0e6f};
  const int frames = int(vals.size());
  for (int m = 0; m < 10; ++m) {
    const RigResult r = run_function(ids, {vals}, const_lanes(1, frames, float(m)), 1);
    require_finite_bounded(r);
    for (int i = 0; i < frames; ++i) {
      const float x = vals[size_t(i)];
      const float act = r.outlets[size_t(ids.out)][0][size_t(i)];
      const double exp = ref_function(m, x);
      CAPTURE(m);
      CAPTURE(i);
      CAPTURE(x);
      if (m == 0 || m == 8 || m == 9) {
        CHECK(act == float(exp));
      } else if (m == 1) {
        require_close_rel(act, exp, 1e-6, 1e-7);
      } else if (m == 2) {
        require_close_rel(act, exp, 1e-5, 1e-37);
      } else if (m == 3) {
        if (x <= 0.0f)
          CHECK(act == 0.0f);
        else
          require_close_rel(act, exp, 1e-5, 1e-5);
      } else if (m == 4 || m == 5) {
        require_close_abs(act, exp, 2e-5);
      } else if (m == 6) {
        require_close_abs(act, exp, 2e-6);
        CHECK(act >= -1.0f);
        CHECK(act <= 1.0f);
      } else if (m == 7) {
        require_close_abs(act, exp, 2e-5);
      }
    }
  }
}

TEST_CASE("function: edge cases for Square Root, Exponential, Logarithm, Trig, Arctangent, Round and Sign") {
  const Ids ids;
  constexpr int kFrames = 16;

  SUBCASE("Square Root preserves sign and maps 0 to 0") {
    const std::vector<float> vals = {-9.0f, -4.0f, -1.0f, -0.25f, -0.0f, 0.0f, 0.25f, 1.0f,
                                     4.0f, 9.0f, -1.0e6f, 1.0e6f, -16.0f, 16.0f, -2.0f, 2.0f};
    const RigResult r = run_function(ids, {vals}, const_lanes(1, kFrames, 1.0f), 1);
    CHECK(r.outlets[size_t(ids.out)][0][0] == -3.0f);
    CHECK(r.outlets[size_t(ids.out)][0][3] == -0.5f);
    CHECK(r.outlets[size_t(ids.out)][0][4] == 0.0f);
    CHECK(r.outlets[size_t(ids.out)][0][5] == 0.0f);
    CHECK(r.outlets[size_t(ids.out)][0][6] == 0.5f);
    CHECK(r.outlets[size_t(ids.out)][0][9] == 3.0f);
    CHECK(r.outlets[size_t(ids.out)][0][10] == -1000.0f);
    CHECK(r.outlets[size_t(ids.out)][0][11] == 1000.0f);
  }

  SUBCASE("Exponential and Logarithm undo each other") {
    const std::vector<float> exp_in = {-12.0f, -8.0f, -3.5f, -1.0f, -0.25f, 0.0f, 0.25f, 0.5f,
                                       1.0f, 2.5f, 4.0f, 8.0f, 12.0f, 15.0f, 18.0f, 19.5f};
    const RigResult e = run_function(ids, {exp_in}, const_lanes(1, kFrames, 2.0f), 1);
    const RigResult le =
        run_function(ids, e.outlets[size_t(ids.out)], const_lanes(1, kFrames, 3.0f), 1);
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(i);
      require_close_abs(le.outlets[size_t(ids.out)][0][size_t(i)], double(exp_in[size_t(i)]), 2e-4);
    }

    const std::vector<float> log_in = {1e-5f, 1e-4f, 0.001f, 0.01f, 0.1f, 0.25f, 0.5f, 1.0f,
                                       1.5f, 2.0f, 4.0f, 10.0f, 100.0f, 1000.0f, 1e4f, 5e5f};
    const RigResult lg = run_function(ids, {log_in}, const_lanes(1, kFrames, 3.0f), 1);
    const RigResult el =
        run_function(ids, lg.outlets[size_t(ids.out)], const_lanes(1, kFrames, 2.0f), 1);
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(i);
      require_close_rel(el.outlets[size_t(ids.out)][0][size_t(i)], double(log_in[size_t(i)]), 5e-5, 1e-7);
    }

    const std::vector<float> nonpos = {-1e6f, -10.0f, -1.0f, -1e-20f, -0.0f, 0.0f, -0.5f, -2.0f,
                                       -3.0f, -4.0f, -5.0f, -6.0f, -7.0f, -8.0f, -9.0f, -100.0f};
    const RigResult lz = run_function(ids, {nonpos}, const_lanes(1, kFrames, 3.0f), 1);
    for (int i = 0; i < kFrames; ++i) CHECK(lz.outlets[size_t(ids.out)][0][size_t(i)] == 0.0f);
  }

  SUBCASE("Sine and Cosine take turns and stay accurate for large turn counts") {
    const std::vector<float> turns = {0.0f, 0.25f, 0.5f, 0.75f, 1.0f, -0.25f, -0.5f, -0.75f,
                                      1000.0f, 1000.25f, 1000.5f, 1000.75f,
                                      -10000.25f, -10000.5f, 999999.75f, -1000000.0f};
    const RigResult rs = run_function(ids, {turns}, const_lanes(1, kFrames, 4.0f), 1);
    const RigResult rc = run_function(ids, {turns}, const_lanes(1, kFrames, 5.0f), 1);
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(i);
      require_close_abs(rs.outlets[size_t(ids.out)][0][size_t(i)], ref_function(4, turns[size_t(i)]), 2e-6);
      require_close_abs(rc.outlets[size_t(ids.out)][0][size_t(i)], ref_function(5, turns[size_t(i)]), 2e-6);
    }
  }

  SUBCASE("Arctangent stays within 2e-6 and inside [-1, 1] across wide range") {
    std::vector<float> xs(size_t(256), 0.0f);
    for (int i = 0; i < 128; ++i) {
      const double mag = std::pow(10.0, -5.0 + 11.0 * double(i) / 127.0);
      xs[size_t(i)] = float(-mag);
      xs[size_t(255 - i)] = float(mag);
    }
    const RigResult r = run_function(ids, {xs}, const_lanes(1, 256, 6.0f), 1);
    for (int i = 0; i < 256; ++i) {
      const float act = r.outlets[size_t(ids.out)][0][size_t(i)];
      CAPTURE(i);
      CHECK(act >= -1.0f);
      CHECK(act <= 1.0f);
      require_close_abs(act, ref_function(6, xs[size_t(i)]), 2e-6);
    }
    const RigResult rz = run_function(ids, const_lanes(1, kFrames, 0.0f), const_lanes(1, kFrames, 6.0f), 1);
    CHECK(rz.outlets[size_t(ids.out)][0][0] == 0.0f);
    const RigResult rp1 = run_function(ids, const_lanes(1, kFrames, 1.0f), const_lanes(1, kFrames, 6.0f), 1);
    const RigResult rm1 = run_function(ids, const_lanes(1, kFrames, -1.0f), const_lanes(1, kFrames, 6.0f), 1);
    require_close_abs(rp1.outlets[size_t(ids.out)][0][0], 0.5, 2e-6);
    require_close_abs(rm1.outlets[size_t(ids.out)][0][0], -0.5, 2e-6);
  }

  SUBCASE("Round rounds halves upwards and Sign yields -1, 0 or 1") {
    const float below_half = std::nextafter(0.5f, 0.0f);
    const float below_neg_half = std::nextafter(-0.5f, -1.0f);
    const std::vector<float> vals = {
        -2.5f, -1.5f, -0.5f, below_neg_half, -0.0f, 0.0f, below_half, 0.5f,
        1.5f, 2.5f, 999999.5f, -999999.5f, -1e-20f, 1e-20f, 1.0e6f, -1.0e6f};
    const std::vector<float> round_exp = {
        -2.0f, -1.0f, 0.0f, -1.0f, 0.0f, 0.0f, 0.0f, 1.0f,
        2.0f, 3.0f, 1000000.0f, -999999.0f, 0.0f, 0.0f, 1000000.0f, -1000000.0f};
    const std::vector<float> sign_exp = {
        -1.0f, -1.0f, -1.0f, -1.0f, 0.0f, 0.0f, 1.0f, 1.0f,
        1.0f, 1.0f, 1.0f, -1.0f, -1.0f, 1.0f, 1.0f, -1.0f};
    const RigResult rr = run_function(ids, {vals}, const_lanes(1, kFrames, 8.0f), 1);
    const RigResult rs = run_function(ids, {vals}, const_lanes(1, kFrames, 9.0f), 1);
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(i);
      CHECK(rr.outlets[size_t(ids.out)][0][size_t(i)] == round_exp[size_t(i)]);
      CHECK(rs.outlets[size_t(ids.out)][0][size_t(i)] == sign_exp[size_t(i)]);
    }
  }
}

TEST_CASE("function: switching Model across blocks updates immediately") {
  const Ids ids;
  constexpr int kFrames = 160;
  const LaneSignals in = sine_lanes(1, kFrames, 750.0, kSr, 2.5);
  LaneSignals model = const_lanes(1, kFrames, 0.0f);
  for (int m = 0; m < 10; ++m)
    for (int i = m * kBlock; i < (m + 1) * kBlock; ++i) model[0][size_t(i)] = float(m);
  const RigResult r = run_function(ids, in, model, 1);
  require_finite_bounded(r);
  for (int m = 0; m < 10; ++m) {
    for (int i = m * kBlock; i < (m + 1) * kBlock; ++i) {
      const float x = in[0][size_t(i)];
      const float act = r.outlets[size_t(ids.out)][0][size_t(i)];
      const double exp = ref_function(m, x);
      CAPTURE(m);
      CAPTURE(i);
      require_close_rel(act, exp, 5e-5, 2e-5);
    }
  }
}

TEST_CASE("function: bad samples on Inlet stay finite within 1e6 and recover immediately") {
  const Ids ids;
  constexpr int kFrames = 64;
  for (int m = 0; m < 10; ++m) {
    for (float bad : bad_inlet_values()) {
      LaneSignals in = const_lanes(1, kFrames, 0.25f);
      for (int i = 0; i < 16; ++i) in[0][size_t(i)] = bad;
      const RigResult r = run_function(ids, in, const_lanes(1, kFrames, float(m)), 1);
      require_finite_bounded(r);
      const double exp = ref_function(m, 0.25f);
      for (int i = 16; i < kFrames; ++i) {
        CAPTURE(m);
        CAPTURE(i);
        require_close_rel(r.outlets[size_t(ids.out)][0][size_t(i)], exp, 2e-5, 2e-5);
      }
    }
  }
}

TEST_CASE("function: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  const Ids ids;
  constexpr int kFrames = 1024;
  for (int lanes : {1, 4, 5, 16}) {
    const LaneSignals in = random_lane_signals(lanes, kFrames, -20.0f, 20.0f, 6101);
    std::vector<float> models(size_t(lanes), 0.0f);
    for (int l = 0; l < lanes; ++l) models[size_t(l)] = float(l % 10);
    const LaneSignals model = const_per_lane(models, kFrames);
    const RigResult rs = run_function<FunctionScalar>(ids, in, model, lanes);
    const RigResult rv = run_function<Function>(ids, in, model, lanes);
    CAPTURE(lanes);
    require_bit_exact_all(rs, rv);
  }
}

TEST_CASE("function: block sizes 1 and 64 give bit-identical output") {
  const Ids ids;
  constexpr int kFrames = 512;
  const LaneSignals in = random_lane_signals(10, kFrames, -20.0f, 20.0f, 6201);
  const LaneSignals model = const_per_lane({0, 1, 2, 3, 4, 5, 6, 7, 8, 9}, kFrames);
  const RigResult r1 = run_function(ids, in, model, 10, 1);
  const RigResult r64 = run_function(ids, in, model, 10, 64);
  require_bit_exact_all(r1, r64);
}

TEST_CASE("function: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<Function>();
}

TEST_CASE("function: CPU bench at 48 kHz, block 16, 16 Lanes is within budget") {
  const Ids ids;
  constexpr int kFrames = 48000;
  ModuleRig rig = ModuleRig::of<Function>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  rig.set_inlet(ids.in, sine_lanes(16, kFrames, 440.0, kSr, 2.0));
  rig.set_param(ids.model, const_lanes(16, kFrames, 6.0f));
  check_bench_budget(rig, 1.0, "function");
}
