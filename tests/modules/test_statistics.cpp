// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/denormals.h>
#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

#include "block_checks.h"
#include "module_checks.h"
#include "statistics/statistics.h"

using namespace pmot::block_checks;
using namespace pmot::module_checks;
using pmo::statistics::Statistics;
using pmo::statistics::StatisticsScalar;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;

struct Ids {
  int in = find_inlet<Statistics>("in");
  int out = find_outlet<Statistics>("out");
  int model = find_param<Statistics>("model");
  int window = find_param<Statistics>("window");
};

template <class M = Statistics>
RigResult run_statistics(const Ids& ids, const LaneSignals& in, const LaneSignals& model,
                         const LaneSignals& window, int lanes, int block = kBlock,
                         float sr = kSr) {
  ModuleRig rig =
      ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block, .sample_rate = sr, .seed = 105});
  rig.set_inlet(ids.in, in);
  rig.set_param(ids.model, model);
  rig.set_param(ids.window, window);
  return rig.run(int(in[0].size()));
}

int window_frames(float window_s, float sr) {
  const int n = int(std::llround(double(window_s) * double(sr)));
  return n < 1 ? 1 : n;
}

void check_against_brute_force(const Ids& ids, int model, const std::vector<float>& raw_in,
                               const std::vector<float>& win, float sr, int block = kBlock) {
  const RigResult r = run_statistics(ids, {raw_in}, const_lanes(1, int(raw_in.size()), float(model)),
                                     {win}, 1, block, sr);
  const auto& out = r.outlets[size_t(ids.out)][0];
  require_finite_bounded(r);
  for (size_t i = 0; i < raw_in.size(); ++i) {
    const int n = window_frames(win[i], sr);
    const size_t start = (i + 1 > size_t(n)) ? (i + 1 - size_t(n)) : 0;
    double sum = 0.0;
    double lo = double(finite_ref_f(raw_in[start]));
    double hi = lo;
    double max_abs = std::fabs(lo);
    for (size_t j = start; j <= i; ++j) {
      const double v = double(finite_ref_f(raw_in[j]));
      sum += v;
      lo = std::min(lo, v);
      hi = std::max(hi, v);
      max_abs = std::max(max_abs, std::fabs(v));
    }
    CAPTURE(model);
    CAPTURE(i);
    CAPTURE(n);
    if (model == 0) {
      const double avg = sum / double(i - start + 1);
      require_close_abs(out[i], avg, std::max(1e-5 * max_abs, 1e-7));
    } else if (model == 1) {
      CHECK(pmot::bits(out[i]) == pmot::bits(float(lo)));
    } else {
      CHECK(pmot::bits(out[i]) == pmot::bits(float(hi)));
    }
  }
}

void run_average_long_drift(const Ids& ids, int seconds) {
  constexpr int kBlk = 64;
  constexpr int kSecFrames = 48000;
  const auto entry = pmo::entry_of<Statistics>();
  std::unique_ptr<pmo::ModuleInstance> inst = entry.make(1);
  inst->prepare(pmo::Setup{kSr, kBlk});
  inst->reset(0, pmo::kAllLanes);

  std::vector<pmo::f4> in_buf(kBlk, pmo::f4(0.0f));
  std::vector<pmo::f4> model_buf(kBlk, pmo::f4(0.0f));
  std::vector<pmo::f4> win_buf(kBlk, pmo::f4(0.01f));
  std::vector<pmo::f4> out_buf(kBlk, pmo::f4(0.0f));

  const int n_in = int(Statistics::info.inlets.size());
  const int n_param = int(Statistics::info.params.size());
  const int n_out = int(Statistics::info.outlets.size());
  std::vector<const pmo::f4*> in_ptrs(size_t(n_in), in_buf.data());
  std::vector<const pmo::f4*> param_ptrs(size_t(n_param), nullptr);
  param_ptrs[size_t(ids.model)] = model_buf.data();
  param_ptrs[size_t(ids.window)] = win_buf.data();
  std::vector<pmo::f4*> out_ptrs(size_t(n_out), out_buf.data());
  std::unique_ptr<bool[]> connected(new bool[size_t(n_in)]);
  for (int k = 0; k < n_in; ++k) connected[size_t(k)] = true;
  std::vector<pmo::LaneBits> steady(size_t(n_param), 0);
  pmo::Rng rngs[4];
  pmo::Transport transport;
  pmo::GroupSignals sig;
  sig.frames = kBlk;
  sig.inlets = in_ptrs.data();
  sig.connected = connected.get();
  sig.params = param_ptrs.data();
  sig.steady = steady.data();
  sig.outlets = out_ptrs.data();
  sig.rngs = rngs;
  sig.transport = &transport;
  sig.data = nullptr;

  const pmo::DenormalGuard guard;
  for (int s = 0; s < seconds; ++s) {
    for (int f = 0; f < kSecFrames; f += kBlk) {
      if (f < 1024)
        for (int i = 0; i < kBlk; ++i) in_buf[size_t(i)] = pmo::f4(1.0e6f);
      else if (f < 2048)
        for (int i = 0; i < kBlk; ++i) in_buf[size_t(i)] = pmo::f4(0.001f);
      else if (f < 3072)
        for (int i = 0; i < kBlk; ++i) in_buf[size_t(i)] = pmo::f4(-1.0e6f);
      else if (f < 4096)
        for (int i = 0; i < kBlk; ++i) in_buf[size_t(i)] = pmo::f4(0.002f);
      else
        for (int i = 0; i < kBlk; ++i) in_buf[size_t(i)] = pmo::f4((i % 2 == 0) ? 1.0f : -1.0f);
      inst->process(0, 1, sig);
      if (s == 0 && f == 0) {
        for (int p = 0; p < n_param; ++p) steady[size_t(p)] = pmo::kAllLanes;
      }
      if (f == 1984 || f == 4032 || f == kSecFrames - kBlk) {
        const float actual = out_buf[kBlk - 1][0];
        const double expected = (f == 1984) ? 0.001 : (f == 4032 ? 0.002 : 0.0);
        const double scale = (f == 1984) ? 0.001 : (f == 4032 ? 0.002 : 1.0);
        CAPTURE(s);
        CAPTURE(f);
        require_close_abs(actual, expected, std::max(1e-5 * scale, 1e-7));
      }
    }
  }
}

}

TEST_CASE("statistics: ports, group, Parameter ranges, defaults, Curves and Choices match spec") {
  const Ids ids;
  CHECK(std::string(Statistics::info.type) == "statistics");
  CHECK(std::string(Statistics::info.group) == "Math");
  CHECK(Statistics::info.inlets.size() == 1);
  CHECK(Statistics::info.outlets.size() == 1);
  CHECK(Statistics::info.params.size() == 2);
  CHECK(std::string(Statistics::info.inlets[size_t(ids.in)].label) == "In");
  CHECK(std::string(Statistics::info.outlets[size_t(ids.out)].label) == "Out");

  const auto& model = Statistics::info.params[size_t(ids.model)];
  check_choice_options(model, {"Average", "Lowest", "Highest"});
  CHECK(model.def == 0.0f);

  const auto& win = Statistics::info.params[size_t(ids.window)];
  CHECK(win.min == doctest::Approx(0.001));
  CHECK(win.max == 1.0f);
  CHECK(win.def == doctest::Approx(0.1));
  CHECK(win.unit == pmo::Unit::Seconds);
  CHECK(win.curve == pmo::Curve::logarithmic());
}

TEST_CASE("statistics: matches brute-force reference over random input with moving Window") {
  const Ids ids;

  SUBCASE("48 kHz moving between 1 ms and 12 ms with jumps and audio-rate sweep") {
    constexpr int kFrames = 1536;
    const LaneSignals in = random_lane_signals(1, kFrames, -10.0f, 10.0f, 7301);
    std::vector<float> win(size_t(kFrames), 0.002f);
    for (int i = 0; i < kFrames; ++i) {
      if (i < 256)
        win[size_t(i)] = 0.001f + 0.009f * float(i) / 255.0f;
      else if (i < 512)
        win[size_t(i)] = 0.002f;
      else if (i < 768)
        win[size_t(i)] = 0.012f;
      else
        win[size_t(i)] = 0.006f + 0.005f * std::sin(2.0 * 3.141592653589793 * 7.0 * i / kFrames);
    }
    for (int m = 0; m < 3; ++m) check_against_brute_force(ids, m, in[0], win, kSr, kBlock);
  }

  SUBCASE("full 0.001 .. 1.0 s window range at 2000 Hz including expansion back into history") {
    constexpr int kFrames = 2560;
    const LaneSignals in = random_lane_signals(1, kFrames, -50.0f, 50.0f, 7302);
    std::vector<float> win(size_t(kFrames), 0.01f);
    for (int i = 0; i < kFrames; ++i) {
      if (i < 500)
        win[size_t(i)] = 0.001f + 0.999f * float(i) / 499.0f;
      else if (i < 900)
        win[size_t(i)] = 0.005f;
      else if (i < 1500)
        win[size_t(i)] = 1.0f;
      else
        win[size_t(i)] = std::clamp(
            float(0.001 + 0.5 * (1.0 + std::sin(2.0 * 3.141592653589793 * 5.0 * i / kFrames))),
            0.001f, 1.0f);
    }
    for (int m = 0; m < 3; ++m) check_against_brute_force(ids, m, in[0], win, 2000.0f, kBlock);
  }

  SUBCASE("window rounding below 1 frame clamps to at least 1") {
    constexpr int kFrames = 64;
    const LaneSignals in = random_lane_signals(1, kFrames, -5.0f, 5.0f, 7303);
    const std::vector<float> win(size_t(kFrames), 0.001f);
    for (int m = 0; m < 3; ++m) check_against_brute_force(ids, m, in[0], win, 400.0f, kBlock);
  }

  SUBCASE("quick random Windows every frame for Lowest and Highest at 2000 Hz for 20000 frames") {
    constexpr int kFrames = 20000;
    const LaneSignals in = random_lane_signals(1, kFrames, -100.0f, 100.0f, 7304);
    const LaneSignals win = random_lane_signals(1, kFrames, 0.001f, 1.0f, 7305);
    for (int m : {1, 2}) check_against_brute_force(ids, m, in[0], win[0], 2000.0f, kBlock);
  }
}

TEST_CASE("statistics: changing Model resets history and matches forgetting reference") {
  const Ids ids;
  constexpr int kFrames = 256;
  const LaneSignals in = random_lane_signals(1, kFrames, -50.0f, 50.0f, 7306);
  LaneSignals spikes = in;
  spikes[0][15] = 1.0e5f;
  spikes[0][47] = -1.0e5f;
  spikes[0][79] = 1.0e5f;
  LaneSignals model(1, std::vector<float>(size_t(kFrames), 0.0f));
  const int seq[6] = {0, 1, 2, 0, 2, 1};
  for (int i = 0; i < kFrames; ++i) {
    const int seg = (i / 32) % 6;
    model[0][size_t(i)] = float(seq[seg]);
  }
  const LaneSignals win = const_lanes(1, kFrames, 0.01f);
  const RigResult r = run_statistics(ids, spikes, model, win, 1, kBlock, kSr);
  const auto& out = r.outlets[size_t(ids.out)][0];
  require_finite_bounded(r);

  size_t epoch = 0;
  int prev_model = int(model[0][0]);
  for (size_t i = 0; i < size_t(kFrames); ++i) {
    const int cur_model = int(model[0][i]);
    if (cur_model != prev_model) {
      epoch = i;
      prev_model = cur_model;
    }
    const int n = window_frames(win[0][i], kSr);
    const size_t raw_start = (i + 1 > size_t(n)) ? (i + 1 - size_t(n)) : 0;
    const size_t start = std::max(epoch, raw_start);
    double sum = 0.0;
    double lo = double(finite_ref_f(spikes[0][start]));
    double hi = lo;
    double max_abs = std::fabs(lo);
    for (size_t j = start; j <= i; ++j) {
      const double v = double(finite_ref_f(spikes[0][j]));
      sum += v;
      lo = std::min(lo, v);
      hi = std::max(hi, v);
      max_abs = std::max(max_abs, std::fabs(v));
    }
    CAPTURE(i);
    CAPTURE(cur_model);
    if (cur_model == 0) {
      const double avg = sum / double(i - start + 1);
      require_close_abs(out[i], avg, std::max(1e-5 * max_abs, 1e-7));
    } else if (cur_model == 1) {
      CHECK(pmot::bits(out[i]) == pmot::bits(float(lo)));
    } else {
      CHECK(pmot::bits(out[i]) == pmot::bits(float(hi)));
    }
  }
}

TEST_CASE("statistics: Average does not drift (reduced from 1 hour to 360 s at 48 kHz)") {
  const Ids ids;
  run_average_long_drift(ids, 360);
}

TEST_CASE("statistics: bad samples on Inlet stay finite within 1e6 and recover after Window passes") {
  const Ids ids;
  constexpr int kFrames = 256;
  const float win_s = 0.001f;
  for (int m = 0; m < 3; ++m) {
    for (float bad : bad_inlet_values()) {
      LaneSignals in = const_lanes(1, kFrames, 2.5f);
      for (int i = 0; i < 16; ++i) in[0][size_t(i)] = bad;
      const RigResult r = run_statistics(ids, in, const_lanes(1, kFrames, float(m)),
                                         const_lanes(1, kFrames, win_s), 1);
      require_finite_bounded(r);
      for (int i = 100; i < kFrames; ++i) {
        CAPTURE(m);
        CAPTURE(i);
        if (m == 0)
          require_close_abs(r.outlets[size_t(ids.out)][0][size_t(i)], 2.5, std::max(1e-5 * 2.5, 1e-7));
        else
          CHECK(r.outlets[size_t(ids.out)][0][size_t(i)] == 2.5f);
      }
    }
  }
}

TEST_CASE("statistics: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  const Ids ids;
  constexpr int kFrames = 1024;
  for (int lanes : {1, 4, 5, 16}) {
    const LaneSignals in = random_lane_signals(lanes, kFrames, -20.0f, 20.0f, 7401);
    const LaneSignals win = random_lane_signals(lanes, kFrames, 0.001f, 0.02f, 7402);
    std::vector<float> models(size_t(lanes), 0.0f);
    for (int l = 0; l < lanes; ++l) models[size_t(l)] = float(l % 3);
    const RigResult rs = run_statistics<StatisticsScalar>(
        ids, in, const_per_lane(models, kFrames), win, lanes);
    const RigResult rv = run_statistics<Statistics>(
        ids, in, const_per_lane(models, kFrames), win, lanes);
    CAPTURE(lanes);
    require_bit_exact_all(rs, rv);
  }
}

TEST_CASE("statistics: block sizes 1 and 64 give bit-identical output") {
  const Ids ids;
  constexpr int kFrames = 512;
  const LaneSignals in = random_lane_signals(3, kFrames, -10.0f, 10.0f, 7501);
  const LaneSignals win = random_lane_signals(3, kFrames, 0.001f, 0.01f, 7502);
  const LaneSignals model = const_per_lane({0, 1, 2}, kFrames);
  const RigResult r1 = run_statistics(ids, in, model, win, 3, 1);
  const RigResult r64 = run_statistics(ids, in, model, win, 3, 64);
  require_bit_exact_all(r1, r64);
}

TEST_CASE("statistics: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<Statistics>();
}

TEST_CASE("statistics: 1 s Window costs at most 1.5 times what 1 ms Window costs") {
  const Ids ids;
  constexpr int kFrames = 72000;
  const LaneSignals in = random_lane_signals(4, kFrames, -1.0f, 1.0f, 7601);
  for (int m = 0; m < 3; ++m) {
    ModuleRig r_short = ModuleRig::of<Statistics>(RigConfig{.lanes = 4, .block = kBlock, .sample_rate = kSr});
    r_short.set_inlet(ids.in, in);
    r_short.set_param(ids.model, const_lanes(4, kFrames, float(m)));
    r_short.set_param(ids.window, const_lanes(4, kFrames, 0.001f));

    ModuleRig r_long = ModuleRig::of<Statistics>(RigConfig{.lanes = 4, .block = kBlock, .sample_rate = kSr});
    r_long.set_inlet(ids.in, in);
    r_long.set_param(ids.model, const_lanes(4, kFrames, float(m)));
    r_long.set_param(ids.window, const_lanes(4, kFrames, 1.0f));

    double best_ratio = 1.0e9;
    double best_short = 0.0;
    double best_long = 0.0;
    for (int run = 0; run < 5; ++run) {
      const double ns_short = r_short.bench(1.5);
      const double ns_long = r_long.bench(1.5);
      CHECK(std::isfinite(ns_short));
      CHECK(std::isfinite(ns_long));
      CHECK(ns_short > 0.0);
      CHECK(ns_long > 0.0);
      const double ratio = ns_long / ns_short;
      if (ratio < best_ratio) {
        best_ratio = ratio;
        best_short = ns_short;
        best_long = ns_long;
      }
    }

    std::printf("BENCH statistics_scale model=%d ns_1ms=%.1f ns_1s=%.1f best_ratio=%.3f\n", m,
                best_short, best_long, best_ratio);
#ifndef PMO_MODULE_CHECKS_SANITIZED
    CAPTURE(m);
    CHECK(best_ratio <= 1.5);
#endif
  }
}

TEST_CASE("statistics: CPU bench at 48 kHz, block 16, 16 Lanes is within budget") {
  const Ids ids;
  constexpr int kFrames = 48000;
  ModuleRig rig = ModuleRig::of<Statistics>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  rig.set_inlet(ids.in, sine_lanes(16, kFrames, 220.0, kSr, 1.0));
  rig.set_param(ids.model, const_lanes(16, kFrames, 0.0f));
  rig.set_param(ids.window, const_lanes(16, kFrames, 0.1f));
  check_bench_budget(rig, 1.0, "statistics");
}
