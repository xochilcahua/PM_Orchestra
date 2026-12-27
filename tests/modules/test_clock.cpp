// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/denormals.h>
#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "block_checks.h"
#include "clock/clock.h"
#include "module_checks.h"

using namespace pmot::block_checks;
using namespace pmot::module_checks;
using pmo::clock_block::Clock;
using pmo::clock_block::ClockScalar;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;

constexpr std::array<double, 20> kDivisions = {
    1.0 / 12.0, 0.125, 1.0 / 6.0, 0.1875, 0.25,
    1.0 / 3.0,  0.375, 0.5,       2.0 / 3.0, 0.75,
    1.0,        4.0 / 3.0, 1.5,   2.0,    8.0 / 3.0,
    3.0,        4.0,   6.0,       8.0,    16.0,
};

struct Ids {
  int reset = find_inlet<Clock>("reset");
  int out = find_outlet<Clock>("out");
  int phase = find_outlet<Clock>("phase");
  int sync = find_param<Clock>("sync");
  int rate = find_param<Clock>("rate");
  int division = find_param<Clock>("division");
  int swing = find_param<Clock>("swing");
};

int pulse_len(float sr) {
  const int n = int(std::floor(double(sr) * 0.001 + 0.5));
  return n > 1 ? n : 1;
}

std::vector<int64_t> pulse_starts(const std::vector<float>& out) {
  std::vector<int64_t> starts;
  for (size_t i = 0; i < out.size(); ++i) {
    if (out[i] > 0.5f && (i == 0 || out[i - 1] <= 0.5f)) starts.push_back(int64_t(i));
  }
  return starts;
}

void swing_step_phase(double pos, double swing, int64_t& step_out, double& phase_out) {
  const double pair = std::floor(pos * 0.5);
  const double u = pos - 2.0 * pair;
  const double first_len = 1.0 + swing;
  if (u < first_len) {
    step_out = int64_t(2.0 * pair);
    phase_out = u / first_len;
  } else {
    step_out = int64_t(2.0 * pair) + 1;
    phase_out = (u - first_len) / (1.0 - swing);
  }
  if (phase_out >= 1.0) phase_out = 0.99999994;
  if (phase_out < 0.0) phase_out = 0.0;
}

void check_binary_and_phase(const Ids& ids, const RigResult& r) {
  const auto& out_all = r.outlets[size_t(ids.out)];
  const auto& ph_all = r.outlets[size_t(ids.phase)];
  for (size_t l = 0; l < out_all.size(); ++l) {
    require_clean(out_all[l]);
    require_clean(ph_all[l]);
    for (size_t i = 0; i < out_all[l].size(); ++i) {
      const float ov = out_all[l][i];
      const bool ok_bin = pmot::bits(ov) == pmot::bits(0.0f) || pmot::bits(ov) == pmot::bits(1.0f);
      const float pv = ph_all[l][i];
      CAPTURE(l);
      CAPTURE(i);
      CHECK(ok_bin);
      CHECK(pv >= 0.0f);
      CHECK(pv < 1.0f);
    }
  }
}

template <class M = Clock>
RigResult run_clock(const Ids& ids, const LaneSignals* reset, const LaneSignals& sync,
                    const LaneSignals& rate, const LaneSignals& division, const LaneSignals& swing,
                    int lanes, int block = kBlock, float sr = kSr,
                    std::function<pmo::Transport(int)> transport = {}) {
  ModuleRig rig =
      ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = block, .sample_rate = sr, .seed = 301});
  if (reset) rig.set_inlet(ids.reset, *reset);
  rig.set_param(ids.sync, sync);
  rig.set_param(ids.rate, rate);
  rig.set_param(ids.division, division);
  rig.set_param(ids.swing, swing);
  if (transport) rig.set_transport(std::move(transport));
  return rig.run(int(rate[0].size()));
}

void run_10min_free_check(const Ids& ids, float rate_hz, float swing_val) {
  constexpr int kBlk = 64;
  constexpr int64_t kTotalFrames = 600ll * 48000ll;
  constexpr double kSrD = 48000.0;
  ClockScalar mod;
  mod.prepare(pmo::Setup{kSr, kBlk});
  mod.reset();

  const int n_in = int(Clock::info.inlets.size());
  const int n_param = int(Clock::info.params.size());
  const int n_out = int(Clock::info.outlets.size());
  std::vector<float> in_buf(size_t(n_in * kBlk), 0.0f);
  std::vector<float> param_buf(size_t(n_param * kBlk), 0.0f);
  std::vector<float> out_buf(size_t(n_out * kBlk), 0.0f);
  for (int i = 0; i < kBlk; ++i) {
    param_buf[size_t(ids.sync * kBlk + i)] = 0.0f;
    param_buf[size_t(ids.rate * kBlk + i)] = rate_hz;
    param_buf[size_t(ids.division * kBlk + i)] = 7.0f;
    param_buf[size_t(ids.swing * kBlk + i)] = swing_val;
  }
  std::unique_ptr<bool[]> connected(new bool[size_t(n_in)]);
  for (int k = 0; k < n_in; ++k) connected[size_t(k)] = false;
  std::vector<pmo::LaneBits> steady(size_t(n_param), 0);
  pmo::Rng rngs[4];
  pmo::Transport tr{120.0, 0.0, false};
  pmo::GroupSignals sig;
  sig.frames = kBlk;
  sig.connected = connected.get();
  sig.steady = steady.data();
  sig.rngs = rngs;
  sig.transport = &tr;

  const pmo::DenormalGuard guard;
  int64_t expected_count = 0;
  int64_t actual_count = 0;
  int64_t max_err = 0;
  float prev_out = 0.0f;
  const double step_frames = kSrD / double(rate_hz);
  const auto expected_frame_for = [&](int64_t step) {
    const int64_t pair = step / 2;
    const double steps_pos = double(pair) * 2.0 + ((step & 1) ? (1.0 + double(swing_val)) : 0.0);
    return steps_pos * step_frames;
  };

  for (int64_t base = 0; base < kTotalFrames; base += kBlk) {
    const bool fresh = base == 0;
    if (base == kBlk)
      for (int p = 0; p < n_param; ++p) steady[size_t(p)] = pmo::kAllLanes;
    pmo::LaneIo io(sig, 0, fresh, in_buf.data(), param_buf.data(), out_buf.data(), kBlk);
    mod.process(io);
    const float* out = out_buf.data() + ids.out * kBlk;
    const float* ph = out_buf.data() + ids.phase * kBlk;
    for (int i = 0; i < kBlk; ++i) {
      const float ov = out[i];
      const float pv = ph[i];
      if (!(pv >= 0.0f && pv < 1.0f)) {
        CAPTURE(rate_hz);
        CAPTURE(swing_val);
        CAPTURE(base + i);
        CAPTURE(pv);
        REQUIRE(pv >= 0.0f);
        REQUIRE(pv < 1.0f);
      }
      if (ov > 0.5f && prev_out <= 0.5f) {
        const double exp_f = expected_frame_for(actual_count);
        const int64_t err = int64_t(std::llround(std::fabs(double(base + i) - exp_f)));
        if (err > max_err) max_err = err;
        ++actual_count;
      }
      prev_out = ov;
    }
  }
  while (expected_frame_for(expected_count) < double(kTotalFrames)) ++expected_count;
  CAPTURE(rate_hz);
  CAPTURE(swing_val);
  CAPTURE(actual_count);
  CAPTURE(expected_count);
  CAPTURE(max_err);
  CHECK(std::llabs(actual_count - expected_count) <= 1);
  CHECK(max_err <= 1);
}

void run_10min_tempo_check(const Ids& ids, float swing_val) {
  constexpr int kBlk = 64;
  constexpr int64_t kTotalFrames = 600ll * 48000ll;
  constexpr double kSrD = 48000.0;
  constexpr double kTempo = 127.0;
  constexpr int kDivIdx = 7;
  constexpr double kDivBeats = kDivisions[kDivIdx];
  const double beats_per_frame = (kTempo / 60.0) / kSrD;
  ClockScalar mod;
  mod.prepare(pmo::Setup{kSr, kBlk});
  mod.reset();

  const int n_in = int(Clock::info.inlets.size());
  const int n_param = int(Clock::info.params.size());
  const int n_out = int(Clock::info.outlets.size());
  std::vector<float> in_buf(size_t(n_in * kBlk), 0.0f);
  std::vector<float> param_buf(size_t(n_param * kBlk), 0.0f);
  std::vector<float> out_buf(size_t(n_out * kBlk), 0.0f);
  for (int i = 0; i < kBlk; ++i) {
    param_buf[size_t(ids.sync * kBlk + i)] = 1.0f;
    param_buf[size_t(ids.rate * kBlk + i)] = 2.0f;
    param_buf[size_t(ids.division * kBlk + i)] = float(kDivIdx);
    param_buf[size_t(ids.swing * kBlk + i)] = swing_val;
  }
  std::unique_ptr<bool[]> connected(new bool[size_t(n_in)]);
  for (int k = 0; k < n_in; ++k) connected[size_t(k)] = false;
  std::vector<pmo::LaneBits> steady(size_t(n_param), 0);
  pmo::Rng rngs[4];
  pmo::Transport tr{kTempo, 0.0, true};
  pmo::GroupSignals sig;
  sig.frames = kBlk;
  sig.connected = connected.get();
  sig.steady = steady.data();
  sig.rngs = rngs;
  sig.transport = &tr;

  const pmo::DenormalGuard guard;
  int64_t actual_count = 0;
  int64_t max_err = 0;
  float prev_out = 0.0f;
  const auto expected_frame_for = [&](int64_t step) {
    const int64_t pair = step / 2;
    const double steps_pos = double(pair) * 2.0 + ((step & 1) ? (1.0 + double(swing_val)) : 0.0);
    return (steps_pos * kDivBeats) / beats_per_frame;
  };

  for (int64_t base = 0; base < kTotalFrames; base += kBlk) {
    const bool fresh = base == 0;
    if (base == kBlk)
      for (int p = 0; p < n_param; ++p) steady[size_t(p)] = pmo::kAllLanes;
    tr.beat = double(base) * beats_per_frame;
    pmo::LaneIo io(sig, 0, fresh, in_buf.data(), param_buf.data(), out_buf.data(), kBlk);
    mod.process(io);
    const float* out = out_buf.data() + ids.out * kBlk;
    for (int i = 0; i < kBlk; ++i) {
      const float ov = out[i];
      if (ov > 0.5f && prev_out <= 0.5f) {
        const double exp_f = expected_frame_for(actual_count);
        const int64_t err = int64_t(std::llround(std::fabs(double(base + i) - exp_f)));
        if (err > max_err) max_err = err;
        ++actual_count;
      }
      prev_out = ov;
    }
  }
  int64_t expected_count = 0;
  while (expected_frame_for(expected_count) < double(kTotalFrames)) ++expected_count;
  CAPTURE(swing_val);
  CAPTURE(actual_count);
  CAPTURE(expected_count);
  CAPTURE(max_err);
  CHECK(std::llabs(actual_count - expected_count) <= 1);
  CHECK(max_err <= 1);
}

}

TEST_CASE("clock: ports, group, Parameter ranges, defaults, Curves and Choices match spec") {
  const Ids ids;
  CHECK(std::string(Clock::info.type) == "clock");
  CHECK(std::string(Clock::info.group) == "Clock");
  CHECK(Clock::info.inlets.size() == 1);
  CHECK(Clock::info.outlets.size() == 2);
  CHECK(Clock::info.params.size() == 4);
  CHECK(std::string(Clock::info.inlets[size_t(ids.reset)].label) == "Reset");
  CHECK(std::string(Clock::info.outlets[size_t(ids.out)].label) == "Pulse");
  CHECK(std::string(Clock::info.outlets[size_t(ids.phase)].label) == "Phase");

  const auto& sync = Clock::info.params[size_t(ids.sync)];
  check_choice_options(sync, {"Free", "Tempo"});
  CHECK(sync.def == 1.0f);

  const auto& rate = Clock::info.params[size_t(ids.rate)];
  CHECK(std::string(rate.label) == "Rate");
  CHECK(rate.min == doctest::Approx(0.01));
  CHECK(rate.max == 200.0f);
  CHECK(rate.def == 2.0f);
  CHECK(rate.unit == pmo::Unit::Hertz);
  CHECK(rate.curve == pmo::Curve::logarithmic());

  const auto& div = Clock::info.params[size_t(ids.division)];
  check_choice_options(div, {"1/32t", "1/32", "1/16t", "1/32.", "1/16", "1/8t", "1/16.", "1/8",
                             "1/4t", "1/8.", "1/4", "1/2t", "1/4.", "1/2", "1t", "1/2.", "1",
                             "1.", "2 bars", "4 bars"});
  CHECK(div.def == 7.0f);

  const auto& swing = Clock::info.params[size_t(ids.swing)];
  CHECK(std::string(swing.label) == "Swing");
  CHECK(swing.min == 0.0f);
  CHECK(swing.max == 0.75f);
  CHECK(swing.def == 0.0f);
  CHECK(swing.curve == pmo::Curve::linear());
}

TEST_CASE("clock: Free mode starts with pulse, respects Reset and swing 0, 1/3, 0.75") {
  const Ids ids;
  constexpr int kFrames = 48000;
  constexpr float kRate = 10.0f;
  const double step_f = double(kSr) / double(kRate);
  const int plen = pulse_len(kSr);

  for (float sw : {0.0f, 1.0f / 3.0f, 0.75f}) {
    const RigResult r = run_clock(ids, nullptr, const_lanes(1, kFrames, 0.0f),
                                  const_lanes(1, kFrames, kRate), const_lanes(1, kFrames, 7.0f),
                                  const_lanes(1, kFrames, sw), 1);
    check_binary_and_phase(ids, r);
    const auto& out = r.outlets[size_t(ids.out)][0];
    const auto& ph = r.outlets[size_t(ids.phase)][0];
    CHECK(out[0] == 1.0f);
    CHECK(out[size_t(plen - 1)] == 1.0f);
    CHECK(out[size_t(plen)] == 0.0f);
    CHECK(ph[0] == 0.0f);

    const std::vector<int64_t> starts = pulse_starts(out);
    REQUIRE(starts.size() == 10);
    for (size_t s = 0; s < starts.size(); ++s) {
      const int64_t pair = int64_t(s / 2);
      const double pos = double(pair) * 2.0 + ((s & 1) ? (1.0 + double(sw)) : 0.0);
      const double exp_frame = pos * step_f;
      CAPTURE(sw);
      CAPTURE(s);
      CAPTURE(exp_frame);
      CHECK(std::fabs(double(starts[s]) - exp_frame) <= 1.0);
    }

    const int mid_even = int(std::llround(0.5 * (1.0 + double(sw)) * step_f));
    CAPTURE(sw);
    require_close_abs(ph[size_t(mid_even)], 0.5, 0.01);
  }

  LaneSignals reset = const_lanes(1, kFrames, 0.0f);
  reset[0][1000] = 1.0f;
  reset[0][1001] = 1.0f;
  const RigResult rr = run_clock(ids, &reset, const_lanes(1, kFrames, 0.0f),
                                 const_lanes(1, kFrames, 10.0f), const_lanes(1, kFrames, 7.0f),
                                 const_lanes(1, kFrames, 1.0f / 3.0f), 1);
  const auto& rout = rr.outlets[size_t(ids.out)][0];
  const auto& rph = rr.outlets[size_t(ids.phase)][0];
  CHECK(rout[999] == 0.0f);
  CHECK(rout[1000] == 1.0f);
  CHECK(rph[1000] == 0.0f);
  const std::vector<int64_t> rstarts = pulse_starts(rout);
  bool found_reset_next = false;
  for (size_t s = 0; s + 1 < rstarts.size(); ++s) {
    if (rstarts[s] == 1000) {
      const double exp_next = 1000.0 + (1.0 + 1.0 / 3.0) * step_f;
      CHECK(std::fabs(double(rstarts[s + 1]) - exp_next) <= 1.0);
      found_reset_next = true;
    }
  }
  CHECK(found_reset_next);
}

TEST_CASE("clock: Tempo mode follows changing tempo, loops, jumps, swing and Reset ignored") {
  const Ids ids;

  SUBCASE("host playing with tempo change, loop and forward jump") {
    constexpr int kFrames = 96000;
    const int b_tempo_change = 24000 / kBlock;
    const int b_loop = 48000 / kBlock;
    const int b_jump = 72000 / kBlock;
    LaneSignals reset = const_lanes(1, kFrames, 0.0f);
    reset[0][1000] = 1.0f;

    auto transport = [&](int block) {
      if (block < b_tempo_change) {
        const double beat = double(block * kBlock) * (120.0 / 60.0) / double(kSr);
        return pmo::Transport{120.0, beat, true};
      }
      if (block < b_loop) {
        const double base = double(b_tempo_change * kBlock) * (120.0 / 60.0) / double(kSr);
        const double beat = base + double((block - b_tempo_change) * kBlock) * (180.0 / 60.0) / double(kSr);
        return pmo::Transport{180.0, beat, true};
      }
      if (block < b_jump) {
        const double beat = double((block - b_loop) * kBlock) * (120.0 / 60.0) / double(kSr);
        return pmo::Transport{120.0, beat, true};
      }
      const double beat = 5.3 + double((block - b_jump) * kBlock) * (120.0 / 60.0) / double(kSr);
      return pmo::Transport{120.0, beat, true};
    };

    const RigResult r = run_clock(ids, &reset, const_lanes(1, kFrames, 1.0f),
                                  const_lanes(1, kFrames, 2.0f), const_lanes(1, kFrames, 10.0f),
                                  const_lanes(1, kFrames, 0.0f), 1, kBlock, kSr, transport);
    check_binary_and_phase(ids, r);
    const auto& out = r.outlets[size_t(ids.out)][0];
    CHECK(out[0] == 1.0f);
    CHECK(out[1000] == 0.0f);
    CHECK(out[48000] == 1.0f);
    CHECK(out[72000] == 0.0f);

    const std::vector<int64_t> starts = pulse_starts(out);
    int64_t jump_next = -1;
    for (int64_t s : starts) {
      if (s > 72000) {
        jump_next = s;
        break;
      }
    }
    const double exp_jump_next = 72000.0 + (0.7 / (120.0 / 60.0)) * double(kSr);
    CHECK(std::fabs(double(jump_next) - exp_jump_next) <= 1.0);
  }

  SUBCASE("host stops and runs freely at the tempo of the standing host, then snaps back on restart") {
    constexpr int kFrames = 144000;
    const int b_stop = 48000 / kBlock;
    const int b_start = 96000 / kBlock;
    auto transport = [&](int block) {
      if (block < b_stop) {
        return pmo::Transport{120.0, double(block * kBlock) * (120.0 / 60.0) / double(kSr), true};
      }
      if (block < b_start) {
        return pmo::Transport{90.0, 2.0, false};
      }
      return pmo::Transport{120.0, 10.0 + double((block - b_start) * kBlock) * (120.0 / 60.0) / double(kSr), true};
    };
    const RigResult r = run_clock(ids, nullptr, const_lanes(1, kFrames, 1.0f),
                                  const_lanes(1, kFrames, 2.0f), const_lanes(1, kFrames, 10.0f),
                                  const_lanes(1, kFrames, 0.0f), 1, kBlock, kSr, transport);
    const std::vector<int64_t> starts = pulse_starts(r.outlets[size_t(ids.out)][0]);
    std::vector<int64_t> stopped;
    for (int64_t s : starts)
      if (s >= 48000 && s < 96000) stopped.push_back(s);
    REQUIRE(stopped.size() >= 2);
    CHECK(std::fabs(double(stopped[1] - stopped[0]) - 32000.0) <= 2.0);
    CHECK(r.outlets[size_t(ids.out)][0][96000] == 1.0f);
    CHECK(r.outlets[size_t(ids.phase)][0][96000] == 0.0f);
  }

  SUBCASE("host stopping just before the end of a pair emits one pulse with phase 0") {
    constexpr int kFrames = 256;
    const double beat_step = (120.0 / 60.0) / double(kSr);
    const double start_beat = 1.0 - double(kBlock) * beat_step - 2e-7;
    auto transport = [&](int block) {
      if (block == 0) return pmo::Transport{120.0, start_beat, true};
      return pmo::Transport{120.0, 1.0 - 2e-7, false};
    };
    const RigResult r = run_clock(ids, nullptr, const_lanes(1, kFrames, 1.0f),
                                  const_lanes(1, kFrames, 2.0f), const_lanes(1, kFrames, 7.0f),
                                  const_lanes(1, kFrames, 0.0f), 1, kBlock, kSr, transport);
    check_binary_and_phase(ids, r);
    const auto& out = r.outlets[size_t(ids.out)][0];
    const auto& ph = r.outlets[size_t(ids.phase)][0];
    const int plen = pulse_len(kSr);
    CHECK(out[size_t(kBlock - 1)] == 0.0f);
    CHECK(out[size_t(kBlock)] == 1.0f);
    CHECK(ph[size_t(kBlock)] == 0.0f);
    CHECK(ph[size_t(kBlock + 1)] > 0.0f);
    CHECK(ph[size_t(kBlock + 1)] < 0.01f);
    CHECK(out[size_t(kBlock + plen - 1)] == 1.0f);
    CHECK(out[size_t(kBlock + plen)] == 0.0f);
  }

  SUBCASE("swing 1/3 and 0.75 in Tempo mode match exact beat positions") {
    constexpr int kFrames = 96000;
    const double div_beats = kDivisions[7];
    auto transport = [](int block) {
      return pmo::Transport{120.0, double(block * kBlock) * (120.0 / 60.0) / double(kSr), true};
    };
    for (float sw : {0.0f, 1.0f / 3.0f, 0.75f}) {
      const RigResult r = run_clock(ids, nullptr, const_lanes(1, kFrames, 1.0f),
                                    const_lanes(1, kFrames, 2.0f), const_lanes(1, kFrames, 7.0f),
                                    const_lanes(1, kFrames, sw), 1, kBlock, kSr, transport);
      const std::vector<int64_t> starts = pulse_starts(r.outlets[size_t(ids.out)][0]);
      REQUIRE(starts.size() == 8);
      for (size_t s = 0; s < starts.size(); ++s) {
        const int64_t pair = int64_t(s / 2);
        const double step_pos = double(pair) * 2.0 + ((s & 1) ? (1.0 + double(sw)) : 0.0);
        const double exp_frame = step_pos * div_beats / 2.0 * double(kSr);
        CAPTURE(sw);
        CAPTURE(s);
        CHECK(std::fabs(double(starts[s]) - exp_frame) <= 1.0);
      }
    }
  }
}

TEST_CASE("clock: 10 minutes at 48 kHz stays within 1 frame in Free and Tempo modes") {
  const Ids ids;
  for (float sw : {0.0f, 1.0f / 3.0f, 0.75f}) {
    run_10min_free_check(ids, 1.7f, sw);
    run_10min_tempo_check(ids, sw);
  }
}

TEST_CASE("clock: audio-rate movement of Rate and Swing keeps outputs clean and in range") {
  const Ids ids;
  constexpr int kFrames = 4096;
  const LaneSignals rate = sweep_lanes(1, kFrames, 0.5f, 40.0f);
  const LaneSignals swing = sweep_lanes(1, kFrames, 0.0f, 0.75f);
  const RigResult r = run_clock(ids, nullptr, const_lanes(1, kFrames, 0.0f), rate,
                                const_lanes(1, kFrames, 7.0f), swing, 1);
  check_binary_and_phase(ids, r);
  CHECK(pulse_starts(r.outlets[size_t(ids.out)][0]).size() >= 1);
}

TEST_CASE("clock: bad samples on Reset stay finite within 1e6 and recover cleanly") {
  const Ids ids;
  constexpr int kFrames = 512;
  for (float bad : bad_inlet_values()) {
    LaneSignals reset = const_lanes(1, kFrames, 0.0f);
    for (int i = 0; i < 16; ++i) reset[0][size_t(i)] = bad;
    reset[0][200] = 1.0f;
    const RigResult r = run_clock(ids, &reset, const_lanes(1, kFrames, 0.0f),
                                  const_lanes(1, kFrames, 5.0f), const_lanes(1, kFrames, 7.0f),
                                  const_lanes(1, kFrames, 0.0f), 1);
    require_finite_bounded(r, 1.0);
    check_binary_and_phase(ids, r);
    CHECK(r.outlets[size_t(ids.out)][0][200] == 1.0f);
    CHECK(r.outlets[size_t(ids.phase)][0][200] == 0.0f);
  }
}

TEST_CASE("clock: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  const Ids ids;
  constexpr int kFrames = 1024;
  auto transport = [](int block) {
    return pmo::Transport{123.0, double(block * kBlock) * (123.0 / 60.0) / double(kSr), (block % 40) < 25};
  };
  for (int lanes : {1, 4, 5, 16}) {
    const LaneSignals reset = random_lane_signals(lanes, kFrames, 0.0f, 1.0f, 5101);
    const LaneSignals rate = random_lane_signals(lanes, kFrames, 1.0f, 50.0f, 5102);
    const LaneSignals swing = random_lane_signals(lanes, kFrames, 0.0f, 0.75f, 5103);
    std::vector<float> syncs(size_t(lanes), 0.0f);
    std::vector<float> divs(size_t(lanes), 0.0f);
    for (int l = 0; l < lanes; ++l) {
      syncs[size_t(l)] = float(l % 2);
      divs[size_t(l)] = float(l % 20);
    }
    const RigResult rs = run_clock<ClockScalar>(ids, &reset, const_per_lane(syncs, kFrames), rate,
                                                const_per_lane(divs, kFrames), swing, lanes, kBlock,
                                                kSr, transport);
    const RigResult rv = run_clock<Clock>(ids, &reset, const_per_lane(syncs, kFrames), rate,
                                          const_per_lane(divs, kFrames), swing, lanes, kBlock, kSr,
                                          transport);
    CAPTURE(lanes);
    require_bit_exact_all(rs, rv);
  }
}

TEST_CASE("clock: block sizes 1 and 64 give bit-identical output") {
  const Ids ids;
  constexpr int kFrames = 512;
  const LaneSignals reset = random_lane_signals(4, kFrames, 0.0f, 1.0f, 5201);
  const LaneSignals rate = random_lane_signals(4, kFrames, 2.0f, 40.0f, 5202);
  const LaneSignals swing = random_lane_signals(4, kFrames, 0.0f, 0.75f, 5203);
  const LaneSignals sync = const_per_lane({0, 1, 0, 1}, kFrames);
  const LaneSignals div = const_per_lane({4, 7, 10, 12}, kFrames);
  auto tr1 = [](int block) { return pmo::Transport{175.78125, double(block) / 16384.0, true}; };
  auto tr64 = [](int block) { return pmo::Transport{175.78125, double(block * 64) / 16384.0, true}; };
  const RigResult r1 = run_clock(ids, &reset, sync, rate, div, swing, 4, 1, kSr, tr1);
  const RigResult r64 = run_clock(ids, &reset, sync, rate, div, swing, 4, 64, kSr, tr64);
  require_bit_exact_all(r1, r64);
}

TEST_CASE("clock: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<Clock>();
}

TEST_CASE("clock: CPU bench at 48 kHz, block 16, 16 Lanes is within budget") {
  const Ids ids;
  constexpr int kFrames = 48000;
  ModuleRig rig = ModuleRig::of<Clock>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  rig.set_param(ids.sync, const_lanes(16, kFrames, 0.0f));
  rig.set_param(ids.rate, const_lanes(16, kFrames, 4.0f));
  rig.set_param(ids.division, const_lanes(16, kFrames, 7.0f));
  rig.set_param(ids.swing, const_lanes(16, kFrames, 0.25f));
  check_bench_budget(rig, 1.0, "clock");
}

TEST_CASE("clock: Tempo mode gives the first pulse when one sample is a tiny part of a long Division") {
  const Ids ids;
  constexpr int kFrames = 6400;
  constexpr float kHighRate = 192000.0f;
  const auto longest = std::max_element(std::begin(kDivisions), std::end(kDivisions));
  const int division = int(longest - std::begin(kDivisions));
  for (double start : {0.0, 2.0 * *longest}) {
    const auto transport = [&](int block) {
      return pmo::Transport{20.0, start + double(block * kBlock) * (20.0 / 60.0) / double(kHighRate), true};
    };
    const RigResult r = run_clock(ids, nullptr, const_lanes(1, kFrames, 1.0f), const_lanes(1, kFrames, 2.0f),
                                  const_lanes(1, kFrames, float(division)), const_lanes(1, kFrames, 0.0f), 1, kBlock,
                                  kHighRate, transport);
    CAPTURE(start);
    CHECK(pulse_starts(r.outlets[size_t(ids.out)][0]) == std::vector<int64_t>{0});
  }
}

TEST_CASE("clock: Tempo mode keeps the pulse when a host loop lands a little late, gives it once, and adds none mid-step") {
  const Ids ids;
  constexpr int kFrames = 9600;
  constexpr int kJumpFrame = 4800;
  const double beat_step = (120.0 / 60.0) / double(kSr);
  const auto pulses = [&](double before, double after) {
    const auto transport = [&](int block) {
      const int frame = block * kBlock;
      return frame < kJumpFrame ? pmo::Transport{120.0, before + double(frame - kJumpFrame) * beat_step, true}
                                : pmo::Transport{120.0, after + double(frame - kJumpFrame) * beat_step, true};
    };
    const RigResult r = run_clock(ids, nullptr, const_lanes(1, kFrames, 1.0f), const_lanes(1, kFrames, 2.0f),
                                  const_lanes(1, kFrames, 10.0f), const_lanes(1, kFrames, 0.0f), 1, kBlock, kSr, transport);
    return pulse_starts(r.outlets[size_t(ids.out)][0]);
  };
  CHECK(pulses(7.999, 4.001) == std::vector<int64_t>{kJumpFrame});
  CHECK(pulses(8.01, 4.01).size() == 1);
  CHECK(pulses(7.9, 4.5).empty());
  CHECK(pulses(4.5, 8.001) == std::vector<int64_t>{kJumpFrame});
}
