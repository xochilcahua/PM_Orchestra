// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/testing/module_rig.h>

#include <cmath>
#include <cstring>
#include <vector>

#include "module/t9_modules.h"
#include "support/bits.h"

using namespace t9;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {
constexpr int kLanesUsed = 5;
constexpr int kFrames = 480000;

LaneSignals signals(uint64_t seed, float lo, float hi) {
  LaneSignals s(kLanesUsed, std::vector<float>(kFrames));
  for (int l = 0; l < kLanesUsed; ++l) {
    pmot::XorShift r(seed + 1000u * uint64_t(l));
    for (float& x : s[l]) x = lo + (hi - lo) * 0.4995f * (r.signed_unit() + 1.0f);
  }
  return s;
}

template <class M>
void check_block_sizes() {
  const LaneSignals in = signals(1, -1.0f, 1.0f), coef = signals(2, 0.0f, 1.0f), gain = signals(3, 0.0f, 2.0f);
  LaneSignals first;
  for (int block : {1, 2, 4, 8, 16, 32, 64}) {
    ModuleRig rig = ModuleRig::of<M>(RigConfig{.lanes = kLanesUsed, .block = block});
    rig.set_inlet(OnePoleInfo::kIn, in);
    rig.set_param(OnePoleInfo::kCoef, coef);
    rig.set_param(OnePoleInfo::kGain, gain);
    const RigResult r = rig.run(kFrames);
    REQUIRE(r.outlets.size() == 1);
    REQUIRE(r.outlets[0].size() == size_t(kLanesUsed));
    double energy = 0;
    for (int l = 0; l < kLanesUsed; ++l) {
      REQUIRE(r.outlets[0][l].size() == size_t(kFrames));
      for (float x : r.outlets[0][l]) {
        REQUIRE_UNARY(std::isfinite(x));
        energy += double(x) * x;
      }
    }
    CHECK(energy > 1.0);
    if (first.empty()) {
      first = r.outlets[0];
      continue;
    }
    for (int l = 0; l < kLanesUsed; ++l) {
      CAPTURE(block);
      CAPTURE(l);
      CHECK(std::memcmp(r.outlets[0][l].data(), first[l].data(), sizeof(float) * kFrames) == 0);
    }
  }
}
}

TEST_CASE("rig_block_size: scalar form, 10 s, bit-identical at block sizes 1 to 64") {
  check_block_sizes<OnePoleScalar>();
}
TEST_CASE("rig_block_size: SIMD form, 10 s, bit-identical at block sizes 1 to 64") {
  check_block_sizes<OnePoleSimd>();
}
