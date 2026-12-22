// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/analyze/measure.h>

#include <cmath>
#include <vector>

#include "support/synth.h"

using namespace pmo::analyze;

TEST_CASE("1 kHz sine plus an inharmonic tone at -60 dB reports -60 +- 1 dB") {
  for (double sr : {48000.0, 96000.0}) {
    auto x = pmot::render({{1000.0, 0.5, 0.0}, {2345.6, 0.5 * pmot::db_to_amp(-60.0), 1.1}}, sr, 3.0);
    const double a_given = alias_level_db(x, sr, 1000.0);
    const double a_measured = alias_level_db(x, sr);
    INFO("sr=" << sr << " given=" << a_given << " measured=" << a_measured);
    CHECK(std::abs(a_given + 60.0) <= 1.0);
    CHECK(std::abs(a_measured + 60.0) <= 1.0);
  }
}

TEST_CASE("a pure sine reports an alias level below -120 dB") {
  for (double sr : {48000.0, 96000.0}) {
    auto x = pmot::sine(1000.0, 0.5, sr, 3.0);
    CHECK(alias_level_db(x, sr, 1000.0) < -120.0);
    CHECK(alias_level_db(x, sr) < -120.0);
  }
}

TEST_CASE("harmonics of f0 are not counted as alias energy") {
  const double sr = 48000.0;
  std::vector<pmot::Partial> p;
  for (int k = 1; k <= 10; ++k) p.push_back({440.0 * k, 0.3 / k, 0.2 * k});
  auto x = pmot::render(p, sr, 3.0);
  CHECK(alias_level_db(x, sr, 440.0) < -120.0);
}

TEST_CASE("a tone within 1 percent of a harmonic is treated as harmonic, one outside is not") {
  const double sr = 48000.0;
  auto near_tone = pmot::render({{1000.0, 0.5, 0.0}, {2010.0, 0.05, 0.4}}, sr, 3.0);
  auto far_tone = pmot::render({{1000.0, 0.5, 0.0}, {2060.0, 0.05, 0.4}}, sr, 3.0);
  CHECK(alias_level_db(near_tone, sr, 1000.0) < -100.0);
  CHECK(std::abs(alias_level_db(far_tone, sr, 1000.0) - 10.0 * std::log10(0.05 * 0.05 / (0.5 * 0.5 + 0.05 * 0.05))) <= 0.5);
}
