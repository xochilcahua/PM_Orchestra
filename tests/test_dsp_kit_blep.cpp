// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/dsp/blep.h>
#include <pmo/lanes.h>
#include <pmo/math.h>

#include <cmath>

#include "support/dsp_common.h"

using pmo::f4;

TEST_CASE_TEMPLATE("blep: cubic kernels vanish outside two samples", T, float, f4) {
  for (float x : {-3.0f, -2.0f, 2.0f, 2.5f, 4.0f}) {
    CHECK(pmot::lane(pmo::dsp::cubic_blep(T(x)), 0) == 0.0f);
    CHECK(pmot::lane(pmo::dsp::cubic_blamp(T(x)), 0) == 0.0f);
  }
}

TEST_CASE_TEMPLATE("blep: cubic step residual is odd and matches the integrated cubic B-spline", T, float, f4) {
  for (float x : {-1.75f, -1.25f, -1.0f, -0.75f, -0.25f, 0.25f, 0.75f, 1.0f, 1.25f, 1.75f}) {
    const float a = pmot::lane(pmo::dsp::cubic_blep(T(x)), 0);
    const float b = pmot::lane(pmo::dsp::cubic_blep(T(-x)), 0);
    CHECK(std::fabs(a + b) <= 1e-6f);
    const float c = pmot::lane(pmo::dsp::cubic_blamp(T(x)), 0);
    const float d = pmot::lane(pmo::dsp::cubic_blamp(T(-x)), 0);
    CHECK(std::fabs(c - d) <= 1e-6f);
  }
  for (float x : {-1.25f, -0.5f, 0.3f, 0.9f, 1.4f}) {
    const float h = 1e-4f;
    const float a = pmot::lane(pmo::dsp::cubic_blamp(T(x + h)), 0);
    const float b = pmot::lane(pmo::dsp::cubic_blamp(T(x - h)), 0);
    const float r = pmot::lane(pmo::dsp::cubic_blep(T(x)), 0);
    CHECK(std::fabs((a - b) / (2.0f * h) - r) <= 2e-3f);
  }
}

TEST_CASE_TEMPLATE("blep: scalar and SIMD kernels are bit-exact", T, float, f4) {
  for (int i = 0; i < 97; ++i) {
    const float x = -2.2f + 0.045f * float(i);
    const float a = pmot::lane(pmo::dsp::cubic_blep(float(x)), 0);
    const float b = pmot::lane(pmo::dsp::cubic_blep(T(x)), 0);
    const float c = pmot::lane(pmo::dsp::cubic_blamp(float(x)), 0);
    const float d = pmot::lane(pmo::dsp::cubic_blamp(T(x)), 0);
    CHECK(a == b);
    CHECK(c == d);
  }
}
