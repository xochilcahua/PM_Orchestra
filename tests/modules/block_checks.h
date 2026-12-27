// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <doctest/doctest.h>

#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#include "module_checks.h"

namespace pmot::block_checks {

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigResult;

template <class M>
inline int find_inlet(std::string_view id) {
  const int idx = pmo::index_of(M::info.inlets, id);
  REQUIRE(idx >= 0);
  return idx;
}

template <class M>
inline int find_outlet(std::string_view id) {
  const int idx = pmo::index_of(M::info.outlets, id);
  REQUIRE(idx >= 0);
  return idx;
}

template <class M>
inline int find_param(std::string_view id) {
  const int idx = pmo::index_of(M::info.params, id);
  REQUIRE(idx >= 0);
  return idx;
}

inline int find_option(const pmo::ParamInfo& p, std::string_view label) {
  for (size_t i = 0; i < p.options.size(); ++i)
    if (label == p.options[i]) return int(i);
  REQUIRE(false);
  return -1;
}

inline std::vector<float> bad_inlet_values() {
  return {
      std::numeric_limits<float>::quiet_NaN(),
      std::numeric_limits<float>::infinity(),
      -std::numeric_limits<float>::infinity(),
      1.0e30f,
      -1.0e30f,
  };
}

inline double finite_ref(double x) {
  if (!std::isfinite(x)) return 0.0;
  if (x > 1.0e6) return 1.0e6;
  if (x < -1.0e6) return -1.0e6;
  return x;
}

inline float finite_ref_f(float x) {
  if (!std::isfinite(x)) return 0.0f;
  if (x > 1.0e6f) return 1.0e6f;
  if (x < -1.0e6f) return -1.0e6f;
  return x;
}

inline void require_finite_bounded(const RigResult& r, double limit = 1.0e6) {
  REQUIRE(!r.outlets.empty());
  for (size_t o = 0; o < r.outlets.size(); ++o) {
    for (size_t l = 0; l < r.outlets[o].size(); ++l) {
      const std::vector<float>& lane = r.outlets[o][l];
      pmot::module_checks::require_clean(lane);
      for (size_t i = 0; i < lane.size(); ++i) {
        const float v = lane[i];
        if (!(std::fabs(double(v)) <= limit)) {
          CAPTURE(o);
          CAPTURE(l);
          CAPTURE(i);
          CAPTURE(v);
          CAPTURE(limit);
          REQUIRE(std::fabs(double(v)) <= limit);
        }
      }
    }
  }
}

inline void require_bit_exact_all(const RigResult& a, const RigResult& b) {
  REQUIRE(a.outlets.size() == b.outlets.size());
  for (size_t o = 0; o < a.outlets.size(); ++o) {
    CAPTURE(o);
    pmot::module_checks::require_bit_exact(a.outlets[o], b.outlets[o]);
  }
}

inline void require_close_abs(float actual, double expected, double tol) {
  const double err = std::fabs(double(actual) - expected);
  if (!(err <= tol)) {
    CAPTURE(actual);
    CAPTURE(expected);
    CAPTURE(err);
    CAPTURE(tol);
    CHECK(err <= tol);
  }
}

inline void require_close_rel(float actual, double expected, double rel_tol, double abs_tol = 1e-6) {
  const double tol = abs_tol + rel_tol * std::fabs(expected);
  const double err = std::fabs(double(actual) - expected);
  if (!(err <= tol)) {
    CAPTURE(actual);
    CAPTURE(expected);
    CAPTURE(err);
    CAPTURE(tol);
    CHECK(err <= tol);
  }
}

inline void require_within_ulps(float actual, float expected, uint32_t max_ulps) {
  if (actual == expected) return;
  REQUIRE(std::isfinite(actual));
  REQUIRE(std::isfinite(expected));
  const int32_t ia = int32_t(pmot::bits(actual));
  const int32_t ib = int32_t(pmot::bits(expected));
  const uint32_t oa = ia < 0 ? uint32_t(0x80000000u) - uint32_t(ia) : uint32_t(ia);
  const uint32_t ob = ib < 0 ? uint32_t(0x80000000u) - uint32_t(ib) : uint32_t(ib);
  const uint32_t dist = oa > ob ? oa - ob : ob - oa;
  if (dist > max_ulps) {
    CAPTURE(actual);
    CAPTURE(expected);
    CAPTURE(dist);
    CAPTURE(max_ulps);
    CHECK(dist <= max_ulps);
  }
}

inline LaneSignals random_lane_signals(int lanes, int frames, float lo, float hi, uint64_t seed) {
  LaneSignals s(size_t(lanes), std::vector<float>(size_t(frames), 0.0f));
  const double span = double(hi) - double(lo);
  for (int l = 0; l < lanes; ++l) {
    pmot::XorShift r(seed + 1000003ull * uint64_t(l + 1));
    for (int i = 0; i < frames; ++i) {
      const double u = double(r.next()) * (1.0 / 4294967296.0);
      s[size_t(l)][size_t(i)] = float(double(lo) + u * span);
    }
  }
  return s;
}

inline void check_choice_options(const pmo::ParamInfo& p, const std::vector<const char*>& expected) {
  CHECK(p.unit == pmo::Unit::Choice);
  CHECK(p.min == 0.0f);
  CHECK(int(p.max) == int(expected.size()) - 1);
  REQUIRE(p.options.size() == expected.size());
  for (size_t i = 0; i < expected.size(); ++i)
    CHECK(std::string(p.options[i]) == std::string(expected[i]));
}

}
