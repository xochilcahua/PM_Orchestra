// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/dsp/delay_line.h>
#include <pmo/lanes.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <vector>

#include "support/bits.h"
#include "support/dsp_common.h"

using pmo::f4;
using pmo::dsp::DelayLine;

namespace {
constexpr double kFs = 48000.0;
constexpr size_t kWin = 4800;
}

TEST_CASE_TEMPLATE("delay: integer reads return exactly the sample pushed d pushes ago", T, float, f4) {
  DelayLine<T> dl;
  dl.prepare(64);
  const auto sig = pmot::make_noise(5000, 77);
  for (size_t n = 0; n < sig.size(); ++n) {
    dl.push(pmot::build<T>([&](int l) { return sig[n] + float(l); }));
    for (int d : {0, 1, 2, 7, 33, 63, 64}) {
      if (n < size_t(d)) continue;
      for (int l = 0; l < pmot::kLanesOf<T>; ++l)
        REQUIRE(pmot::bits(pmot::lane(dl.read(d), l)) == pmot::bits(sig[n - d] + float(l)));
    }
  }
}

TEST_CASE_TEMPLATE("delay: reset clears the line; prepare resizes", T, float, f4) {
  DelayLine<T> dl;
  dl.prepare(16);
  for (int i = 0; i < 100; ++i) dl.push(T(1.0f));
  dl.reset();
  for (int d = 0; d <= 16; ++d) CHECK(pmot::lane(dl.read(d), 0) == 0.0f);
  dl.prepare(200);
  for (int i = 0; i < 300; ++i) dl.push(T(float(i)));
  CHECK(pmot::lane(dl.read(200), 0) == 99.0f);
  CHECK(pmot::lane(dl.read(0), 0) == 299.0f);
}

TEST_CASE("delay: reset time does not grow with line length") {
  DelayLine<float> short_line;
  DelayLine<float> long_line;
  short_line.prepare(64);
  long_line.prepare(16 * 48000);
  for (int i = 0; i < 100000; ++i) {
    short_line.push(float(i));
    long_line.push(float(i));
  }
  auto measure_ns = [](DelayLine<float>& dl) {
    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 1000; ++i) {
      dl.reset();
      std::atomic_signal_fence(std::memory_order_acq_rel);
    }
    std::atomic_signal_fence(std::memory_order_acq_rel);
    const std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - t0;
    return elapsed.count() * 1e9 / 1000.0;
  };
  const double short_ns = measure_ns(short_line);
  const double long_ns = measure_ns(long_line);
  std::printf("RESET delayline short_ns=%.2f long_ns=%.2f\n", short_ns, long_ns);
  CHECK(long_ns < 4.0 * short_ns + 50.0);
  CHECK(long_line.read(0) == 0.0f);
  CHECK(long_line.read(12345) == 0.0f);
  long_line.push(7.0f);
  CHECK(long_line.read(0) == 7.0f);
  CHECK(long_line.read(1) == 0.0f);
}

TEST_CASE("delay: partial reset clears only the reset Lane's integer reads") {
  DelayLine<f4> dl;
  dl.prepare(64);
  for (int i = 0; i < 40; ++i) dl.push(f4(1.0f, 2.0f, 3.0f, 4.0f));
  dl.reset(pmo::m4(false, true, false, false));
  dl.push(f4(5.0f, 6.0f, 7.0f, 8.0f));
  const f4 newest = dl.read(0);
  CHECK(newest[0] == 5.0f);
  CHECK(newest[1] == 6.0f);
  CHECK(newest[2] == 7.0f);
  CHECK(newest[3] == 8.0f);
  const f4 older = dl.read(1);
  CHECK(older[0] == 1.0f);
  CHECK(older[1] == 0.0f);
  CHECK(older[2] == 3.0f);
  CHECK(older[3] == 4.0f);
  const f4 oldest = dl.read(5);
  CHECK(oldest[0] == 1.0f);
  CHECK(oldest[1] == 0.0f);
  CHECK(oldest[2] == 3.0f);
  CHECK(oldest[3] == 4.0f);
}

TEST_CASE("delay: partial reset applies to Lagrange taps") {
  DelayLine<f4> dl;
  dl.prepare(64);
  for (int i = 0; i < 40; ++i) dl.push(f4(5.0f, 9.0f, 3.0f, 4.0f));
  dl.reset(pmo::m4(false, true, false, false));
  for (int i = 0; i < 4; ++i) dl.push(f4(5.0f, 1.0f, 3.0f, 4.0f));
  DelayLine<f4> fresh;
  fresh.prepare(64);
  for (int i = 0; i < 4; ++i) fresh.push(f4(5.0f, 1.0f, 3.0f, 4.0f));
  const f4 y = dl.read_lagrange3(f4(4.5f));
  const f4 f = fresh.read_lagrange3(f4(4.5f));
  CHECK(y[0] == 5.0f);
  CHECK(y[1] == f[1]);
  CHECK(y[1] == -0.0625f);
  CHECK(y[2] == 3.0f);
  CHECK(y[3] == 4.0f);
}

TEST_CASE("delay: guarded and unguarded reads match across partial lane resets") {
  constexpr int kMax = 64;
  DelayLine<f4> line;
  DelayLine<f4> ref;
  line.prepare(kMax);
  ref.prepare(kMax);
  for (int i = 0; i < 50; ++i) {
    const f4 old(1.0f + float(i), 100.0f + float(i), 3.0f + float(i), 4.0f + float(i));
    line.push(old);
    ref.push(f4(old[0], 0.0f, old[2], old[3]));
  }
  line.reset(pmo::m4(false, true, false, false));
  CHECK(line.read(0)[1] == 0.0f);
  for (int k = 0; k <= 80; ++k) {
    for (int d : {0, 1, 7, 32, 63, 64}) {
      const f4 a = line.read(d);
      const f4 b = ref.read(d);
      CAPTURE(k);
      CAPTURE(d);
      for (int l = 0; l < 4; ++l) CHECK(pmot::bits(a[l]) == pmot::bits(b[l]));
    }
    for (float delay : {1.0f, 1.5f, 2.25f, 10.5f, 32.5f, 60.75f, 62.0f}) {
      const f4 a = line.read_lagrange3(f4(delay));
      const f4 b = ref.read_lagrange3(f4(delay));
      CAPTURE(k);
      CAPTURE(delay);
      for (int l = 0; l < 4; ++l) CHECK(pmot::bits(a[l]) == pmot::bits(b[l]));
    }
    if (k < 80) {
      const f4 next(10.0f + float(k), 20.0f + float(k), 30.0f + float(k), 40.0f + float(k));
      line.push(next);
      ref.push(next);
    }
  }
}

TEST_CASE("delay: scalar guarded Lagrange boundary excludes the first stale tap") {
  DelayLine<float> stale;
  stale.prepare(64);
  for (int i = 0; i < 128; ++i) stale.push(float(1000 + i));
  stale.reset();
  DelayLine<float> fresh;
  fresh.prepare(64);
  for (int i = 1; i <= 4; ++i) {
    stale.push(float(i));
    fresh.push(float(i));
  }
  const float a = stale.read_lagrange3(2.5f);
  const float b = fresh.read_lagrange3(2.5f);
  CHECK(a == b);
}

TEST_CASE("delay: clean switches exactly after the maximum guarded read") {
  DelayLine<f4> dl;
  dl.prepare(8);
  for (int i = 0; i < 32; ++i)
    dl.push(f4(100.0f + float(i), 200.0f + float(i), 300.0f + float(i), 400.0f + float(i)));
  dl.reset(pmo::m4(false, true, false, false));
  for (int i = 0; i < 8; ++i)
    dl.push(f4(float(i + 1), float(10 + i), float(20 + i), float(30 + i)));
  CHECK_FALSE(dl.clean());
  CHECK(dl.read(8)[1] == 0.0f);
  dl.push(f4(99.0f, 55.0f, 77.0f, 88.0f));
  CHECK(dl.clean());
  CHECK(dl.read(8)[1] == 10.0f);
}

TEST_CASE_TEMPLATE("delay: Lagrange read at an integer delay is exact", T, float, f4) {
  DelayLine<T> dl;
  dl.prepare(64);
  const auto sig = pmot::make_noise(2000, 5);
  for (size_t n = 0; n < sig.size(); ++n) {
    dl.push(T(sig[n]));
    if (n < 64) continue;
    for (int k = 1; k <= 62; ++k) {
      const T a = dl.read_lagrange3(T(float(k)));
      const T b = dl.read(k);
      for (int l = 0; l < pmot::kLanesOf<T>; ++l)
        REQUIRE_MESSAGE(pmot::lane(a, l) == pmot::lane(b, l), "n=" << n << " k=" << k);
    }
  }
}

TEST_CASE_TEMPLATE("delay: Lagrange read reproduces a ramp (polynomial of degree <= 3)", T, float, f4) {
  DelayLine<T> dl;
  dl.prepare(64);
  const int n_total = 400;
  for (int n = 0; n < n_total; ++n) dl.push(T(0.001f * float(n)));
  for (int i = 0; i <= 100; ++i) {
    const float D = 1.0f + 0.01f * float(i);
    const T y = dl.read_lagrange3(T(D));
    const float expected = 0.001f * (float(n_total - 1) - D);
    CHECK_MESSAGE(std::abs(pmot::lane(y, 0) - expected) <= 2e-6f, "D=" << D);
  }
}

TEST_CASE_TEMPLATE("delay: Lagrange phase delay error, fractional delays in 0.01 steps", T, float, f4) {
  struct Case { double f; double tol; };
  const Case cases[] = {{480.0, 0.001}, {2400.0, 0.001}, {4800.0, 0.001},
                        {7200.0, 0.01}, {9600.0, 0.01}};
  double worst[5] = {0, 0, 0, 0, 0};
  for (int ci = 0; ci < 5; ++ci) {
    const double f = cases[ci].f;
    std::vector<float> x(kWin + 200);
    for (size_t n = 0; n < x.size(); ++n)
      x[n] = float(std::cos(2.0 * pmot::kPi * f / kFs * double(n)));
    for (int k0 = 0; k0 <= 100; k0 += pmot::kLanesOf<T>) {
      DelayLine<T> dl;
      dl.prepare(16);
      const T D = pmot::build<T>([&](int l) { return 1.0f + 0.01f * float(std::min(k0 + l, 100)); });
      std::vector<float> y[4];
      for (int l = 0; l < pmot::kLanesOf<T>; ++l) y[l].resize(x.size());
      for (size_t n = 0; n < x.size(); ++n) {
        dl.push(T(x[n]));
        const T o = dl.read_lagrange3(D);
        for (int l = 0; l < pmot::kLanesOf<T>; ++l) y[l][n] = pmot::lane(o, l);
      }
      for (int l = 0; l < pmot::kLanesOf<T>; ++l) {
        if (k0 + l > 100) break;
        const double Dl = double(1.0f + 0.01f * float(k0 + l));
        const auto X = pmot::dft_at(x, 100, kWin, f, kFs);
        const auto Y = pmot::dft_at(y[l], 100, kWin, f, kFs);
        const double phase = std::arg(Y / X);
        const double measured = -phase / (2.0 * pmot::kPi * f / kFs);
        worst[ci] = std::max(worst[ci], std::abs(measured - Dl));
      }
    }
  }
  for (int ci = 0; ci < 5; ++ci)
    CHECK_MESSAGE(worst[ci] <= cases[ci].tol,
                  "f=" << cases[ci].f << " Hz: worst phase-delay error " << worst[ci]
                       << " samples exceeds " << cases[ci].tol);
}
