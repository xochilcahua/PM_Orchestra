// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <limits>
#include <doctest/doctest.h>

#include <pmo/param_map.h>

#include <algorithm>
#include <cmath>
#include <string>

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
const ParamInfo kTime{"time", "Time", 0.0f, 30.0f, 0.5f, Unit::Seconds, {}, Curve::middle(0.3f)};
const ParamInfo kFader{"level", "Level", -60.0f, 6.0f, 0.0f, Unit::Decibels, {}, Curve::middle(-12.0f)};
const ParamInfo kRate{"rate", "Rate", 0.01f, 100.0f, 1.0f, Unit::Hertz, {}, Curve::logarithmic()};
const ParamInfo kShift{"shift", "Shift", -5000.0f, 5000.0f, 0.0f, Unit::Plain, {}, Curve::two_sided(60.0f)};
const ParamInfo kUneven{"uneven", "Uneven", -2.0f, 10.0f, 0.0f, Unit::Plain, {}, Curve::two_sided(0.5f)};
const ParamInfo kCoarse{"coarse", "Coarse", -48.0f, 127.0f, 0.0f, Unit::Semitones, {}, Curve::core(-48.0f, 43.2f)};
const ParamInfo kCut{"cut", "Cut", -36.0f, 144.0f, 0.0f, Unit::Semitones, {}, Curve::core(16.0f, 136.0f)};
const ParamInfo kCurvedChoice{"model", "Model", 0.0f, 3.0f, 0.0f, Unit::Choice, kOpts, Curve::middle(0.5f)};
const ParamInfo* const kCurved[] = {&kTime, &kFader, &kRate, &kShift, &kUneven, &kCoarse, &kCut};
}

TEST_CASE("every curve: ends exact, outside clamped, a slot that is not a number gives min") {
  for (const ParamInfo* p : kCurved) {
    CAPTURE(std::string(p->id));
    CHECK(param_from_slot(*p, 0.0f) == p->min);
    CHECK(param_from_slot(*p, 1.0f) == p->max);
    CHECK(param_from_slot(*p, -3.0f) == p->min);
    CHECK(param_from_slot(*p, 7.0f) == p->max);
    CHECK(param_from_slot(*p, std::nanf("")) == p->min);
    CHECK(slot_from_param(*p, p->min) == 0.0f);
    CHECK(slot_from_param(*p, p->max) == 1.0f);
    CHECK(slot_from_param(*p, p->min - 1.0f) == 0.0f);
    CHECK(slot_from_param(*p, p->max + 1.0f) == 1.0f);
    CHECK(slot_from_param(*p, std::nanf("")) == 0.0f);
  }
}

TEST_CASE("every curve: strictly rising over 20001 positions, value to knob and back") {
  for (const ParamInfo* p : kCurved) {
    CAPTURE(std::string(p->id));
    float last = p->min;
    int flat = 0;
    double worst = 0.0;
    for (int i = 1; i <= 20000; ++i) {
      const float v = param_from_slot(*p, float(i) / 20000.0f);
      if (!(v > last)) ++flat;
      last = v;
      const double back = double(param_from_slot(*p, slot_from_param(*p, v)));
      worst = std::max(worst, std::fabs(back - double(v)) / std::max(std::fabs(double(v)), 1e-4 * double(p->max - p->min)));
    }
    CHECK(flat == 0);
    CHECK(worst < 1e-4);
  }
}

TEST_CASE("middle: the named value is at the middle of the knob, also as a fader") {
  CHECK(param_from_slot(kTime, 0.5f) == doctest::Approx(0.3f));
  CHECK(param_from_slot(kFader, 0.5f) == doctest::Approx(-12.0f));
  CHECK(slot_from_param(kFader, 0.0f) > 0.7f);
}

TEST_CASE("logarithmic: equal steps are equal ratios") {
  CHECK(param_from_slot(kRate, 0.5f) == doctest::Approx(1.0f));
  CHECK(param_from_slot(kRate, 0.25f) == doctest::Approx(0.1f));
  CHECK(param_from_slot(kRate, 0.75f) == doctest::Approx(10.0f));
}

TEST_CASE("two-sided: zero exactly in the middle, both sides open the same way") {
  for (const ParamInfo* p : {&kShift, &kUneven}) {
    CHECK(param_from_slot(*p, 0.5f) == 0.0f);
    CHECK(slot_from_param(*p, 0.0f) == 0.5f);
  }
  CHECK(param_from_slot(kShift, 0.75f) == doctest::Approx(60.0f));
  CHECK(param_from_slot(kShift, 0.25f) == doctest::Approx(-60.0f));
  CHECK(param_from_slot(kUneven, 0.75f) == doctest::Approx(0.5f));
  CHECK(param_from_slot(kUneven, 0.25f) == doctest::Approx(-0.5f));
}

TEST_CASE("core: linear in semitones inside, five hundredths of the travel for each end outside") {
  CHECK(param_from_slot(kCoarse, 0.5f) == doctest::Approx(0.0f).epsilon(1e-6));
  CHECK(std::fabs(param_from_slot(kCoarse, 0.5f)) < 1e-5f);
  CHECK(param_from_slot(kCoarse, 0.25f) == doctest::Approx(-24.0f));
  CHECK(param_from_slot(kCoarse, 0.75f) == doctest::Approx(24.0f));
  CHECK(param_from_slot(kCoarse, 0.95f) == doctest::Approx(43.2f));
  CHECK(param_from_slot(kCut, 0.05f) == doctest::Approx(16.0f));
  CHECK(param_from_slot(kCut, 0.5f) == doctest::Approx(76.0f));
  CHECK(param_from_slot(kCut, 0.95f) == doctest::Approx(136.0f));
}

TEST_CASE("a map in display units puts every value at the same place") {
  const ParamInfo fine{"fine", "Fine", -1.0f, 1.0f, 0.0f, Unit::Semitones, {}, Curve::two_sided(0.2f)};
  const CurveMap cents(-100.0, 100.0, fine.curve.scaled(100.0));
  for (float s : {0.0f, 0.1f, 0.25f, 0.5f, 0.6f, 0.9f, 1.0f})
    CHECK(cents.value(double(s)) == doctest::Approx(100.0 * double(param_from_slot(fine, s))));
}

TEST_CASE("a slot that comes from a stored value gives that stored value back") {
  for (const ParamInfo* p : kCurved)
    for (double stored : {0.3, 1.0, 2.7}) {
      const float slot = slot_from_param(*p, float(stored));
      CHECK(stored_or_from_slot(*p, stored, slot) == stored);
      CHECK(stored_or_from_slot(*p, stored, 0.9f) == double(param_from_slot(*p, 0.9f)));
    }
}

TEST_CASE("a slot that is not a number leaves the stored value alone") {
  for (const ParamInfo* p : kCurved)
    CHECK(stored_or_from_slot(*p, 1.0, std::numeric_limits<float>::quiet_NaN()) == 1.0);
}

TEST_CASE("a core that does not fit its range falls back to linear") {
  const float nan = std::numeric_limits<float>::quiet_NaN();
  for (const Curve& wrong : {Curve::core(5.0f, 5.0f), Curve::core(8.0f, 2.0f), Curve::core(-2.0f, 8.0f),
                             Curve::core(2.0f, 12.0f), Curve::core(nan, 8.0f), Curve::core(2.0f, nan)}) {
    const CurveMap map(0.0, 10.0, wrong);
    for (double s : {0.0, 0.1, 0.5, 0.95, 1.0}) {
      CHECK(map.value(s) == doctest::Approx(10.0 * s));
      CHECK(map.slot(10.0 * s) == doctest::Approx(s));
    }
  }
}

TEST_CASE("a Choice ignores the curve") {
  for (float s : {0.0f, 0.2f, 0.4f, 0.5f, 0.7f, 1.0f})
    CHECK(param_from_slot(kCurvedChoice, s) == param_from_slot(kChoice, s));
  CHECK(slot_from_param(kCurvedChoice, 2.0f) == slot_from_param(kChoice, 2.0f));
}
