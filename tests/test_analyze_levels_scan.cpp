// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/analyze/measure.h>
#include <pmo/analyze/wav.h>

#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

#include "support/bits.h"
#include "support/synth.h"

using namespace pmo::analyze;

TEST_CASE("RMS and peak agree with a direct computation to 1e-6 relative") {
  pmot::XorShift r(99);
  for (int trial = 0; trial < 3; ++trial) {
    std::vector<float> x(10000 + 777 * trial);
    for (auto& v : x) v = r.signed_unit() * (0.1f + 0.4f * float(trial));
    x[1234] = -0.97f - 0.01f * float(trial);
    double sumsq = 0, peak = 0;
    for (float v : x) { sumsq += double(v) * double(v); peak = std::max(peak, std::abs(double(v))); }
    const double rms = std::sqrt(sumsq / double(x.size()));
    Levels l = measure_levels(x);
    CHECK(std::abs(l.rms - rms) <= 1e-6 * rms);
    CHECK(std::abs(l.peak - peak) <= 1e-6 * peak);
  }
}

TEST_CASE("RMS and peak of a unit sine") {
  auto x = pmot::sine(1000.0, 1.0, 48000.0, 1.0);
  Levels l = measure_levels(x);
  CHECK(std::abs(l.rms - std::sqrt(0.5)) <= 1e-6 * std::sqrt(0.5));
  CHECK(std::abs(l.peak - 1.0) <= 1e-6);
}

TEST_CASE("NaN, Inf and subnormal scan reports exact counts and first indices") {
  std::vector<float> x = pmot::sine(440.0, 0.5, 48000.0, 0.5);
  const float nan = std::numeric_limits<float>::quiet_NaN();
  const float inf = std::numeric_limits<float>::infinity();
  for (size_t i : {100u, 2000u, 2001u}) x[i] = nan;
  for (size_t i : {500u, 9000u}) x[i] = inf;
  x[7000] = -inf;
  const size_t sub_at[5] = {300, 301, 302, 15000, 23999};
  const uint32_t sub_bits[5] = {1u, 0x80000001u, 0x007FFFFFu, 0x00400000u, 0x80000100u};
  for (int k = 0; k < 5; ++k) x[sub_at[k]] = pmot::from_bits(sub_bits[k]);

  auto check = [](const ScanResult& s) {
    CHECK(s.nan_count == 3);
    CHECK(s.pos_inf_count == 2);
    CHECK(s.neg_inf_count == 1);
    CHECK(s.denormal_count == 5);
    REQUIRE(s.first_nan.has_value());
    REQUIRE(s.first_pos_inf.has_value());
    REQUIRE(s.first_neg_inf.has_value());
    REQUIRE(s.first_denormal.has_value());
    CHECK(*s.first_nan == 100);
    CHECK(*s.first_pos_inf == 500);
    CHECK(*s.first_neg_inf == 7000);
    CHECK(*s.first_denormal == 300);
  };
  check(scan_non_finite(x));

  Audio a; a.sample_rate = 48000.0; a.channels = {x};
  const std::string path = pmot::tmp_path("scan.wav");
  REQUIRE(write_wav(path, a, WavFormat::Float32));
  Audio b;
  REQUIRE(read_wav(path, b));
  REQUIRE(b.channels.size() == 1);
  check(scan_non_finite(b.channels[0]));
}

TEST_CASE("a clean signal has no non-finite or subnormal samples; zeros are not subnormal") {
  auto x = pmot::sine(440.0, 0.5, 48000.0, 0.5);
  x[10] = 0.0f; x[11] = -0.0f;
  ScanResult s = scan_non_finite(x);
  CHECK(s.nan_count == 0);
  CHECK(s.pos_inf_count == 0);
  CHECK(s.neg_inf_count == 0);
  CHECK(s.denormal_count == 0);
  CHECK_FALSE(s.first_nan.has_value());
  CHECK_FALSE(s.first_pos_inf.has_value());
  CHECK_FALSE(s.first_neg_inf.has_value());
  CHECK_FALSE(s.first_denormal.has_value());
}

TEST_CASE("DC mean of a sine plus 0.01 is 0.01 within 1e-6") {
  for (double sr : {48000.0, 96000.0}) {
    auto x = pmot::sine(440.0, 0.5, sr, 1.0);
    for (auto& v : x) v += 0.01f;
    CHECK(std::abs(dc_mean(x) - 0.01) <= 1e-6);
  }
}

TEST_CASE("DC mean of a plain sine is below 1e-6") {
  auto x = pmot::sine(440.0, 0.5, 48000.0, 1.0);
  CHECK(std::abs(dc_mean(x)) <= 1e-6);
}

TEST_CASE("onset after 1000 zeros is at sample 1000 +- 1") {
  for (double sr : {48000.0, 96000.0}) {
    std::vector<float> x(1000, 0.0f);
    auto s = pmot::sine(440.0, 0.5, sr, 0.5);
    x.insert(x.end(), s.begin(), s.end());
    SilenceResult r = detect_silence_onset(x);
    CHECK_FALSE(r.silent);
    REQUIRE(r.onset_sample.has_value());
    CHECK(*r.onset_sample >= 999);
    CHECK(*r.onset_sample <= 1001);
  }
}

TEST_CASE("onset with a loud first sample is at sample 0") {
  auto x = pmot::sine(440.0, 0.5, 48000.0, 0.1);
  for (auto& v : x) v += 0.1f;
  SilenceResult r = detect_silence_onset(x);
  REQUIRE(r.onset_sample.has_value());
  CHECK(*r.onset_sample == 0);
}

TEST_CASE("a file below -90 dBFS for its whole length is silent") {
  auto quiet = pmot::sine(440.0, pmot::db_to_amp(-95.0), 48000.0, 1.0);
  SilenceResult r = detect_silence_onset(quiet);
  CHECK(r.silent);
  CHECK_FALSE(r.onset_sample.has_value());
  std::vector<float> zeros(48000, 0.0f);
  CHECK(detect_silence_onset(zeros).silent);
}

TEST_CASE("the silence threshold is adjustable") {
  auto x = pmot::sine(440.0, pmot::db_to_amp(-95.0), 48000.0, 1.0);
  CHECK(detect_silence_onset(x, -90.0).silent);
  SilenceResult r = detect_silence_onset(x, -100.0);
  CHECK_FALSE(r.silent);
  CHECK(r.onset_sample.has_value());
}
