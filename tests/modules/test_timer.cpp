// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/testing/module_rig.h>

#include <cmath>
#include <cstdint>
#include <string>
#include <type_traits>
#include <vector>

#include "block_checks.h"
#include "module_checks.h"
#include "support/bits.h"
#include "timer/timer.h"

using namespace pmot::block_checks;
using namespace pmot::module_checks;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;
using pmo::timer_block::Timer;
using pmo::timer_block::TimerScalar;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;

struct Ids {
  int start = find_inlet<Timer>("start");
  int stop = find_inlet<Timer>("stop");
  int out = find_outlet<Timer>("out");
  int rate = find_outlet<Timer>("rate");
  int running = find_outlet<Timer>("running");
};

template <class M = Timer>
RigResult run_timer(const Ids& ids, const LaneSignals& start, const LaneSignals* stop, int lanes,
                    int block = kBlock, float sr = kSr) {
  ModuleRig rig =
      ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block, .sample_rate = sr, .seed = 305});
  rig.set_inlet(ids.start, start);
  if (stop) rig.set_inlet(ids.stop, *stop);
  return rig.run(int(start[0].size()));
}

}

TEST_CASE("timer: ports, group match spec") {
  const Ids ids;
  CHECK(std::string(Timer::info.type) == "timer");
  CHECK(std::string(Timer::info.group) == "Clock");
  CHECK(Timer::info.inlets.size() == 2);
  CHECK(Timer::info.outlets.size() == 3);
  CHECK(Timer::info.params.size() == 0);
  CHECK(std::string(Timer::info.inlets[size_t(ids.start)].label) == "Start");
  CHECK(std::string(Timer::info.inlets[size_t(ids.stop)].label) == "Stop");
  CHECK(std::string(Timer::info.outlets[size_t(ids.out)].label) == "Time");
  CHECK(std::string(Timer::info.outlets[size_t(ids.rate)].label) == "Rate");
  CHECK(std::string(Timer::info.outlets[size_t(ids.running)].label) == "Elapsed");
}

TEST_CASE("timer: unconnected Stop measures between Start Rises; connected Stop measures Start to Stop") {
  const Ids ids;
  constexpr int kFrames = 512;

  SUBCASE("no Cable at Stop measures interval between consecutive Start Rises") {
    LaneSignals start = const_lanes(1, kFrames, 0.0f);
    start[0][10] = 1.0f;
    start[0][110] = 1.0f;
    start[0][360] = 1.0f;
    const RigResult r = run_timer(ids, start, nullptr, 1, kBlock, kSr);
    const auto& out = r.outlets[size_t(ids.out)][0];
    const auto& rate = r.outlets[size_t(ids.rate)][0];
    const auto& run = r.outlets[size_t(ids.running)][0];
    for (int i = 0; i < 10; ++i) {
      CHECK(out[size_t(i)] == 0.0f);
      CHECK(rate[size_t(i)] == 0.0f);
      CHECK(run[size_t(i)] == 0.0f);
    }
    CHECK(out[10] == 0.0f);
    CHECK(rate[10] == 0.0f);
    CHECK(run[10] == 0.0f);
    require_close_abs(run[11], 1.0 / double(kSr), 1e-7);
    require_close_abs(run[109], 99.0 / double(kSr), 1e-7);
    require_close_abs(out[110], 100.0 / double(kSr), 1e-7);
    require_close_rel(rate[110], double(kSr) / 100.0, 1e-6);
    CHECK(run[110] == 0.0f);
    require_close_abs(out[359], 100.0 / double(kSr), 1e-7);
    require_close_abs(out[360], 250.0 / double(kSr), 1e-7);
    require_close_rel(rate[360], double(kSr) / 250.0, 1e-6);
    CHECK(run[360] == 0.0f);
    require_close_abs(run[400], 40.0 / double(kSr), 1e-7);
  }

  SUBCASE("Cable at Stop ignores second Start measurement and requires Start before Stop") {
    LaneSignals start = const_lanes(1, kFrames, 0.0f);
    LaneSignals stop = const_lanes(1, kFrames, 0.0f);
    stop[0][5] = 1.0f;
    start[0][20] = 1.0f;
    start[0][120] = 1.0f;
    stop[0][200] = 1.0f;
    stop[0][250] = 1.0f;
    const RigResult r = run_timer(ids, start, &stop, 1, kBlock, kSr);
    const auto& out = r.outlets[size_t(ids.out)][0];
    const auto& rate = r.outlets[size_t(ids.rate)][0];
    const auto& run = r.outlets[size_t(ids.running)][0];
    CHECK(out[5] == 0.0f);
    CHECK(rate[5] == 0.0f);
    CHECK(run[5] == 0.0f);
    CHECK(out[120] == 0.0f);
    CHECK(rate[120] == 0.0f);
    CHECK(run[120] == 0.0f);
    CHECK(out[199] == 0.0f);
    require_close_abs(out[200], 80.0 / double(kSr), 1e-7);
    require_close_rel(rate[200], double(kSr) / 80.0, 1e-6);
    require_close_abs(out[250], 80.0 / double(kSr), 1e-7);
    require_close_rel(rate[250], double(kSr) / 80.0, 1e-6);
  }

  SUBCASE("connected Stop held low differs from unconnected Stop") {
    LaneSignals start = const_lanes(1, kFrames, 0.0f);
    LaneSignals stop = const_lanes(1, kFrames, 0.0f);
    start[0][10] = 1.0f;
    start[0][110] = 1.0f;
    const RigResult r_unconn = run_timer(ids, start, nullptr, 1, kBlock, kSr);
    const RigResult r_conn = run_timer(ids, start, &stop, 1, kBlock, kSr);
    require_close_abs(r_unconn.outlets[size_t(ids.out)][0][110], 100.0 / double(kSr), 1e-7);
    CHECK(r_conn.outlets[size_t(ids.out)][0][110] == 0.0f);
    CHECK(r_conn.outlets[size_t(ids.rate)][0][110] == 0.0f);
  }
}

TEST_CASE("timer: Elapsed stops growing at 1000 s") {
  const Ids ids;
  constexpr float kLowSr = 100.0f;
  constexpr int kFrames = 102400;
  LaneSignals start = const_lanes(1, kFrames, 0.0f);
  start[0][10] = 1.0f;
  const RigResult r = run_timer(ids, start, nullptr, 1, 64, kLowSr);
  const auto& run = r.outlets[size_t(ids.running)][0];
  require_close_abs(run[100009], 999.99, 1e-3);
  CHECK(run[100010] == 1000.0f);
  CHECK(run[102399] == 1000.0f);
}

TEST_CASE("timer: frame counters are saturating uint32 in scalar and u4 in SIMD") {
  static_assert(std::is_same_v<pmo::timer_block::TimerState<float>::Counter, uint32_t>);
  static_assert(std::is_same_v<pmo::timer_block::TimerState<pmo::f4>::Counter, pmo::dsp::u4>);
  CHECK(true);
}

TEST_CASE("timer: direct seconds, rate and elapsed formulas reach 1000 s at 48 and 768 kHz") {
  using namespace pmo::timer_block;
  CHECK(timer_time_seconds(48000000.0f, 48000.0f) == 1000.0f);
  CHECK(timer_elapsed_seconds(48000000.0f, 48000.0f) == 1000.0f);
  CHECK(timer_elapsed_seconds(48001000.0f, 48000.0f) == 1000.0f);
  CHECK(timer_time_seconds(768000000.0f, 768000.0f) == 1000.0f);
  CHECK(timer_elapsed_seconds(768000000.0f, 768000.0f) == 1000.0f);
  CHECK(timer_elapsed_seconds(767232000.0f, 768000.0f) < 1000.0f);
  CHECK(timer_elapsed_seconds(768010000.0f, 768000.0f) == 1000.0f);
  CHECK(timer_rate(48000000.0f, 48000.0f) == 1.0e-3f);
  CHECK(timer_rate(0.0f, 48000.0f) == 0.0f);
}

TEST_CASE("timer: direct formulas give identical bits in scalar and f4") {
  using namespace pmo::timer_block;
  const float rates[] = {1.0f, 100.0f, 48000.0f, 96000.0f, 192000.0f, 768000.0f};
  const uint32_t frame_values[] = {
      0u, 1u, 2u, 47u, 48u, 49u, 47999u, 48000u, 48001u, 767999u, 768000u, 768001u,
      16777216u, 16777217u, 48000000u, 252144000u, 48001000u, 768000000u, 768010000u,
      0xFFFFFFFFu};
  for (float sr : rates) {
    for (uint32_t frames : frame_values) {
      const float frames_scalar = pmo::dsp::to_float(frames);
      const pmo::f4 frames_vec = pmo::dsp::to_float(pmo::dsp::u4(frames));
      const float time_scalar = timer_time_seconds(frames_scalar, sr);
      const pmo::f4 time_vec = timer_time_seconds(frames_vec, pmo::f4(sr));
      const float rate_scalar = timer_rate(frames_scalar, sr);
      const pmo::f4 rate_vec = timer_rate(frames_vec, pmo::f4(sr));
      const float elapsed_scalar = timer_elapsed_seconds(frames_scalar, sr);
      const pmo::f4 elapsed_vec = timer_elapsed_seconds(frames_vec, pmo::f4(sr));
      CAPTURE(sr);
      CAPTURE(frames);
      CHECK(pmot::bits(time_scalar) == pmot::bits(time_vec[0]));
      CHECK(pmot::bits(rate_scalar) == pmot::bits(rate_vec[0]));
      CHECK(pmot::bits(elapsed_scalar) == pmot::bits(elapsed_vec[0]));
    }
  }
}

TEST_CASE("timer: bad samples on both Inlets stay finite within 1e6 and recover") {
  const Ids ids;
  constexpr int kFrames = 256;
  for (int which = 0; which < 2; ++which) {
    for (float bad : bad_inlet_values()) {
      LaneSignals start = const_lanes(1, kFrames, 0.0f);
      LaneSignals stop = const_lanes(1, kFrames, 0.0f);
      for (int i = 0; i < 16; ++i) {
        if (which == 0) start[0][size_t(i)] = bad;
        else stop[0][size_t(i)] = bad;
      }
      start[0][100] = 1.0f;
      stop[0][148] = 1.0f;
      const RigResult r = run_timer(ids, start, &stop, 1);
      require_finite_bounded(r, 1.0e6);
      require_close_abs(r.outlets[size_t(ids.out)][0][148], 48.0 / double(kSr), 1e-7);
      require_close_rel(r.outlets[size_t(ids.rate)][0][148], double(kSr) / 48.0, 1e-6);
    }
  }
}

TEST_CASE("timer: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes across block sizes") {
  const Ids ids;
  constexpr int kFrames = 512;
  for (int lanes : {1, 4, 5, 16}) {
    const LaneSignals start = random_lane_signals(lanes, kFrames, 0.0f, 1.0f, 5701);
    const LaneSignals stop = random_lane_signals(lanes, kFrames, 0.0f, 1.0f, 5702);
    for (int block : {1, 2, 4, 8, 16, 32, 64}) {
      CAPTURE(lanes);
      CAPTURE(block);
      const RigResult rs1 = run_timer<TimerScalar>(ids, start, nullptr, lanes, block);
      const RigResult rv1 = run_timer<Timer>(ids, start, nullptr, lanes, block);
      require_bit_exact_all(rs1, rv1);
      const RigResult rs2 = run_timer<TimerScalar>(ids, start, &stop, lanes, block);
      const RigResult rv2 = run_timer<Timer>(ids, start, &stop, lanes, block);
      require_bit_exact_all(rs2, rv2);
    }
  }
}

TEST_CASE("timer: every block size from 1 to 64 gives bit-identical output") {
  const Ids ids;
  constexpr int kFrames = 512;
  const LaneSignals start = random_lane_signals(4, kFrames, 0.0f, 1.0f, 5801);
  const LaneSignals stop = random_lane_signals(4, kFrames, 0.0f, 1.0f, 5802);
  const RigResult ref = run_timer(ids, start, &stop, 4, 64);
  for (int block : {1, 2, 4, 8, 16, 32, 64}) {
    CAPTURE(block);
    const RigResult r = run_timer(ids, start, &stop, 4, block);
    require_bit_exact_all(ref, r);
  }
}

TEST_CASE("timer: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<Timer>();
}

TEST_CASE("timer: CPU bench at 48 kHz, block 16, 16 Lanes is within budget") {
  const Ids ids;
  constexpr int kFrames = 48000;
  LaneSignals start(16, std::vector<float>(size_t(kFrames), 0.0f));
  LaneSignals stop(16, std::vector<float>(size_t(kFrames), 0.0f));
  for (int l = 0; l < 16; ++l) {
    for (int i = 0; i < kFrames; i += 2400) start[size_t(l)][size_t(i)] = 1.0f;
    for (int i = 1000; i < kFrames; i += 2400) stop[size_t(l)][size_t(i)] = 1.0f;
  }
  ModuleRig rig = ModuleRig::of<Timer>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  rig.set_inlet(ids.start, start);
  rig.set_inlet(ids.stop, stop);
  check_bench_budget(rig, 1.0, "timer");
}
