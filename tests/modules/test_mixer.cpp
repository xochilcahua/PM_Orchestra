// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/analyze/measure.h>
#include <pmo/testing/module_rig.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

#include "module_checks.h"
#include "mixer/mixer.h"

using namespace pmot::module_checks;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;
using pmo::mixer::Mixer;
using pmo::mixer::MixerScalar;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;
constexpr int kInlets = 8;

int inlet(int strip, bool right) { return Mixer::kIn1L + strip * 2 + (right ? 1 : 0); }

RigResult run_mixer(int lanes, int frames, const std::array<std::optional<LaneSignals>, kInlets>& ins,
                    const std::array<float, 4>& levels, const std::array<float, 4>& pans, float offset) {
  ModuleRig rig = ModuleRig::of<Mixer>(RigConfig{.lanes = lanes, .block = kBlock, .sample_rate = kSr});
  for (int s = 0; s < 4; ++s) {
    for (bool right : {false, true})
      if (ins[size_t(s * 2 + (right ? 1 : 0))]) rig.set_inlet(inlet(s, right), *ins[size_t(s * 2 + (right ? 1 : 0))]);
    rig.set_param(Mixer::kLevel1 + s, const_lanes(lanes, frames, levels[size_t(s)]));
    rig.set_param(Mixer::kPan1 + s, const_lanes(lanes, frames, pans[size_t(s)]));
  }
  rig.set_param(Mixer::kOffset, const_lanes(lanes, frames, offset));
  return rig.run(frames);
}

std::array<std::optional<LaneSignals>, kInlets> no_ins() { return {}; }

double db_of(double gain) { return 20.0 * std::log10(gain); }

}

TEST_CASE("mixer: Level gains are 1 at 0 dB, 0.5 at -6.02 dB and exactly 0 at the minimum") {
  constexpr int kFrames = 256;
  auto ins = no_ins();
  ins[0] = const_lanes(1, kFrames, 1.0f);
  const float level_min = Mixer::info.params[size_t(Mixer::kLevel1)].min;
  const float level_max = Mixer::info.params[size_t(Mixer::kLevel1)].max;
  CHECK(level_max == 6.0f);
  const auto at = [&](float db) {
    const RigResult r = run_mixer(1, kFrames, ins, {db, 0.0f, 0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f, 0.0f}, 0.0f);
    return r.outlets[Mixer::kLeft][0];
  };
  CHECK(at(0.0f)[0] == 1.0f);
  const std::vector<float>& half = at(-6.020599913279624f);
  CHECK(std::fabs(double(half[0]) - 0.5) <= 1e-6);
  const std::vector<float>& off = at(level_min);
  for (float x : off) CHECK(pmot::bits(x) == 0u);
  CHECK(std::fabs(double(at(level_max)[0]) - std::pow(10.0, 6.0 / 20.0)) <= 1e-5);
}

TEST_CASE("mixer: equal-power pan for a mono strip") {
  constexpr int kFrames = 256;
  auto ins = no_ins();
  ins[0] = const_lanes(1, kFrames, 1.0f);
  const auto gains = [&](float pan) {
    const RigResult r = run_mixer(1, kFrames, ins, {0.0f, 0, 0, 0}, {pan, 0, 0, 0}, 0.0f);
    return std::pair<double, double>{r.outlets[Mixer::kLeft][0][0], r.outlets[Mixer::kRight][0][0]};
  };
  SUBCASE("centre is -3.01 dB on each side") {
    const auto [l, r] = gains(0.0f);
    CHECK(std::fabs(db_of(l) - (-3.01)) <= 0.01);
    CHECK(std::fabs(db_of(r) - (-3.01)) <= 0.01);
    CHECK(std::fabs(l - r) <= 1e-6);
  }
  SUBCASE("extremes silence the far side exactly") {
    const auto [l0, r0] = gains(-1.0f);
    CHECK(l0 == 1.0);
    CHECK(r0 == 0.0);
    const auto [l1, r1] = gains(1.0f);
    CHECK(l1 == 0.0);
    CHECK(r1 == 1.0);
  }
  SUBCASE("L squared plus R squared stays 1 over 101 pan positions") {
    for (int i = 0; i <= 100; ++i) {
      const float pan = float(-1.0 + i * 0.02);
      const auto [l, r] = gains(pan);
      CAPTURE(pan);
      CHECK(std::fabs(l * l + r * r - 1.0) <= 1e-6);
    }
  }
  SUBCASE("a pan that changes between blocks is followed, not cached stale") {
    LaneSignals pan = const_lanes(1, 768, -1.0f);
    for (int i = 256; i < 512; ++i) pan[0][size_t(i)] = 0.5f;
    for (int i = 512; i < 768; ++i) pan[0][size_t(i)] = -0.25f;
    ModuleRig rig = ModuleRig::of<Mixer>(RigConfig{.lanes = 1, .block = kBlock, .sample_rate = kSr});
    rig.set_inlet(Mixer::kIn1L, const_lanes(1, 768, 1.0f));
    rig.set_param(Mixer::kPan1, pan);
    const RigResult r = rig.run(768);
    const double seg[3] = {-1.0, 0.5, -0.25};
    for (int s = 0; s < 3; ++s) {
      const double angle = (seg[s] + 1.0) * 3.141592653589793 / 4.0;
      const double l = r.outlets[Mixer::kLeft][0][size_t(s * 256 + 100)];
      const double rr = r.outlets[Mixer::kRight][0][size_t(s * 256 + 100)];
      CHECK(std::fabs(l - std::cos(angle)) <= 2e-6);
      CHECK(std::fabs(rr - std::sin(angle)) <= 2e-6);
    }
  }
}

TEST_CASE("mixer: a stereo strip pans as a balance, and an uncabled Right copies Left") {
  constexpr int kFrames = 256;
  auto ins = no_ins();
  ins[0] = const_lanes(1, kFrames, 0.6f);
  ins[1] = const_lanes(1, kFrames, -0.4f);
  for (float pan : {-1.0f, -0.5f, 0.0f, 0.5f, 1.0f}) {
    const RigResult r = run_mixer(1, kFrames, ins, {0.0f, 0, 0, 0}, {pan, 0, 0, 0}, 0.0f);
    const double angle = (double(pan) + 1.0) * 3.141592653589793 / 4.0;
    CAPTURE(pan);
    CHECK(std::fabs(double(r.outlets[Mixer::kLeft][0][10]) - 0.6 * std::cos(angle)) <= 2e-6);
    CHECK(std::fabs(double(r.outlets[Mixer::kRight][0][10]) - (-0.4) * std::sin(angle)) <= 2e-6);
  }
  SUBCASE("uncabled Right takes the Left signal (hard right passes it whole)") {
    auto mono = no_ins();
    mono[0] = const_lanes(1, kFrames, 0.75f);
    const RigResult r = run_mixer(1, kFrames, mono, {0.0f, 0, 0, 0}, {1.0f, 0, 0, 0}, 0.0f);
    for (float x : r.outlets[Mixer::kRight][0]) CHECK(x == 0.75f);
    for (float x : r.outlets[Mixer::kLeft][0]) CHECK(x == 0.0f);
  }
}

TEST_CASE("mixer: Offset adds its value to both Outlets exactly") {
  constexpr int kFrames = 512;
  for (float off : {0.37f, -0.5f, 1.0f}) {
    const RigResult r = run_mixer(2, kFrames, no_ins(), {0, 0, 0, 0}, {0, 0, 0, 0}, off);
    for (int o : {Mixer::kLeft, Mixer::kRight})
      for (int l = 0; l < 2; ++l)
        for (float x : r.outlets[size_t(o)][size_t(l)]) CHECK(pmot::bits(x) == pmot::bits(off));
  }
  {
    const LaneSignals off = sweep_lanes(1, kFrames, -1.0f, 1.0f);
    ModuleRig rig = ModuleRig::of<Mixer>(RigConfig{.lanes = 1, .block = kBlock, .sample_rate = kSr});
    rig.set_param(Mixer::kOffset, off);
    const RigResult r = rig.run(kFrames);
    for (int i = 0; i < kFrames; ++i) {
      CHECK(pmot::bits(r.outlets[Mixer::kLeft][0][size_t(i)]) == pmot::bits(off[0][size_t(i)]));
      CHECK(pmot::bits(r.outlets[Mixer::kRight][0][size_t(i)]) == pmot::bits(off[0][size_t(i)]));
    }
  }
  {
    auto ins = no_ins();
    ins[0] = const_lanes(1, kFrames, 1.0f);
    const RigResult r = run_mixer(1, kFrames, ins, {0, 0, 0, 0}, {-1.0f, 0, 0, 0}, 0.25f);
    CHECK(r.outlets[Mixer::kLeft][0][0] == 1.25f);
    CHECK(r.outlets[Mixer::kRight][0][0] == 0.25f);
  }
}

TEST_CASE("mixer: 60 s stability at minimum, maximum and swept Parameters, full-scale inputs") {
  constexpr int kFrames = 60 * 48000;
  const float level_min = Mixer::info.params[size_t(Mixer::kLevel1)].min;
  const float level_max = Mixer::info.params[size_t(Mixer::kLevel1)].max;
  auto full_ins = [&] {
    std::array<std::optional<LaneSignals>, kInlets> ins;
    for (int k = 0; k < kInlets; ++k) ins[size_t(k)] = full_scale_lanes(1, kFrames, 300 + uint64_t(k));
    return ins;
  };
  const double gain_max = std::pow(10.0, double(level_max) / 20.0);
  auto scenario = [&](const LaneSignals& levels, const LaneSignals& pans, const LaneSignals& offset,
                      double level_gain_max, double offset_max) {
    ModuleRig rig = ModuleRig::of<Mixer>(RigConfig{.lanes = 1, .block = kBlock, .sample_rate = kSr});
    auto ins = full_ins();
    for (int s = 0; s < 4; ++s) {
      rig.set_inlet(inlet(s, false), *ins[size_t(s * 2)]);
      rig.set_inlet(inlet(s, true), *ins[size_t(s * 2 + 1)]);
      rig.set_param(Mixer::kLevel1 + s, levels);
      rig.set_param(Mixer::kPan1 + s, pans);
    }
    rig.set_param(Mixer::kOffset, offset);
    const RigResult r = rig.run(kFrames);
    const double bound = 4.0 * 1.0 * level_gain_max + offset_max + 1e-4;
    return require_stable(r, bound);
  };
  SUBCASE("every Parameter at its minimum") {
    scenario(const_lanes(1, kFrames, level_min), const_lanes(1, kFrames, -1.0f),
             const_lanes(1, kFrames, -1.0f), 0.0, 1.0);
  }
  SUBCASE("every Parameter at its maximum") {
    scenario(const_lanes(1, kFrames, level_max), const_lanes(1, kFrames, 1.0f),
             const_lanes(1, kFrames, 1.0f), gain_max, 1.0);
  }
  SUBCASE("every Parameter swept at audio rate") {
    scenario(sweep_lanes(1, kFrames, level_min, level_max), sweep_lanes(1, kFrames, -1.0f, 1.0f),
             sweep_lanes(1, kFrames, -1.0f, 1.0f), gain_max, 1.0);
  }
}

TEST_CASE("mixer: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  constexpr int kFrames = 4096;
  const float level_min = Mixer::info.params[size_t(Mixer::kLevel1)].min;
  const float level_max = Mixer::info.params[size_t(Mixer::kLevel1)].max;
  for (int lanes : {1, 4, 5, 16}) {
    LaneSignals ins[kInlets], levels, pans, offset;
    for (int k = 0; k < kInlets; ++k) {
      ins[k].assign(size_t(lanes), std::vector<float>(size_t(kFrames)));
      for (int l = 0; l < lanes; ++l) {
        pmot::XorShift r(uint64_t(7000 + 97 * k + l));
        for (int i = 0; i < kFrames; ++i) ins[k][size_t(l)][size_t(i)] = r.signed_unit();
      }
    }
    auto audio_param = [&](float lo, float hi, uint64_t seed) {
      LaneSignals s(lanes, std::vector<float>(size_t(kFrames)));
      for (int l = 0; l < lanes; ++l) {
        pmot::XorShift r(seed + uint64_t(l));
        for (int i = 0; i < kFrames; ++i)
          s[size_t(l)][size_t(i)] = lo + (hi - lo) * 0.5f * (r.signed_unit() + 1.0f);
      }
      return s;
    };
    levels = audio_param(level_min, level_max, 21000);
    pans = audio_param(-1.0f, 1.0f, 31000);
    offset = audio_param(-1.0f, 1.0f, 41000);
    auto rig_of = [&](auto type_tag) {
      using M = decltype(type_tag);
      ModuleRig rig = ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = kBlock, .sample_rate = kSr});
      for (int s = 0; s < 4; ++s) {
        rig.set_inlet(inlet(s, false), ins[s * 2]);
        rig.set_inlet(inlet(s, true), ins[s * 2 + 1]);
        rig.set_param(Mixer::kLevel1 + s, levels);
        rig.set_param(Mixer::kPan1 + s, pans);
      }
      rig.set_param(Mixer::kOffset, offset);
      return rig;
    };
    ModuleRig rs = rig_of(MixerScalar{});
    ModuleRig rv = rig_of(Mixer{});
    const RigResult a = rs.run(kFrames), b = rv.run(kFrames);
    CAPTURE(lanes);
    require_bit_exact(a.outlets[Mixer::kLeft], b.outlets[Mixer::kLeft]);
    require_bit_exact(a.outlets[Mixer::kRight], b.outlets[Mixer::kRight]);
  }
}

TEST_CASE("mixer: CPU bench at 48 kHz, block 16, 16 Lanes is within the utilities budget") {
  constexpr int kFrames = 48000;
  ModuleRig rig = ModuleRig::of<Mixer>(RigConfig{.lanes = 16, .block = kBlock, .sample_rate = kSr});
  for (int s = 0; s < 4; ++s) {
    rig.set_inlet(inlet(s, false), sine_lanes(16, kFrames, 220.0 + 110.0 * s, kSr));
    rig.set_inlet(inlet(s, true), sine_lanes(16, kFrames, 330.0 + 110.0 * s, kSr));
    rig.set_param(Mixer::kLevel1 + s, const_lanes(16, kFrames, 0.0f));
    rig.set_param(Mixer::kPan1 + s, const_lanes(16, kFrames, 0.25f));
  }
  rig.set_param(Mixer::kOffset, const_lanes(16, kFrames, 0.0f));
  check_bench_budget(rig, 1.0, "mixer");
}

TEST_CASE("mixer: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<Mixer>();
}
