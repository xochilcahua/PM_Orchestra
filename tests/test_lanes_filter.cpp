// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/lanes.h>

#include <cmath>
#include <vector>

#include "support/bits.h"

using pmo::f4;

namespace {

template <class T>
struct TwoPole {
  T z1{0.0f}, z2{0.0f};
  T step(T in, T g, T k) {
    const T a1 = T(1.0f) / (T(1.0f) + g * (g + k));
    const T a2 = g * a1;
    const T a3 = g * a2;
    const T v3 = in - z2;
    const T v1 = a1 * z1 + a2 * v3;
    const T v2 = z2 + a2 * z1 + a3 * v3;
    z1 = T(2.0f) * v1 - z1;
    z2 = T(2.0f) * v2 - z2;
    return v2;
  }
};

constexpr int kFrames = 4096;

}

TEST_CASE("two-pole filter: f4 Lanes are bit-identical to four scalar runs") {
  pmot::XorShift rng(2024);
  std::vector<float> in[4], g[4];
  const float base_g[4] = {0.03f, 0.2f, 0.7f, 1.6f};
  const float res_k[4] = {1.9f, 1.0f, 0.3f, 0.05f};
  for (int l = 0; l < 4; ++l) {
    float prev = 0.0f;
    for (int i = 0; i < kFrames; ++i) {
      const float x = rng.signed_unit();
      in[l].push_back(x);
      g[l].push_back(base_g[l] + 0.1f * prev * prev);
      prev = x;
    }
  }

  std::vector<float> ref[4];
  for (int l = 0; l < 4; ++l) {
    TwoPole<float> f;
    for (int i = 0; i < kFrames; ++i) ref[l].push_back(f.step(in[l][i], g[l][i], res_k[l]));
  }

  TwoPole<f4> f;
  const f4 k(res_k[0], res_k[1], res_k[2], res_k[3]);
  std::vector<float> got[4];
  for (int i = 0; i < kFrames; ++i) {
    const f4 x(in[0][i], in[1][i], in[2][i], in[3][i]);
    const f4 gg(g[0][i], g[1][i], g[2][i], g[3][i]);
    const f4 y = f.step(x, gg, k);
    for (int l = 0; l < 4; ++l) got[l].push_back(y[l]);
  }

  for (int l = 0; l < 4; ++l) {
    float peak = 0.0f;
    for (float v : ref[l]) { REQUIRE(std::isfinite(v)); peak = std::fmax(peak, std::fabs(v)); }
    CHECK(peak > 0.01f);
  }

  size_t bad = 0;
  for (int l = 0; l < 4; ++l)
    for (int i = 0; i < kFrames; ++i)
      if (!pmot::same(got[l][i], ref[l][i])) ++bad;
  CHECK_MESSAGE(bad == 0, bad << " of " << 4 * kFrames
                              << " samples differ (is -ffp-contract=off in effect?)");
}
