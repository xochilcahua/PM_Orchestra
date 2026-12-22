// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/analyze/measure.h>

#include <algorithm>
#include <cmath>
#include <vector>

#include "support/synth.h"

using namespace pmo::analyze;

TEST_CASE("f0 of pure sines is within 0.1 cent at 48 kHz and 96 kHz") {
  for (double sr : {48000.0, 96000.0}) {
    for (double f : {41.2, 110.0, 440.0, 1760.0, 4000.0}) {
      auto x = pmot::sine(f, 0.5, sr, 3.0);
      F0Result r = estimate_f0(x, sr);
      INFO("sr=" << sr << " f=" << f << " measured=" << r.hz);
      REQUIRE(r.valid);
      CHECK(std::abs(pmot::cents(r.hz, f)) <= 0.1);
    }
  }
}

TEST_CASE("f0 of a 10-harmonic sawtooth-like sum at 220 Hz is within 0.1 cent") {
  for (double sr : {48000.0, 96000.0}) {
    auto x = pmot::saw_like(220.0, 10, sr, 3.0);
    F0Result r = estimate_f0(x, sr);
    INFO("sr=" << sr << " measured=" << r.hz);
    REQUIRE(r.valid);
    CHECK(std::abs(pmot::cents(r.hz, 220.0)) <= 0.1);
  }
}

TEST_CASE("220 and 220.3 Hz over 2 s is a detuned pair: f0 is null") {
  auto x = pmot::render({{220.0, 0.3, 0.0}, {220.3, 0.2, 1.0}}, 48000.0, 2.0);
  CHECK_FALSE(estimate_f0(x, 48000.0).valid);
}

TEST_CASE("f0 of silence is reported as not valid") {
  std::vector<float> z(48000, 0.0f);
  CHECK_FALSE(estimate_f0(z, 48000.0).valid);
}

TEST_CASE("eight sines give exactly eight peaks, each within 0.1 cent and 0.1 dB") {
  const double freqs[8] = {220.5, 523.25, 1000.0, 1777.7, 3100.3, 5432.1, 8000.8, 12345.6};
  const double levels[8] = {0.0, -6.0, -12.0, -20.0, -30.0, -40.0, -50.0, -60.0};
  for (double sr : {48000.0, 96000.0}) {
    std::vector<pmot::Partial> parts;
    for (int i = 0; i < 8; ++i) parts.push_back({freqs[i], pmot::db_to_amp(levels[i]), 0.7 * i});
    auto x = pmot::render(parts, sr, 3.0);
    PeakOptions opt;
    opt.min_level_db = -70.0;
    auto peaks = find_peaks(x, sr, opt);
    INFO("sr=" << sr);
    REQUIRE(peaks.size() == 8);
    for (size_t i = 1; i < peaks.size(); ++i) CHECK(peaks[i].freq_hz > peaks[i - 1].freq_hz);
    for (int i = 0; i < 8; ++i) {
      INFO("peak " << i << " freq=" << peaks[size_t(i)].freq_hz << " level=" << peaks[size_t(i)].level_db);
      CHECK(std::abs(pmot::cents(peaks[size_t(i)].freq_hz, freqs[i])) <= 0.1);
      CHECK(std::abs(peaks[size_t(i)].level_db - levels[i]) <= 0.1);
    }
  }
}

TEST_CASE("peaks below min_level_db are not reported") {
  const double sr = 48000.0;
  auto x = pmot::render({{1000.0, 1.0}, {3000.0, pmot::db_to_amp(-60.0), 1.0}}, sr, 2.0);
  PeakOptions opt;
  opt.min_level_db = -40.0;
  CHECK(find_peaks(x, sr, opt).size() == 1);
  opt.min_level_db = -70.0;
  CHECK(find_peaks(x, sr, opt).size() == 2);
}

TEST_CASE("max_peaks keeps the loudest peaks") {
  const double sr = 48000.0;
  auto x = pmot::render({{500.0, 0.1, 0.0}, {1500.0, 1.0, 1.0}, {2500.0, 0.3, 2.0}}, sr, 2.0);
  PeakOptions opt;
  opt.min_level_db = -70.0;
  opt.max_peaks = 2;
  auto p = find_peaks(x, sr, opt);
  REQUIRE(p.size() == 2);
  CHECK(std::abs(pmot::cents(p[0].freq_hz, 1500.0)) <= 0.1);
  CHECK(std::abs(pmot::cents(p[1].freq_hz, 2500.0)) <= 0.1);
}
