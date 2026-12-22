// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/analyze/measure.h>

#include <cmath>
#include <limits>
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

TEST_CASE("Karplus-Strong tones (1 ms pulse): f0 within 1 cent, first 5 harmonics listed") {
  for (double f : {41.2, 55.0, 82.4, 110.0, 147.0}) {
    auto ks = pmot::karplus_strong(f, kSr, 4.0, 48);
    INFO("nominal " << f << " true f0 " << ks.true_f0);
    auto r = estimate_f0(ks.x, kSr);
    REQUIRE(r.valid);
    INFO("measured f0 " << r.hz);
    CHECK(std::abs(pmot::cents(r.hz, ks.true_f0)) <= 1.0);
    auto peaks = find_peaks(ks.x, kSr);
    for (int k = 1; k <= 5; ++k) {
      INFO("harmonic " << k);
      CHECK(pmot::has_freq(peaks, k * ks.true_f0, 10.0));
    }
  }
}

TEST_CASE("steady band-limited pulse train at 41.2 Hz: f0 within 1 cent, first 5 harmonics listed") {
  auto x = pmot::pulse_train(41.2, kSr, 3.0, 12000.0);
  auto r = estimate_f0(x, kSr);
  REQUIRE(r.valid);
  INFO("measured f0 " << r.hz);
  CHECK(std::abs(pmot::cents(r.hz, 41.2)) <= 1.0);
  auto peaks = find_peaks(x, kSr);
  for (int k = 1; k <= 5; ++k) {
    INFO("harmonic " << k);
    CHECK(pmot::has_freq(peaks, k * 41.2, 5.0));
  }
}

TEST_CASE("equal 10 s sines at 440 and 440 + d Hz read as two peaks, each within 1 cent") {
  for (double d : {1.0, 5.0, 10.0, 20.0})
    for (double phase : {0.0, 1.3}) {
      auto x = pmot::render({{440.0, 0.3, 0.0}, {440.0 + d, 0.3, phase}}, kSr, 10.0);
      auto peaks = find_peaks(x, kSr);
      INFO("d=" << d << " phase=" << phase << " npeaks=" << peaks.size());
      REQUIRE(peaks.size() == 2);
      CHECK(std::abs(pmot::cents(peaks[0].freq_hz, 440.0)) <= 1.0);
      CHECK(std::abs(pmot::cents(peaks[1].freq_hz, 440.0 + d)) <= 1.0);
    }
}

TEST_CASE("440 and 443 Hz pair, both T60 4 s: two peaks, each T60 within 5 percent") {
  for (double phase : {0.0, 1.3}) {
    auto x = pmot::render({{440.0, 0.3, 0.0, 4.0}, {443.0, 0.3, phase, 4.0}}, kSr, 10.0);
    PeakOptions opt;
    opt.measure_t60 = true;
    opt.min_level_db = -50.0;
    auto peaks = find_peaks(x, kSr, opt);
    INFO("phase=" << phase << " npeaks=" << peaks.size());
    REQUIRE(peaks.size() == 2);
    for (auto& p : peaks) {
      INFO("peak " << p.freq_hz << " t60 " << p.t60_s);
      REQUIRE(std::isfinite(p.t60_s));
      CHECK(std::abs(p.t60_s - 4.0) <= 0.05 * 4.0);
    }
  }
}

TEST_CASE("110 Hz harmonic tone with the fundamental missing or 40 dB down reads f0 = 110 Hz within 1 cent") {
  const double a40 = pmot::db_to_amp(-40.0) * 0.2;
  const std::vector<std::vector<pmot::Partial>> tones = {
      {{220, .2, 1.0}, {330, .2, 2.0}, {440, .2, 3.0}, {550, .1, 0.5}, {660, .1, 0.4}},
      {{110, a40, 0.0}, {220, .2, 1.0}, {330, .2, 2.0}, {440, .1, 0.3}},
      {{110, a40, 2.0}, {220, .2, 0.0}, {330, .2, 1.0}, {440, .2, 0.2}, {550, .1, 0.9}}};
  for (size_t i = 0; i < tones.size(); ++i) {
    auto x = pmot::render(tones[i], kSr, 2.0);
    auto r = estimate_f0(x, kSr);
    INFO("tone " << i << " f0 " << r.hz);
    REQUIRE(r.valid);
    CHECK(std::abs(pmot::cents(r.hz, 110.0)) <= 1.0);
  }
}

TEST_CASE("T60 is null (NaN) when the fitted level falls by less than 1 dB over the file") {
  PeakOptions opt;
  opt.measure_t60 = true;
  {
    auto x = pmot::sine(440.0, 0.5, kSr, 3.0);
    auto peaks = find_peaks(x, kSr, opt);
    REQUIRE(peaks.size() >= 1);
    for (auto& p : peaks) CHECK(std::isnan(p.t60_s));
  }
  {
    auto x = pmot::render({{440.0, 0.5, 0.0, 20.0}}, kSr, 0.25);
    auto peaks = find_peaks(x, kSr, opt);
    REQUIRE(peaks.size() >= 1);
    for (auto& p : peaks) CHECK(std::isnan(p.t60_s));
  }
}

TEST_CASE("T60 stays within 3 percent under a noise floor of rms 0.02") {
  for (uint64_t seed : {1u, 2u, 3u})
    for (double t60 : {0.5, 1.0}) {
      auto x = pmot::render({{440.0, 0.5, 0.0, t60}}, kSr, 3.0);
      pmot::add_noise(x, 0.02, seed);
      PeakOptions opt;
      opt.measure_t60 = true;
      opt.min_level_db = -60.0;
      auto peaks = find_peaks(x, kSr, opt);
      const Peak* p = nearest(peaks, 440.0);
      INFO("seed " << seed << " t60 " << t60);
      REQUIRE(p != nullptr);
      CHECK(std::abs(pmot::cents(p->freq_hz, 440.0)) <= 10.0);
      INFO("measured " << p->t60_s);
      REQUIRE(std::isfinite(p->t60_s));
      CHECK(std::abs(p->t60_s - t60) <= 0.03 * t60);
    }
}

TEST_CASE("alias level of a -40 dB tone at 2.06 f0 and 2.35 f0, f0 of 55 and 110 Hz") {
  for (double f0 : {55.0, 110.0})
    for (double ratio : {2.06, 2.35})
      for (double secs : {0.1, 0.5, 1.0, 3.0, 10.0}) {
        auto x = pmot::render({{f0, 0.5, 0.0}, {f0 * ratio, 0.005, 1.0}}, kSr, secs);
        const double a = alias_level_db(x, kSr, f0);
        INFO("f0 " << f0 << " ratio " << ratio << " len " << secs << " alias " << a);
        if (secs >= 3.0) {
          REQUIRE_FALSE(std::isnan(a));
          CHECK(std::abs(a + 40.0) <= 2.0);
        } else if (secs <= 0.1) {
          CHECK(std::isnan(a));
        } else if (!std::isnan(a)) {
          CHECK(std::abs(a + 40.0) <= 2.0);
        }
      }
}

TEST_CASE("alias level with f0 measured (f0_hz = 0) agrees at 3 s and 10 s") {
  for (double f0 : {55.0, 110.0})
    for (double secs : {3.0, 10.0}) {
      auto x = pmot::render({{f0, 0.5, 0.0}, {f0 * 2.35, 0.005, 1.0}}, kSr, secs);
      const double a = alias_level_db(x, kSr);
      INFO("f0 " << f0 << " len " << secs << " alias " << a);
      REQUIRE_FALSE(std::isnan(a));
      CHECK(std::abs(a + 40.0) <= 2.0);
    }
}

TEST_CASE("at f0 55 Hz and 10 s, a -40 dB tone at 80.35 f0 is also found") {
  const double f0 = 55.0;
  auto x = pmot::render({{f0, 0.5, 0.0}, {f0 * 80.35, 0.005, 1.0}}, kSr, 10.0);
  const double a = alias_level_db(x, kSr, f0);
  INFO("alias " << a);
  REQUIRE_FALSE(std::isnan(a));
  CHECK(std::abs(a + 40.0) <= 2.0);
}

TEST_CASE("non-finite input: find_peaks returns no peaks and estimate_f0 is not valid") {
  const float bad[] = {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(),
                       -std::numeric_limits<float>::infinity()};
  for (float b : bad) {
    auto x = pmot::sine(440.0, 0.5, kSr, 2.0);
    x[50] = b;
    CHECK(find_peaks(x, kSr).empty());
    PeakOptions opt;
    opt.measure_t60 = true;
    CHECK(find_peaks(x, kSr, opt).empty());
    CHECK_FALSE(estimate_f0(x, kSr).valid);
  }
}
