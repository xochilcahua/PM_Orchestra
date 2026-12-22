// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/analyze/measure.h>

#include <cmath>
#include <vector>

#include "support/synth.h"

using namespace pmo::analyze;

TEST_CASE("single decaying sines: T60 within 2 percent") {
  for (double sr : {48000.0, 96000.0}) {
    for (double t60 : {0.05, 0.5, 2.0, 20.0}) {
      const double seconds = std::max(0.5, 1.2 * t60);
      auto x = pmot::render({{440.0, 0.5, 0.3, t60}}, sr, seconds);
      PeakOptions opt;
      opt.measure_t60 = true;
      opt.min_level_db = -70.0;
      auto peaks = find_peaks(x, sr, opt);
      INFO("sr=" << sr << " t60=" << t60);
      REQUIRE(peaks.size() >= 1);
      const Peak* best = &peaks[0];
      for (auto& p : peaks) if (p.level_db > best->level_db) best = &p;
      INFO("measured t60=" << best->t60_s);
      REQUIRE(std::isfinite(best->t60_s));
      CHECK(std::abs(best->t60_s - t60) <= 0.02 * t60);
    }
  }
}

TEST_CASE("a sum of three decaying sines: each peak's T60 within 2 percent") {
  const double f[3] = {300.0, 750.0, 1900.0};
  const double t[3] = {0.8, 1.5, 3.0};
  for (double sr : {48000.0, 96000.0}) {
    std::vector<pmot::Partial> parts;
    for (int i = 0; i < 3; ++i) parts.push_back({f[i], 0.3, 0.5 * i, t[i]});
    auto x = pmot::render(parts, sr, 4.0);
    PeakOptions opt;
    opt.measure_t60 = true;
    opt.min_level_db = -50.0;
    auto peaks = find_peaks(x, sr, opt);
    INFO("sr=" << sr);
    REQUIRE(peaks.size() == 3);
    for (int i = 0; i < 3; ++i) {
      INFO("peak " << i << " freq=" << peaks[size_t(i)].freq_hz << " t60=" << peaks[size_t(i)].t60_s);
      CHECK(std::abs(pmot::cents(peaks[size_t(i)].freq_hz, f[i])) <= 5.0);
      REQUIRE(std::isfinite(peaks[size_t(i)].t60_s));
      CHECK(std::abs(peaks[size_t(i)].t60_s - t[i]) <= 0.02 * t[i]);
    }
  }
}

TEST_CASE("t60_s is NaN when measure_t60 is off") {
  auto x = pmot::render({{440.0, 0.5, 0.0, 1.0}}, 48000.0, 2.0);
  PeakOptions opt;
  auto peaks = find_peaks(x, 48000.0, opt);
  REQUIRE(peaks.size() >= 1);
  CHECK(std::isnan(peaks[0].t60_s));
}
