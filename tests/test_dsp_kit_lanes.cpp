// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/denormals.h>

#include <cmath>
#include <vector>

#include "support/dsp_render.h"

namespace {
constexpr size_t kTenSeconds = 480000;

void check_all(const std::vector<float> in[4]) {
  pmo::DenormalGuard guard;
  for (const auto& r : pmot::all_renderers()) {
    std::vector<float> out4[4];
    r->run4(in, out4);
    for (int l = 0; l < 4; ++l) {
      std::vector<float> out1;
      r->run1(l, in[l], out1);
      REQUIRE(out1.size() == out4[l].size());
      size_t bad = 0, nonfinite = 0, first_bad = 0;
      for (size_t i = 0; i < out1.size(); ++i) {
        if (!std::isfinite(out1[i])) ++nonfinite;
        if (!pmot::same(out1[i], out4[l][i])) { if (!bad) first_bad = i; ++bad; }
      }
      CHECK_MESSAGE(bad == 0, r->name() << " lane " << l << ": " << bad
                                        << " samples differ from the scalar run (first at " << first_bad << ")");
      CHECK_MESSAGE(nonfinite == 0, r->name() << " lane " << l << ": " << nonfinite << " non-finite samples");
    }
  }
}
}

TEST_CASE("dsp kit: f4 Lanes equal four scalar runs on 10 s of noise") {
  std::vector<float> in[4];
  for (int l = 0; l < 4; ++l) in[l] = pmot::make_noise(kTenSeconds, 1000 + l, 0.5f + 0.1f * l);
  check_all(in);
}

TEST_CASE("dsp kit: f4 Lanes equal four scalar runs on 10 s of swept sine") {
  std::vector<float> in[4];
  for (int l = 0; l < 4; ++l)
    in[l] = pmot::make_sweep(kTenSeconds, 48000.0, 20.0 + 15.0 * l, 20000.0 - 1500.0 * l, 0.9f);
  check_all(in);
}
