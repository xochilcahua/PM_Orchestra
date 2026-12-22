// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/analyze/measure.h>

#include <cmath>
#include <vector>

#include "support/synth.h"

using namespace pmo::analyze;

namespace {
constexpr double kSr = 48000.0;
const Peak* nearest(const std::vector<Peak>& peaks, double hz) {
  const Peak* best = nullptr;
  for (auto& p : peaks)
    if (!best || std::abs(pmot::cents(p.freq_hz, hz)) < std::abs(pmot::cents(best->freq_hz, hz))) best = &p;
  return best;
}
}

TEST_CASE("fast partial 14 dB below a slow one is listed with onset_db and T60") {
  auto x = pmot::render({{440.0, 0.5, 0.0, 5.0}, {1000.0, 0.1, 0.7, 0.1}}, kSr, 5.0);
  PeakOptions opt;
  opt.measure_t60 = true;
  auto peaks = find_peaks(x, kSr, opt);
  const Peak* fast = nearest(peaks, 1000.0);
  REQUIRE(fast != nullptr);
  INFO("1000 Hz peak: " << fast->freq_hz << " Hz, onset " << fast->onset_db << " dB, T60 " << fast->t60_s);
  CHECK(std::abs(pmot::cents(fast->freq_hz, 1000.0)) <= 10.0);
  CHECK(std::abs(fast->onset_db - (-20.0)) <= 1.0);
  REQUIRE(std::isfinite(fast->t60_s));
  CHECK(std::abs(fast->t60_s - 0.1) <= 0.01);
  const Peak* slow = nearest(peaks, 440.0);
  REQUIRE(slow != nullptr);
  CHECK(std::abs(slow->onset_db - pmot::amp_to_db(0.5)) <= 1.0);
}

TEST_CASE("a partial beside a close unresolved partial has null onset_db") {
  auto x = pmot::render({{130.65, 0.17, 0.0, 1.457}, {131.33, pmot::db_to_amp(-28.57), 0.0, 0.196}}, kSr, 4.0);
  auto peaks = find_peaks(x, kSr);
  REQUIRE(peaks.size() == 1);
  CHECK(std::isnan(peaks[0].onset_db));
}

TEST_CASE("a partial that holds briefly then drops has null onset_db") {
  std::vector<float> x(size_t(kSr * 0.5));
  const double hold = 0.008;
  for (size_t i = 0; i < x.size(); ++i) {
    const double t = double(i) / kSr;
    const double env = t <= hold ? 0.5 : 0.5 * std::exp(-(t - hold) * pmot::kLn1000 / 0.10);
    x[i] = float(env * std::sin(2.0 * pmot::kPi * 440.0 * t));
  }
  auto peaks = find_peaks(x, kSr);
  const Peak* p = nearest(peaks, 440.0);
  REQUIRE(p != nullptr);
  CHECK(std::isnan(p->onset_db));
}

TEST_CASE("min_level_db applies to onset_db, not to the level averaged over the file") {
  auto x = pmot::render({{440.0, 0.5, 0.0, 5.0}, {1000.0, 0.1, 0.7, 0.1}}, kSr, 5.0);
  PeakOptions opt;
  opt.min_level_db = -25.0;
  CHECK(pmot::has_freq(find_peaks(x, kSr, opt), 1000.0, 10.0));
  opt.min_level_db = -15.0;
  auto peaks = find_peaks(x, kSr, opt);
  CHECK_FALSE(pmot::has_freq(peaks, 1000.0, 10.0));
  CHECK(pmot::has_freq(peaks, 440.0, 10.0));
}

TEST_CASE("struck bar: partial at 3930 Hz, T60 0.2 s, -10 dB at onset, is listed") {
  auto x = pmot::render({{440.0, 1.0, 0.0, 2.0}, {1212.6, 0.6, 0.0, 0.9}, {2377.8, 0.4, 0.0, 0.4},
                         {3930.0, pmot::db_to_amp(-10.0), 0.0, 0.2}}, kSr, 3.0);
  for (double min_db : {-80.0, -30.0}) {
    PeakOptions opt;
    opt.measure_t60 = true;
    opt.min_level_db = min_db;
    auto peaks = find_peaks(x, kSr, opt);
    INFO("min_level_db " << min_db);
    const Peak* p = nearest(peaks, 3930.0);
    REQUIRE(p != nullptr);
    INFO("3930 Hz peak: " << p->freq_hz << " Hz, onset " << p->onset_db << " dB, T60 " << p->t60_s);
    CHECK(std::abs(pmot::cents(p->freq_hz, 3930.0)) <= 10.0);
    CHECK(std::abs(p->onset_db - (-10.0)) <= 1.0);
    REQUIRE(std::isfinite(p->t60_s));
    CHECK(std::abs(p->t60_s - 0.2) <= 0.02);
  }
}

TEST_CASE("T60 fit range reads each stage of a two-stage decay") {
  auto x = pmot::render({{440.0, 0.5, 0.0, 0.5}, {440.0, 0.002, 0.0, 5.0}}, kSr, 12.0);
  struct Stage { double from, to, t60; };
  for (Stage s : {Stage{0.0, -15.0, 0.5}, Stage{-60.0, -80.0, 5.0}}) {
    PeakOptions opt;
    opt.measure_t60 = true;
    opt.min_level_db = -90.0;
    opt.t60_from_db = s.from;
    opt.t60_to_db = s.to;
    auto peaks = find_peaks(x, kSr, opt);
    const Peak* p = nearest(peaks, 440.0);
    INFO("range " << s.from << "," << s.to);
    REQUIRE(p != nullptr);
    INFO("measured " << p->t60_s);
    REQUIRE(std::isfinite(p->t60_s));
    CHECK(std::abs(p->t60_s - s.t60) <= 0.05 * s.t60);
  }
}
