// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <pmo/dsp/safety_limiter.h>

#include "engine/t13.h"

#include <limits>
using namespace t13;

namespace {
constexpr float kInf = std::numeric_limits<float>::infinity();
constexpr float kNan = std::numeric_limits<float>::quiet_NaN();
constexpr float kMax = std::numeric_limits<float>::max();

Stereo limit(std::vector<float> l, double rate = 48000, std::vector<float> r = {}) {
  if (r.empty()) r = l;
  pmo::dsp::SafetyLimiter lim;
  lim.prepare(float(rate));
  for (size_t i = 0; i < l.size(); i += 16) lim.process(l.data() + i, r.data() + i, int(std::min<size_t>(16, l.size() - i)));
  return {std::move(l), std::move(r)};
}
std::vector<float> sine(double amp, size_t frames, double rate = 48000) {
  std::vector<float> x(frames);
  for (size_t i = 0; i < frames; ++i) x[i] = float(amp * std::sin(2 * kPi * 1000 * double(i) / rate));
  return x;
}
bool within_ceiling(const std::vector<float>& x) {
  return std::all_of(x.begin(), x.end(), [](float v) { return std::isfinite(v) && std::abs(v) <= 1.0f; });
}
const double kQuiet = std::pow(10.0, -12.0 / 20);
}

TEST_CASE("safety: the clipping stage stays within 1 for inputs up to 1e6") {
  const float ulp_above = std::nextafter(1.0f, 2.0f);
  float before = -1.0f;
  for (double x = -1e6; x <= 1e6; x = x < -10 ? x * 0.999 : x < 10 ? x + 0.001 : x * 1.001) {
    const float y = pmo::dsp::soft_clip(float(x));
    REQUIRE(std::abs(y) <= ulp_above);
    pmo::dsp::SafetyLimiter stage;
    stage.prepare(48000);
    float l = float(x), r = -l;
    stage.process(&l, &r, 1);
    REQUIRE(std::abs(l) <= 1.0f);
    REQUIRE(std::abs(r) <= 1.0f);
    REQUIRE(y >= before - 1e-6f);
    before = y;
    if (std::abs(x) < 2.99) REQUIRE(y == doctest::Approx(x * (27 + x * x) / (27 + 9 * x * x)).epsilon(1e-5));
  }
  CHECK(pmo::dsp::soft_clip(1e6f) == 1.0f);
  CHECK(pmo::dsp::soft_clip(-1e6f) == -1.0f);
}

TEST_CASE("safety: a 1 kHz sine at -12 dBFS passes nearly unchanged") {
  for (double rate : {24000.0, 48000.0, 96000.0}) {
    CAPTURE(rate);
    const auto out = limit(sine(kQuiet, 60000, rate), rate).l;
    const double level = amplitude_at(out, 1000, rate, 4000, 48000);
    CHECK(std::abs(db(level / kQuiet)) <= 0.2);
    for (int k = 2; k * 1000 < rate / 2; ++k) {
      CAPTURE(k);
      CHECK(db(amplitude_at(out, k * 1000, rate, 4000, 48000) / level) <= -40.0);
    }
  }
}

TEST_CASE("safety: never above the ceiling, never non-finite") {
  std::mt19937 rng(1);
  std::vector<float> l, r;
  const float nasty[] = {kInf, -kInf, kNan, kMax, -kMax, 1e38f, -1e38f, 1e-40f, 0.0f, 3.0f, -100.0f};
  for (int i = 0; i < 200000; ++i) {
    auto next = [&] { return rng() % 4 == 0 ? nasty[rng() % 11] : (float(rng() % 2001) - 1000.0f) * std::pow(10.0f, float(rng() % 30) - 5.0f); };
    l.push_back(next());
    r.push_back(next());
  }
  const Stereo out = limit(l, 48000, r);
  CHECK(within_ceiling(out.l));
  CHECK(within_ceiling(out.r));
}

TEST_CASE("safety: a non-finite burst does not poison the limiter") {
  for (float bad : {kNan, kInf, -kInf}) {
    CAPTURE(bad);
    std::vector<float> x = sine(kQuiet, 48000);
    std::fill(x.begin() + 20000, x.begin() + 24800, bad);
    for (bool left_only : {false, true}) {
      const Stereo out = limit(x, 48000, left_only ? sine(kQuiet, 48000) : std::vector<float>{});
      CHECK(within_ceiling(out.l));
      for (size_t i = 20000; i < 24800; ++i) REQUIRE(out.l[i] == 0.0f);
      const double before = rms(out.l, 9600, 4800);
      CHECK(std::abs(db(rms(out.l, 24800, 4800) / before)) <= 0.2);
      CHECK(std::abs(db(rms(out.l, 24800 + 4800, 4800) / before)) <= 0.1);
      CHECK(within_ceiling(out.r));
    }
  }
}

TEST_CASE("safety: after a blow-up to 1e38 the sound is back within 10 s") {
  for (float big : {1e38f, kMax}) {
    CAPTURE(big);
    std::vector<float> l = sine(kQuiet, 48000 * 12), r = l;
    for (size_t i = 0; i < 4800; ++i) {
      l[i] = (i / 7) % 2 ? big : -big;
      r[i] = -l[i];
    }
    const Stereo out = limit(l, 48000, r);
    CHECK(within_ceiling(out.l));
    const size_t at = 4800 + 480000 - 4800;
    CHECK(db(rms(out.l, at, 4800) * std::sqrt(2.0) / kQuiet) >= -1.0);
    CHECK(db(rms(out.r, at, 4800) * std::sqrt(2.0) / kQuiet) >= -1.0);
  }
}

namespace {
double release_time(double rate) {
  const size_t burst = size_t(rate / 2);
  std::vector<float> x(burst + size_t(5 * rate), 0.01f);
  std::fill(x.begin(), x.begin() + long(burst), 10.0f);
  const auto y = limit(x, rate).l;
  const double start = y[burst] / 0.01;
  REQUIRE(start < 0.2);
  for (size_t i = burst; i < y.size(); ++i)
    if (y[i] / 0.01 >= start + 0.63 * (1 - start)) return double(i - burst) / rate;
  return 1e9;
}
double attack_time(double rate) {
  std::vector<float> x(size_t(rate / 10), 2.0f);
  const auto y = limit(x, rate).l;
  const double half = 0.5 * (y.front() + y.back());
  for (size_t i = 1; i < y.size(); ++i)
    if (y[i] <= half) return (double(i - 1) + (y[i - 1] - half) / (y[i - 1] - y[i])) / rate;
  return 1e9;
}
}

TEST_CASE("safety: release and attack times do not depend on the sample rate") {
  double peak = 10.0, n = 0;
  for (const double target = 0.1 + 0.63 * 0.9; 1.0 / peak < target; ++n) peak += 0.00002 * (0.01 - peak);
  const double reference = n / 48000;
  const double at48 = release_time(48000), at96 = release_time(96000), at24 = release_time(24000);
  CAPTURE(reference);
  CHECK(std::abs(at48 / reference - 1) <= 0.02);
  CHECK(std::abs(at96 / at48 - 1) <= 0.02);
  CHECK(std::abs(at24 / at48 - 1) <= 0.02);
  CHECK(std::abs(attack_time(96000) / attack_time(48000) - 1) <= 0.1);
}

TEST_CASE("safety: both channels are turned down together") {
  const std::vector<float> loud(48000, 4.0f), quiet(48000, 0.01f);
  for (const Stereo& s : {limit(loud, 48000, quiet), [&] { Stereo t = limit(quiet, 48000, loud); std::swap(t.l, t.r); return t; }()}) {
    CHECK(s.r[40000] == doctest::Approx(0.0025).epsilon(0.02));
    CHECK(s.l[40000] > 0.5f);
  }
}

TEST_CASE("safety: no latency, and reset() starts afresh") {
  std::vector<float> x(1000);
  x[300] = 0.5f;
  const auto y = limit(x).l;
  for (size_t i = 0; i < y.size(); ++i) REQUIRE((y[i] != 0.0f) == (i == 300));
  CHECK(y[300] > 0.45f);

  pmo::dsp::SafetyLimiter lim;
  lim.prepare(48000);
  std::vector<float> loud(4800, 50.0f), loud2 = loud, a = sine(0.5, 4800), b = a;
  lim.process(loud.data(), loud2.data(), 4800);
  lim.reset();
  lim.process(a.data(), b.data(), 4800);
  CHECK(first_difference(a, limit(sine(0.5, 4800)).l) == -1);
}
