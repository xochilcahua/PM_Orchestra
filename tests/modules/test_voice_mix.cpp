// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/dsp/pan.h>
#include <pmo/math.h>
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "module_checks.h"
#include "voice_mix/voice_mix.h"

using namespace pmot::module_checks;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;
using pmo::voice_mix::VoiceMix;

namespace {

constexpr float kSr = 48000.0f;

RigResult run_mix(const LaneSignals& left, const LaneSignals& right, const LaneSignals& pan, int lanes,
                  int frames) {
  ModuleRig rig = ModuleRig::of<VoiceMix>(RigConfig{.lanes = lanes, .block = 16, .sample_rate = kSr, .seed = 7});
  rig.set_inlet(VoiceMix::kLeft, left);
  rig.set_inlet(VoiceMix::kRight, right);
  rig.set_inlet(VoiceMix::kPan, pan);
  return rig.run(frames);
}

}

TEST_CASE("voice_mix: ports and Max Tail match the ticket") {
  REQUIRE(VoiceMix::info.inlets.size() == 3);
  CHECK(std::string(VoiceMix::info.inlets[0].id) == "left");
  CHECK(std::string(VoiceMix::info.inlets[1].id) == "right");
  CHECK(std::string(VoiceMix::info.inlets[2].id) == "pan");
  CHECK(VoiceMix::info.inlets[1].copies == int(VoiceMix::kLeft));
  REQUIRE(VoiceMix::info.outlets.size() == 2);
  CHECK(std::string(VoiceMix::info.outlets[0].id) == "left");
  CHECK(std::string(VoiceMix::info.outlets[1].id) == "right");
  REQUIRE(VoiceMix::info.params.size() == 1);
  CHECK(std::string(VoiceMix::info.params[0].id) == "max_tail");
  CHECK(VoiceMix::info.params[0].unit == pmo::Unit::Seconds);
  CHECK(VoiceMix::info.params[0].def == 20.0f);
  CHECK(VoiceMix::info.params[0].min == 0.0f);
  CHECK(VoiceMix::info.params[0].max == 60.0f);
}

TEST_CASE("voice_mix: equal-power Pan at centre gives -3.01 dB per side and follows every Lane") {
  constexpr int kFrames = 512;
  LaneSignals left(4, std::vector<float>(kFrames));
  LaneSignals right(4, std::vector<float>(kFrames));
  LaneSignals pan(4, std::vector<float>(kFrames));
  for (int l = 0; l < 4; ++l) {
    for (int i = 0; i < kFrames; ++i) {
      left[l][size_t(i)] = float(0.25 * (1 + l)) * float((i % 5) - 2) * 0.2f;
      right[l][size_t(i)] = -left[l][size_t(i)] * 0.5f;
      pan[l][size_t(i)] = float(-1.0 + 2.0 * double(i) / double(kFrames - 1)) * float(l == 3 ? -1 : 1);
    }
  }
  const RigResult r = run_mix(left, right, pan, 4, kFrames);
  for (int l = 0; l < 4; ++l)
    for (int i = 0; i < kFrames; ++i) {
      float gl, gr;
      pmo::dsp::equal_power_pan(pan[l][size_t(i)], gl, gr);
      CAPTURE(l);
      CAPTURE(i);
      REQUIRE(pmot::bits(r.outlets[VoiceMix::kLeft][size_t(l)][size_t(i)]) ==
              pmot::bits(left[l][size_t(i)] * gl));
      REQUIRE(pmot::bits(r.outlets[VoiceMix::kRight][size_t(l)][size_t(i)]) ==
              pmot::bits(right[l][size_t(i)] * gr));
    }
  const LaneSignals ones = const_lanes(4, 64, 1.0f);
  const LaneSignals centre = const_lanes(4, 64, 0.0f);
  const RigResult c = run_mix(ones, ones, centre, 4, 64);
  const double db = 20.0 * std::log10(double(c.outlets[VoiceMix::kLeft][0][10]));
  CHECK(std::abs(db + 3.010299956639812) <= 0.01);
  CHECK(std::abs(double(c.outlets[VoiceMix::kLeft][0][10]) - double(c.outlets[VoiceMix::kRight][0][10])) < 1e-7);
}

TEST_CASE("voice_mix: hard left and hard right mute the other side") {
  constexpr int kFrames = 64;
  const LaneSignals ones = const_lanes(4, kFrames, 0.75f);
  const RigResult l = run_mix(ones, ones, const_lanes(4, kFrames, -1.0f), 4, kFrames);
  const RigResult r = run_mix(ones, ones, const_lanes(4, kFrames, 1.0f), 4, kFrames);
  for (int lane = 0; lane < 4; ++lane)
    for (int i = 0; i < kFrames; ++i) {
      CAPTURE(lane);
      CAPTURE(i);
      REQUIRE(l.outlets[VoiceMix::kLeft][size_t(lane)][size_t(i)] == 0.75f);
      REQUIRE(l.outlets[VoiceMix::kRight][size_t(lane)][size_t(i)] == 0.0f);
      REQUIRE(r.outlets[VoiceMix::kLeft][size_t(lane)][size_t(i)] == 0.0f);
      REQUIRE(r.outlets[VoiceMix::kRight][size_t(lane)][size_t(i)] == 0.75f);
    }
}
