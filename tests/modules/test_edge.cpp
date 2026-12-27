// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/testing/module_rig.h>

#include <cmath>
#include <vector>

#include "block_checks.h"
#include "edge/edge.h"
#include "module_checks.h"

using namespace pmot::block_checks;
using namespace pmot::module_checks;
using pmo::edge::Edge;
using pmo::edge::EdgeScalar;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;

struct Ids {
  int in = find_inlet<Edge>("in");
  int rise = find_outlet<Edge>("rise");
  int fall = find_outlet<Edge>("fall");
  int change = find_outlet<Edge>("change");
  int threshold = find_param<Edge>("threshold");
  int amount = find_param<Edge>("amount");
};

template <class M = Edge>
RigResult run_edge(const Ids& ids, const LaneSignals& in, const LaneSignals& threshold,
                   const LaneSignals& amount, int lanes, int block = kBlock, float sr = kSr) {
  ModuleRig rig =
      ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block, .sample_rate = sr, .seed = 109});
  rig.set_inlet(ids.in, in);
  rig.set_param(ids.threshold, threshold);
  rig.set_param(ids.amount, amount);
  return rig.run(int(in[0].size()));
}

int pulse_len(float sr) {
  const int n = int(std::llround(double(sr) / 1000.0));
  return n < 1 ? 1 : n;
}

void check_binary_all(const RigResult& r) {
  for (size_t o = 0; o < r.outlets.size(); ++o) {
    for (size_t l = 0; l < r.outlets[o].size(); ++l) {
      for (size_t i = 0; i < r.outlets[o][l].size(); ++i) {
        const float v = r.outlets[o][l][i];
        const bool ok = pmot::bits(v) == pmot::bits(0.0f) || pmot::bits(v) == pmot::bits(1.0f);
        CAPTURE(o);
        CAPTURE(l);
        CAPTURE(i);
        CHECK(ok);
      }
    }
  }
}

void ref_edge(const std::vector<float>& raw_in, const std::vector<float>& thr,
              const std::vector<float>& amt, float sr,
              std::vector<float>& exp_rise, std::vector<float>& exp_fall,
              std::vector<float>& exp_change) {
  const size_t n = raw_in.size();
  exp_rise.assign(n, 0.0f);
  exp_fall.assign(n, 0.0f);
  exp_change.assign(n, 0.0f);
  const int len = pulse_len(sr);
  bool was_high = false;
  bool first = true;
  double last_val = 0.0;
  int rem_r = 0, rem_f = 0, rem_c = 0;
  for (size_t i = 0; i < n; ++i) {
    const double x = double(finite_ref_f(raw_in[i]));
    const bool high = x > double(thr[i]);
    const bool rise = high && !was_high;
    const bool fall = !high && was_high;
    was_high = high;
    bool chg = false;
    if (first) {
      last_val = x;
      first = false;
    } else if (std::fabs(x - last_val) > double(amt[i])) {
      last_val = x;
      chg = true;
    }
    if (rise) rem_r = len;
    if (fall) rem_f = len;
    if (chg) rem_c = len;
    exp_rise[i] = rem_r > 0 ? 1.0f : 0.0f;
    exp_fall[i] = rem_f > 0 ? 1.0f : 0.0f;
    exp_change[i] = rem_c > 0 ? 1.0f : 0.0f;
    if (rem_r > 0) --rem_r;
    if (rem_f > 0) --rem_f;
    if (rem_c > 0) --rem_c;
  }
}

}

TEST_CASE("edge: ports, group, Parameter ranges, defaults and Curves match spec") {
  const Ids ids;
  CHECK(std::string(Edge::info.type) == "edge");
  CHECK(std::string(Edge::info.group) == "Logic");
  CHECK(Edge::info.inlets.size() == 1);
  CHECK(Edge::info.outlets.size() == 3);
  CHECK(Edge::info.params.size() == 2);
  CHECK(std::string(Edge::info.inlets[size_t(ids.in)].label) == "In");
  CHECK(std::string(Edge::info.outlets[size_t(ids.rise)].label) == "Rise");
  CHECK(std::string(Edge::info.outlets[size_t(ids.fall)].label) == "Fall");
  CHECK(std::string(Edge::info.outlets[size_t(ids.change)].label) == "Change");

  const auto& thr = Edge::info.params[size_t(ids.threshold)];
  CHECK(std::string(thr.label) == "Threshold");
  CHECK(thr.min == -100.0f);
  CHECK(thr.max == 100.0f);
  CHECK(thr.def == 0.5f);
  CHECK(thr.curve == pmo::Curve::two_sided(1.0f));

  const auto& amt = Edge::info.params[size_t(ids.amount)];
  CHECK(std::string(amt.label) == "Change By");
  CHECK(amt.min == 0.0f);
  CHECK(amt.max == 10.0f);
  CHECK(amt.def == doctest::Approx(0.01));
  CHECK(amt.curve == pmo::Curve::middle(0.5f));
}

TEST_CASE("edge: pulses last exactly round(rate / 1000) frames at 44.1, 48, 96 and 192 kHz") {
  const Ids ids;
  for (float sr : {44100.0f, 48000.0f, 96000.0f, 192000.0f}) {
    const int expected = pulse_len(sr);
    constexpr int kFrames = 1024;
    LaneSignals in = const_lanes(1, kFrames, 0.0f);
    for (int i = 100; i < 400; ++i) in[0][size_t(i)] = 1.0f;
    const RigResult r = run_edge(ids, in, const_lanes(1, kFrames, 0.5f),
                                 const_lanes(1, kFrames, 0.5f), 1, kBlock, sr);
    check_binary_all(r);
    int rise_count = 0, fall_count = 0, change_count = 0;
    for (int i = 0; i < kFrames; ++i) {
      if (r.outlets[size_t(ids.rise)][0][size_t(i)] == 1.0f) {
        CHECK(i >= 100);
        CHECK(i < 100 + expected);
        ++rise_count;
      }
      if (r.outlets[size_t(ids.fall)][0][size_t(i)] == 1.0f) {
        CHECK(i >= 400);
        CHECK(i < 400 + expected);
        ++fall_count;
      }
      if (r.outlets[size_t(ids.change)][0][size_t(i)] == 1.0f) ++change_count;
    }
    CAPTURE(sr);
    CHECK(rise_count == expected);
    CHECK(fall_count == expected);
    CHECK(change_count == 2 * expected);
  }

  constexpr int kLowFrames = 64;
  LaneSignals in = const_lanes(1, kLowFrames, 0.0f);
  in[0][10] = 1.0f;
  const RigResult rlow = run_edge(ids, in, const_lanes(1, kLowFrames, 0.5f),
                                  const_lanes(1, kLowFrames, 0.5f), 1, kBlock, 400.0f);
  CHECK(rlow.outlets[size_t(ids.rise)][0][9] == 0.0f);
  CHECK(rlow.outlets[size_t(ids.rise)][0][10] == 1.0f);
  CHECK(rlow.outlets[size_t(ids.rise)][0][11] == 0.0f);
}

TEST_CASE("edge: Rise at frame 0, exact threshold boundary, Change strict inequality and retrigger") {
  const Ids ids;
  constexpr int kFrames = 256;

  SUBCASE("first frame above threshold fires Rise, never Change or Fall") {
    const RigResult r = run_edge(ids, const_lanes(1, kFrames, 1.0f),
                                 const_lanes(1, kFrames, 0.5f),
                                 const_lanes(1, kFrames, 0.0f), 1);
    check_binary_all(r);
    CHECK(r.outlets[size_t(ids.rise)][0][0] == 1.0f);
    CHECK(r.outlets[size_t(ids.rise)][0][47] == 1.0f);
    CHECK(r.outlets[size_t(ids.rise)][0][48] == 0.0f);
    for (int i = 0; i < kFrames; ++i) {
      CHECK(r.outlets[size_t(ids.fall)][0][size_t(i)] == 0.0f);
      CHECK(r.outlets[size_t(ids.change)][0][size_t(i)] == 0.0f);
    }
  }

  SUBCASE("equality to threshold is low and equality to amount does not fire Change") {
    LaneSignals in = const_lanes(1, kFrames, 0.5f);
    in[0][10] = 0.500001f;
    in[0][20] = 0.5f;
    in[0][100] = 1.5f;
    in[0][160] = 1.5001f;
    const RigResult r = run_edge(ids, in, const_lanes(1, kFrames, 0.5f),
                                 const_lanes(1, kFrames, 1.0f), 1);
    CHECK(r.outlets[size_t(ids.rise)][0][0] == 0.0f);
    CHECK(r.outlets[size_t(ids.rise)][0][10] == 1.0f);
    CHECK(r.outlets[size_t(ids.fall)][0][20] == 1.0f);
    CHECK(r.outlets[size_t(ids.change)][0][100] == 0.0f);
    CHECK(r.outlets[size_t(ids.change)][0][160] == 1.0f);
  }

  SUBCASE("new cause during a pulse restarts pulse duration") {
    LaneSignals in = const_lanes(1, kFrames, 0.0f);
    for (int i = 10; i < 20; ++i) in[0][size_t(i)] = 1.0f;
    for (int i = 30; i < 256; ++i) in[0][size_t(i)] = 1.0f;
    const RigResult r = run_edge(ids, in, const_lanes(1, kFrames, 0.5f),
                                 const_lanes(1, kFrames, 0.5f), 1);
    for (int i = 10; i < 78; ++i) {
      CAPTURE(i);
      CHECK(r.outlets[size_t(ids.rise)][0][size_t(i)] == 1.0f);
    }
    CHECK(r.outlets[size_t(ids.rise)][0][78] == 0.0f);
    for (int i = 20; i < 68; ++i) CHECK(r.outlets[size_t(ids.fall)][0][size_t(i)] == 1.0f);
    CHECK(r.outlets[size_t(ids.fall)][0][68] == 0.0f);
    for (int i = 10; i < 78; ++i) CHECK(r.outlets[size_t(ids.change)][0][size_t(i)] == 1.0f);
    CHECK(r.outlets[size_t(ids.change)][0][78] == 0.0f);
  }
}

TEST_CASE("edge: audio-rate movement of Threshold and Change By matches reference") {
  const Ids ids;
  constexpr int kFrames = 512;
  const LaneSignals in = sine_lanes(1, kFrames, 310.0, kSr, 2.0);
  const LaneSignals thr = sweep_lanes(1, kFrames, -1.5f, 1.5f);
  const LaneSignals amt = sweep_lanes(1, kFrames, 0.0f, 1.5f);
  const RigResult r = run_edge(ids, in, thr, amt, 1);
  check_binary_all(r);
  std::vector<float> er, ef, ec;
  ref_edge(in[0], thr[0], amt[0], kSr, er, ef, ec);
  for (int i = 0; i < kFrames; ++i) {
    CAPTURE(i);
    CHECK(pmot::bits(r.outlets[size_t(ids.rise)][0][size_t(i)]) == pmot::bits(er[size_t(i)]));
    CHECK(pmot::bits(r.outlets[size_t(ids.fall)][0][size_t(i)]) == pmot::bits(ef[size_t(i)]));
    CHECK(pmot::bits(r.outlets[size_t(ids.change)][0][size_t(i)]) == pmot::bits(ec[size_t(i)]));
  }
}

TEST_CASE("edge: bad samples on Inlet stay binary within 1e6 and recover cleanly") {
  const Ids ids;
  constexpr int kFrames = 256;
  for (float bad : bad_inlet_values()) {
    LaneSignals in = const_lanes(1, kFrames, 0.0f);
    for (int i = 0; i < 16; ++i) in[0][size_t(i)] = bad;
    for (int i = 160; i < kFrames; ++i) in[0][size_t(i)] = 2.0f;
    const RigResult r = run_edge(ids, in, const_lanes(1, kFrames, 0.5f),
                                 const_lanes(1, kFrames, 0.5f), 1);
    require_finite_bounded(r, 1.0);
    check_binary_all(r);
    CHECK(r.outlets[size_t(ids.rise)][0][159] == 0.0f);
    CHECK(r.outlets[size_t(ids.rise)][0][160] == 1.0f);
    CHECK(r.outlets[size_t(ids.fall)][0][159] == 0.0f);
    CHECK(r.outlets[size_t(ids.change)][0][159] == 0.0f);
    CHECK(r.outlets[size_t(ids.change)][0][160] == 1.0f);
  }
}

TEST_CASE("edge: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  const Ids ids;
  constexpr int kFrames = 1024;
  for (int lanes : {1, 4, 5, 16}) {
    const LaneSignals in = random_lane_signals(lanes, kFrames, -5.0f, 5.0f, 8701);
    const LaneSignals thr = random_lane_signals(lanes, kFrames, -2.0f, 2.0f, 8702);
    const LaneSignals amt = random_lane_signals(lanes, kFrames, 0.0f, 2.0f, 8703);
    const RigResult rs = run_edge<EdgeScalar>(ids, in, thr, amt, lanes);
    const RigResult rv = run_edge<Edge>(ids, in, thr, amt, lanes);
    CAPTURE(lanes);
    require_bit_exact_all(rs, rv);
  }
}

TEST_CASE("edge: block sizes 1 and 64 give bit-identical output") {
  const Ids ids;
  constexpr int kFrames = 512;
  const LaneSignals in = random_lane_signals(4, kFrames, -5.0f, 5.0f, 8801);
  const LaneSignals thr = random_lane_signals(4, kFrames, -2.0f, 2.0f, 8802);
  const LaneSignals amt = random_lane_signals(4, kFrames, 0.0f, 2.0f, 8803);
  const RigResult r1 = run_edge(ids, in, thr, amt, 4, 1);
  const RigResult r64 = run_edge(ids, in, thr, amt, 4, 64);
  require_bit_exact_all(r1, r64);
}

TEST_CASE("edge: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<Edge>();
}

TEST_CASE("edge: CPU bench at 48 kHz, block 16, 16 Lanes is within budget") {
  const Ids ids;
  constexpr int kFrames = 48000;
  ModuleRig rig = ModuleRig::of<Edge>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  rig.set_inlet(ids.in, sine_lanes(16, kFrames, 200.0, kSr, 2.0));
  rig.set_param(ids.threshold, const_lanes(16, kFrames, 0.5f));
  rig.set_param(ids.amount, const_lanes(16, kFrames, 0.1f));
  check_bench_budget(rig, 1.0, "edge");
}
