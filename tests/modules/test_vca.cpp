// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/analyze/measure.h>
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <cstdint>
#include <vector>

#include "module_checks.h"
#include "vca/vca.h"

using namespace pmot::module_checks;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;
using pmo::vca::Vca;
using pmo::vca::VcaScalar;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;

RigResult run_vca(const LaneSignals& in, const LaneSignals& gain, int lanes) {
  ModuleRig rig = ModuleRig::of<Vca>(RigConfig{.lanes = lanes, .block = kBlock, .sample_rate = kSr});
  rig.set_inlet(Vca::kIn, in);
  rig.set_param(Vca::kGain, gain);
  return rig.run(int(in[0].size()));
}

}

TEST_CASE("vca: gain law is exact for constant and audio-rate Gain") {
  constexpr int kFrames = 4096;
  LaneSignals in(4, std::vector<float>(kFrames));
  for (int l = 0; l < 4; ++l) {
    pmot::XorShift r(1000 + l);
    for (int i = 0; i < kFrames; ++i) in[l][size_t(i)] = r.signed_unit();
  }
  for (float g : {-1.0f, -0.5f, 0.0f, 0.25f, 1.0f}) {
    const RigResult r = run_vca(in, const_lanes(4, kFrames, g), 4);
    for (int l = 0; l < 4; ++l)
      for (int i = 0; i < kFrames; ++i) {
        CAPTURE(g);
        CAPTURE(l);
        CAPTURE(i);
        REQUIRE(pmot::bits(r.outlets[Vca::kOut][l][size_t(i)]) == pmot::bits(in[l][size_t(i)] * g));
      }
  }
  LaneSignals gain = sweep_lanes(4, kFrames, -1.0f, 1.0f);
  for (int l = 0; l < 4; ++l)
    for (int i = 0; i < kFrames; ++i) gain[l][size_t(i)] = ((i / 7 + l) % 3 == 0) ? -gain[l][size_t(i)] : gain[l][size_t(i)];
  const RigResult r = run_vca(in, gain, 4);
  for (int l = 0; l < 4; ++l)
    for (int i = 0; i < kFrames; ++i)
      REQUIRE(pmot::bits(r.outlets[Vca::kOut][l][size_t(i)]) == pmot::bits(in[l][size_t(i)] * gain[l][size_t(i)]));
}

TEST_CASE("vca: as a ring modulator, 1 kHz x 100 Hz gives equal 900/1100 Hz peaks and nothing at 1 kHz") {
  constexpr int kFrames = 48000;
  const LaneSignals in = sine_lanes(1, kFrames, 1000.0, kSr);
  const LaneSignals gain = sine_lanes(1, kFrames, 100.0, kSr);
  const RigResult r = run_vca(in, gain, 1);
  const std::vector<float>& x = r.outlets[Vca::kOut][0];

  pmo::analyze::PeakOptions opt;
  opt.min_level_db = -140.0;
  const std::vector<pmo::analyze::Peak> peaks = pmo::analyze::find_peaks(x, kSr, opt);
  auto peak_near = [&](double hz) {
    const pmo::analyze::Peak* best = nullptr;
    for (const auto& p : peaks)
      if (std::fabs(p.freq_hz - hz) < 10.0 && (!best || p.level_db > best->level_db)) best = &p;
    return best;
  };
  const auto* lo = peak_near(900.0);
  const auto* hi = peak_near(1100.0);
  REQUIRE(lo != nullptr);
  REQUIRE(hi != nullptr);
  CHECK(std::fabs(lo->level_db - hi->level_db) <= 0.01);
  CHECK(lo->level_db > -7.0);
  CHECK(hi->level_db > -7.0);
  const auto* at1k = peak_near(1000.0);
  CHECK((at1k == nullptr || at1k->level_db <= -120.0));
}

TEST_CASE("vca: 60 s stability at Gain minimum, maximum and swept, full-scale input") {
  constexpr int kFrames = 60 * 48000;
  const LaneSignals in = full_scale_lanes(4, kFrames, 77);
  const double in_peak = peak_abs(in);
  SUBCASE("Gain at minimum (-1)") {
    const RigResult r = run_vca(in, const_lanes(4, kFrames, -1.0f), 4);
    CHECK(require_stable(r, in_peak) <= in_peak);
  }
  SUBCASE("Gain at maximum (1)") {
    const RigResult r = run_vca(in, const_lanes(4, kFrames, 1.0f), 4);
    CHECK(require_stable(r, in_peak) <= in_peak);
  }
  SUBCASE("Gain swept at audio rate") {
    const RigResult r = run_vca(in, sweep_lanes(4, kFrames, -1.0f, 1.0f), 4);
    CHECK(require_stable(r, in_peak) <= in_peak);
  }
}

TEST_CASE("vca: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  constexpr int kFrames = 8192;
  for (int lanes : {1, 4, 5, 16}) {
    LaneSignals in(lanes, std::vector<float>(kFrames)), gain(lanes, std::vector<float>(kFrames));
    for (int l = 0; l < lanes; ++l) {
      pmot::XorShift r1(5000 + l), r2(9000 + l);
      for (int i = 0; i < kFrames; ++i) {
        in[l][size_t(i)] = r1.signed_unit();
        gain[l][size_t(i)] = r2.signed_unit();
      }
    }
    ModuleRig rs = ModuleRig::of<VcaScalar>(RigConfig{.lanes = lanes, .block = kBlock, .sample_rate = kSr});
    rs.set_inlet(Vca::kIn, in);
    rs.set_param(Vca::kGain, gain);
    ModuleRig rv = ModuleRig::of<Vca>(RigConfig{.lanes = lanes, .block = kBlock, .sample_rate = kSr});
    rv.set_inlet(Vca::kIn, in);
    rv.set_param(Vca::kGain, gain);
    CAPTURE(lanes);
    require_bit_exact(rs.run(kFrames).outlets[Vca::kOut], rv.run(kFrames).outlets[Vca::kOut]);
  }
}

TEST_CASE("vca: CPU bench at 48 kHz, block 16, 16 Lanes is within the utilities budget") {
  constexpr int kFrames = 48000;
  ModuleRig rig = ModuleRig::of<Vca>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  rig.set_inlet(Vca::kIn, sine_lanes(16, kFrames, 440.0, kSr));
  rig.set_param(Vca::kGain, const_lanes(16, kFrames, 0.5f));
  check_bench_budget(rig, 1.0, "vca");
}

TEST_CASE("vca: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<Vca>();
}
