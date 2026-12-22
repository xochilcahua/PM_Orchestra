// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/lanes.h>

#include <cmath>
#include <cstring>
#include <type_traits>

#include "support/bits.h"

using pmo::f4;
using pmo::m4;
using pmot::same;

namespace {

const pmot::Pairs& pairs() { static const pmot::Pairs p = pmot::make_pairs(); return p; }

void lanes_of(const f4& v, float out[4]) { v.store(out); }

template <class F4Op, class FOp>
void check_binary(const char* name, F4Op f4op, FOp fop) {
  const auto& p = pairs();
  REQUIRE(p.a.size() >= 10000);
  size_t bad = 0;
  for (size_t i = 0; i < p.a.size(); i += 4) {
    float r[4];
    lanes_of(f4op(f4::load(&p.a[i]), f4::load(&p.b[i])), r);
    for (int l = 0; l < 4; ++l) {
      const float e = fop(p.a[i + l], p.b[i + l]);
      if (!same(r[l], e)) {
        if (bad++ < 5)
          MESSAGE(name << ": a=" << p.a[i + l] << " (0x" << std::hex << pmot::bits(p.a[i + l])
                       << ") b=" << p.b[i + l] << " (0x" << pmot::bits(p.b[i + l]) << ") got 0x"
                       << pmot::bits(r[l]) << " want 0x" << pmot::bits(e) << std::dec);
      }
    }
  }
  CHECK_MESSAGE(bad == 0, name << ": " << bad << " mismatching Lane results");
}

template <class F4Op, class FOp>
void check_unary(const char* name, F4Op f4op, FOp fop) {
  const auto& p = pairs();
  size_t bad = 0, n = 0;
  for (const auto* list : {&p.a, &p.b}) {
    for (size_t i = 0; i + 4 <= list->size(); i += 4) {
      float r[4];
      lanes_of(f4op(f4::load(&(*list)[i])), r);
      for (int l = 0; l < 4; ++l, ++n)
        if (!same(r[l], fop((*list)[i + l]))) ++bad;
    }
  }
  REQUIRE(n >= 10000);
  CHECK_MESSAGE(bad == 0, name << ": " << bad << " mismatching Lane results");
}

template <class F4Cmp, class FCmp>
void check_compare(const char* name, F4Cmp f4cmp, FCmp fcmp) {
  const auto& p = pairs();
  size_t bad = 0;
  for (size_t i = 0; i < p.a.size(); i += 4) {
    const m4 m = f4cmp(f4::load(&p.a[i]), f4::load(&p.b[i]));
    for (int l = 0; l < 4; ++l)
      if (m[l] != fcmp(p.a[i + l], p.b[i + l])) ++bad;
  }
  CHECK_MESSAGE(bad == 0, name << ": " << bad << " mismatching Lane results");
}

}

TEST_CASE("constants and layout") {
  static_assert(pmo::kLanes == 4);
  static_assert(pmo::kMaxFrames == 64);
  static_assert(sizeof(f4) == 4 * sizeof(float));
  static_assert(alignof(f4) >= 16);
  static_assert(std::is_trivially_copyable_v<f4>);
  static_assert(std::is_trivially_copyable_v<m4>);
  CHECK(pmo::kLanes == 4);
  CHECK(pmo::kMaxFrames == 64);
}

TEST_CASE("f4 construction: broadcast, four values, lane read") {
  const f4 a(2.5f);
  const f4 b(1.0f, -0.0f, 3.0f, 4.5f);
  for (int l = 0; l < 4; ++l) CHECK(same(a[l], 2.5f));
  CHECK(same(b[0], 1.0f));
  CHECK(same(b[1], -0.0f));
  CHECK(same(b[2], 3.0f));
  CHECK(same(b[3], 4.5f));
  const f4 z;
  for (int l = 0; l < 4; ++l) CHECK(same(z[l], 0.0f));
}

TEST_CASE("f4 arithmetic is bit-identical to per-Lane float") {
  check_binary("add", [](f4 a, f4 b) { return a + b; }, [](float a, float b) { return a + b; });
  check_binary("sub", [](f4 a, f4 b) { return a - b; }, [](float a, float b) { return a - b; });
  check_binary("mul", [](f4 a, f4 b) { return a * b; }, [](float a, float b) { return a * b; });
  check_binary("div", [](f4 a, f4 b) { return a / b; }, [](float a, float b) { return a / b; });
  check_unary("neg", [](f4 a) { return -a; }, [](float a) { return -a; });
}

TEST_CASE("f4 compound assignment matches the plain operators") {
  const auto& p = pairs();
  size_t bad = 0;
  for (size_t i = 0; i < p.a.size(); i += 4) {
    const f4 a = f4::load(&p.a[i]), b = f4::load(&p.b[i]);
    f4 s = a; s += b;
    f4 d = a; d -= b;
    f4 m = a; m *= b;
    f4 q = a; q /= b;
    for (int l = 0; l < 4; ++l)
      if (!same(s[l], (a + b)[l]) || !same(d[l], (a - b)[l]) || !same(m[l], (a * b)[l]) ||
          !same(q[l], (a / b)[l]))
        ++bad;
  }
  CHECK(bad == 0);
}

TEST_CASE("f4 mixed float operands (float on either side)") {
  const auto& p = pairs();
  size_t bad = 0;
  for (size_t i = 0; i < p.a.size(); i += 4) {
    const f4 a = f4::load(&p.a[i]);
    const float s = p.b[i];
    const f4 r1 = a * s, r2 = s - a;
    for (int l = 0; l < 4; ++l)
      if (!same(r1[l], p.a[i + l] * s) || !same(r2[l], s - p.a[i + l])) ++bad;
  }
  CHECK(bad == 0);
}

TEST_CASE("min, max, abs, floor are bit-identical to the scalar definitions") {
  check_binary("min", [](f4 a, f4 b) { return pmo::min(a, b); },
               [](float a, float b) { return a < b ? a : b; });
  check_binary("max", [](f4 a, f4 b) { return pmo::max(a, b); },
               [](float a, float b) { return a > b ? a : b; });
  check_unary("abs", [](f4 a) { return pmo::abs(a); }, [](float a) { return std::fabs(a); });
  check_unary("floor", [](f4 a) { return pmo::floor(a); }, [](float a) { return std::floor(a); });
}

TEST_CASE("comparisons produce m4 matching scalar IEEE comparisons") {
  check_compare("lt", [](f4 a, f4 b) { return a < b; }, [](float a, float b) { return a < b; });
  check_compare("le", [](f4 a, f4 b) { return a <= b; }, [](float a, float b) { return a <= b; });
  check_compare("gt", [](f4 a, f4 b) { return a > b; }, [](float a, float b) { return a > b; });
  check_compare("ge", [](f4 a, f4 b) { return a >= b; }, [](float a, float b) { return a >= b; });
  check_compare("eq", [](f4 a, f4 b) { return a == b; }, [](float a, float b) { return a == b; });
  check_compare("ne", [](f4 a, f4 b) { return a != b; }, [](float a, float b) { return a != b; });
}

TEST_CASE("m4: construction, all(), any, none, exhaustive over 16 masks") {
  const m4 all = m4::all();
  for (int l = 0; l < 4; ++l) CHECK(all[l]);
  CHECK(pmo::any(all));
  CHECK_FALSE(pmo::none(all));

  const m4 off(false);
  for (int l = 0; l < 4; ++l) CHECK_FALSE(off[l]);
  CHECK_FALSE(pmo::any(off));
  CHECK(pmo::none(off));

  for (int bitsv = 0; bitsv < 16; ++bitsv) {
    const bool b0 = bitsv & 1, b1 = bitsv & 2, b2 = bitsv & 4, b3 = bitsv & 8;
    const m4 m(b0, b1, b2, b3);
    CHECK(m[0] == b0);
    CHECK(m[1] == b1);
    CHECK(m[2] == b2);
    CHECK(m[3] == b3);
    CHECK(pmo::any(m) == (bitsv != 0));
    CHECK(pmo::none(m) == (bitsv == 0));
  }
}

TEST_CASE("m4: &, | and ~ are per-Lane logical operators, exhaustive over 16 masks") {
  for (int av = 0; av < 16; ++av) {
    const m4 a((av & 1) != 0, (av & 2) != 0, (av & 4) != 0, (av & 8) != 0);
    for (int l = 0; l < 4; ++l) CHECK((~a)[l] == (((av >> l) & 1) == 0));
    for (int bv = 0; bv < 16; ++bv) {
      const m4 b((bv & 1) != 0, (bv & 2) != 0, (bv & 4) != 0, (bv & 8) != 0);
      const m4 anded = a & b;
      const m4 ored = a | b;
      for (int l = 0; l < 4; ++l) {
        const bool x = ((av >> l) & 1) != 0;
        const bool y = ((bv >> l) & 1) != 0;
        CHECK(anded[l] == (x && y));
        CHECK(ored[l] == (x || y));
      }
    }
  }
}

TEST_CASE("select picks per Lane, all forms") {
  const auto& p = pairs();
  size_t bad = 0, n = 0;
  for (size_t i = 0; i + 4 <= p.a.size(); i += 4) {
    const f4 x = f4::load(&p.a[i]), y = f4::load(&p.b[i]);
    const f4 a = f4::load(&p.b[(i + 8) % (p.a.size() - 3) / 4 * 4]);
    const f4 b = f4::load(&p.a[(i + 12) % (p.a.size() - 3) / 4 * 4]);
    const m4 m = x < y;
    const f4 r = pmo::select(m, a, b);
    const f4 rs1 = pmo::select(m, 0.0f, b);
    const f4 rs2 = pmo::select(m, a, -1.5f);
    for (int l = 0; l < 4; ++l, ++n) {
      const bool c = p.a[i + l] < p.b[i + l];
      if (!same(r[l], c ? a[l] : b[l]) || !same(rs1[l], c ? 0.0f : b[l]) ||
          !same(rs2[l], c ? a[l] : -1.5f))
        ++bad;
    }
  }
  REQUIRE(n >= 10000);
  CHECK(bad == 0);
}

TEST_CASE("select with all() and none masks returns exactly one operand, bits intact") {
  const f4 a(pmot::from_bits(1u), -0.0f, pmot::from_bits(0x7FC00000u), 1e30f);
  const f4 b(5.0f, 6.0f, 7.0f, 8.0f);
  const f4 ra = pmo::select(m4::all(), a, b);
  const f4 rb = pmo::select(m4(false), a, b);
  for (int l = 0; l < 4; ++l) {
    CHECK(same(ra[l], a[l]));
    CHECK(same(rb[l], b[l]));
  }
}

TEST_CASE("interleaved f4[frames] load and store") {
  alignas(16) float inter[pmo::kMaxFrames * pmo::kLanes];
  pmot::XorShift r(77);
  const auto vals = pmot::random_values(pmo::kMaxFrames * pmo::kLanes, 99);
  for (int i = 0; i < pmo::kMaxFrames * pmo::kLanes; ++i) inter[i] = vals[i];
  inter[0] = -0.0f;
  inter[5] = pmot::from_bits(1u);

  f4 g[pmo::kMaxFrames];
  for (int i = 0; i < pmo::kMaxFrames; ++i) g[i] = f4::load(inter + i * pmo::kLanes);
  for (int i = 0; i < pmo::kMaxFrames; ++i)
    for (int l = 0; l < pmo::kLanes; ++l) CHECK(same(g[i][l], inter[i * pmo::kLanes + l]));

  alignas(16) float back[pmo::kMaxFrames * pmo::kLanes] = {};
  for (int i = 0; i < pmo::kMaxFrames; ++i) g[i].store(back + i * pmo::kLanes);
  for (int i = 0; i < pmo::kMaxFrames * pmo::kLanes; ++i) CHECK(same(back[i], inter[i]));

  alignas(16) float raw[pmo::kMaxFrames * pmo::kLanes] = {};
  std::memcpy(raw, g, sizeof g);
  for (int i = 0; i < pmo::kMaxFrames * pmo::kLanes; ++i) CHECK(same(raw[i], inter[i]));

  float guard[6] = {9, 9, 9, 9, 9, 9};
  f4(1, 2, 3, 4).store(guard + 1);
  CHECK(guard[0] == 9);
  CHECK(guard[1] == 1);
  CHECK(guard[4] == 4);
  CHECK(guard[5] == 9);
}

TEST_CASE("every f4 operation reads each Lane independently") {
  const f4 a(1.0f, 2.0f, 3.0f, 4.0f), b1(5.0f, 6.0f, 7.0f, 8.0f), b2(5.0f, 60.0f, 7.0f, 8.0f);
  const f4 r1 = a / b1 + a * b1, r2 = a / b2 + a * b2;
  CHECK(same(r1[0], r2[0]));
  CHECK_FALSE(same(r1[1], r2[1]));
  CHECK(same(r1[2], r2[2]));
  CHECK(same(r1[3], r2[3]));
}
