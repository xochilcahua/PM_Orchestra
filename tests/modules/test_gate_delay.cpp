// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/dsp/rounding.h>
#include <pmo/module_instance.h>
#include <pmo/testing/module_rig.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include "block_checks.h"
#include "gate_delay/gate_delay.h"
#include "module_checks.h"

using namespace pmot::block_checks;
using namespace pmot::module_checks;
using pmo::gate_delay_block::GateDelay;
using pmo::gate_delay_block::GateDelayScalar;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;

struct Ids {
  int in = find_inlet<GateDelay>("in");
  int out = find_outlet<GateDelay>("out");
  int time = find_param<GateDelay>("time");
};

void check_binary(const RigResult& r) {
  for (size_t o = 0; o < r.outlets.size(); ++o) {
    for (size_t l = 0; l < r.outlets[o].size(); ++l) {
      require_clean(r.outlets[o][l]);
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

template <class M = GateDelay>
RigResult run_gate_delay(const Ids& ids, const LaneSignals& in, const LaneSignals& time, int lanes,
                         int block = kBlock, float sr = kSr) {
  ModuleRig rig =
      ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block, .sample_rate = sr, .seed = 308});
  rig.set_inlet(ids.in, in);
  rig.set_param(ids.time, time);
  return rig.run(int(in[0].size()));
}

int count_rising_edges(const std::vector<float>& out) {
  int n = 0;
  for (size_t i = 0; i < out.size(); ++i)
    if (out[i] > 0.5f && (i == 0 || out[i - 1] <= 0.5f)) ++n;
  return n;
}

std::vector<float> direct_gate_delay_scalar(float time_value) {
  constexpr float kDirectSr = 100.0f;
  constexpr int kStride = pmo::kMaxFrames;
  constexpr int kFrames = 260;
  pmo::gate_delay_block::GateDelayScalar module;
  module.prepare(pmo::Setup{kDirectSr, kStride});
  module.reset();
  std::vector<float> result(size_t(kFrames), 0.0f);
  std::unique_ptr<bool[]> connected(new bool[1]);
  connected[0] = true;
  std::vector<pmo::LaneBits> steady(1, 0);
  pmo::Rng rngs[4];
  pmo::Transport transport{};
  for (int base = 0; base < kFrames; base += kStride) {
    const int frames = kFrames - base < kStride ? kFrames - base : kStride;
    std::array<float, kStride> in_buf{};
    std::array<float, kStride> param_buf{};
    std::array<float, kStride> out_buf{};
    for (int i = 0; i < frames; ++i) {
      const int f = base + i;
      in_buf[size_t(i)] = (f >= 4 && f < 8) ? 1.0f : 0.0f;
      param_buf[size_t(i)] = time_value;
    }
    pmo::GroupSignals sig{};
    sig.frames = frames;
    sig.connected = connected.get();
    sig.steady = steady.data();
    sig.rngs = rngs;
    sig.transport = &transport;
    pmo::LaneIo io(sig, 0, false, in_buf.data(), param_buf.data(), out_buf.data(), kStride);
    module.process(io);
    for (int i = 0; i < frames; ++i) result[size_t(base + i)] = out_buf[size_t(i)];
  }
  return result;
}

std::array<std::vector<float>, 4> direct_gate_delay_simd(const std::array<float, 4>& times) {
  constexpr float kDirectSr = 100.0f;
  constexpr int kStride = pmo::kMaxFrames;
  constexpr int kFrames = 260;
  pmo::gate_delay_block::GateDelay module;
  module.prepare(pmo::Setup{kDirectSr, kStride});
  module.reset(pmo::m4::all());
  std::array<std::vector<float>, 4> result;
  for (auto& lane : result) lane.assign(size_t(kFrames), 0.0f);
  std::unique_ptr<bool[]> connected(new bool[1]);
  connected[0] = true;
  std::vector<pmo::LaneBits> steady(1, 0);
  pmo::Rng rngs[4];
  pmo::Transport transport{};
  for (int base = 0; base < kFrames; base += kStride) {
    const int frames = kFrames - base < kStride ? kFrames - base : kStride;
    std::vector<pmo::f4> in_buf(static_cast<size_t>(kStride));
    std::vector<pmo::f4> param_buf(static_cast<size_t>(kStride));
    std::vector<pmo::f4> out_buf(static_cast<size_t>(kStride));
    for (int i = 0; i < frames; ++i) {
      const int f = base + i;
      in_buf[size_t(i)] = pmo::f4((f >= 4 && f < 8) ? 1.0f : 0.0f);
      param_buf[size_t(i)] = pmo::f4(times[0], times[1], times[2], times[3]);
    }
    const pmo::f4* in_ptrs[1] = {in_buf.data()};
    const pmo::f4* param_ptrs[1] = {param_buf.data()};
    pmo::f4* out_ptrs[1] = {out_buf.data()};
    pmo::GroupSignals sig{};
    sig.frames = frames;
    sig.inlets = in_ptrs;
    sig.connected = connected.get();
    sig.params = param_ptrs;
    sig.steady = steady.data();
    sig.outlets = out_ptrs;
    sig.rngs = rngs;
    sig.transport = &transport;
    pmo::GroupIo io(sig, 0);
    module.process(io);
    for (int i = 0; i < frames; ++i) {
      for (int lane = 0; lane < 4; ++lane)
        result[size_t(lane)][size_t(base + i)] = out_buf[size_t(i)][lane];
    }
  }
  return result;
}

int expected_delay_at_100_hz(float time_value) {
  if (time_value != time_value || time_value <= 0.0f) return 0;
  if (time_value >= 2.0f) return 200;
  return int(pmo::dsp::round_half_up(time_value * 100.0f));
}

void check_delayed_gate(const std::vector<float>& out, int delay) {
  REQUIRE(out.size() == 260);
  for (int i = 0; i < 260; ++i) {
    const bool high = i >= 4 + delay && i < 8 + delay;
    CAPTURE(i);
    CAPTURE(delay);
    CHECK(pmot::bits(out[size_t(i)]) == pmot::bits(high ? 1.0f : 0.0f));
  }
}

}

TEST_CASE("gate_delay: ports, group, Parameter ranges, defaults and Curves match spec") {
  const Ids ids;
  CHECK(std::string(GateDelay::info.type) == "gate_delay");
  CHECK(std::string(GateDelay::info.group) == "Clock");
  CHECK(GateDelay::info.inlets.size() == 1);
  CHECK(GateDelay::info.outlets.size() == 1);
  CHECK(GateDelay::info.params.size() == 1);
  CHECK(std::string(GateDelay::info.inlets[size_t(ids.in)].label) == "In");
  CHECK(std::string(GateDelay::info.outlets[size_t(ids.out)].label) == "Out");

  const auto& time = GateDelay::info.params[size_t(ids.time)];
  CHECK(std::string(time.label) == "Time");
  CHECK(time.min == 0.0f);
  CHECK(time.max == 2.0f);
  CHECK(time.def == doctest::Approx(0.1));
  CHECK(time.unit == pmo::Unit::Seconds);
  CHECK(time.curve == pmo::Curve::middle(0.2f));
}

TEST_CASE("gate_delay: zero delay passes same frame, keeps gate length across Time change, outputs 0 or 1") {
  const Ids ids;
  constexpr float kTestSr = 1000.0f;
  constexpr int kFrames = 256;

  SUBCASE("time 0 passes gate in the same frame normalized to 0 and 1") {
    LaneSignals in = const_lanes(1, kFrames, 0.0f);
    for (int i = 10; i < 30; ++i) in[0][size_t(i)] = 2.5f;
    for (int i = 50; i < 55; ++i) in[0][size_t(i)] = 0.7f;
    const RigResult r =
        run_gate_delay(ids, in, const_lanes(1, kFrames, 0.0f), 1, kBlock, kTestSr);
    check_binary(r);
    const auto& out = r.outlets[size_t(ids.out)][0];
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(i);
      CHECK(out[size_t(i)] == (in[0][size_t(i)] > 0.5f ? 1.0f : 0.0f));
    }
  }

  SUBCASE("Time is read at Rise and kept for matching Fall so gate keeps its length") {
    LaneSignals in = const_lanes(1, kFrames, 0.0f);
    LaneSignals time = const_lanes(1, kFrames, 0.02f);
    for (int i = 10; i < 25; ++i) in[0][size_t(i)] = 1.0f;
    for (int i = 15; i < kFrames; ++i) time[0][size_t(i)] = 0.005f;
    const RigResult r = run_gate_delay(ids, in, time, 1, kBlock, kTestSr);
    check_binary(r);
    const auto& out = r.outlets[size_t(ids.out)][0];
    for (int i = 0; i < 30; ++i) CHECK(out[size_t(i)] == 0.0f);
    for (int i = 30; i < 45; ++i) {
      CAPTURE(i);
      CHECK(out[size_t(i)] == 1.0f);
    }
    for (int i = 45; i < kFrames; ++i) CHECK(out[size_t(i)] == 0.0f);
  }

  SUBCASE("edges never overtake each other when Time drops sharply") {
    LaneSignals in = const_lanes(1, kFrames, 0.0f);
    LaneSignals time = const_lanes(1, kFrames, 0.05f);
    for (int i = 10; i < 20; ++i) in[0][size_t(i)] = 1.0f;
    for (int i = 25; i < kFrames; ++i) time[0][size_t(i)] = 0.001f;
    for (int i = 30; i < 35; ++i) in[0][size_t(i)] = 1.0f;
    const RigResult r = run_gate_delay(ids, in, time, 1, kBlock, kTestSr);
    check_binary(r);
    const auto& out = r.outlets[size_t(ids.out)][0];
    for (int i = 0; i < 60; ++i) CHECK(out[size_t(i)] == 0.0f);
    for (int i = 60; i < 70; ++i) {
      CAPTURE(i);
      CHECK(out[size_t(i)] == 1.0f);
    }
    for (int i = 71; i < kFrames; ++i) CHECK(out[size_t(i)] == 0.0f);
  }
}

TEST_CASE("gate_delay: more than 256 waiting edges drops extra Gates whole and recovers") {
  const Ids ids;
  constexpr float kTestSr = 1000.0f;
  constexpr int kFrames = 2048;
  constexpr int kSendGates = 150;
  LaneSignals in = const_lanes(1, kFrames, 0.0f);
  LaneSignals time = const_lanes(1, kFrames, 1.0f);
  for (int g = 0; g < kSendGates; ++g) {
    const int base = 10 + g * 4;
    in[0][size_t(base)] = 1.0f;
    in[0][size_t(base + 1)] = 1.0f;
  }
  const int recover_start = 1800;
  for (int i = recover_start; i < kFrames; ++i) time[0][size_t(i)] = 0.005f;
  in[0][size_t(recover_start + 10)] = 1.0f;
  in[0][size_t(recover_start + 11)] = 1.0f;

  const RigResult r = run_gate_delay(ids, in, time, 1, kBlock, kTestSr);
  check_binary(r);
  const auto& out = r.outlets[size_t(ids.out)][0];

  for (int g = 0; g < 128; ++g) {
    const int rise = 1010 + g * 4;
    CAPTURE(g);
    CHECK(out[size_t(rise - 1)] == 0.0f);
    CHECK(out[size_t(rise)] == 1.0f);
    CHECK(out[size_t(rise + 1)] == 1.0f);
    CHECK(out[size_t(rise + 2)] == 0.0f);
  }
  for (int i = 1010 + 128 * 4; i < recover_start; ++i) {
    CAPTURE(i);
    CHECK(out[size_t(i)] == 0.0f);
  }
  CHECK(out[size_t(recover_start + 14)] == 0.0f);
  CHECK(out[size_t(recover_start + 15)] == 1.0f);
  CHECK(out[size_t(recover_start + 16)] == 1.0f);
  CHECK(out[size_t(recover_start + 17)] == 0.0f);
  CHECK(count_rising_edges(out) == 129);
}

TEST_CASE("gate_delay: audio-rate movement of Time keeps output binary and clean") {
  const Ids ids;
  constexpr int kFrames = 2048;
  LaneSignals in(1, std::vector<float>(size_t(kFrames), 0.0f));
  for (int g = 0; g < 20; ++g) {
    for (int i = g * 80; i < g * 80 + 20; ++i) in[0][size_t(i)] = 1.0f;
  }
  const LaneSignals time = sweep_lanes(1, kFrames, 0.0f, 0.01f);
  const RigResult r = run_gate_delay(ids, in, time, 1);
  check_binary(r);
  CHECK(count_rising_edges(r.outlets[size_t(ids.out)][0]) >= 1);
}

TEST_CASE("gate_delay: bad samples on Inlet stay binary within 1e6 and recover") {
  const Ids ids;
  constexpr int kFrames = 512;
  for (float bad : bad_inlet_values()) {
    LaneSignals in = const_lanes(1, kFrames, 0.0f);
    for (int i = 0; i < 16; ++i) in[0][size_t(i)] = bad;
    for (int i = 200; i < 220; ++i) in[0][size_t(i)] = 1.0f;
    const RigResult r = run_gate_delay(ids, in, const_lanes(1, kFrames, 0.001f), 1);
    require_finite_bounded(r, 1.0);
    check_binary(r);
    const auto& out = r.outlets[size_t(ids.out)][0];
    CHECK(out[247] == 0.0f);
    CHECK(out[248] == 1.0f);
    CHECK(out[267] == 1.0f);
    CHECK(out[268] == 0.0f);
  }
}

TEST_CASE("gate_delay: invalid Time clamps to 0 or 2 s before rounding in scalar and SIMD") {
  const float nan = std::numeric_limits<float>::quiet_NaN();
  const float inf = std::numeric_limits<float>::infinity();
  for (float bad : {nan, inf, -inf}) {
    CAPTURE(bad);
    const std::array<float, 4> times = {bad, bad, bad, bad};
    const int delay = expected_delay_at_100_hz(bad);
    check_delayed_gate(direct_gate_delay_scalar(bad), delay);
    const auto simd = direct_gate_delay_simd(times);
    for (int lane = 0; lane < 4; ++lane) {
      CAPTURE(lane);
      check_delayed_gate(simd[size_t(lane)], expected_delay_at_100_hz(times[size_t(lane)]));
    }
  }
  const std::array<float, 4> mixed = {nan, inf, -inf, 0.5f};
  const auto simd = direct_gate_delay_simd(mixed);
  for (int lane = 0; lane < 4; ++lane) {
    CAPTURE(lane);
    check_delayed_gate(simd[size_t(lane)], expected_delay_at_100_hz(mixed[size_t(lane)]));
  }
}

TEST_CASE("gate_delay: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  const Ids ids;
  constexpr int kFrames = 1024;
  for (int lanes : {1, 4, 5, 16}) {
    const LaneSignals in = random_lane_signals(lanes, kFrames, 0.0f, 1.0f, 6301);
    const LaneSignals time = random_lane_signals(lanes, kFrames, 0.0f, 0.01f, 6302);
    const RigResult rs = run_gate_delay<GateDelayScalar>(ids, in, time, lanes);
    const RigResult rv = run_gate_delay<GateDelay>(ids, in, time, lanes);
    CAPTURE(lanes);
    require_bit_exact_all(rs, rv);
  }
}

TEST_CASE("gate_delay: block sizes 1 to 64 give bit-identical scalar and SIMD output") {
  const Ids ids;
  constexpr int kFrames = 512;
  const LaneSignals in = random_lane_signals(4, kFrames, 0.0f, 1.0f, 6401);
  const LaneSignals time = random_lane_signals(4, kFrames, 0.0f, 0.01f, 6402);
  const RigResult ref_scalar = run_gate_delay<GateDelayScalar>(ids, in, time, 4, 64);
  const RigResult ref_simd = run_gate_delay<GateDelay>(ids, in, time, 4, 64);
  require_bit_exact_all(ref_scalar, ref_simd);
  for (int block : {1, 2, 4, 8, 16, 32, 64}) {
    CAPTURE(block);
    const RigResult scalar = run_gate_delay<GateDelayScalar>(ids, in, time, 4, block);
    const RigResult simd = run_gate_delay<GateDelay>(ids, in, time, 4, block);
    require_bit_exact_all(ref_scalar, scalar);
    require_bit_exact_all(ref_simd, simd);
  }
}

TEST_CASE("gate_delay: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<GateDelay>();
}

TEST_CASE("gate_delay: CPU bench at 48 kHz, block 16, 16 Lanes is within budget") {
  const Ids ids;
  constexpr int kFrames = 48000;
  ModuleRig rig =
      ModuleRig::of<GateDelay>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  rig.set_inlet(ids.in, sine_lanes(16, kFrames, 40.0, kSr, 1.0));
  rig.set_param(ids.time, const_lanes(16, kFrames, 0.05f));
  check_bench_budget(rig, 1.0, "gate_delay");
}
