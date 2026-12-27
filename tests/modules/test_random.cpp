// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <cmath>
#include <vector>

#include "block_checks.h"
#include "module_checks.h"
#include "random/random.h"

using namespace pmot::block_checks;
using namespace pmot::module_checks;
using pmo::random_block::Random;
using pmo::random_block::RandomScalar;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;

struct Ids {
  int clock = find_inlet<Random>("clock");
  int reset = find_inlet<Random>("reset");
  int out = find_outlet<Random>("out");
  int model = find_param<Random>("model");
  int rate = find_param<Random>("rate");
  int amount = find_param<Random>("amount");
  int length = find_param<Random>("length");
  int change = find_param<Random>("change");
};

template <class M = Random>
RigResult run_random(const Ids& ids, const LaneSignals& clock, const LaneSignals& reset,
                     const LaneSignals& model, const LaneSignals& rate,
                     const LaneSignals& amount, const LaneSignals& length,
                     const LaneSignals& change, int lanes, int block = kBlock, float sr = kSr,
                     bool connect_clock = true, bool connect_reset = true, uint64_t seed = 201) {
  ModuleRig rig =
      ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block, .sample_rate = sr, .seed = seed});
  if (connect_clock) rig.set_inlet(ids.clock, clock);
  if (connect_reset) rig.set_inlet(ids.reset, reset);
  rig.set_param(ids.model, model);
  rig.set_param(ids.rate, rate);
  rig.set_param(ids.amount, amount);
  rig.set_param(ids.length, length);
  rig.set_param(ids.change, change);
  return rig.run(int(model[0].size()));
}

LaneSignals pulse_train(int lanes, int frames, int period, int offset = 0) {
  LaneSignals s(size_t(lanes), std::vector<float>(size_t(frames), 0.0f));
  for (int l = 0; l < lanes; ++l)
    for (int i = offset; i < frames; i += period) s[size_t(l)][size_t(i)] = 1.0f;
  return s;
}

double mean_of(const std::vector<float>& v) {
  double sum = 0.0;
  for (float x : v) sum += double(x);
  return sum / double(v.size());
}

double stddev_of(const std::vector<float>& v, double mean) {
  double sum = 0.0;
  for (float x : v) {
    const double d = double(x) - mean;
    sum += d * d;
  }
  return std::sqrt(sum / double(v.size()));
}

}

TEST_CASE("random: ports, group, Parameter ranges, defaults, Curves and Choices match spec") {
  const Ids ids;
  CHECK(std::string(Random::info.type) == "random");
  CHECK(std::string(Random::info.group) == "Modulation");
  CHECK(Random::info.inlets.size() == 2);
  CHECK(Random::info.outlets.size() == 1);
  CHECK(Random::info.params.size() == 5);
  CHECK(std::string(Random::info.inlets[size_t(ids.clock)].label) == "Clock");
  CHECK(std::string(Random::info.inlets[size_t(ids.reset)].label) == "Reset");
  CHECK(std::string(Random::info.outlets[size_t(ids.out)].label) == "Out");

  const auto& model = Random::info.params[size_t(ids.model)];
  check_choice_options(model, {"Stepped", "Smooth", "Walk", "Pattern"});
  CHECK(model.def == 0.0f);

  const auto& rate = Random::info.params[size_t(ids.rate)];
  CHECK(std::string(rate.label) == "Rate");
  CHECK(rate.min == doctest::Approx(0.01));
  CHECK(rate.max == 200.0f);
  CHECK(rate.def == 2.0f);
  CHECK(rate.unit == pmo::Unit::Hertz);
  CHECK(rate.curve == pmo::Curve::logarithmic());

  const auto& amount = Random::info.params[size_t(ids.amount)];
  CHECK(std::string(amount.label) == "Amount");
  CHECK(amount.min == 0.0f);
  CHECK(amount.max == 1.0f);
  CHECK(amount.def == 1.0f);
  CHECK(amount.curve == pmo::Curve::linear());

  const auto& length = Random::info.params[size_t(ids.length)];
  CHECK(std::string(length.label) == "Length");
  CHECK(length.min == 1.0f);
  CHECK(length.max == 32.0f);
  CHECK(length.def == 8.0f);
  CHECK(length.curve == pmo::Curve::linear());

  const auto& change = Random::info.params[size_t(ids.change)];
  CHECK(std::string(change.label) == "Change");
  CHECK(change.min == 0.0f);
  CHECK(change.max == 1.0f);
  CHECK(change.def == 0.0f);
  CHECK(change.curve == pmo::Curve::linear());
}

TEST_CASE("random: connected Clock ignores Rate, unconnected Clock uses Rate and starts at frame 0") {
  const Ids ids;
  constexpr int kFrames = 1024;
  const LaneSignals clk = pulse_train(1, kFrames, 64, 4);
  const LaneSignals zero = const_lanes(1, kFrames, 0.0f);
  const LaneSignals one = const_lanes(1, kFrames, 1.0f);
  const LaneSignals len = const_lanes(1, kFrames, 8.0f);

  for (int m = 0; m < 4; ++m) {
    const LaneSignals model = const_lanes(1, kFrames, float(m));
    const RigResult r_slow = run_random(ids, clk, zero, model, const_lanes(1, kFrames, 0.05f),
                                        one, len, zero, 1, kBlock, kSr, true, false, 303);
    const RigResult r_fast = run_random(ids, clk, zero, model, const_lanes(1, kFrames, 200.0f),
                                        one, len, zero, 1, kBlock, kSr, true, false, 303);
    CAPTURE(m);
    require_bit_exact_all(r_slow, r_fast);
  }

  const RigResult r_free_slow =
      run_random(ids, zero, zero, zero, const_lanes(1, kFrames, 10.0f), one, len, zero, 1,
                 kBlock, 1000.0f, false, false, 304);
  const RigResult r_free_fast =
      run_random(ids, zero, zero, zero, const_lanes(1, kFrames, 100.0f), one, len, zero, 1,
                 kBlock, 1000.0f, false, false, 304);
  const auto& slow_out = r_free_slow.outlets[size_t(ids.out)][0];
  const auto& fast_out = r_free_fast.outlets[size_t(ids.out)][0];
  CHECK(pmot::bits(slow_out[0]) == pmot::bits(fast_out[0]));
  for (int i = 1; i < 100; ++i) CHECK(pmot::bits(slow_out[size_t(i)]) == pmot::bits(slow_out[0]));
  int fast_changes = 0;
  for (int i = 1; i < 200; ++i)
    if (pmot::bits(fast_out[size_t(i)]) != pmot::bits(fast_out[size_t(i - 1)])) ++fast_changes;
  CHECK(fast_changes >= 18);
  CHECK(fast_changes <= 22);
}

TEST_CASE("random: Stepped values are evenly spread across -1 .. 1 and scaled by Amount") {
  const Ids ids;
  constexpr int kSteps = 10000;
  constexpr int kFrames = kSteps * 2;
  const LaneSignals clk = pulse_train(1, kFrames, 2, 0);
  const LaneSignals zero = const_lanes(1, kFrames, 0.0f);
  const LaneSignals one = const_lanes(1, kFrames, 1.0f);
  const LaneSignals len = const_lanes(1, kFrames, 8.0f);
  const RigResult r =
      run_random(ids, clk, zero, zero, one, one, len, zero, 1, kBlock, kSr, true, false, 404);
  require_finite_bounded(r, 1.0);
  std::vector<float> samples;
  samples.reserve(kSteps);
  int bins[10] = {};
  float lo = 1.0f, hi = -1.0f;
  for (int s = 0; s < kSteps; ++s) {
    const float v = r.outlets[size_t(ids.out)][0][size_t(s * 2)];
    samples.push_back(v);
    CHECK(v >= -1.0f);
    CHECK(v <= 1.0f);
    lo = std::min(lo, v);
    hi = std::max(hi, v);
    int b = int((double(v) + 1.0) * 5.0);
    if (b >= 10) b = 9;
    if (b < 0) b = 0;
    ++bins[b];
  }
  const double mean = mean_of(samples);
  const double sd = stddev_of(samples, mean);
  CHECK(std::fabs(mean) < 0.03);
  CHECK(std::fabs(sd - 1.0 / std::sqrt(3.0)) < 0.03);
  CHECK(lo < -0.99f);
  CHECK(hi > 0.99f);
  for (int b = 0; b < 10; ++b) {
    CAPTURE(b);
    CHECK(bins[b] > 850);
    CHECK(bins[b] < 1150);
  }

  const LaneSignals clk2 = pulse_train(1, 256, 2, 0);
  const LaneSignals zero2 = const_lanes(1, 256, 0.0f);
  const LaneSignals one2 = const_lanes(1, 256, 1.0f);
  const LaneSignals len2 = const_lanes(1, 256, 8.0f);
  const RigResult r_half = run_random(ids, clk2, zero2, zero2, one2, const_lanes(1, 256, 0.5f),
                                      len2, zero2, 1, kBlock, kSr, true, false, 404);
  const RigResult r_zero = run_random(ids, clk2, zero2, zero2, one2, zero2,
                                      len2, zero2, 1, kBlock, kSr, true, false, 404);
  for (int i = 0; i < 256; ++i) {
    const float v1 = r.outlets[size_t(ids.out)][0][size_t(i)];
    const float vh = r_half.outlets[size_t(ids.out)][0][size_t(i)];
    const float vz = r_zero.outlets[size_t(ids.out)][0][size_t(i)];
    CAPTURE(i);
    CHECK(pmot::bits(vh) == pmot::bits(v1 * 0.5f));
    CHECK(vz == 0.0f);
  }
}

TEST_CASE("random: Smooth glides in LFO Smooth shape, arrives and waits, never jumps") {
  const Ids ids;

  SUBCASE("free mode glides smoothly between step targets without jumps") {
    constexpr float sr = 4800.0f;
    constexpr int kPeriod = 48;
    constexpr int kFrames = kPeriod * 40;
    const LaneSignals zero = const_lanes(1, kFrames, 0.0f);
    const LaneSignals one = const_lanes(1, kFrames, 1.0f);
    const RigResult r = run_random(ids, zero, zero, one, const_lanes(1, kFrames, 100.0f), one,
                                   const_lanes(1, kFrames, 8.0f), zero, 1, kBlock, sr, false,
                                   false, 505);
    const auto& out = r.outlets[size_t(ids.out)][0];
    require_finite_bounded(r, 1.0);
    double max_diff = 0.0;
    double max_range = 0.0;
    float lo = 1.0f, hi = -1.0f;
    for (int i = 0; i < kFrames; ++i) {
      lo = std::min(lo, out[size_t(i)]);
      hi = std::max(hi, out[size_t(i)]);
      if (i > 0) max_diff = std::max(max_diff, std::fabs(double(out[size_t(i)]) - double(out[size_t(i - 1)])));
    }
    max_range = double(hi) - double(lo);
    CHECK(max_range > 1.2);
    CHECK(max_diff < 0.08);
    for (int s = 1; s < 35; ++s) {
      const int base = s * kPeriod;
      const double v0 = double(out[size_t(base)]);
      const double v1 = double(out[size_t(base + kPeriod)]);
      const double span = v1 - v0;
      if (std::fabs(span) < 0.2) continue;
      for (int k = 1; k < kPeriod; ++k) {
        const double t = double(k) / double(kPeriod);
        const double shaped = 0.5 - 0.5 * std::cos(3.141592653589793 * t);
        const double exp = v0 + span * shaped;
        CAPTURE(s);
        CAPTURE(k);
        require_close_abs(out[size_t(base + k)], exp, 0.08);
      }
    }
  }

  SUBCASE("external clock uses 0.1 s before first period, then last period, arrives and waits") {
    constexpr float sr = 1000.0f;
    constexpr int kFrames = 1024;
    LaneSignals clk = const_lanes(1, kFrames, 0.0f);
    clk[0][10] = 1.0f;
    clk[0][260] = 1.0f;
    clk[0][310] = 1.0f;
    clk[0][610] = 1.0f;
    const LaneSignals zero = const_lanes(1, kFrames, 0.0f);
    const LaneSignals one = const_lanes(1, kFrames, 1.0f);
    const RigResult r = run_random(ids, clk, zero, one, one, one, const_lanes(1, kFrames, 8.0f),
                                   zero, 1, kBlock, sr, true, false, 606);
    const auto& out = r.outlets[size_t(ids.out)][0];
    require_finite_bounded(r, 1.0);
    double max_diff = 0.0;
    for (int i = 1; i < kFrames; ++i)
      max_diff = std::max(max_diff, std::fabs(double(out[size_t(i)]) - double(out[size_t(i - 1)])));
    CHECK(max_diff < 0.08);
    for (int i = 130; i < 259; ++i) {
      CAPTURE(i);
      require_close_abs(out[size_t(i)], double(out[259]), 1e-4);
    }
    for (int i = 380; i < 609; ++i) {
      CAPTURE(i);
      require_close_abs(out[size_t(i)], double(out[609]), 1e-4);
    }
  }
}

TEST_CASE("random: Walk stays inside -1 .. 1 and moves by at most 0.25 per step") {
  const Ids ids;
  constexpr int kSteps = 10000;
  constexpr int kFrames = kSteps * 2;
  const LaneSignals clk = pulse_train(1, kFrames, 2, 0);
  const LaneSignals zero = const_lanes(1, kFrames, 0.0f);
  const LaneSignals one = const_lanes(1, kFrames, 1.0f);
  const RigResult r = run_random(ids, clk, zero, const_lanes(1, kFrames, 2.0f), one, one,
                                 const_lanes(1, kFrames, 8.0f), zero, 1, kBlock, kSr, true, false,
                                 707);
  const auto& out = r.outlets[size_t(ids.out)][0];
  require_finite_bounded(r, 1.0);
  std::vector<float> samples;
  samples.reserve(kSteps);
  double max_step = 0.0;
  for (int s = 0; s < kSteps; ++s) {
    const float v = out[size_t(s * 2)];
    CHECK(v >= -1.0f);
    CHECK(v <= 1.0f);
    CHECK(pmot::bits(out[size_t(s * 2 + 1)]) == pmot::bits(v));
    if (s > 0) max_step = std::max(max_step, std::fabs(double(v) - double(samples.back())));
    samples.push_back(v);
  }
  CHECK(max_step <= 0.25 + 1e-6);
  CHECK(max_step > 0.20);
  const double sd = stddev_of(samples, mean_of(samples));
  CHECK(sd > 0.3);
}

TEST_CASE("random: Pattern repeats exactly with Change 0, mutates with Change > 0, and honors Reset") {
  const Ids ids;
  const int zero_len = 320;
  const LaneSignals zero = const_lanes(1, zero_len, 0.0f);
  const LaneSignals one = const_lanes(1, zero_len, 1.0f);
  const LaneSignals model = const_lanes(1, zero_len, 3.0f);

  SUBCASE("exact repetition with Change 0 across lengths 1, 5, 8 and 32") {
    for (int len : {1, 5, 8, 32}) {
      constexpr int kFrames = 1024;
      const LaneSignals clk = pulse_train(1, kFrames, 2, 0);
      const RigResult r = run_random(ids, clk, const_lanes(1, kFrames, 0.0f),
                                     const_lanes(1, kFrames, 3.0f),
                                     const_lanes(1, kFrames, 1.0f),
                                     const_lanes(1, kFrames, 1.0f),
                                     const_lanes(1, kFrames, float(len)),
                                     const_lanes(1, kFrames, 0.0f), 1, kBlock, kSr, true, false,
                                     808);
      const auto& out = r.outlets[size_t(ids.out)][0];
      const int steps = kFrames / 2;
      for (int s = len; s < steps; ++s) {
        CAPTURE(len);
        CAPTURE(s);
        CHECK(pmot::bits(out[size_t(s * 2)]) == pmot::bits(out[size_t((s - len) * 2)]));
      }
      if (len >= 5) {
        int distinct = 0;
        for (int a = 0; a < len; ++a) {
          bool dup = false;
          for (int b = 0; b < a; ++b)
            if (pmot::bits(out[size_t(a * 2)]) == pmot::bits(out[size_t(b * 2)])) dup = true;
          if (!dup) ++distinct;
        }
        CHECK(distinct == len);
      }
    }
  }

  SUBCASE("Reset returns to first place and keeps values") {
    const LaneSignals clk = pulse_train(1, zero_len, 2, 0);
    LaneSignals rst = const_lanes(1, zero_len, 0.0f);
    rst[0][2 * 13 - 1] = 1.0f;
    const RigResult r =
        run_random(ids, clk, rst, model, one, one, const_lanes(1, zero_len, 8.0f), zero, 1, kBlock,
                   kSr, true, true, 809);
    const auto& out = r.outlets[size_t(ids.out)][0];
    for (int k = 0; k < 8; ++k) {
      CAPTURE(k);
      CHECK(pmot::bits(out[size_t((13 + k) * 2)]) == pmot::bits(out[size_t(k * 2)]));
    }
  }

  SUBCASE("Change 1 replaces every step and Change 0.5 replaces roughly half") {
    constexpr int kSteps = 1600;
    constexpr int kFrames = kSteps * 2;
    const LaneSignals clk = pulse_train(1, kFrames, 2, 0);
    const RigResult r1 = run_random(ids, clk, const_lanes(1, kFrames, 0.0f),
                                    const_lanes(1, kFrames, 3.0f), const_lanes(1, kFrames, 1.0f),
                                    const_lanes(1, kFrames, 1.0f), const_lanes(1, kFrames, 16.0f),
                                    const_lanes(1, kFrames, 1.0f), 1, kBlock, kSr, true, false,
                                    810);
    const auto& o1 = r1.outlets[size_t(ids.out)][0];
    int same1 = 0;
    for (int s = 16; s < kSteps; ++s)
      if (pmot::bits(o1[size_t(s * 2)]) == pmot::bits(o1[size_t((s - 16) * 2)])) ++same1;
    CHECK(same1 == 0);

    const RigResult rh = run_random(ids, clk, const_lanes(1, kFrames, 0.0f),
                                    const_lanes(1, kFrames, 3.0f), const_lanes(1, kFrames, 1.0f),
                                    const_lanes(1, kFrames, 1.0f), const_lanes(1, kFrames, 16.0f),
                                    const_lanes(1, kFrames, 0.5f), 1, kBlock, kSr, true, false,
                                    811);
    const auto& oh = rh.outlets[size_t(ids.out)][0];
    int changed = 0;
    for (int s = 16; s < kSteps; ++s)
      if (pmot::bits(oh[size_t(s * 2)]) != pmot::bits(oh[size_t((s - 16) * 2)])) ++changed;
    const double ratio = double(changed) / double(kSteps - 16);
    CHECK(ratio > 0.44);
    CHECK(ratio < 0.56);
  }

  SUBCASE("Reset does nothing in Stepped, Smooth and Walk") {
    constexpr int kFrames = 256;
    const LaneSignals clk = pulse_train(1, kFrames, 8, 0);
    const LaneSignals rst = pulse_train(1, kFrames, 12, 3);
    for (int m : {0, 1, 2}) {
      const RigResult ra = run_random(ids, clk, const_lanes(1, kFrames, 0.0f),
                                      const_lanes(1, kFrames, float(m)),
                                      const_lanes(1, kFrames, 1.0f),
                                      const_lanes(1, kFrames, 1.0f),
                                      const_lanes(1, kFrames, 8.0f),
                                      const_lanes(1, kFrames, 0.0f), 1, kBlock, kSr, true, true,
                                      812);
      const RigResult rb = run_random(ids, clk, rst, const_lanes(1, kFrames, float(m)),
                                      const_lanes(1, kFrames, 1.0f),
                                      const_lanes(1, kFrames, 1.0f),
                                      const_lanes(1, kFrames, 8.0f),
                                      const_lanes(1, kFrames, 0.0f), 1, kBlock, kSr, true, true,
                                      812);
      CAPTURE(m);
      require_bit_exact_all(ra, rb);
    }
  }
}

TEST_CASE("random: audio-rate movement of Amount scales every frame") {
  const Ids ids;
  constexpr int kFrames = 256;
  const LaneSignals clk = pulse_train(1, kFrames, 8, 0);
  const LaneSignals zero = const_lanes(1, kFrames, 0.0f);
  const LaneSignals one = const_lanes(1, kFrames, 1.0f);
  const LaneSignals amt = sweep_lanes(1, kFrames, 0.0f, 1.0f);
  const RigResult r_unit =
      run_random(ids, clk, zero, zero, one, one, const_lanes(1, kFrames, 8.0f), zero, 1, kBlock,
                 kSr, true, false, 909);
  const RigResult r_mod =
      run_random(ids, clk, zero, zero, one, amt, const_lanes(1, kFrames, 8.0f), zero, 1, kBlock,
                 kSr, true, false, 909);
  for (int i = 0; i < kFrames; ++i) {
    const float vu = r_unit.outlets[size_t(ids.out)][0][size_t(i)];
    const float vm = r_mod.outlets[size_t(ids.out)][0][size_t(i)];
    CAPTURE(i);
    CHECK(pmot::bits(vm) == pmot::bits(vu * amt[0][size_t(i)]));
  }
}

TEST_CASE("random: bad samples on Clock and Reset stay bounded within 1 and recover") {
  const Ids ids;
  constexpr int kFrames = 128;
  for (int m = 0; m < 4; ++m) {
    for (int which = 0; which < 2; ++which) {
      for (float bad : bad_inlet_values()) {
        LaneSignals clk = const_lanes(1, kFrames, 0.0f);
        LaneSignals rst = const_lanes(1, kFrames, 0.0f);
        for (int i = 0; i < 16; ++i) {
          if (which == 0)
            clk[0][size_t(i)] = bad;
          else
            rst[0][size_t(i)] = bad;
        }
        clk[0][32] = 1.0f;
        clk[0][64] = 1.0f;
        const RigResult r = run_random(ids, clk, rst, const_lanes(1, kFrames, float(m)),
                                       const_lanes(1, kFrames, 2.0f),
                                       const_lanes(1, kFrames, 1.0f),
                                       const_lanes(1, kFrames, 8.0f),
                                       const_lanes(1, kFrames, 0.0f), 1, kBlock, kSr, true, true,
                                       919);
        require_finite_bounded(r, 1.0);
      }
    }
  }
}

TEST_CASE("random: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  const Ids ids;
  constexpr int kFrames = 1024;
  for (int lanes : {1, 4, 5, 16}) {
    const LaneSignals clk = random_lane_signals(lanes, kFrames, 0.0f, 1.0f, 9201);
    const LaneSignals rst = random_lane_signals(lanes, kFrames, 0.0f, 1.0f, 9202);
    const LaneSignals rate = random_lane_signals(lanes, kFrames, 1.0f, 100.0f, 9203);
    const LaneSignals amt = random_lane_signals(lanes, kFrames, 0.0f, 1.0f, 9204);
    const LaneSignals len = random_lane_signals(lanes, kFrames, 1.0f, 32.0f, 9205);
    const LaneSignals chg = random_lane_signals(lanes, kFrames, 0.0f, 1.0f, 9206);
    std::vector<float> models(size_t(lanes), 0.0f);
    for (int l = 0; l < lanes; ++l) models[size_t(l)] = float(l % 4);
    const LaneSignals model = const_per_lane(models, kFrames);
    const RigResult rs =
        run_random<RandomScalar>(ids, clk, rst, model, rate, amt, len, chg, lanes, kBlock, kSr,
                                 true, true, 9207);
    const RigResult rv = run_random<Random>(ids, clk, rst, model, rate, amt, len, chg, lanes,
                                            kBlock, kSr, true, true, 9207);
    CAPTURE(lanes);
    require_bit_exact_all(rs, rv);
  }
}

TEST_CASE("random: block sizes 1 and 64 give bit-identical output") {
  const Ids ids;
  constexpr int kFrames = 512;
  const LaneSignals clk = random_lane_signals(4, kFrames, 0.0f, 1.0f, 9301);
  const LaneSignals rst = random_lane_signals(4, kFrames, 0.0f, 1.0f, 9302);
  const LaneSignals rate = random_lane_signals(4, kFrames, 2.0f, 80.0f, 9303);
  const LaneSignals amt = random_lane_signals(4, kFrames, 0.0f, 1.0f, 9304);
  const LaneSignals len = random_lane_signals(4, kFrames, 1.0f, 32.0f, 9305);
  const LaneSignals chg = random_lane_signals(4, kFrames, 0.0f, 1.0f, 9306);
  const LaneSignals model = const_per_lane({0, 1, 2, 3}, kFrames);
  const RigResult r1 =
      run_random(ids, clk, rst, model, rate, amt, len, chg, 4, 1, kSr, true, true, 9307);
  const RigResult r64 =
      run_random(ids, clk, rst, model, rate, amt, len, chg, 4, 64, kSr, true, true, 9307);
  require_bit_exact_all(r1, r64);
}

TEST_CASE("random: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<Random>();
}

TEST_CASE("random: CPU bench at 48 kHz, block 16, 16 Lanes is within budget") {
  const Ids ids;
  constexpr int kFrames = 48000;
  ModuleRig rig =
      ModuleRig::of<Random>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  rig.set_param(ids.model, const_lanes(16, kFrames, 1.0f));
  rig.set_param(ids.rate, const_lanes(16, kFrames, 10.0f));
  rig.set_param(ids.amount, const_lanes(16, kFrames, 1.0f));
  rig.set_param(ids.length, const_lanes(16, kFrames, 8.0f));
  rig.set_param(ids.change, const_lanes(16, kFrames, 0.0f));
  check_bench_budget(rig, 1.0, "random");
}
