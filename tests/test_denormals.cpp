// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/denormals.h>

#include <cmath>
#include <type_traits>

namespace {

float subnormal_product() {
  volatile float a = 1e-20f, b = 1e-20f;
  volatile float p = a * b;
  return p;
}

float subnormal_input_sum() {
  volatile float tiny = 1e-40f, zero = 0.0f;
  volatile float s = tiny + zero;
  return s;
}

}

TEST_CASE("DenormalGuard: a subnormal product reads as zero inside, and is restored after") {
  const float before = subnormal_product();
  REQUIRE(before != 0.0f);
  REQUIRE(std::fpclassify(before) == FP_SUBNORMAL);

  {
    pmo::DenormalGuard guard;
    CHECK(subnormal_product() == 0.0f);
    CHECK(subnormal_input_sum() == 0.0f);
  }

  const float after = subnormal_product();
  CHECK(after != 0.0f);
  CHECK(std::fpclassify(after) == FP_SUBNORMAL);
  CHECK(after == before);
  CHECK(subnormal_input_sum() != 0.0f);
}

TEST_CASE("DenormalGuard nests: the inner guard leaves flushing on, the outer restores") {
  {
    pmo::DenormalGuard outer;
    {
      pmo::DenormalGuard inner;
      CHECK(subnormal_product() == 0.0f);
    }
    CHECK(subnormal_product() == 0.0f);
  }
  CHECK(subnormal_product() != 0.0f);
}

TEST_CASE("DenormalGuard is neither copyable nor movable (a scope object)") {
  static_assert(!std::is_copy_constructible_v<pmo::DenormalGuard>);
  static_assert(!std::is_copy_assignable_v<pmo::DenormalGuard>);
  static_assert(!std::is_move_constructible_v<pmo::DenormalGuard>);
  static_assert(!std::is_move_assignable_v<pmo::DenormalGuard>);
  CHECK(true);
}

TEST_CASE("normal arithmetic is unaffected inside the guard") {
  pmo::DenormalGuard guard;
  volatile float a = 1.5f, b = 2.0f;
  CHECK(a * b == 3.0f);
  volatile float tiny = 1e-30f;
  CHECK(tiny * 1.0f == doctest::Approx(1e-30f));
}
