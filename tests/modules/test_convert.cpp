// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/testing/module_rig.h>

#include <cmath>
#include <vector>

#include "block_checks.h"
#include "convert/convert.h"
#include "module_checks.h"

using namespace pmot::block_checks;
using namespace pmot::module_checks;
using pmo::convert::Convert;
using pmo::convert::ConvertScalar;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;

struct Ids {
  int in = find_inlet<Convert>("in");
  int out = find_outlet<Convert>("out");
  int model = find_param<Convert>("model");
};

template <class M = Convert>
RigResult run_convert(const Ids& ids, const LaneSignals& in, const LaneSignals& model, int lanes,
                      int block = kBlock) {
  ModuleRig rig =
      ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block, .sample_rate = kSr, .seed = 102});
  rig.set_inlet(ids.in, in);
  rig.set_param(ids.model, model);
  return rig.run(int(in[0].size()));
}

double ref_convert(int model, float raw_x) {
  const double x = double(finite_ref_f(raw_x));
  switch (model) {
    case 0:
      return finite_ref(440.0 * std::exp2((x - 69.0) / 12.0));
    case 1:
      return x <= 0.0 ? -120.0 : finite_ref(std::max(-120.0, 69.0 + 12.0 * std::log2(x / 440.0)));
    case 2:
      return finite_ref(std::pow(10.0, x / 20.0));
    case 3:
      return x <= 0.0 ? -120.0 : finite_ref(std::max(-120.0, 20.0 * std::log10(x)));
    case 4:
      return finite_ref(std::exp2(x / 12.0));
    case 5:
      return x <= 0.0 ? -120.0 : finite_ref(std::max(-120.0, 12.0 * std::log2(x)));
    default:
      return 0.0;
  }
}

}

TEST_CASE("convert: ports, group, Parameter ranges, defaults and Choices match spec") {
  const Ids ids;
  CHECK(std::string(Convert::info.type) == "convert");
  CHECK(std::string(Convert::info.group) == "Math");
  CHECK(Convert::info.inlets.size() == 1);
  CHECK(Convert::info.outlets.size() == 1);
  CHECK(Convert::info.params.size() == 1);
  CHECK(std::string(Convert::info.inlets[size_t(ids.in)].label) == "In");
  CHECK(std::string(Convert::info.outlets[size_t(ids.out)].label) == "Out");

  const auto& model = Convert::info.params[size_t(ids.model)];
  check_choice_options(model, {"Note to Hz", "Hz to Note", "dB to Gain", "Gain to dB",
                               "Semitones to Ratio", "Ratio to Semitones"});
  CHECK(model.def == 0.0f);
}

TEST_CASE("convert: every Model matches double-precision reference and anchor values") {
  const Ids ids;
  constexpr int kFrames = 16;

  SUBCASE("Note to Hz") {
    const std::vector<float> notes = {0.0f, 21.0f, 33.0f, 45.0f, 57.0f, 60.0f, 69.0f, 81.0f,
                                      93.0f, 105.0f, 127.0f, 69.5f, 57.25f, 200.0f, -20.0f, 1000.0f};
    const RigResult r = run_convert(ids, {notes}, const_lanes(1, kFrames, 0.0f), 1);
    require_finite_bounded(r);
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(i);
      require_close_rel(r.outlets[size_t(ids.out)][0][size_t(i)], ref_convert(0, notes[size_t(i)]), 2e-5, 1e-6);
    }
    require_close_abs(r.outlets[size_t(ids.out)][0][6], 440.0, 1e-3);
    CHECK(r.outlets[size_t(ids.out)][0][15] == 1.0e6f);
  }

  SUBCASE("Hz to Note never goes below -120 and gives -120 at or below 0") {
    const std::vector<float> hz = {-100.0f, -1.0f, -0.0f, 0.0f, 1e-9f, 0.001f, 0.007f, 27.5f,
                                   55.0f, 110.0f, 220.0f, 440.0f, 880.0f, 1760.0f, 12543.854f, 20000.0f};
    const RigResult r = run_convert(ids, {hz}, const_lanes(1, kFrames, 1.0f), 1);
    require_finite_bounded(r);
    for (int i = 0; i < 7; ++i) CHECK(r.outlets[size_t(ids.out)][0][size_t(i)] == -120.0f);
    for (int i = 7; i < kFrames; ++i) {
      CAPTURE(i);
      const float act = r.outlets[size_t(ids.out)][0][size_t(i)];
      CHECK(act >= -120.0f);
      require_close_abs(act, ref_convert(1, hz[size_t(i)]), 1e-4);
    }
    require_close_abs(r.outlets[size_t(ids.out)][0][11], 69.0, 1e-4);
  }

  SUBCASE("dB to Gain") {
    const std::vector<float> dbs = {-120.0f, -100.0f, -60.0f, -40.0f, -20.0f, -6.0f, -3.0f, 0.0f,
                                    3.0f, 6.0f, 20.0f, 40.0f, 60.0f, 120.0f, 200.0f, -200.0f};
    const RigResult r = run_convert(ids, {dbs}, const_lanes(1, kFrames, 2.0f), 1);
    require_finite_bounded(r);
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(i);
      require_close_rel(r.outlets[size_t(ids.out)][0][size_t(i)], ref_convert(2, dbs[size_t(i)]), 2e-5, 1e-7);
    }
    require_close_abs(r.outlets[size_t(ids.out)][0][7], 1.0, 1e-6);
    CHECK(r.outlets[size_t(ids.out)][0][14] == 1.0e6f);
  }

  SUBCASE("Gain to dB never goes below -120 dB") {
    const std::vector<float> gains = {-10.0f, -0.0f, 0.0f, 1e-9f, 1e-7f, 1e-6f, 1e-5f, 0.001f,
                                      0.01f, 0.1f, 0.5f, 1.0f, 2.0f, 10.0f, 100.0f, 1.0e6f};
    const RigResult r = run_convert(ids, {gains}, const_lanes(1, kFrames, 3.0f), 1);
    require_finite_bounded(r);
    for (int i = 0; i < 5; ++i) CHECK(r.outlets[size_t(ids.out)][0][size_t(i)] == -120.0f);
    CHECK(r.outlets[size_t(ids.out)][0][5] >= -120.0f);
    require_close_abs(r.outlets[size_t(ids.out)][0][5], -120.0, 5e-4);
    for (int i = 6; i < kFrames; ++i) {
      CAPTURE(i);
      require_close_abs(r.outlets[size_t(ids.out)][0][size_t(i)], ref_convert(3, gains[size_t(i)]), 5e-4);
      CHECK(r.outlets[size_t(ids.out)][0][size_t(i)] >= -120.0f);
    }
  }

  SUBCASE("Semitones to Ratio") {
    const std::vector<float> sts = {-60.0f, -36.0f, -24.0f, -12.0f, -7.0f, -1.0f, 0.0f, 1.0f,
                                    7.0f, 12.0f, 24.0f, 36.0f, 60.0f, 120.0f, 300.0f, -120.0f};
    const RigResult r = run_convert(ids, {sts}, const_lanes(1, kFrames, 4.0f), 1);
    require_finite_bounded(r);
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(i);
      require_close_rel(r.outlets[size_t(ids.out)][0][size_t(i)], ref_convert(4, sts[size_t(i)]), 2e-5, 1e-7);
    }
    require_close_abs(r.outlets[size_t(ids.out)][0][6], 1.0, 1e-6);
    require_close_abs(r.outlets[size_t(ids.out)][0][9], 2.0, 1e-5);
    require_close_abs(r.outlets[size_t(ids.out)][0][3], 0.5, 1e-5);
    CHECK(r.outlets[size_t(ids.out)][0][14] == 1.0e6f);
  }

  SUBCASE("Ratio to Semitones never goes below -120 and gives -120 at or below 0") {
    const std::vector<float> ratios = {-5.0f, -0.01f, -0.0f, 0.0f, 1e-9f, 1e-6f, 0.0005f, 0.03125f,
                                       0.25f, 0.5f, 1.0f, 1.5f, 2.0f, 8.0f, 32.0f, 1.0e6f};
    const RigResult r = run_convert(ids, {ratios}, const_lanes(1, kFrames, 5.0f), 1);
    require_finite_bounded(r);
    for (int i = 0; i < 7; ++i) CHECK(r.outlets[size_t(ids.out)][0][size_t(i)] == -120.0f);
    for (int i = 7; i < kFrames; ++i) {
      CAPTURE(i);
      const float act = r.outlets[size_t(ids.out)][0][size_t(i)];
      CHECK(act >= -120.0f);
      require_close_abs(act, ref_convert(5, ratios[size_t(i)]), 1e-4);
    }
  }

  SUBCASE("all three logarithms reach -120 smoothly with no jump on the way to 0") {
    constexpr int kSteps = 64;
    std::vector<float> xs(size_t(kSteps), 0.0f);
    for (int i = 0; i < kSteps - 1; ++i)
      xs[size_t(i)] = float(std::pow(10.0, 1.0 - 11.0 * double(i) / double(kSteps - 2)));
    xs[size_t(kSteps - 1)] = 0.0f;
    for (int m : {1, 3, 5}) {
      const RigResult r = run_convert(ids, {xs}, const_lanes(1, kSteps, float(m)), 1);
      const auto& out = r.outlets[size_t(ids.out)][0];
      CHECK(out[size_t(kSteps - 1)] == -120.0f);
      for (int i = 0; i < kSteps; ++i) {
        CAPTURE(m);
        CAPTURE(i);
        CHECK(out[size_t(i)] >= -120.0f);
        if (i > 0) CHECK(out[size_t(i)] <= out[size_t(i - 1)] + 1e-4f);
        require_close_abs(out[size_t(i)], ref_convert(m, xs[size_t(i)]), 5e-4);
      }
      CHECK(out[size_t(kSteps - 2)] == -120.0f);
    }
  }
}

TEST_CASE("convert: round trips meet spec tolerances across full ranges") {
  const Ids ids;
  constexpr int kFrames = 256;

  SUBCASE("Note -> Hz -> Note within 0.01 semitone for 0 .. 127") {
    std::vector<float> notes(size_t(kFrames), 0.0f);
    for (int i = 0; i < kFrames; ++i) notes[size_t(i)] = float(127.0 * double(i) / double(kFrames - 1));
    const RigResult hz = run_convert(ids, {notes}, const_lanes(1, kFrames, 0.0f), 1);
    const RigResult back = run_convert(ids, hz.outlets[size_t(ids.out)], const_lanes(1, kFrames, 1.0f), 1);
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(i);
      require_close_abs(back.outlets[size_t(ids.out)][0][size_t(i)], double(notes[size_t(i)]), 0.01);
    }
  }

  SUBCASE("dB -> Gain -> dB within 0.001 dB for -100 .. 40 dB") {
    std::vector<float> dbs(size_t(kFrames), 0.0f);
    for (int i = 0; i < kFrames; ++i) dbs[size_t(i)] = float(-100.0 + 140.0 * double(i) / double(kFrames - 1));
    const RigResult gain = run_convert(ids, {dbs}, const_lanes(1, kFrames, 2.0f), 1);
    const RigResult back = run_convert(ids, gain.outlets[size_t(ids.out)], const_lanes(1, kFrames, 3.0f), 1);
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(i);
      require_close_abs(back.outlets[size_t(ids.out)][0][size_t(i)], double(dbs[size_t(i)]), 0.001);
    }
  }

  SUBCASE("Semitones -> Ratio -> Semitones within 0.01 semitone for -60 .. 60") {
    std::vector<float> sts(size_t(kFrames), 0.0f);
    for (int i = 0; i < kFrames; ++i) sts[size_t(i)] = float(-60.0 + 120.0 * double(i) / double(kFrames - 1));
    const RigResult ratio = run_convert(ids, {sts}, const_lanes(1, kFrames, 4.0f), 1);
    const RigResult back = run_convert(ids, ratio.outlets[size_t(ids.out)], const_lanes(1, kFrames, 5.0f), 1);
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(i);
      require_close_abs(back.outlets[size_t(ids.out)][0][size_t(i)], double(sts[size_t(i)]), 0.01);
    }
  }
}

TEST_CASE("convert: switching Model across blocks updates immediately") {
  const Ids ids;
  constexpr int kFrames = 96;
  const LaneSignals in = const_lanes(1, kFrames, 2.0f);
  LaneSignals model = const_lanes(1, kFrames, 0.0f);
  for (int m = 0; m < 6; ++m)
    for (int i = m * kBlock; i < (m + 1) * kBlock; ++i) model[0][size_t(i)] = float(m);
  const RigResult r = run_convert(ids, in, model, 1);
  for (int m = 0; m < 6; ++m) {
    const double exp = ref_convert(m, 2.0f);
    for (int i = m * kBlock; i < (m + 1) * kBlock; ++i) {
      CAPTURE(m);
      CAPTURE(i);
      require_close_rel(r.outlets[size_t(ids.out)][0][size_t(i)], exp, 2e-5, 2e-4);
    }
  }
}

TEST_CASE("convert: bad samples on Inlet stay finite within 1e6 and recover immediately") {
  const Ids ids;
  constexpr int kFrames = 64;
  for (int m = 0; m < 6; ++m) {
    for (float bad : bad_inlet_values()) {
      LaneSignals in = const_lanes(1, kFrames, 2.0f);
      for (int i = 0; i < 16; ++i) in[0][size_t(i)] = bad;
      const RigResult r = run_convert(ids, in, const_lanes(1, kFrames, float(m)), 1);
      require_finite_bounded(r);
      const double exp = ref_convert(m, 2.0f);
      for (int i = 16; i < kFrames; ++i) {
        CAPTURE(m);
        CAPTURE(i);
        require_close_rel(r.outlets[size_t(ids.out)][0][size_t(i)], exp, 2e-5, 2e-4);
      }
    }
  }
}

TEST_CASE("convert: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  const Ids ids;
  constexpr int kFrames = 1024;
  for (int lanes : {1, 4, 5, 16}) {
    const LaneSignals in = random_lane_signals(lanes, kFrames, -20.0f, 120.0f, 6301);
    std::vector<float> models(size_t(lanes), 0.0f);
    for (int l = 0; l < lanes; ++l) models[size_t(l)] = float(l % 6);
    const LaneSignals model = const_per_lane(models, kFrames);
    const RigResult rs = run_convert<ConvertScalar>(ids, in, model, lanes);
    const RigResult rv = run_convert<Convert>(ids, in, model, lanes);
    CAPTURE(lanes);
    require_bit_exact_all(rs, rv);
  }
}

TEST_CASE("convert: block sizes 1 and 64 give bit-identical output") {
  const Ids ids;
  constexpr int kFrames = 512;
  const LaneSignals in = random_lane_signals(6, kFrames, -10.0f, 120.0f, 6401);
  const LaneSignals model = const_per_lane({0, 1, 2, 3, 4, 5}, kFrames);
  const RigResult r1 = run_convert(ids, in, model, 6, 1);
  const RigResult r64 = run_convert(ids, in, model, 6, 64);
  require_bit_exact_all(r1, r64);
}

TEST_CASE("convert: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<Convert>();
}

TEST_CASE("convert: CPU bench at 48 kHz, block 16, 16 Lanes is within budget") {
  const Ids ids;
  constexpr int kFrames = 48000;
  ModuleRig rig = ModuleRig::of<Convert>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  rig.set_inlet(ids.in, sweep_lanes(16, kFrames, 24.0f, 96.0f));
  rig.set_param(ids.model, const_lanes(16, kFrames, 0.0f));
  check_bench_budget(rig, 1.0, "convert");
}
