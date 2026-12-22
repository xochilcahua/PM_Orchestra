// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/dsp/adaa.h>
#include <pmo/lanes.h>
#include <pmo/math.h>

#include <cmath>
#include <vector>

#include "support/dsp_common.h"

using pmo::f4;
using pmo::dsp::AdaaHardClip;
using pmo::dsp::AdaaTanh;

namespace {

constexpr double kFs = 48000.0;
constexpr size_t kWarm = 192;
constexpr size_t kWin = 4800;

double alias_power(const std::vector<float>& y) {
  double p = 0;
  for (int bin = 1; bin <= 2000; ++bin) {
    if (bin % 500 == 0) continue;
    p += 2.0 * std::norm(pmot::dft_at(y, kWarm, kWin, 10.0 * bin, kFs));
  }
  return std::max(p, 1e-30);
}

std::vector<float> drive_signal() {
  std::vector<float> x(kWarm + kWin);
  for (size_t n = 0; n < x.size(); ++n)
    x[n] = float(10.0 * std::sin(2.0 * pmot::kPi * 5000.0 * double(n) / kFs));
  return x;
}

template <class T, class Shaper>
std::vector<float> run(Shaper& s, const std::vector<float>& x) {
  std::vector<float> y(x.size());
  for (size_t n = 0; n < x.size(); ++n) y[n] = pmot::lane(s.process(T(x[n])), 0);
  return y;
}

}

TEST_CASE_TEMPLATE("adaa: hard clip lowers alias level by >= 10 dB (5 kHz sine, gain 10, 48 kHz)", T, float, f4) {
  const auto x = drive_signal();
  std::vector<float> naive(x.size());
  for (size_t n = 0; n < x.size(); ++n) naive[n] = pmot::lane(pmo::dsp::hard_clip(T(x[n])), 0);
  AdaaHardClip<T> adaa;
  const auto y = run<T>(adaa, x);
  const double a_naive = 10.0 * std::log10(alias_power(naive));
  const double a_adaa = 10.0 * std::log10(alias_power(y));
  MESSAGE("hard clip alias: naive " << a_naive << " dB, ADAA " << a_adaa << " dB");
  CHECK(a_naive > -60.0);
  CHECK_MESSAGE(a_naive - a_adaa >= 10.0, "improvement only " << a_naive - a_adaa << " dB");
}

TEST_CASE_TEMPLATE("adaa: tanh lowers alias level by >= 10 dB (5 kHz sine, gain 10, 48 kHz)", T, float, f4) {
  const auto x = drive_signal();
  std::vector<float> naive(x.size());
  for (size_t n = 0; n < x.size(); ++n) naive[n] = pmot::lane(pmo::math::tanh(T(x[n])), 0);
  AdaaTanh<T> adaa;
  const auto y = run<T>(adaa, x);
  const double a_naive = 10.0 * std::log10(alias_power(naive));
  const double a_adaa = 10.0 * std::log10(alias_power(y));
  MESSAGE("tanh alias: naive " << a_naive << " dB, ADAA " << a_adaa << " dB");
  CHECK(a_naive > -60.0);
  CHECK_MESSAGE(a_naive - a_adaa >= 10.0, "improvement only " << a_naive - a_adaa << " dB");
}

TEST_CASE_TEMPLATE("adaa: stays finite and correct when consecutive inputs are equal", T, float, f4) {
  const float values[] = {0.0f, 1e-8f, 0.25f, 1.0f, -1.0f, 2.0f, -3.0f, 50.0f, -100.0f, 1e4f, 1e6f};
  for (float v : values) {
    AdaaHardClip<T> hc;
    AdaaTanh<T> th;
    for (int n = 0; n < 8; ++n) {
      const float a = pmot::lane(hc.process(T(v)), 0);
      const float b = pmot::lane(th.process(T(v)), 0);
      REQUIRE_MESSAGE(std::isfinite(a), "hard clip, x=" << v << " step " << n);
      REQUIRE_MESSAGE(std::isfinite(b), "tanh, x=" << v << " step " << n);
      if (n >= 2) {
        CHECK_MESSAGE(std::abs(a - std::clamp(v, -1.0f, 1.0f)) <= 1e-6f, "hard clip x=" << v);
        CHECK_MESSAGE(std::abs(b - std::tanh(v)) <= 1e-3f, "tanh x=" << v << " got " << b);
      }
    }
  }
  AdaaTanh<T> th;
  th.process(T(100.0f));
  const float y = pmot::lane(th.process(T(1000.0f)), 0);
  CHECK(std::isfinite(y));
  CHECK(std::abs(y - 1.0f) <= 1e-3f);
}

TEST_CASE_TEMPLATE("adaa: output is the mean of the shaper at the last two inputs (slow, moderate signal)", T, float, f4) {
  AdaaHardClip<T> hc;
  AdaaTanh<T> th;
  float prev = 0.0f;
  for (int n = 0; n < 400; ++n) {
    const float x = 0.5f * float(std::sin(0.05 * n));
    const float a = pmot::lane(hc.process(T(x)), 0);
    const float b = pmot::lane(th.process(T(x)), 0);
    CHECK(std::abs(a - 0.5f * (x + prev)) <= 1e-4f);
    CHECK(std::abs(b - 0.5f * (std::tanh(x) + std::tanh(prev))) <= 1e-3f);
    prev = x;
  }
}

TEST_CASE_TEMPLATE("adaa: reset forgets the previous input", T, float, f4) {
  AdaaHardClip<T> hc;
  hc.process(T(0.9f));
  hc.reset();
  AdaaHardClip<T> fresh;
  CHECK(pmot::lane(hc.process(T(0.4f)), 0) == pmot::lane(fresh.process(T(0.4f)), 0));
}
