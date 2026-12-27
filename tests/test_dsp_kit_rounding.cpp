// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/dsp/rounding.h>

#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

#include "support/bits.h"

using pmo::f4;

namespace {

std::vector<float> rounding_values() {
  std::vector<float> values = {
      0.0f,
      -0.0f,
      0.5f,
      -0.5f,
      std::nextafter(0.5f, 0.0f),
      std::nextafter(0.5f, 1.0f),
      std::nextafter(-0.5f, 0.0f),
      std::nextafter(-0.5f, -1.0f),
      1.5f,
      -1.5f,
      48.499996f,
      std::nextafter(48.5f, 0.0f),
      48.5f,
      48.500004f,
      -48.5f,
      16777215.0f,
      16777216.0f,
      std::numeric_limits<float>::infinity(),
      -std::numeric_limits<float>::infinity(),
      std::numeric_limits<float>::quiet_NaN(),
  };
  const auto extra = pmot::special_values();
  values.insert(values.end(), extra.begin(), extra.end());
  return values;
}

}

TEST_CASE("dsp kit rounding: halves round upwards without the old floor(x + 0.5) addition") {
  CHECK(pmo::dsp::round_half_up(std::nextafter(0.5f, 0.0f)) == 0.0f);
  CHECK(pmo::dsp::round_half_up(0.5f) == 1.0f);
  CHECK(pmo::dsp::round_half_up(-0.5f) == 0.0f);
  CHECK(pmo::dsp::round_half_up(std::nextafter(-0.5f, -1.0f)) == -1.0f);
  CHECK(pmo::dsp::round_half_up(48.499996f) == 48.0f);
  CHECK(pmo::dsp::round_half_up(48.5f) == 49.0f);
  CHECK(pmo::dsp::round_half_up(-48.5f) == -48.0f);
  CHECK(pmo::dsp::round_half_up(2.5f) == 3.0f);
  CHECK(pmo::dsp::round_half_up(1.4999999f) == 1.0f);
}

TEST_CASE("dsp kit rounding: f4 is bit-identical to scalar on every Lane") {
  const std::vector<float> values = rounding_values();
  REQUIRE(values.size() % 4 == 0);
  for (size_t i = 0; i < values.size(); i += 4) {
    const f4 out = pmo::dsp::round_half_up(f4::load(values.data() + i));
    for (int lane = 0; lane < 4; ++lane) {
      const float got = out[lane];
      const float expected = pmo::dsp::round_half_up(values[i + size_t(lane)]);
      CAPTURE(i);
      CAPTURE(lane);
      CHECK(pmot::same(got, expected));
    }
  }
}
