// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/dsp/u4.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

#include "support/bits.h"

using pmo::m4;
using pmo::dsp::u4;

namespace {

std::vector<uint32_t> edge_values() {
  constexpr uint32_t k2_24 = uint32_t(1) << 24;
  return {
      0u,
      1u,
      2u,
      k2_24 - 2u,
      k2_24 - 1u,
      k2_24,
      k2_24 + 1u,
      k2_24 + 2u,
      k2_24 + 3u,
      (uint32_t(1) << 31) - 1u,
      uint32_t(1) << 31,
      (uint32_t(1) << 31) + 1u,
      std::numeric_limits<uint32_t>::max() - 2u,
      std::numeric_limits<uint32_t>::max() - 1u,
      std::numeric_limits<uint32_t>::max(),
  };
}

std::vector<uint32_t> padded_edges() {
  std::vector<uint32_t> v = edge_values();
  while (v.size() % 4 != 0) v.push_back(0xA5A5A5A5u);
  return v;
}

}

TEST_CASE("dsp kit u4: unsigned conversion matches float(uint32_t) on edge values") {
  for (uint32_t x : edge_values()) {
    const float expected = static_cast<float>(x);
    const float scalar = pmo::dsp::to_float(x);
    CAPTURE(x);
    CHECK(pmot::bits(scalar) == pmot::bits(expected));
  }
  const std::vector<uint32_t> values = padded_edges();
  for (size_t i = 0; i < values.size(); i += 4) {
    const u4 in = u4::load(values.data() + i);
    const pmo::f4 converted = pmo::dsp::to_float(in);
    const pmo::f4 unsigned_converted = pmo::dsp::to_f4_unsigned(in);
    for (int lane = 0; lane < 4; ++lane) {
      const float expected = static_cast<float>(values[i + size_t(lane)]);
      CAPTURE(i);
      CAPTURE(lane);
      CHECK(pmot::bits(converted[lane]) == pmot::bits(expected));
      CHECK(pmot::bits(unsigned_converted[lane]) == pmot::bits(expected));
    }
  }
}

TEST_CASE("dsp kit u4: signed conversion remains signed for existing callers") {
  const u4 signed_values(0xFFFFFFFFu, 0x80000000u, 0x7FFFFFFFu, 1u);
  const pmo::f4 converted = pmo::dsp::to_f4(signed_values);
  CHECK(converted[0] == -1.0f);
  CHECK(converted[1] == -2147483648.0f);
  CHECK(converted[2] == 2147483647.0f);
  CHECK(converted[3] == 1.0f);
}

TEST_CASE("dsp kit u4: unsigned comparisons match scalar uint32 ordering") {
  const std::vector<uint32_t> values = {
      0u,
      1u,
      12345u,
      (uint32_t(1) << 31) - 1u,
      uint32_t(1) << 31,
      0x80000001u,
      0xFFFFFFFEu,
      0xFFFFFFFFu,
  };
  for (uint32_t x : values) {
    for (uint32_t y : values) {
      const u4 vx(x), vy(y);
      const bool less = (vx < vy)[0];
      const bool less_equal = (vx <= vy)[0];
      const bool greater = (vx > vy)[0];
      const bool greater_equal = (vx >= vy)[0];
      const bool equal = (vx == vy)[0];
      const bool not_equal = (vx != vy)[0];
      CAPTURE(x);
      CAPTURE(y);
      CHECK(less == (x < y));
      CHECK(less_equal == (x <= y));
      CHECK(greater == (x > y));
      CHECK(greater_equal == (x >= y));
      CHECK(equal == (x == y));
      CHECK(not_equal == (x != y));
    }
  }
}

TEST_CASE("dsp kit u4: select chooses scalar or per-Lane values") {
  CHECK(pmo::dsp::select(true, 0xFFFFFFFFu, 7u) == 0xFFFFFFFFu);
  CHECK(pmo::dsp::select(false, 0xFFFFFFFFu, 7u) == 7u);
  const u4 a(0xFFFFFFFFu, 0x80000000u, 0u, 123u);
  const u4 b(1u, 2u, 0xFFFFFFFEu, 456u);
  for (int bits = 0; bits < 16; ++bits) {
    const m4 mask((bits & 1) != 0, (bits & 2) != 0, (bits & 4) != 0, (bits & 8) != 0);
    const u4 picked = pmo::dsp::select(mask, a, b);
    for (int lane = 0; lane < 4; ++lane) {
      const uint32_t expected = ((bits >> lane) & 1) != 0 ? a[lane] : b[lane];
      CAPTURE(bits);
      CAPTURE(lane);
      CHECK(picked[lane] == expected);
    }
  }
}

TEST_CASE("dsp kit u4: saturating add of one stops at uint32 max") {
  CHECK(pmo::dsp::add_one_saturating(0u) == 1u);
  CHECK(pmo::dsp::add_one_saturating(0xFFFFFFFEu) == 0xFFFFFFFFu);
  CHECK(pmo::dsp::add_one_saturating(0xFFFFFFFFu) == 0xFFFFFFFFu);
  const u4 in(0u, 0xFFFFFFFEu, 0xFFFFFFFFu, 0x80000000u);
  const u4 out = pmo::dsp::add_one_saturating(in);
  CHECK(out[0] == 1u);
  CHECK(out[1] == 0xFFFFFFFFu);
  CHECK(out[2] == 0xFFFFFFFFu);
  CHECK(out[3] == 0x80000001u);
}
