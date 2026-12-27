// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cmath>

namespace pmo::dsp {

constexpr double kBowEpsilon = 0.0015;
constexpr double kBowEpsilonSq = kBowEpsilon * kBowEpsilon;
constexpr double kBowInvEpsilon = 1.0 / kBowEpsilon;
constexpr double kBowFrictionScale = 0.15;
constexpr double kBowSlopeScale = 0.5 / kBowFrictionScale;
constexpr double kBowMaxStiffness = 0.42;
constexpr double kBowTolerance = 1.0e-6;
constexpr double kBowBracketTolerance = 1.0e-7;
constexpr int kBowMaxIterations = 28;

struct BowFrictionTerms {
  double s2;
  double s;
  double inv_q;
  double envelope;
  double u_over_s;
  double phi;
};

inline BowFrictionTerms bow_friction_terms(double u) {
  const double abs_u = std::fabs(u);
  const double s2 = u * u + kBowEpsilonSq;
  const double s = std::sqrt(s2);
  const double inv_q = 1.0 / (1.0 + abs_u / kBowFrictionScale);
  const double envelope = 0.5 + 0.5 * inv_q;
  const double u_over_s = u / s;
  return {s2, s, inv_q, envelope, u_over_s, u_over_s * envelope};
}

inline double bow_friction_slope(const BowFrictionTerms& terms) {
  return (kBowEpsilonSq / (terms.s2 * terms.s)) * terms.envelope -
         std::fabs(terms.u_over_s) * (kBowSlopeScale * terms.inv_q * terms.inv_q);
}

inline double bow_friction(double u) {
  const double abs_u = std::fabs(u);
  const double s = std::sqrt(u * u + kBowEpsilonSq);
  const double q = 1.0 + abs_u / kBowFrictionScale;
  return (u / s) * (0.5 + 0.5 / q);
}

inline void bow_friction_and_slope(double u, double& phi, double& slope) {
  const BowFrictionTerms terms = bow_friction_terms(u);
  phi = terms.phi;
  slope = bow_friction_slope(terms);
}

inline double solve_bow_slip(double d, double k) {
  k = std::clamp(k, 0.0, kBowMaxStiffness);
  if (k == 0.0) return d;
  double lo = d - k;
  double hi = d + k;
  double u = std::clamp(d / (1.0 + k * kBowInvEpsilon), lo, hi);
  for (int iter = 0; iter < kBowMaxIterations; ++iter) {
    const BowFrictionTerms terms = bow_friction_terms(u);
    const double r = u + k * terms.phi - d;
    if (std::fabs(r) <= kBowTolerance) break;
    if (r < 0.0)
      lo = u;
    else
      hi = u;
    if (hi - lo < kBowBracketTolerance) break;
    const double phi_prime = bow_friction_slope(terms);
    const double candidate = u - r / (1.0 + k * phi_prime);
    u = (candidate > lo && candidate < hi) ? candidate : 0.5 * (lo + hi);
  }
  return u;
}

}
