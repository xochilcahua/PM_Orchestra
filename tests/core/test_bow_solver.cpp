// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/dsp/bow.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <random>

namespace {

constexpr double kRegEpsilon = 0.0015;
constexpr double kMaxK = 0.42;
constexpr double kResidualLimit = 1.0e-6;
constexpr double kRootLimit = 1.0e-7;
constexpr int kStressCases = 1000000;

long double friction_phi_ld(long double u) {
  const long double abs_u = std::fabsl(u);
  const long double e = static_cast<long double>(kRegEpsilon);
  const long double s = std::sqrt(u * u + e * e);
  return (u / s) * (0.5L + 0.5L / (1.0L + abs_u / 0.15L));
}

double friction_phi(double u) {
  return static_cast<double>(friction_phi_ld(static_cast<long double>(u)));
}

double residual(double u, double d, double k) {
  return u + k * friction_phi(u) - d;
}

double bisect_root_ld(double d, double k) {
  const long double dl = static_cast<long double>(d);
  const long double kl = static_cast<long double>(k);
  long double lo = dl - kl;
  long double hi = dl + kl;
  for (int i = 0; i < 80; ++i) {
    const long double mid = 0.5L * (lo + hi);
    const long double r = mid + kl * friction_phi_ld(mid) - dl;
    if (r < 0.0L)
      lo = mid;
    else
      hi = mid;
  }
  return static_cast<double>(0.5L * (lo + hi));
}

bool solve_ok(double u, double d, double k) {
  if (!std::isfinite(u)) return false;
  if (std::fabs(residual(u, d, k)) <= kResidualLimit) return true;
  return std::fabs(u - bisect_root_ld(d, k)) <= kRootLimit;
}

double steepest_slope_u() {
  double best_u = 0.022;
  double best_slope = 0.0;
  const long double e = static_cast<long double>(kRegEpsilon);
  for (int i = 1; i <= 5000; ++i) {
    const long double u = static_cast<long double>(i) * 1.0e-5L;
    const long double s = std::sqrt(u * u + e * e);
    const long double q = 1.0L + u / 0.15L;
    const long double dphi = (e * e / (s * s * s)) * (0.5L + 0.5L / q) -
                             (u / s) * (0.5L / (0.15L * q * q));
    if (static_cast<double>(dphi) < best_slope) {
      best_slope = static_cast<double>(dphi);
      best_u = static_cast<double>(u);
    }
  }
  return best_u;
}

}

TEST_CASE("bow solver: one million random cases converge within residual or root tolerance") {
  std::mt19937_64 rng(0xB0F5017E12345678ull);
  std::uniform_real_distribution<double> dist_d(-10.0, 10.0);
  std::uniform_real_distribution<double> dist_k(0.0, kMaxK);

  double worst_residual = 0.0;
  double worst_root_error = 0.0;
  int out_of_bracket = 0;
  int non_finite = 0;
  int failures = 0;

  for (int i = 0; i < kStressCases; ++i) {
    const double d = dist_d(rng);
    const double k = dist_k(rng);
    const double u = pmo::dsp::solve_bow_slip(d, k);
    if (!std::isfinite(u)) {
      ++non_finite;
      continue;
    }
    if (u < d - k - 1.0e-12 || u > d + k + 1.0e-12) ++out_of_bracket;
    const double r = std::fabs(residual(u, d, k));
    if (r > worst_residual) worst_residual = r;
    if (r > kResidualLimit) {
      const double err = std::fabs(u - bisect_root_ld(d, k));
      worst_root_error = std::max(worst_root_error, err);
      if (err > kRootLimit) ++failures;
    }
  }

  std::printf("BOW_SOLVER_STRESS cases=%d worst_residual=%.3e worst_fallback_root=%.3e\n",
              kStressCases, worst_residual, worst_root_error);
  CHECK(non_finite == 0);
  CHECK(out_of_bracket == 0);
  CHECK(failures == 0);
}

TEST_CASE("bow solver: adversarial corners around steepest friction slope converge accurately") {
  constexpr std::array<double, 9> kValues = {
      0.0, 1.0e-9, 0.01, 0.1, 0.25, 0.35, 0.41, 0.4199, 0.42};
  const double u_steep = steepest_slope_u();

  double worst_residual = 0.0;
  double worst_root_error = 0.0;
  int failures = 0;

  for (double k : kValues) {
    for (int step = -600; step <= 600; ++step) {
      const double u_star = double(step) * 0.0005;
      const double d = u_star + k * friction_phi(u_star);
      const double u = pmo::dsp::solve_bow_slip(d, k);
      REQUIRE(std::isfinite(u));
      const double r = std::fabs(residual(u, d, k));
      const double err = std::fabs(u - bisect_root_ld(d, k));
      worst_residual = std::max(worst_residual, r);
      worst_root_error = std::max(worst_root_error, err);
      if (r > kResidualLimit && err > kRootLimit) ++failures;
    }
    for (double center : {-u_steep, u_steep}) {
      for (int offset = -300; offset <= 300; ++offset) {
        const double u_star = center + double(offset) * 1.0e-5;
        const double d = u_star + k * friction_phi(u_star);
        const double u = pmo::dsp::solve_bow_slip(d, k);
        REQUIRE(std::isfinite(u));
        const double r = std::fabs(residual(u, d, k));
        const double err = std::fabs(u - bisect_root_ld(d, k));
        worst_residual = std::max(worst_residual, r);
        worst_root_error = std::max(worst_root_error, err);
        if (r > kResidualLimit && err > kRootLimit) ++failures;
      }
    }
  }

  CAPTURE(u_steep);
  CAPTURE(worst_residual);
  CAPTURE(worst_root_error);
  CHECK(failures == 0);
}

TEST_CASE("bow solver: k clamping, zero, symmetry, monotonicity and passivity") {
  for (double d : {-5.0, -0.022, 0.0, 0.022, 5.0}) {
    CHECK(pmo::dsp::solve_bow_slip(d, 0.0) == d);
    CHECK(pmo::dsp::solve_bow_slip(d, -0.25) == d);
    for (double k_over : {0.42, 0.5, 1.0, 10.0}) {
      const double u = pmo::dsp::solve_bow_slip(d, k_over);
      REQUIRE(std::isfinite(u));
      CHECK(solve_ok(u, d, kMaxK));
    }
  }

  for (double k : {0.0, 0.05, 0.25, 0.42}) {
    CHECK(std::fabs(pmo::dsp::solve_bow_slip(0.0, k)) <= 1.0e-12);
    double previous = -1.0e9;
    for (int i = -200; i <= 200; ++i) {
      const double d = double(i) * 0.01;
      const double u = pmo::dsp::solve_bow_slip(d, k);
      const double u_neg = pmo::dsp::solve_bow_slip(-d, k);
      REQUIRE(std::isfinite(u));
      CHECK(std::fabs(u + u_neg) <= 1.0e-12);
      if (i > -200) CHECK(u > previous);
      previous = u;
      const double dv = d - u;
      CHECK(dv * (-u) <= 1.0e-12);
      CHECK(std::fabs(u) <= std::fabs(d) + 1.0e-12);
    }
  }
}

TEST_CASE("bow solver: extreme finite free slip velocities stay accurate") {
  for (double d : {-1.0e5, -100.0, -1.0e-6, -1.0e-12, 1.0e-12, 1.0e-6, 100.0, 1.0e5}) {
    for (double k : {0.01, 0.25, 0.42}) {
      const double u = pmo::dsp::solve_bow_slip(d, k);
      CAPTURE(d);
      CAPTURE(k);
      CAPTURE(u);
      CHECK(solve_ok(u, d, k));
    }
  }
}
