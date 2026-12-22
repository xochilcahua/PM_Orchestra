// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/param_map.h>

#include <cmath>

using namespace pmo;

namespace {
const char* const kOpts[] = {"A", "B", "C", "D"};
const ParamInfo kLinear{"gain", "Gain", 0.0f, 2.0f, 1.0f};
const ParamInfo kHz{"freq", "Freq", 24.0f, 108.0f, 69.0f, Unit::Semitones};
const ParamInfo kChoice{"model", "Model", 0.0f, 3.0f, 0.0f, Unit::Choice, kOpts};
}

TEST_CASE("linear Parameter: ends exact, middle linear, slot clamped") {
  CHECK(param_from_slot(kLinear, 0.0f) == 0.0f);
  CHECK(param_from_slot(kLinear, 1.0f) == 2.0f);
  CHECK(param_from_slot(kLinear, 0.25f) == doctest::Approx(0.5f));
  CHECK(param_from_slot(kLinear, -3.0f) == 0.0f);
  CHECK(param_from_slot(kLinear, 7.0f) == 2.0f);
  CHECK(slot_from_param(kLinear, 0.5f) == doctest::Approx(0.25f));
  CHECK(slot_from_param(kLinear, 5.0f) == 1.0f);
}

TEST_CASE("exponential in Hz: a Semitones Parameter is linear in semitones") {
  CHECK(param_from_slot(kHz, 0.0f) == 24.0f);
  CHECK(param_from_slot(kHz, 1.0f) == 108.0f);
  const float mid = param_from_slot(kHz, 0.5f);
  CHECK(mid == doctest::Approx(66.0f));
  const double hz = 440.0 * std::pow(2.0, (double(mid) - 69.0) / 12.0);
  const double lo = 440.0 * std::pow(2.0, (24.0 - 69.0) / 12.0), hi = 440.0 * std::pow(2.0, (108.0 - 69.0) / 12.0);
  CHECK(hz == doctest::Approx(std::sqrt(lo * hi)));
  CHECK(slot_from_param(kHz, 66.0f) == doctest::Approx(0.5f));
}

TEST_CASE("Choice: nearest index, ends exact, round trip") {
  CHECK(param_from_slot(kChoice, 0.0f) == 0.0f);
  CHECK(param_from_slot(kChoice, 1.0f) == 3.0f);
  CHECK(param_from_slot(kChoice, 0.4f) == 1.0f);
  CHECK(param_from_slot(kChoice, 0.5f) == 2.0f);
  CHECK(param_from_slot(kChoice, 0.7f) == 2.0f);
  for (int i = 0; i <= 3; ++i) CHECK(param_from_slot(kChoice, slot_from_param(kChoice, float(i))) == float(i));
}

namespace {
const ParamInfo kTime{"time", "Time", 0.0f, 30.0f, 0.5f, Unit::Seconds, {}, Taper::Fine};
const ParamInfo kRate{"rate", "Rate", 0.01f, 100.0f, 1.0f, Unit::Plain, {}, Taper::Fine};
const ParamInfo kRateHz{"rate", "Rate", 0.01f, 100.0f, 1.0f, Unit::Hertz, {}, Taper::Fine};
const ParamInfo kFineChoice{"model", "Model", 0.0f, 3.0f, 0.0f, Unit::Choice, kOpts, Taper::Fine};
}

TEST_CASE("Fine taper: value = min + (max - min) * s^4, both directions") {
  for (const ParamInfo* p : {&kTime, &kRate}) {
    CHECK(param_from_slot(*p, 0.0f) == p->min);
    CHECK(param_from_slot(*p, 1.0f) == p->max);
    CHECK(slot_from_param(*p, p->min) == 0.0f);
    CHECK(slot_from_param(*p, p->max) == 1.0f);
    CHECK(param_from_slot(*p, 0.9f) > param_from_slot(*p, 0.1f));
    CHECK(param_from_slot(*p, 0.5f) == doctest::Approx(p->min + (p->max - p->min) * 0.0625f));
    CHECK(slot_from_param(*p, p->min + (p->max - p->min) * 0.0625f) == doctest::Approx(0.5f));
  }
  CHECK(param_from_slot(kTime, 0.5f) == doctest::Approx(1.875f));
  CHECK(param_from_slot(kRate, 0.5f) == doctest::Approx(0.01f + 99.99f * 0.0625f));
  for (float slot : {0.0f, 0.25f, 0.5f, 0.9f, 1.0f}) {
    CHECK(param_from_slot(kRateHz, slot) == param_from_slot(kRate, slot));
    CHECK(slot_from_param(kRateHz, param_from_slot(kRateHz, slot)) ==
          slot_from_param(kRate, param_from_slot(kRate, slot)));
  }
}

TEST_CASE("Fine taper: round trip within 1e-5 of the range, monotonic over 1001 positions") {
  for (const ParamInfo* p : {&kTime, &kRate}) {
    float last = p->min;
    for (int i = 0; i <= 1000; ++i) {
      const float s = float(i) / 1000.0f;
      const float v = param_from_slot(*p, s);
      CHECK(v >= last);
      last = v;
      CHECK(std::fabs(double(param_from_slot(*p, slot_from_param(*p, v))) - double(v)) <= 1e-5 * double(p->max - p->min));
    }
  }
}

TEST_CASE("a Choice ignores the taper") {
  for (float s : {0.0f, 0.2f, 0.4f, 0.5f, 0.7f, 1.0f}) {
    CHECK(param_from_slot(kFineChoice, s) == param_from_slot(kChoice, s));
    CHECK(slot_from_param(kFineChoice, 2.0f) == slot_from_param(kChoice, 2.0f));
  }
}
