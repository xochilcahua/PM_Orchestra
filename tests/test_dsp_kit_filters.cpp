// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/dsp/dc_blocker.h>
#include <pmo/dsp/one_pole.h>
#include <pmo/lanes.h>

#include <algorithm>
#include <cmath>
#include <vector>

#include "support/dsp_common.h"

using pmo::f4;
using pmo::dsp::DcBlocker;
using pmo::dsp::OnePole;
using pmo::dsp::OnePoleMode;

TEST_CASE_TEMPLATE("one-pole: gain at the cutoff is -3.01 dB +- 0.1 dB", T, float, f4) {
  const double fss[] = {44100.0, 48000.0, 96000.0};
  double worst = 0;
  for (OnePoleMode mode : {OnePoleMode::Lowpass, OnePoleMode::Highpass}) {
    for (double fs : fss) {
      const double fcs[] = {20.0, 100.0, 1000.0, 5000.0, 10000.0, 0.45 * fs};
      for (size_t i = 0; i < 6; i += pmot::kLanesOf<T>) {
        const int count = int(std::min<size_t>(pmot::kLanesOf<T>, 6 - i));
        OnePole<T> p;
        p.prepare(float(fs));
        p.set(mode, pmot::build<T>([&](int l) { return float(fcs[i + std::min(l, count - 1)]); }));
        const size_t len = size_t(std::min(60.0 * fs / (2.0 * pmot::kPi * fcs[i]) + 2000.0, 2.0e6));
        std::vector<std::vector<float>> h(count, std::vector<float>(len));
        for (size_t n = 0; n < len; ++n) {
          const T y = p.process(T(n == 0 ? 1.0f : 0.0f));
          for (int l = 0; l < count; ++l) h[l][n] = pmot::lane(y, l);
        }
        for (int l = 0; l < count; ++l) {
          const double fc = fcs[i + l];
          const double w = 2.0 * pmot::kPi * fc / fs;
          double re = 0, im = 0;
          for (size_t n = 0; n < h[l].size(); ++n) {
            re += double(h[l][n]) * std::cos(w * double(n));
            im -= double(h[l][n]) * std::sin(w * double(n));
          }
          const double db = pmot::to_db(std::hypot(re, im));
          worst = std::max(worst, std::abs(db + 3.01));
          CHECK_MESSAGE(std::abs(db + 3.01) <= 0.1,
                        (mode == OnePoleMode::Lowpass ? "lowpass" : "highpass")
                            << " fs=" << fs << " fc=" << fc << ": gain at cutoff " << db << " dB");
        }
      }
    }
  }
  MESSAGE("worst deviation from -3.01 dB: " << worst << " dB");
}

TEST_CASE_TEMPLATE("one-pole: low-pass passes DC, high-pass blocks DC and passes near Nyquist", T, float, f4) {
  OnePole<T> lp, hp;
  lp.prepare(48000.0f);
  hp.prepare(48000.0f);
  lp.set(OnePoleMode::Lowpass, T(1000.0f));
  hp.set(OnePoleMode::Highpass, T(1000.0f));
  float ylp = 0, yhp = 0;
  for (int n = 0; n < 20000; ++n) {
    ylp = pmot::lane(lp.process(T(1.0f)), 0);
    yhp = pmot::lane(hp.process(T(1.0f)), 0);
  }
  CHECK(std::abs(ylp - 1.0f) <= 1e-5f);
  CHECK(std::abs(yhp) <= 1e-5f);
  hp.reset();
  double peak = 0;
  for (int n = 0; n < 2000; ++n) {
    const float y = pmot::lane(hp.process(T((n & 1) ? -1.0f : 1.0f)), 0);
    if (n > 1000) peak = std::max(peak, double(std::fabs(y)));
  }
  CHECK(std::abs(peak - 1.0) <= 0.05);
}

TEST_CASE_TEMPLATE("one-pole: reset clears state", T, float, f4) {
  OnePole<T> p;
  p.prepare(48000.0f);
  p.set(OnePoleMode::Lowpass, T(500.0f));
  const float a = pmot::lane(p.process(T(1.0f)), 0);
  for (int i = 0; i < 100; ++i) p.process(T(0.3f));
  p.reset();
  CHECK(pmot::lane(p.process(T(1.0f)), 0) == a);
}

TEST_CASE_TEMPLATE("dc blocker: step response is r^n and DC is below -100 dBFS after 2 s", T, float, f4) {
  constexpr int fs = 48000;
  for (float r : {0.95f, 0.99f, 0.995f, 0.999f}) {
    DcBlocker<T> d;
    d.set_pole(T(r));
    double pr = 1.0;
    for (int n = 0; n < 200; ++n) {
      const float y = pmot::lane(d.process(T(1.0f)), 0);
      CHECK_MESSAGE(std::abs(double(y) - pr) <= 2e-6, "r=" << r << " n=" << n);
      pr *= double(r);
    }
  }
  for (float r : {0.99f, 0.995f, 0.999f}) {
    DcBlocker<T> d;
    d.set_pole(T(r));
    for (int n = 0; n < 2 * fs; ++n) d.process(T(1.0f));
    double sum = 0;
    for (int n = 0; n < fs / 10; ++n) sum += double(pmot::lane(d.process(T(1.0f)), 0));
    const double mean = sum / (fs / 10);
    CHECK_MESSAGE(std::abs(mean) < 1e-5, "r=" << r << ": mean " << mean << " (-100 dBFS is 1e-5)");
  }
  DcBlocker<T> d;
  for (int n = 0; n < 2 * fs; ++n) d.process(T(1.0f));
  double sum = 0;
  for (int n = 0; n < fs / 10; ++n) sum += double(pmot::lane(d.process(T(1.0f)), 0));
  CHECK(std::abs(sum / (fs / 10)) < 1e-5);
}

TEST_CASE_TEMPLATE("dc blocker: the pole is settable (0.9999 leaves a visible residue) and audio passes", T, float, f4) {
  constexpr int fs = 48000;
  DcBlocker<T> slow;
  slow.set_pole(T(0.9999f));
  for (int n = 0; n < 2 * fs; ++n) slow.process(T(1.0f));
  CHECK(std::abs(pmot::lane(slow.process(T(1.0f)), 0)) > 1e-5f);

  DcBlocker<T> d;
  d.set_pole(T(0.995f));
  std::vector<float> y(fs);
  std::vector<float> x(fs);
  for (int n = 0; n < fs; ++n) {
    x[n] = float(std::sin(2.0 * pmot::kPi * 3000.0 * n / fs));
    y[n] = pmot::lane(d.process(T(x[n])), 0);
  }
  const double gx = std::abs(pmot::dft_at(x, 24000, 24000, 3000.0, fs));
  const double gy = std::abs(pmot::dft_at(y, 24000, 24000, 3000.0, fs));
  CHECK(std::abs(pmot::to_db(gy / gx)) <= 0.05);
}
