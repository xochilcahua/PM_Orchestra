// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/analyze/measure.h>
#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <optional>
#include <vector>

#include "module_checks.h"
#include "lfo/lfo.h"

using namespace pmot::module_checks;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;
using pmo::lfo::Lfo;
using pmo::lfo::LfoScalar;

namespace {

constexpr int kBlock = 16;
constexpr double kPi = 3.141592653589793;

struct Run {
  int lanes = 1;
  int frames = 4800;
  float sr = 48000.0f;
  float shape = 0.0f;
  float rate = 1.0f;
  float sync = 0.0f;
  float division = 10.0f;
  float offset = 0.0f;
  uint64_t seed = 42;
  std::optional<LaneSignals> rate_sig;
  std::optional<LaneSignals> offset_sig;
  std::optional<LaneSignals> reset_sig;
  std::function<pmo::Transport(int)> transport;
};

template <class M = Lfo>
RigResult run_lfo(const Run& c) {
  ModuleRig rig = ModuleRig::of<M>(
      RigConfig{.lanes = c.lanes, .block = kBlock, .sample_rate = c.sr, .seed = c.seed});
  rig.set_param(Lfo::kShape, const_lanes(c.lanes, c.frames, c.shape));
  if (c.rate_sig)
    rig.set_param(Lfo::kRate, *c.rate_sig);
  else
    rig.set_param(Lfo::kRate, const_lanes(c.lanes, c.frames, c.rate));
  rig.set_param(Lfo::kSync, const_lanes(c.lanes, c.frames, c.sync));
  rig.set_param(Lfo::kDivision, const_lanes(c.lanes, c.frames, c.division));
  if (c.offset_sig)
    rig.set_param(Lfo::kPhaseOffset, *c.offset_sig);
  else
    rig.set_param(Lfo::kPhaseOffset, const_lanes(c.lanes, c.frames, c.offset));
  if (c.reset_sig) rig.set_inlet(Lfo::kReset, *c.reset_sig);
  if (c.transport) rig.set_transport(c.transport);
  return rig.run(c.frames);
}

std::vector<int> wrap_indices(const std::vector<float>& phase) {
  std::vector<int> w;
  if (!phase.empty() && phase[0] == 0.0f) w.push_back(0);
  for (size_t i = 1; i < phase.size(); ++i)
    if (phase[i] < phase[i - 1]) w.push_back(int(i));
  return w;
}

double period_from_wraps(const std::vector<int>& w, int periods) {
  REQUIRE(int(w.size()) > periods);
  return double(w[size_t(periods)] - w[0]) / double(periods);
}

void check_out_in_range(const RigResult& r, int lane) {
  for (int o : {Lfo::kOut, Lfo::kPhase}) require_clean(r.outlets[size_t(o)][size_t(lane)]);
  for (float x : r.outlets[Lfo::kOut][size_t(lane)]) {
    CHECK(x >= -1.0f - 1e-6f);
    CHECK(x <= 1.0f + 1e-6f);
  }
  for (float x : r.outlets[Lfo::kPhase][size_t(lane)]) {
    CHECK(x >= 0.0f);
    CHECK(x < 1.0f);
  }
}

uint64_t output_hash(const RigResult& r) {
  uint64_t h = 1469598103934665603ull;
  for (const LaneSignals& outlet : r.outlets)
    for (const std::vector<float>& lane : outlet)
      for (float x : lane) {
        const uint32_t w = pmot::bits(x);
        for (int b = 0; b < 4; ++b) {
          h ^= uint64_t((w >> (8 * b)) & 0xFFu);
          h *= 1099511628211ull;
        }
      }
  return h;
}

}

TEST_CASE("lfo: Parameter ranges and Choices") {
  const auto& shape = Lfo::info.params[size_t(Lfo::kShape)];
  CHECK(shape.unit == pmo::Unit::Choice);
  CHECK(shape.min == 0.0f);
  CHECK(int(shape.max) == 5);
  REQUIRE(shape.options.size() == 6);
  CHECK(std::string(shape.options[0]) == "Sine");
  CHECK(std::string(shape.options[5]) == "Smooth Random");
  const auto& rate = Lfo::info.params[size_t(Lfo::kRate)];
  CHECK(rate.min == 0.01f);
  CHECK(rate.max == 100.0f);
  CHECK(rate.unit == pmo::Unit::Hertz);
  const auto& sync = Lfo::info.params[size_t(Lfo::kSync)];
  CHECK(int(sync.max) == 1);
  REQUIRE(sync.options.size() == 2);
  const auto& div = Lfo::info.params[size_t(Lfo::kDivision)];
  CHECK(div.unit == pmo::Unit::Choice);
  CHECK(std::string(div.options.front()) == "1/32t");
  CHECK(std::string(div.options.back()) == "4 bars");
  CHECK(std::string(div.options[9]) == "1/8.");
  CHECK(std::string(div.options[10]) == "1/4");
  const auto& off = Lfo::info.params[size_t(Lfo::kPhaseOffset)];
  CHECK(off.min == 0.0f);
  CHECK(off.max == 1.0f);
  REQUIRE(Lfo::info.inlets.size() == 1);
  CHECK(std::string(Lfo::info.inlets[0].id) == "reset");
  REQUIRE(Lfo::info.outlets.size() == 2);
  CHECK(std::string(Lfo::info.outlets[0].id) == "out");
  CHECK(std::string(Lfo::info.outlets[1].id) == "phase");
}

TEST_CASE("lfo: Rate period from Phase wraps over 100 periods within 0.01%") {
  for (float sr_float : {44100.0f, 48000.0f, 96000.0f}) {
    for (float rate : {0.1f, 1.0f, 10.0f, 100.0f}) {
      const double expected = double(sr_float) / double(rate);
      const long long approx = llround(100.0 * expected);
      const int frames = int(((approx + 4096 + kBlock - 1) / kBlock) * kBlock);
      CAPTURE(sr_float);
      CAPTURE(rate);
      Run c;
      c.frames = frames;
      c.sr = sr_float;
      c.rate = rate;
      c.shape = 3.0f;
      const RigResult r = run_lfo(c);
      const std::vector<int> w = wrap_indices(r.outlets[Lfo::kPhase][0]);
      const double period = period_from_wraps(w, 100);
      CHECK(std::fabs(period - expected) / expected <= 0.0001);
    }
  }
}

TEST_CASE("lfo: Tempo sync Division 1/4 at 120 BPM has 0.5 s period over 100 periods") {
  constexpr int kFrames = 24000 * 100 + 4096;
  Run c;
  c.frames = kFrames;
  c.sync = 1.0f;
  c.division = 10.0f;
  c.transport = [](int block) {
    return pmo::Transport{120.0, double(block) * kBlock * 2.0 / 48000.0, true};
  };
  const RigResult r = run_lfo(c);
  const std::vector<int> w = wrap_indices(r.outlets[Lfo::kPhase][0]);
  const double period = period_from_wraps(w, 100);
  CHECK(std::fabs(period - 24000.0) <= 1.0);
}

TEST_CASE("lfo: Tempo sync Division 1/8 dotted at 93 BPM") {
  constexpr double kExpected = (60.0 / 93.0) * 0.75 * 48000.0;
  constexpr int kFrames = int((100.0 * kExpected) + 4096);
  const int frames = (kFrames + kBlock - 1) / kBlock * kBlock;
  Run c;
  c.frames = frames;
  c.sync = 1.0f;
  c.division = 9.0f;
  c.transport = [](int block) {
    return pmo::Transport{93.0, double(block) * kBlock * (93.0 / 60.0) / 48000.0, true};
  };
  const RigResult r = run_lfo(c);
  const std::vector<int> w = wrap_indices(r.outlets[Lfo::kPhase][0]);
  const double period = period_from_wraps(w, 100);
  CHECK(std::fabs(period - kExpected) <= 1.0);
}

TEST_CASE("lfo: while playing, phase 0 falls on Division boundaries within 1 sample") {
  constexpr int kFrames = 48000 * 3;
  Run c;
  c.frames = kFrames;
  c.sync = 1.0f;
  c.division = 10.0f;
  c.transport = [](int block) {
    return pmo::Transport{120.0, double(block) * kBlock * 2.0 / 48000.0, true};
  };
  const RigResult r = run_lfo(c);
  const std::vector<float>& phase = r.outlets[Lfo::kPhase][0];
  const std::vector<int> w = wrap_indices(phase);
  REQUIRE(w.size() >= 6);
  for (int idx : w) {
    const double expected = double(idx) / 24000.0;
    CHECK(std::fabs(expected - std::round(expected)) * 24000.0 <= 1.0);
  }
  CHECK(phase[0] == 0.0f);
}

TEST_CASE("lfo: when the transport stops, the LFO keeps running at the last tempo") {
  constexpr int kFrames = 48000 * 3;
  const int stop_block = 48000 / kBlock;
  Run c;
  c.frames = kFrames;
  c.sync = 1.0f;
  c.division = 10.0f;
  c.transport = [](int block) {
    if (block < stop_block)
      return pmo::Transport{120.0, double(block) * kBlock * 2.0 / 48000.0, true};
    return pmo::Transport{60.0, 2.0, false};
  };
  const RigResult r = run_lfo(c);
  const std::vector<int> w = wrap_indices(r.outlets[Lfo::kPhase][0]);
  REQUIRE(w.size() >= 5);
  std::vector<int> after;
  for (int idx : w)
    if (idx >= 48000) after.push_back(idx);
  REQUIRE(after.size() >= 3);
  CHECK(std::fabs(double(after[1] - after[0]) - 24000.0) <= 1.0);
  CHECK(std::fabs(double(after[2] - after[1]) - 24000.0) <= 1.0);
}

TEST_CASE("lfo: shapes match their definitions from the Phase Outlet") {
  constexpr int kFrames = 4800;
  const std::array<double, 4> dummy{};
  (void)dummy;
  for (int shape = 0; shape < 4; ++shape) {
    Run c;
    c.frames = kFrames;
    c.shape = float(shape);
    c.rate = 100.0f;
    const RigResult r = run_lfo(c);
    const std::vector<float>& out = r.outlets[Lfo::kOut][0];
    const std::vector<float>& ph = r.outlets[Lfo::kPhase][0];
    for (int i = 0; i < kFrames; ++i) {
      const double p = double(ph[size_t(i)]);
      double want = 0.0;
      if (shape == 0) {
        want = std::sin(2.0 * kPi * p);
        CAPTURE(shape);
        CAPTURE(i);
        CHECK(std::fabs(double(out[size_t(i)]) - want) <= 1e-5);
      } else if (shape == 1) {
        want = p < 0.5 ? -1.0 + 4.0 * p : 3.0 - 4.0 * p;
        CHECK(std::fabs(double(out[size_t(i)]) - want) <= 1e-6);
      } else if (shape == 2) {
        want = 2.0 * p - 1.0;
        CHECK(std::fabs(double(out[size_t(i)]) - want) <= 1e-6);
      } else {
        want = p < 0.5 ? 1.0 : -1.0;
        CHECK(double(out[size_t(i)]) == want);
      }
    }
  }
  SUBCASE("Saw at Phase Offset 0 rises from -1 and Square is +1 for the first half") {
    Run c;
    c.frames = 480;
    c.shape = 2.0f;
    c.rate = 100.0f;
    const RigResult r = run_lfo(c);
    CHECK(r.outlets[Lfo::kOut][0][0] == -1.0f);
    Run s;
    s.frames = 480;
    s.shape = 3.0f;
    s.rate = 100.0f;
    const RigResult rs = run_lfo(s);
    CHECK(rs.outlets[Lfo::kOut][0][0] == 1.0f);
    CHECK(rs.outlets[Lfo::kOut][0][239] == 1.0f);
    CHECK(rs.outlets[Lfo::kOut][0][241] == -1.0f);
  }
}

TEST_CASE("lfo: Sample and Hold holds exactly one value per period") {
  constexpr int kFrames = 48000;
  Run c;
  c.frames = kFrames;
  c.shape = 4.0f;
  c.rate = 10.0f;
  const RigResult r = run_lfo(c);
  const std::vector<float>& out = r.outlets[Lfo::kOut][0];
  const std::vector<int> w = wrap_indices(r.outlets[Lfo::kPhase][0]);
  REQUIRE(w.size() >= 9);
  for (size_t seg = 0; seg + 1 < w.size() && seg < 8; ++seg) {
    const float v = out[size_t(w[seg])];
    for (int i = w[seg]; i < w[seg + 1]; ++i) CHECK(pmot::bits(out[size_t(i)]) == pmot::bits(v));
  }
}

TEST_CASE("lfo: Smooth Random is continuous within the step bound") {
  for (float rate : {1.0f, 10.0f, 100.0f}) {
    Run c;
    c.frames = 48000;
    c.shape = 5.0f;
    c.rate = rate;
    const RigResult r = run_lfo(c);
    const std::vector<float>& out = r.outlets[Lfo::kOut][0];
    const double bound = 2.0 * kPi * double(rate) / 48000.0 * 2.0;
    double worst = 0.0;
    for (size_t i = 1; i < out.size(); ++i)
      worst = std::max(worst, double(std::fabs(out[i] - out[i - 1])));
    CAPTURE(rate);
    CHECK(worst <= bound);
  }
}

TEST_CASE("lfo: random shapes stay in range with zero mean over 5000 periods") {
  for (int shape : {4, 5}) {
    constexpr int kFrames = 480 * 5000;
    Run c;
    c.frames = kFrames;
    c.shape = float(shape);
    c.rate = 100.0f;
    c.lanes = 2;
    const RigResult r = run_lfo(c);
    for (int lane = 0; lane < 2; ++lane) {
      check_out_in_range(r, lane);
      const double mean = pmo::analyze::dc_mean(r.outlets[Lfo::kOut][size_t(lane)]);
      CAPTURE(shape);
      CAPTURE(lane);
      CHECK(std::fabs(mean) <= 0.05);
    }
  }
}

TEST_CASE("lfo: the same seed gives the same random sequence and two Lanes differ") {
  for (int shape : {4, 5}) {
    Run c;
    c.frames = 96000;
    c.shape = float(shape);
    c.rate = 10.0f;
    c.lanes = 2;
    c.seed = 1234;
    const RigResult a = run_lfo(c);
    const RigResult b = run_lfo(c);
    CAPTURE(shape);
    require_bit_exact(a.outlets[Lfo::kOut], b.outlets[Lfo::kOut]);
    require_bit_exact(a.outlets[Lfo::kPhase], b.outlets[Lfo::kPhase]);
    int differ = 0;
    for (size_t i = 0; i < a.outlets[Lfo::kOut][0].size(); ++i)
      if (!pmot::same(a.outlets[Lfo::kOut][0][i], a.outlets[Lfo::kOut][1][i])) ++differ;
    CHECK(differ > 1000);
  }
}

TEST_CASE("lfo: a rising edge at Reset sets the phase to Phase Offset in that exact sample") {
  constexpr int kFrames = 8192;
  LaneSignals reset(1, std::vector<float>(size_t(kFrames), 0.0f));
  for (int i = 1000; i < 1010; ++i) reset[0][size_t(i)] = 1.0f;
  for (int i = 3000; i < 3010; ++i) reset[0][size_t(i)] = 1.0f;
  Run c;
  c.frames = kFrames;
  c.shape = 2.0f;
  c.rate = 1.0f;
  c.offset = 0.3f;
  c.reset_sig = reset;
  const RigResult r = run_lfo(c);
  const std::vector<float>& ph = r.outlets[Lfo::kPhase][0];
  CHECK(pmot::bits(ph[1000]) == pmot::bits(0.3f));
  CHECK(pmot::bits(ph[3000]) == pmot::bits(0.3f));
  CHECK(std::fabs(double(r.outlets[Lfo::kOut][0][1000]) - (2.0 * double(0.3f) - 1.0)) <= 1e-6);
  CHECK(ph[1001] > ph[1000]);
  CHECK(ph[0] == 0.3f);
}

TEST_CASE("lfo: Phase Outlet is a 0-1 ramp wrapping once per period") {
  Run c;
  c.frames = 48000;
  c.shape = 0.0f;
  c.rate = 10.0f;
  const RigResult r = run_lfo(c);
  const std::vector<float>& ph = r.outlets[Lfo::kPhase][0];
  const std::vector<int> w = wrap_indices(ph);
  CHECK(w.size() >= 10);
  CHECK(std::fabs(double(w[1] - w[0]) - 4800.0) <= 1.0);
  for (float x : ph) {
    CHECK(x >= 0.0f);
    CHECK(x < 1.0f);
  }
}

TEST_CASE("lfo: 60 s stability at Rate limits, modulated Rate and random Reset") {
  constexpr int kFrames = 60 * 48000;
  SUBCASE("Rate at minimum") {
    Run c;
    c.frames = kFrames;
    c.shape = 0.0f;
    c.rate = 0.01f;
    const RigResult r = run_lfo(c);
    check_out_in_range(r, 0);
  }
  SUBCASE("Rate at maximum") {
    Run c;
    c.frames = kFrames;
    c.shape = 5.0f;
    c.rate = 100.0f;
    const RigResult r = run_lfo(c);
    check_out_in_range(r, 0);
  }
  SUBCASE("Rate modulated at audio rate with negative excursions clamped to the range") {
    LaneSignals rate(1, std::vector<float>(size_t(kFrames)));
    for (int i = 0; i < kFrames; ++i) {
      const double raw = 20.0 + 120.0 * std::sin(2.0 * kPi * 3.0 * double(i) / double(kFrames));
      rate[0][size_t(i)] = float(std::min(100.0, std::max(0.01, raw)));
    }
    Run c;
    c.frames = kFrames;
    c.shape = 0.0f;
    c.rate_sig = rate;
    const RigResult r = run_lfo(c);
    check_out_in_range(r, 0);
  }
  SUBCASE("random audio-rate Reset") {
    LaneSignals reset(1, std::vector<float>(size_t(kFrames)));
    pmot::XorShift xr(999);
    for (int i = 0; i < kFrames; ++i) reset[0][size_t(i)] = (xr.next() & 1) ? 1.0f : 0.0f;
    Run c;
    c.frames = kFrames;
    c.shape = 5.0f;
    c.rate = 10.0f;
    c.offset = 0.25f;
    c.reset_sig = reset;
    const RigResult r = run_lfo(c);
    check_out_in_range(r, 0);
  }
}

TEST_CASE("lfo: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  constexpr int kFrames = 8192;
  for (int shape = 0; shape < 6; ++shape) {
    for (int lanes : {1, 4, 5, 16}) {
      LaneSignals rate(lanes, std::vector<float>(size_t(kFrames)));
      LaneSignals off(lanes, std::vector<float>(size_t(kFrames)));
      LaneSignals reset(lanes, std::vector<float>(size_t(kFrames), 0.0f));
      for (int l = 0; l < lanes; ++l) {
        std::fill(rate[size_t(l)].begin(), rate[size_t(l)].end(), 5.0f + float(l % 7));
        std::fill(off[size_t(l)].begin(), off[size_t(l)].end(), 0.13f * float(l % 5));
        for (int i = 2000; i < 2010; ++i) reset[size_t(l)][size_t(i)] = 1.0f;
      }
      Run c;
      c.lanes = lanes;
      c.frames = kFrames;
      c.shape = float(shape);
      c.rate_sig = rate;
      c.offset_sig = off;
      c.reset_sig = reset;
      c.seed = 77;
      const RigResult a = run_lfo<LfoScalar>(c);
      const RigResult b = run_lfo<Lfo>(c);
      CAPTURE(shape);
      CAPTURE(lanes);
      require_bit_exact(a.outlets[Lfo::kOut], b.outlets[Lfo::kOut]);
      require_bit_exact(a.outlets[Lfo::kPhase], b.outlets[Lfo::kPhase]);
    }
  }
}

TEST_CASE("lfo: free, tempo and moving renders match frozen golden hashes") {
  constexpr int kFrames = 2400;
  uint64_t shape_hash[6] = {};
  for (int shape = 0; shape < 6; ++shape) {
    ModuleRig rig = ModuleRig::of<Lfo>(
        RigConfig{.lanes = 4, .block = kBlock, .sample_rate = 48000.0f, .seed = 123});
    rig.set_param(Lfo::kShape, const_lanes(4, kFrames, float(shape)));
    rig.set_param(Lfo::kRate, const_per_lane({0.5f, 1.3f, 4.0f, 17.0f}, kFrames));
    rig.set_param(Lfo::kSync, const_lanes(4, kFrames, 0.0f));
    rig.set_param(Lfo::kDivision, const_lanes(4, kFrames, 10.0f));
    rig.set_param(Lfo::kPhaseOffset, const_per_lane({0.0f, 0.13f, 0.5f, 0.87f}, kFrames));
    LaneSignals reset{4, std::vector<float>(size_t(kFrames), 0.0f)};
    for (int i = 100; i < 110; ++i) reset[0][size_t(i)] = 1.0f;
    for (int i = 700; i < 710; ++i) reset[1][size_t(i)] = 1.0f;
    for (int i = 1300; i < 1305; ++i) reset[2][size_t(i)] = 1.0f;
    rig.set_inlet(Lfo::kReset, reset);
    shape_hash[shape] = output_hash(rig.run(kFrames));
  }

  ModuleRig tempo = ModuleRig::of<Lfo>(
      RigConfig{.lanes = 4, .block = kBlock, .sample_rate = 48000.0f, .seed = 321});
  tempo.set_param(Lfo::kShape, const_lanes(4, kFrames, 2.0f));
  tempo.set_param(Lfo::kRate, const_lanes(4, kFrames, 1.0f));
  tempo.set_param(Lfo::kSync, const_lanes(4, kFrames, 1.0f));
  tempo.set_param(Lfo::kDivision, const_per_lane({5.0f, 9.0f, 10.0f, 19.0f}, kFrames));
  tempo.set_param(Lfo::kPhaseOffset, const_per_lane({0.0f, 0.1f, 0.25f, 0.5f}, kFrames));
  LaneSignals tempo_reset{4, std::vector<float>(size_t(kFrames), 0.0f)};
  for (int i = 1000; i < 1010; ++i) tempo_reset[0][size_t(i)] = 1.0f;
  tempo.set_inlet(Lfo::kReset, tempo_reset);
  tempo.set_transport([](int block) {
    return pmo::Transport{120.0, 1.25 + double(block) * kBlock * 2.0 / 48000.0, true};
  });
  const uint64_t tempo_hash = output_hash(tempo.run(kFrames));

  ModuleRig moving = ModuleRig::of<Lfo>(
      RigConfig{.lanes = 4, .block = kBlock, .sample_rate = 48000.0f, .seed = 777});
  moving.set_param(Lfo::kShape, const_lanes(4, kFrames, 5.0f));
  LaneSignals rate{4, std::vector<float>(size_t(kFrames))};
  LaneSignals offset{4, std::vector<float>(size_t(kFrames))};
  LaneSignals reset{4, std::vector<float>(size_t(kFrames), 0.0f)};
  for (int l = 0; l < 4; ++l) {
    pmot::XorShift rng(9000 + uint64_t(l));
    for (int i = 0; i < kFrames; ++i) {
      const double raw = 8.0 + 6.0 * std::sin(2.0 * kPi * 3.0 * double(i) / double(kFrames) + 0.3 * l);
      rate[size_t(l)][size_t(i)] = float(std::min(100.0, std::max(0.01, raw)));
      offset[size_t(l)][size_t(i)] = float(i) / float(kFrames) * (0.2f + 0.1f * float(l));
      reset[size_t(l)][size_t(i)] = (rng.next() % 700u == 0) ? 1.0f : 0.0f;
    }
  }
  moving.set_param(Lfo::kRate, rate);
  moving.set_param(Lfo::kSync, const_lanes(4, kFrames, 1.0f));
  moving.set_param(Lfo::kDivision, const_lanes(4, kFrames, 10.0f));
  moving.set_param(Lfo::kPhaseOffset, offset);
  moving.set_inlet(Lfo::kReset, reset);
  moving.set_transport([](int block) {
    const bool playing = block < 80;
    const double tempo = block < 40 ? 120.0 : 93.0;
    const double beat = playing ? double(block) * kBlock * tempo / (60.0 * 48000.0) : 5.0;
    return pmo::Transport{tempo, beat, playing};
  });
  const uint64_t moving_hash = output_hash(moving.run(kFrames));

  ModuleRig unconnected = ModuleRig::of<Lfo>(
      RigConfig{.lanes = 4, .block = kBlock, .sample_rate = 48000.0f, .seed = 456});
  unconnected.set_param(Lfo::kShape, const_lanes(4, kFrames, 0.0f));
  unconnected.set_param(Lfo::kRate, const_per_lane({0.5f, 1.3f, 4.0f, 17.0f}, kFrames));
  unconnected.set_param(Lfo::kSync, const_lanes(4, kFrames, 0.0f));
  unconnected.set_param(Lfo::kDivision, const_lanes(4, kFrames, 10.0f));
  unconnected.set_param(Lfo::kPhaseOffset, const_per_lane({0.0f, 0.13f, 0.5f, 0.87f}, kFrames));
  const uint64_t unconnected_hash = output_hash(unconnected.run(kFrames));

  MESSAGE("lfo golden shapes=" << shape_hash[0] << "," << shape_hash[1] << "," << shape_hash[2] << ","
                                << shape_hash[3] << "," << shape_hash[4] << "," << shape_hash[5]
                                << " tempo=" << tempo_hash << " moving=" << moving_hash
                                << " unconnected=" << unconnected_hash);
  const uint64_t golden[9] = {0xfb8910ef61e554a6ull, 0x957d18f7c3313370ull,
                              0x48a3fcec4ccb0c9aull, 0xc75528f35265da07ull,
                              0xdbe7b012f1028857ull, 0xfc96736498ff6095ull,
                              0xb1019738fcd787b5ull, 0x3ad091a95bff1dccull,
                              0xe74b40c279dee53bull};
  for (int shape = 0; shape < 6; ++shape) {
    CAPTURE(shape);
    CHECK(shape_hash[shape] == golden[shape]);
  }
  CHECK(tempo_hash == golden[6]);
  CHECK(moving_hash == golden[7]);
  CHECK(unconnected_hash == golden[8]);
}

TEST_CASE("lfo: CPU bench at 48 kHz, block 16, 16 Lanes is within 0.1% of one core per Voice") {
  constexpr int kFrames = 48000;
  Run c;
  c.lanes = 16;
  c.frames = kFrames;
  c.shape = 0.0f;
  c.rate = 2.0f;
  ModuleRig rig = ModuleRig::of<Lfo>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = 48000.0f});
  rig.set_param(Lfo::kShape, const_lanes(16, kFrames, 0.0f));
  rig.set_param(Lfo::kRate, const_lanes(16, kFrames, 2.0f));
  rig.set_param(Lfo::kSync, const_lanes(16, kFrames, 0.0f));
  rig.set_param(Lfo::kDivision, const_lanes(16, kFrames, 10.0f));
  rig.set_param(Lfo::kPhaseOffset, const_lanes(16, kFrames, 0.0f));
  check_bench_budget(rig, 1.0, "lfo");
}

TEST_CASE("lfo: Rate has a logarithmic knob") {
  CHECK(Lfo::info.params[size_t(Lfo::kRate)].curve == pmo::Curve::logarithmic());
}

TEST_CASE("lfo: tempo phase at beat 20000 keeps boundaries and step size for triplet and dotted Divisions") {
  struct DivCase {
    float division;
    double beats;
  };
  for (const DivCase& dc : {DivCase{10.0f, 1.0}, DivCase{9.0f, 0.75}, DivCase{5.0f, 1.0 / 3.0}}) {
    constexpr int kFrames = 96000;
    Run c;
    c.frames = kFrames;
    c.sync = 1.0f;
    c.division = dc.division;
    c.transport = [](int block) {
      return pmo::Transport{120.0, 20000.0 + double(block) * kBlock * 2.0 / 48000.0, true};
    };
    const RigResult r = run_lfo(c);
    const std::vector<float>& ph = r.outlets[Lfo::kPhase][0];
    CAPTURE(dc.division);
    const std::vector<int> w = wrap_indices(ph);
    REQUIRE(w.size() >= 3);
    const double period_samples = dc.beats * 24000.0;
    double worst_dist = 0.0;
    for (int idx : w) {
      const double x = (20000.0 + double(idx) / 24000.0) / dc.beats;
      const double frac = x - std::floor(x);
      worst_dist = std::max(worst_dist, std::min(frac, 1.0 - frac) * period_samples);
    }
    CHECK(worst_dist <= 1.0);
    const double ideal_inc = (2.0 / 48000.0) / dc.beats;
    double worst_step = 0.0;
    for (size_t i = 1; i < ph.size(); ++i) {
      double d = double(ph[i]) - double(ph[i - 1]);
      if (d < 0.0) d += 1.0;
      worst_step = std::max(worst_step, std::fabs(d - ideal_inc));
    }
    CHECK(worst_step <= 1e-5);
  }
}

TEST_CASE("lfo: Reset in Tempo mode keeps its shift at the tempo rate until the transport restarts") {
  constexpr int kFrames = 192000;
  constexpr int kStopBlock = 6000;
  constexpr int kRestartBlock = 9000;
  auto transport = [](int block) {
    if (block < kStopBlock)
      return pmo::Transport{120.0, double(block) * kBlock * 2.0 / 48000.0, true};
    if (block < kRestartBlock) return pmo::Transport{60.0, 8.0, false};
    return pmo::Transport{120.0, 8.0 + double(block - kRestartBlock) * kBlock * 2.0 / 48000.0, true};
  };
  LaneSignals reset(2, std::vector<float>(size_t(kFrames), 0.0f));
  for (int i = 1000; i < 1010; ++i) reset[0][size_t(i)] = 1.0f;
  Run c;
  c.frames = kFrames;
  c.lanes = 2;
  c.rate = 1.0f;
  c.sync = 1.0f;
  c.division = 10.0f;
  c.offset = 0.3f;
  c.shape = 0.0f;
  c.transport = transport;
  c.reset_sig = reset;
  const RigResult shifted = run_lfo(c);
  Run plain = c;
  plain.reset_sig = std::nullopt;
  const RigResult grid = run_lfo(plain);
  const std::vector<float>& ph0 = shifted.outlets[Lfo::kPhase][0];
  CHECK(pmot::bits(ph0[1000]) == pmot::bits(0.3f));
  CHECK(std::fabs(double(ph0[1001]) - (double(0.3f) + 1.0 / 24000.0)) <= 1e-6);
  double worst_step = 0.0;
  for (int i = 1001; i <= 5000; ++i) {
    double d = double(ph0[size_t(i)]) - double(ph0[size_t(i - 1)]);
    if (d < 0.0) d += 1.0;
    worst_step = std::max(worst_step, std::fabs(d - 1.0 / 24000.0));
  }
  CHECK(worst_step <= 1e-6);
  const std::vector<int> w = wrap_indices(ph0);
  std::vector<int> after_reset;
  for (int idx : w)
    if (idx > 1000 && idx < 96000) after_reset.push_back(idx);
  REQUIRE(after_reset.size() >= 3);
  CHECK(std::fabs(double(after_reset[1] - after_reset[0]) - 24000.0) <= 1.0);
  CHECK(std::fabs(double(after_reset[2] - after_reset[1]) - 24000.0) <= 1.0);
  int other_lane_diff = 0;
  int shifted_lane_diff = 0;
  for (size_t i = 0; i < ph0.size(); ++i) {
    if (!pmot::same(shifted.outlets[Lfo::kPhase][1][i], grid.outlets[Lfo::kPhase][1][i])) ++other_lane_diff;
    if (i < 96000 && !pmot::same(ph0[i], grid.outlets[Lfo::kPhase][0][i])) ++shifted_lane_diff;
  }
  CHECK(other_lane_diff == 0);
  CHECK(shifted_lane_diff > 1000);
  int after_restart_diff = 0;
  for (size_t i = 144000; i < ph0.size(); ++i)
    if (!pmot::same(ph0[i], shifted.outlets[Lfo::kPhase][1][i]) ||
        !pmot::same(shifted.outlets[Lfo::kOut][0][i], shifted.outlets[Lfo::kOut][1][i]))
      ++after_restart_diff;
  CHECK(after_restart_diff == 0);
  SUBCASE("changing Sync back to Tempo also clears the shift and restores the grid") {
    LaneSignals sync_sig(1, std::vector<float>(size_t(kFrames), 1.0f));
    for (int i = 48000; i < 96000; ++i) sync_sig[0][size_t(i)] = 0.0f;
    LaneSignals reset1(1, std::vector<float>(size_t(kFrames), 0.0f));
    for (int i = 1000; i < 1010; ++i) reset1[0][size_t(i)] = 1.0f;
    auto run_sync = [&](const LaneSignals& sync_in) {
      ModuleRig rig = ModuleRig::of<Lfo>(RigConfig{.lanes = 1, .block = kBlock, .sample_rate = 48000.0f});
      rig.set_param(Lfo::kShape, const_lanes(1, kFrames, 0.0f));
      rig.set_param(Lfo::kRate, const_lanes(1, kFrames, 1.0f));
      rig.set_param(Lfo::kSync, sync_in);
      rig.set_param(Lfo::kDivision, const_lanes(1, kFrames, 10.0f));
      rig.set_param(Lfo::kPhaseOffset, const_lanes(1, kFrames, 0.3f));
      rig.set_inlet(Lfo::kReset, reset1);
      rig.set_transport([](int block) {
        return pmo::Transport{120.0, double(block) * kBlock * 2.0 / 48000.0, true};
      });
      return rig.run(kFrames);
    };
    const RigResult r = run_sync(sync_sig);
    const std::vector<float>& ph = r.outlets[Lfo::kPhase][0];
    CHECK(std::fabs(double(ph[2000]) - (double(0.3f) + 1000.0 / 24000.0)) <= 1e-6);
    double worst_grid = 0.0;
    for (int i = 96000; i < 106000; ++i) {
      const double x = (double(i) / 24000.0) + double(0.3f);
      const double want = x - std::floor(x);
      double d = std::fabs(double(ph[size_t(i)]) - want);
      d = std::min(d, std::fabs(d - 1.0));
      worst_grid = std::max(worst_grid, d);
    }
    CHECK(worst_grid <= 1e-6);
  }
}

TEST_CASE("lfo: Reset in the first block of playback keeps its shift from that sample on") {
  constexpr int kFrames = 256;
  constexpr double kStartBeat = 2.25;
  constexpr double kInc = 1.0 / 24000.0;
  auto run_at = [&](auto tag, int block, int rise_frame) {
    using M = decltype(tag);
    LaneSignals reset_sig(1, std::vector<float>(size_t(kFrames), 0.0f));
    for (int i = rise_frame; i < rise_frame + 10 && i < kFrames; ++i) reset_sig[0][size_t(i)] = 1.0f;
    ModuleRig rig = ModuleRig::of<M>(RigConfig{.lanes = 1, .block = block, .sample_rate = 48000.0f});
    rig.set_param(Lfo::kShape, const_lanes(1, kFrames, 2.0f));
    rig.set_param(Lfo::kRate, const_lanes(1, kFrames, 1.0f));
    rig.set_param(Lfo::kSync, const_lanes(1, kFrames, 1.0f));
    rig.set_param(Lfo::kDivision, const_lanes(1, kFrames, 10.0f));
    rig.set_param(Lfo::kPhaseOffset, const_lanes(1, kFrames, 0.3f));
    rig.set_inlet(Lfo::kReset, reset_sig);
    rig.set_transport([&](int blk) {
      return pmo::Transport{120.0, kStartBeat + double(blk) * double(block) * 2.0 / 48000.0, true};
    });
    return rig.run(kFrames);
  };
  for (int block : {16, 64}) {
    for (int rise_frame : {0, 1, 7}) {
      CAPTURE(block);
      CAPTURE(rise_frame);
      const RigResult simd = run_at(Lfo{}, block, rise_frame);
      const RigResult scalar = run_at(LfoScalar{}, block, rise_frame);
      require_bit_exact(simd.outlets[Lfo::kPhase], scalar.outlets[Lfo::kPhase]);
      const std::vector<float>& ph = simd.outlets[Lfo::kPhase][0];
      CHECK(pmot::bits(ph[size_t(rise_frame)]) == pmot::bits(0.3f));
      for (int i = rise_frame; i < kFrames; ++i) {
        const double want = double(0.3f) + double(i - rise_frame) * kInc;
        CAPTURE(i);
        CHECK(std::fabs(double(ph[size_t(i)]) - want) <= 1e-6);
      }
    }
  }
}

TEST_CASE("lfo: a Phase Offset ramp in Tempo mode is applied per frame at every block size") {
  constexpr int kFrames = 8192;
  LaneSignals offset_sig(1, std::vector<float>(size_t(kFrames)));
  for (int i = 0; i < kFrames; ++i) offset_sig[0][size_t(i)] = float(i) / 16384.0f;
  auto run_at = [&](auto tag, int block, double tempo, double beats_per_frame_divisor) {
    using M = decltype(tag);
    ModuleRig rig = ModuleRig::of<M>(RigConfig{.lanes = 1, .block = block, .sample_rate = 48000.0f});
    rig.set_param(Lfo::kShape, const_lanes(1, kFrames, 2.0f));
    rig.set_param(Lfo::kRate, const_lanes(1, kFrames, 1.0f));
    rig.set_param(Lfo::kSync, const_lanes(1, kFrames, 1.0f));
    rig.set_param(Lfo::kDivision, const_lanes(1, kFrames, 10.0f));
    rig.set_param(Lfo::kPhaseOffset, offset_sig);
    rig.set_transport([&, block](int blk) {
      return pmo::Transport{tempo, double(blk * block) / beats_per_frame_divisor, true};
    });
    return rig.run(kFrames);
  };
  SUBCASE("beat positions exact in double give bit-identical Phase at block sizes 1, 16 and 64") {
    const RigResult reference = run_at(Lfo{}, 1, 175.78125, 16384.0);
    const std::vector<float>& ph = reference.outlets[Lfo::kPhase][0];
    for (int i = 0; i < kFrames; ++i) {
      const double want = double(i) / 16384.0 + double(i) / 16384.0;
      CAPTURE(i);
      CHECK(std::fabs(double(ph[size_t(i)]) - want) <= 1e-6);
    }
    for (int block : {16, 64}) {
      CAPTURE(block);
      const RigResult simd = run_at(Lfo{}, block, 175.78125, 16384.0);
      const RigResult scalar = run_at(LfoScalar{}, block, 175.78125, 16384.0);
      require_bit_exact(reference.outlets[Lfo::kPhase], simd.outlets[Lfo::kPhase]);
      require_bit_exact(reference.outlets[Lfo::kOut], simd.outlets[Lfo::kOut]);
      require_bit_exact(simd.outlets[Lfo::kPhase], scalar.outlets[Lfo::kPhase]);
    }
  }
  SUBCASE("otherwise Phase agrees within 1e-6 at block sizes 1, 16 and 64") {
    const RigResult reference = run_at(Lfo{}, 1, 120.0, 24000.0);
    for (int block : {16, 64}) {
      CAPTURE(block);
      const RigResult simd = run_at(Lfo{}, block, 120.0, 24000.0);
      const std::vector<float>& a = reference.outlets[Lfo::kPhase][0];
      const std::vector<float>& b = simd.outlets[Lfo::kPhase][0];
      for (int i = 0; i < kFrames; ++i) {
        CAPTURE(i);
        CHECK(std::fabs(double(a[size_t(i)]) - double(b[size_t(i)])) <= 1e-6);
      }
    }
  }
}

TEST_CASE("lfo: Tempo mode Phase and Out are bit-identical at block sizes 1, 16 and 64") {
  constexpr int kFrames = 8192;
  auto run_at = [&](auto tag, int block) {
    using M = decltype(tag);
    ModuleRig rig = ModuleRig::of<M>(RigConfig{.lanes = 1, .block = block, .sample_rate = 48000.0f});
    rig.set_param(Lfo::kShape, const_lanes(1, kFrames, 2.0f));
    rig.set_param(Lfo::kRate, const_lanes(1, kFrames, 1.0f));
    rig.set_param(Lfo::kSync, const_lanes(1, kFrames, 1.0f));
    rig.set_param(Lfo::kDivision, const_lanes(1, kFrames, 10.0f));
    rig.set_param(Lfo::kPhaseOffset, const_lanes(1, kFrames, 0.0f));
    rig.set_transport([block](int blk) {
      return pmo::Transport{120.0, double(blk * block) / 24000.0, true};
    });
    return rig.run(kFrames);
  };
  const RigResult reference = run_at(Lfo{}, 1);
  for (int block : {16, 64}) {
    CAPTURE(block);
    const RigResult simd = run_at(Lfo{}, block);
    const RigResult scalar = run_at(LfoScalar{}, block);
    require_bit_exact(reference.outlets[Lfo::kPhase], simd.outlets[Lfo::kPhase]);
    require_bit_exact(reference.outlets[Lfo::kOut], simd.outlets[Lfo::kOut]);
    require_bit_exact(simd.outlets[Lfo::kPhase], scalar.outlets[Lfo::kPhase]);
  }
}

std::array<LaneSignals, 2> lfo_group_drive(float shape, bool reset_lane1_mid) {
  constexpr int kBlockFrames = 16;
  constexpr int kBlocks = 64;
  constexpr int kTotal = kBlockFrames * kBlocks;
  pmo::lfo::Lfo module;
  module.prepare(pmo::Setup{48000.0f, kBlockFrames});
  module.reset(pmo::m4::all());
  alignas(16) pmo::f4 reset_buf[kBlockFrames] = {};
  alignas(16) pmo::f4 param_bufs[5][kBlockFrames];
  alignas(16) pmo::f4 out_bufs[2][kBlockFrames];
  for (int i = 0; i < kBlockFrames; ++i) {
    reset_buf[i] = pmo::f4(0.0f);
    param_bufs[pmo::lfo::Lfo::kShape][i] = pmo::f4(shape);
    param_bufs[pmo::lfo::Lfo::kRate][i] = pmo::f4(5.0f, 6.0f, 7.0f, 8.0f);
    param_bufs[pmo::lfo::Lfo::kSync][i] = pmo::f4(0.0f);
    param_bufs[pmo::lfo::Lfo::kDivision][i] = pmo::f4(10.0f);
    param_bufs[pmo::lfo::Lfo::kPhaseOffset][i] = pmo::f4(0.0f, 0.13f, 0.26f, 0.39f);
  }
  const pmo::f4* inlets[1] = {reset_buf};
  bool connected[1] = {false};
  const pmo::f4* params[5] = {param_bufs[0], param_bufs[1], param_bufs[2], param_bufs[3], param_bufs[4]};
  pmo::LaneBits steady[5] = {};
  pmo::f4* outlets[2] = {out_bufs[0], out_bufs[1]};
  pmo::Rng rngs[4];
  for (int l = 0; l < 4; ++l) rngs[l].seed(77, 0, uint32_t(l));
  pmo::Transport transport{120.0, 0.0, false};
  pmo::GroupSignals signals;
  signals.frames = kBlockFrames;
  signals.inlets = inlets;
  signals.connected = connected;
  signals.params = params;
  signals.steady = steady;
  signals.outlets = outlets;
  signals.rngs = rngs;
  signals.transport = &transport;
  signals.data = nullptr;
  std::array<LaneSignals, 2> result{LaneSignals(4, std::vector<float>(size_t(kTotal))),
                                    LaneSignals(4, std::vector<float>(size_t(kTotal)))};
  for (int block = 0; block < kBlocks; ++block) {
    if (reset_lane1_mid && block == 32) module.reset(pmo::m4(false, true, false, false));
    module.process(pmo::GroupIo(signals, 0));
    for (int o = 0; o < 2; ++o)
      for (int i = 0; i < kBlockFrames; ++i)
        for (int l = 0; l < 4; ++l)
          result[size_t(o)][size_t(l)][size_t(block * kBlockFrames + i)] = out_bufs[o][i][l];
  }
  return result;
}

TEST_CASE("lfo: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  for (int shape = 0; shape < 6; ++shape) {
    const auto plain = lfo_group_drive(float(shape), false);
    const auto reset = lfo_group_drive(float(shape), true);
    CAPTURE(shape);
    for (int lane : {0, 2, 3}) {
      require_bit_exact(LaneSignals{plain[0][size_t(lane)]}, LaneSignals{reset[0][size_t(lane)]});
      require_bit_exact(LaneSignals{plain[1][size_t(lane)]}, LaneSignals{reset[1][size_t(lane)]});
    }
    int lane1_diff = 0;
    for (size_t i = 0; i < plain[0][1].size(); ++i)
      if (!pmot::same(plain[0][1][i], reset[0][1][i]) || !pmot::same(plain[1][1][i], reset[1][1][i]))
        ++lane1_diff;
    CHECK(lane1_diff > 0);
  }
}

TEST_CASE("lfo: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical (shared)") {
  check_reset_one_lane_leaves_others_bit_identical<Lfo>();
}
