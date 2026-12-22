// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/lanes.h>
#include <pmo/math.h>

#include <algorithm>
#include <cfloat>
#include <cstdio>
#include <fstream>
#include <functional>
#include <limits>
#include <sstream>

#include "support/bits.h"
#include "support/dsp_common.h"

using pmo::f4;

namespace {

constexpr size_t kPoints = 1000000;
const long double kPiL = 3.141592653589793238462643383279502884L;

struct Spec {
  const char* name;
  bool relative;
  double bound;
  std::function<std::vector<float>()> points;
  std::function<float(float)> scalar;
  std::function<f4(f4)> vec;
  std::function<long double(long double)> ref;
};

std::vector<float> linear_grid(double lo, double hi) {
  std::vector<float> v(kPoints);
  for (size_t i = 0; i < kPoints; ++i) v[i] = float(lo + (hi - lo) * double(i) / double(kPoints - 1));
  return v;
}
std::vector<float> log_grid(double lo_log2, double hi_log2) {
  std::vector<float> v(kPoints);
  for (size_t i = 0; i < kPoints; ++i)
    v[i] = float(std::exp2(lo_log2 + (hi_log2 - lo_log2) * double(i) / double(kPoints - 1)));
  return v;
}

std::vector<Spec> specs() {
  return {
      {"exp2", true, 1e-6, [] { return linear_grid(-24.0, 24.0); },
       [](float x) { return pmo::math::exp2(x); }, [](f4 x) { return pmo::math::exp2(x); },
       [](long double x) { return exp2l(x); }},
      {"log2", false, 1e-6, [] { return log_grid(-24.0, 24.0); },
       [](float x) { return pmo::math::log2(x); }, [](f4 x) { return pmo::math::log2(x); },
       [](long double x) { return log2l(x); }},
      {"sin", false, 1e-6, [] { return linear_grid(-3.14159265358979, 3.14159265358979); },
       [](float x) { return pmo::math::sin(x); }, [](f4 x) { return pmo::math::sin(x); },
       [](long double x) { return sinl(x); }},
      {"cos", false, 1e-6, [] { return linear_grid(-3.14159265358979, 3.14159265358979); },
       [](float x) { return pmo::math::cos(x); }, [](f4 x) { return pmo::math::cos(x); },
       [](long double x) { return cosl(x); }},
      {"tan_pi", true, 1e-5, [] { return linear_grid(0.0, 0.49); },
       [](float x) { return pmo::math::tan_pi(x); }, [](f4 x) { return pmo::math::tan_pi(x); },
       [](long double x) { return tanl(kPiL * x); }},
      {"tanh", false, 1e-6, [] { return linear_grid(-20.0, 20.0); },
       [](float x) { return pmo::math::tanh(x); }, [](f4 x) { return pmo::math::tanh(x); },
       [](long double x) { return tanhl(x); }},
  };
}

}

TEST_CASE("pmo::math: error bounds over 10^6 points, written to math-errors.txt") {
  std::ostringstream report;
  report << "pmo::math maximum errors over " << kPoints
         << " points per function, against long double libm\n";
  for (const Spec& s : specs()) {
    const std::vector<float> pts = s.points();
    REQUIRE(pts.size() == kPoints);
    long double worst = 0;
    float worst_at = 0;
    bool all_finite = true;
    for (float x : pts) {
      const float y = s.scalar(x);
      if (!std::isfinite(y)) { all_finite = false; worst = INFINITY; worst_at = x; break; }
      const long double r = s.ref((long double)x);
      long double err = std::fabs((long double)y - r);
      if (s.relative) {
        if (r == 0) err = std::fabs((long double)y);
        else err /= std::fabs(r);
      }
      if (err > worst) { worst = err; worst_at = x; }
    }
    char line[256];
    std::snprintf(line, sizeof line, "%-8s max %s error %.3e at x=%.9g (bound %.0e)\n", s.name,
                  s.relative ? "relative" : "absolute", double(worst), double(worst_at), s.bound);
    report << line;
    CHECK_MESSAGE(all_finite, s.name << " produced a non-finite value at " << worst_at);
    CHECK_MESSAGE(double(worst) <= s.bound, line);
  }
  std::fputs(report.str().c_str(), stdout);
  const std::string dir = pmot::evidence_dir();
  if (!dir.empty()) {
    std::ofstream f(dir + "/math-errors.txt", std::ios::binary);
    f << report.str();
  }
}

TEST_CASE("pmo::math: f4 Lanes are bit-identical to scalar float on the same 10^6 points") {
  for (const Spec& s : specs()) {
    const std::vector<float> pts = s.points();
    size_t bad = 0;
    for (size_t i = 0; i < pts.size(); i += 4) {
      const f4 y = s.vec(f4::load(&pts[i]));
      for (int l = 0; l < 4; ++l)
        if (!pmot::same(y[l], s.scalar(pts[i + l]))) ++bad;
    }
    CHECK_MESSAGE(bad == 0, s.name << ": " << bad << " Lane results differ from scalar");
  }
}

TEST_CASE("pmo::math: tanh saturates and stays finite beyond the accuracy range") {
  for (float x : {20.0f, 50.0f, 100.0f, 1e4f, 1e30f, FLT_MAX}) {
    CHECK(std::abs(pmo::math::tanh(x) - 1.0f) <= 1e-6f);
    CHECK(std::abs(pmo::math::tanh(-x) + 1.0f) <= 1e-6f);
  }
  CHECK(pmo::math::tanh(0.0f) == 0.0f);
}

TEST_CASE("pmo::math: sin and cos propagate NaN for scalar and f4") {
  const float nan = std::numeric_limits<float>::quiet_NaN();
  CHECK(std::isfinite(pmo::math::exp2(nan)));
  CHECK(std::isfinite(pmo::math::log2(nan)));
  CHECK(std::isnan(pmo::math::sin(nan)));
  CHECK(std::isnan(pmo::math::cos(nan)));
  CHECK(std::isfinite(pmo::math::tan_pi(nan)));
  CHECK(std::isfinite(pmo::math::tanh(nan)));
  CHECK(std::isfinite(pmo::math::note_to_freq(nan)));
  CHECK(std::isfinite(pmo::math::db_to_gain(nan)));
  const f4 v(nan, 0.25f, nan, -0.25f);
  for (const f4 y : {pmo::math::sin(v), pmo::math::cos(v)}) {
    CHECK(std::isnan(y[0]));
    CHECK(std::isfinite(y[1]));
    CHECK(std::isnan(y[2]));
    CHECK(std::isfinite(y[3]));
  }
}

TEST_CASE("pmo::math: exp2 and log2 hit exact anchors") {
  CHECK(pmo::math::exp2(0.0f) == 1.0f);
  CHECK(std::abs(pmo::math::exp2(1.0f) - 2.0f) <= 2e-6f);
  CHECK(std::abs(pmo::math::log2(1.0f)) <= 1e-6f);
  CHECK(std::abs(pmo::math::log2(8.0f) - 3.0f) <= 1e-6f);
}

TEST_CASE("pmo::math: note_to_freq and db_to_gain (relative error <= 1e-5, chosen by the test)") {
  double worst_n = 0, worst_d = 0;
  for (int i = 0; i <= 14000; ++i) {
    const float note = -20.0f + 0.01f * float(i);
    const double ref = 440.0 * std::pow(2.0, (double(note) - 69.0) / 12.0);
    worst_n = std::max(worst_n, std::abs(double(pmo::math::note_to_freq(note)) - ref) / ref);
  }
  for (int i = 0; i <= 16000; ++i) {
    const float db = -120.0f + 0.01f * float(i);
    const double ref = std::pow(10.0, double(db) / 20.0);
    worst_d = std::max(worst_d, std::abs(double(pmo::math::db_to_gain(db)) - ref) / ref);
  }
  CHECK_MESSAGE(worst_n <= 1e-5, "note_to_freq worst relative error " << worst_n);
  CHECK_MESSAGE(worst_d <= 1e-5, "db_to_gain worst relative error " << worst_d);
  CHECK(std::abs(pmo::math::note_to_freq(69.0f) - 440.0f) <= 440.0f * 1e-5f);
  CHECK(std::abs(pmo::math::db_to_gain(0.0f) - 1.0f) <= 1e-5f);
  CHECK(std::abs(pmo::math::db_to_gain(-6.0205999f) - 0.5f) <= 1e-5f);

  for (int i = 0; i < 2000; i += 4) {
    const float n[4] = {-20.f + 0.07f * i, 3.3f + 0.05f * i, 60.f + 0.001f * i, 100.f - 0.02f * i};
    const f4 fn = pmo::math::note_to_freq(f4::load(n));
    const f4 fg = pmo::math::db_to_gain(f4::load(n));
    for (int l = 0; l < 4; ++l) {
      CHECK(pmot::same(fn[l], pmo::math::note_to_freq(n[l])));
      CHECK(pmot::same(fg[l], pmo::math::db_to_gain(n[l])));
    }
  }
}
