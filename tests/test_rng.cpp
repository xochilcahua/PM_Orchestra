// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/dsp/pink_noise4.h>
#include <pmo/dsp/rng4.h>
#include <pmo/rng.h>

#include "../third_party/sst-basic-blocks/include/sst/basic-blocks/dsp/PinkNoise.h"

#include <cstdint>
#include <set>
#include <vector>

#include "support/bits.h"

namespace {

std::vector<uint32_t> stream_bits(pmo::Rng r, int n) {
  std::vector<uint32_t> v;
  for (int i = 0; i < n; ++i) v.push_back(pmot::bits(r.uniform()));
  return v;
}

constexpr uint64_t kGoldenSeed = 0x504D4F5F4F524348ull;
constexpr uint32_t kPlaceholder = 0xFFFFFFFFu;
constexpr uint32_t kGolden[16] = {
    0x3E970D06u, 0x3F37CD5Du, 0x3F69693Bu, 0x3F200E7Du,
    0x3E6D89D8u, 0x3F4770DAu, 0x3E78BE08u, 0x3E21C870u,
    0x3F128EEFu, 0x3F3F98C0u, 0x3E8A3C90u, 0x3EEC338Au,
    0x3F019413u, 0x3F589001u, 0x3EDCE306u, 0x3F7D75F3u};

}

TEST_CASE("same seed gives the same stream") {
  CHECK(stream_bits(pmo::Rng(12345), 1000) == stream_bits(pmo::Rng(12345), 1000));
  CHECK(stream_bits(pmo::Rng(7, 3, 2), 1000) == stream_bits(pmo::Rng(7, 3, 2), 1000));

  pmo::Rng r(7, 3, 2);
  const auto first = stream_bits(r, 100);
  for (int i = 0; i < 50; ++i) r.uniform();
  r.seed(7, 3, 2);
  CHECK(stream_bits(r, 100) == first);

  pmo::Rng a(99), b = a;
  for (int i = 0; i < 100; ++i) CHECK(pmot::bits(a.uniform()) == pmot::bits(b.uniform()));
}

TEST_CASE("different (Patch seed, Module id, Lane) give different streams") {
  const auto base = stream_bits(pmo::Rng(1000, 5, 0), 64);
  CHECK(base != stream_bits(pmo::Rng(1000, 5, 1), 64));
  CHECK(base != stream_bits(pmo::Rng(1000, 6, 0), 64));
  CHECK(base != stream_bits(pmo::Rng(1001, 5, 0), 64));

  std::vector<std::vector<uint32_t>> s;
  for (uint32_t lane = 0; lane < 4; ++lane) s.push_back(stream_bits(pmo::Rng(42, 9, lane), 64));
  for (int i = 0; i < 4; ++i)
    for (int j = i + 1; j < 4; ++j) {
      CHECK(s[i] != s[j]);
      int equal = 0;
      for (int k = 0; k < 64; ++k) equal += s[i][k] == s[j][k];
      CHECK(equal < 4);
    }

  CHECK(stream_bits(pmo::Rng(1, 2, 3), 32) != stream_bits(pmo::Rng(2, 1, 3), 32));
  CHECK(stream_bits(pmo::Rng(1, 2, 3), 32) != stream_bits(pmo::Rng(1, 3, 2), 32));

  const auto z = stream_bits(pmo::Rng(0, 0, 0), 64);
  CHECK(std::set<uint32_t>(z.begin(), z.end()).size() > 32);
}

TEST_CASE("uniform() stays in [0, 1)") {
  for (uint32_t lane = 0; lane < 4; ++lane) {
    pmo::Rng r(31337, 11, lane);
    for (int i = 0; i < (1 << 20); ++i) {
      const float u = r.uniform();
      REQUIRE(u >= 0.0f);
      REQUIRE(u < 1.0f);
    }
  }
}

TEST_CASE("mean of 2^20 draws is 0.5 +- 0.002") {
  for (uint64_t seed : {1ull, 2024ull, 0xFFFFFFFFFFFFFFFFull}) {
    pmo::Rng r(seed);
    double sum = 0.0;
    constexpr int N = 1 << 20;
    for (int i = 0; i < N; ++i) sum += r.uniform();
    CHECK(sum / N == doctest::Approx(0.5).epsilon(0.002 / 0.5));
  }
}

TEST_CASE("next_u32 is exposed and consistent with the seed") {
  pmo::Rng a(5, 6, 7), b(5, 6, 7);
  std::set<uint32_t> seen;
  for (int i = 0; i < 1000; ++i) {
    const uint32_t x = a.next_u32();
    CHECK(x == b.next_u32());
    seen.insert(x);
  }
  CHECK(seen.size() > 990);
}

TEST_CASE("Xoshiro128StarStar4 matches four scalar Rng streams bit for bit") {
  pmo::Rng scalar[4];
  pmo::dsp::Xoshiro128StarStar4 grouped;
  for (int l = 0; l < 4; ++l) scalar[l].seed(424242, 7, uint32_t(l));
  grouped.load(scalar);
  for (int i = 0; i < 4096; ++i) {
    const pmo::f4 u = grouped.uniform();
    for (int l = 0; l < 4; ++l) CHECK(pmot::bits(u[l]) == pmot::bits(scalar[l].uniform()));
  }
  pmo::Rng back[4];
  grouped.store(back);
  pmo::dsp::Xoshiro128StarStar4 reseeded;
  reseeded.load(back);
  const pmo::f4 u = reseeded.uniform();
  for (int l = 0; l < 4; ++l) CHECK(pmot::bits(u[l]) == pmot::bits(back[l].uniform()));
  pmo::dsp::Xoshiro128StarStar4 by_lane;
  for (int l = 0; l < 4; ++l) {
    pmo::Rng one(99, 3, uint32_t(l));
    by_lane.seed_lane(l, one);
  }
  for (int i = 0; i < 256; ++i) {
    const pmo::f4 v = by_lane.uniform();
    for (int l = 0; l < 4; ++l) {
      pmo::Rng expect(99, 3, uint32_t(l));
      for (int j = 0; j <= i; ++j) {
        const float e = expect.uniform();
        if (j == i) CHECK(pmot::bits(v[l]) == pmot::bits(e));
      }
    }
  }
}

TEST_CASE("PinkNoise4 matches four scalar PinkNoise streams bit for bit, including a mid-run reseed of one Lane") {
  sst::basic_blocks::dsp::PinkNoise scalar[4];
  float buf[4][16] = {};
  int pos[4] = {16, 16, 16, 16};
  const uint32_t seeds[4] = {1u, 0x5EED41F5u, 123456789u, 0xFFFFFFFFu};
  pmo::dsp::PinkNoise4 grouped;
  for (int l = 0; l < 4; ++l) {
    scalar[l].reset(seeds[l]);
    grouped.seed_lane(l, seeds[l]);
  }
  for (int i = 0; i < 10000; ++i) {
    if (i == 5000) {
      scalar[2].reset(777u);
      pos[2] = 16;
      grouped.seed_lane(2, 777u);
    }
    const pmo::f4 v = grouped.next();
    for (int l = 0; l < 4; ++l) {
      if (pos[l] >= 16) {
        scalar[l].generate16(buf[l]);
        pos[l] = 0;
      }
      CHECK(pmot::bits(v[l]) == pmot::bits(buf[l][pos[l]++]));
    }
  }
}

TEST_CASE("uniform_signed is exactly uniform() * 2 - 1, scalar and four-Lane") {
  for (uint64_t seed : {0ull, 1ull, 12345ull, 0xFFFFFFFFFFFFFFFFull}) {
    pmo::Rng a(seed, 3, 1), b(seed, 3, 1);
    for (int i = 0; i < 4096; ++i) CHECK(pmot::bits(a.uniform_signed()) == pmot::bits(b.uniform() * 2.0f - 1.0f));
  }
  pmo::Rng scalar[4];
  pmo::dsp::Xoshiro128StarStar4 grouped;
  for (int l = 0; l < 4; ++l) scalar[l].seed(777, 5, uint32_t(l));
  grouped.load(scalar);
  for (int i = 0; i < 4096; ++i) {
    const pmo::f4 v = grouped.uniform_signed();
    for (int l = 0; l < 4; ++l) CHECK(pmot::bits(v[l]) == pmot::bits(scalar[l].uniform_signed()));
  }
}

TEST_CASE("golden list: first 16 uniform() values for a fixed seed") {
  for (uint32_t g : kGolden)
    REQUIRE_MESSAGE(g != kPlaceholder,
                    "golden list still holds the placeholder: record it once from the "
                    "documented algorithm, then never change it");
  const auto got = stream_bits(pmo::Rng(kGoldenSeed), 16);
  for (int i = 0; i < 16; ++i) CHECK_MESSAGE(got[i] == kGolden[i], "index " << i);
}
