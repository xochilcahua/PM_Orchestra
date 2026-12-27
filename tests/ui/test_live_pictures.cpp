// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <graphics/meter_view.h>
#include <graphics/scope_view.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <numbers>
#include <span>
#include <vector>

using namespace pmo::ui;

namespace {

constexpr double kRate = 48000.0;
constexpr uint32_t kMaxWindow = 65536u - 256u;
constexpr float kNan = std::numeric_limits<float>::quiet_NaN();
constexpr float kInf = std::numeric_limits<float>::infinity();

bool finite_bits(float x) {
  uint32_t bits = 0;
  std::memcpy(&bits, &x, sizeof(bits));
  return (bits & 0x7F800000u) != 0x7F800000u;
}

std::vector<float> step_at(size_t size, size_t index, float before, float after) {
  std::vector<float> samples(size, before);
  for (size_t i = index; i < size; ++i) samples[i] = after;
  return samples;
}

std::vector<float> sine_rising_at(size_t size, size_t crossing, double period) {
  std::vector<float> samples(size);
  for (size_t i = 0; i < size; ++i) {
    const double t = double(i) - double(crossing) + 0.5;
    samples[i] = float(std::sin(2.0 * std::numbers::pi * t / period));
  }
  return samples;
}

ScopeWindow choose(const std::vector<float>& samples, ScopeTrigger trigger, float level,
                   uint32_t window = 960u) {
  return scope_choose_window(std::span<const float>(samples), window, trigger, level, kRate);
}

void check_triggered_at(const ScopeWindow& w, size_t crossing) {
  CHECK(w.triggered);
  CHECK(w.count == 960u);
  CHECK(w.trigger_offset == 96u);
  CHECK(w.start == crossing - 96u);
}

void check_free(const ScopeWindow& w, size_t size) {
  CHECK_FALSE(w.triggered);
  CHECK(w.count == 960u);
  CHECK(w.start == size - 960u);
}

std::vector<ScopeColumn> columns(const std::vector<float>& window, float scale, int width,
                                 bool& has_bad) {
  std::vector<ScopeColumn> out;
  scope_build_columns(std::span<const float>(window), scale, width, out, has_bad);
  return out;
}

void check_columns_clean(const std::vector<ScopeColumn>& out) {
  for (const ScopeColumn& c : out) {
    CHECK(finite_bits(c.y_min));
    CHECK(finite_bits(c.y_max));
    if (!c.has_value) continue;
    CHECK(c.y_min >= 0.0f);
    CHECK(c.y_max <= 1.0f);
    CHECK(c.y_min <= c.y_max);
  }
}

}

TEST_CASE("scope window width follows time and rate within both limits") {
  CHECK(scope_window_frames(0.02, 48000.0, kMaxWindow) == 960u);
  CHECK(scope_window_frames(0.001, 48000.0, kMaxWindow) == 48u);
  CHECK(scope_window_frames(1.0, 48000.0, kMaxWindow) == 48000u);
  CHECK(scope_window_frames(0.001, 44100.0, kMaxWindow) == 44u);
  CHECK(scope_window_frames(0.0015, 44100.0, kMaxWindow) == 66u);
  CHECK(scope_window_frames(1.0, 96000.0, kMaxWindow) == 65280u);
  CHECK(scope_window_frames(1.0, 192000.0, kMaxWindow) == 65280u);
  CHECK(scope_window_frames(0.000001, 48000.0, kMaxWindow) == 1u);
  CHECK(scope_window_frames(0.0, 48000.0, kMaxWindow) == 1u);
}

TEST_CASE("scope pre-trigger is a tenth of the window rounded down") {
  CHECK(scope_pre_trigger_frames(960u) == 96u);
  CHECK(scope_pre_trigger_frames(48u) == 4u);
  CHECK(scope_pre_trigger_frames(65280u) == 6528u);
  CHECK(scope_pre_trigger_frames(19u) == 1u);
  CHECK(scope_pre_trigger_frames(1u) == 0u);
}

TEST_CASE("scope free shows the newest window") {
  const auto samples = sine_rising_at(10000, 500, 1000.0);
  check_free(choose(samples, ScopeTrigger::Free, 0.0f), 10000);
}

TEST_CASE("scope rise and auto place the latest rising crossing of a sine at ten percent") {
  const auto samples = sine_rising_at(10000, 500, 1000.0);
  check_triggered_at(choose(samples, ScopeTrigger::Rise, 0.0f), 8500);
  check_triggered_at(choose(samples, ScopeTrigger::Auto, 0.0f), 8500);
}

TEST_CASE("scope fall places the latest falling crossing of a sine at ten percent") {
  const auto samples = sine_rising_at(10000, 500, 1000.0);
  check_triggered_at(choose(samples, ScopeTrigger::Fall, 0.0f), 9000);
}

TEST_CASE("scope design cases for rise and fall steps") {
  check_triggered_at(choose(step_at(2000, 401, -0.1f, 0.1f), ScopeTrigger::Rise, 0.0f), 401);
  check_triggered_at(choose(step_at(2000, 501, 0.3f, 0.1f), ScopeTrigger::Fall, 0.2f), 501);
}

TEST_CASE("scope exact equality with the level") {
  std::vector<float> rise = step_at(2000, 401, 0.5f, 0.6f);
  check_triggered_at(choose(rise, ScopeTrigger::Rise, 0.5f), 401);
  CHECK_FALSE(choose(step_at(2000, 401, 0.4f, 0.5f), ScopeTrigger::Rise, 0.5f).triggered);
  std::vector<float> fall = step_at(2000, 401, 0.5f, 0.4f);
  check_triggered_at(choose(fall, ScopeTrigger::Fall, 0.5f), 401);
  CHECK_FALSE(choose(step_at(2000, 401, 0.6f, 0.5f), ScopeTrigger::Fall, 0.5f).triggered);
}

TEST_CASE("scope ignores a crossing made of non-finite samples") {
  auto samples = step_at(2000, 401, -0.1f, 0.1f);
  samples[400] = kNan;
  CHECK_FALSE(choose(samples, ScopeTrigger::Rise, 0.0f).triggered);
  samples[400] = -kInf;
  CHECK_FALSE(choose(samples, ScopeTrigger::Rise, 0.0f).triggered);
}

TEST_CASE("scope without any crossing") {
  const std::vector<float> dc(20000, 0.5f);
  check_free(choose(dc, ScopeTrigger::Auto, 0.0f), 20000);
  const ScopeWindow rise = choose(dc, ScopeTrigger::Rise, 0.0f);
  CHECK_FALSE(rise.triggered);
  CHECK(rise.count == 960u);
  const ScopeWindow fall = choose(dc, ScopeTrigger::Fall, 0.0f);
  CHECK_FALSE(fall.triggered);
  CHECK(fall.count == 960u);
}

TEST_CASE("scope auto looks back a tenth of a second or two windows") {
  const auto recent = step_at(20000, 16000, -0.1f, 0.1f);
  check_triggered_at(choose(recent, ScopeTrigger::Auto, 0.0f), 16000);
  const auto old = step_at(20000, 14000, -0.1f, 0.1f);
  check_free(choose(old, ScopeTrigger::Auto, 0.0f), 20000);
  check_triggered_at(choose(old, ScopeTrigger::Rise, 0.0f), 14000);
  const ScopeWindow wide =
      choose(step_at(20000, 11000, -0.1f, 0.1f), ScopeTrigger::Auto, 0.0f, 4800u);
  CHECK(wide.triggered);
  CHECK(wide.start == 10520u);
  CHECK(wide.count == 4800u);
}

TEST_CASE("scope with fewer samples than a window") {
  const std::vector<float> samples(100, 0.25f);
  const ScopeWindow free_run = choose(samples, ScopeTrigger::Free, 0.0f);
  CHECK(free_run.start == 0u);
  CHECK(free_run.count == 100u);
  for (ScopeTrigger t : {ScopeTrigger::Rise, ScopeTrigger::Fall, ScopeTrigger::Auto}) {
    const ScopeWindow w = choose(samples, t, 0.0f);
    CHECK_FALSE(w.triggered);
    CHECK(w.count == 100u);
    CHECK(w.start == 0u);
  }
}

TEST_CASE("scope with empty input") {
  const std::vector<float> none;
  for (ScopeTrigger t :
       {ScopeTrigger::Free, ScopeTrigger::Rise, ScopeTrigger::Fall, ScopeTrigger::Auto}) {
    const ScopeWindow w = choose(none, t, 0.0f);
    CHECK_FALSE(w.triggered);
    CHECK(w.count == 0u);
  }
  bool has_bad = true;
  const auto out = columns(none, 1.0f, 200, has_bad);
  CHECK_FALSE(has_bad);
  for (const ScopeColumn& c : out) CHECK_FALSE(c.has_value);
}

TEST_CASE("scope keeps a single-sample peak visible") {
  for (float peak : {1.0f, -1.0f}) {
    std::vector<float> window(48000, 0.0f);
    window[12345] = peak;
    bool has_bad = false;
    const auto out = columns(window, 1.0f, 200, has_bad);
    REQUIRE(out.size() == 200u);
    int showing = 0;
    for (const ScopeColumn& c : out) {
      CHECK(c.has_value);
      if ((peak > 0.0f ? c.y_max : c.y_min) == (peak > 0.0f ? 1.0f : 0.0f)) ++showing;
    }
    CHECK(showing == 1);
  }
}

TEST_CASE("scope with fewer samples than pixels keeps every sample") {
  std::vector<float> window(10);
  for (size_t i = 0; i < window.size(); ++i) window[i] = 0.1f * float(i);
  bool has_bad = false;
  const auto out = columns(window, 1.0f, 200, has_bad);
  std::vector<float> shown;
  for (const ScopeColumn& c : out)
    if (c.has_value) {
      CHECK(c.y_min == c.y_max);
      shown.push_back(c.y_min);
    }
  REQUIRE(shown.size() == 10u);
  for (size_t i = 0; i < shown.size(); ++i)
    CHECK(shown[i] == doctest::Approx(0.5 + 0.05 * double(i)));
}

TEST_CASE("scope widths one and zero") {
  bool has_bad = false;
  const auto one = columns({0.5f, -1.0f, 0.25f}, 1.0f, 1, has_bad);
  REQUIRE(one.size() == 1u);
  CHECK(one[0].y_min == doctest::Approx(0.0));
  CHECK(one[0].y_max == doctest::Approx(0.75));
  CHECK(columns({0.5f, -1.0f}, 1.0f, 0, has_bad).empty());
}

TEST_CASE("scope flags non-finite samples and never outputs them") {
  bool has_bad = false;
  const auto out = columns({0.5f, kNan, kInf, -kInf, -0.5f}, 1.0f, 1, has_bad);
  CHECK(has_bad);
  REQUIRE(out.size() == 1u);
  CHECK(out[0].has_bad);
  CHECK(out[0].y_min == doctest::Approx(0.25));
  CHECK(out[0].y_max == doctest::Approx(0.75));
  check_columns_clean(out);
  const auto all_bad = columns({kNan, kInf}, 1.0f, 1, has_bad);
  REQUIRE(all_bad.size() == 1u);
  CHECK(all_bad[0].has_bad);
  CHECK_FALSE(all_bad[0].has_value);
  check_columns_clean(all_bad);
}

TEST_CASE("scope vertical scale and clamping") {
  CHECK(scope_normalize_y(1.0f, 2.0f) == doctest::Approx(0.75));
  CHECK(scope_normalize_y(5.0f, 1.0f) == 1.0f);
  CHECK(scope_normalize_y(-5.0f, 1.0f) == 0.0f);
  bool has_bad = false;
  const auto out = columns({50.0f, -50.0f}, 1.0f, 1, has_bad);
  REQUIRE(out.size() == 1u);
  CHECK(out[0].y_min == 0.0f);
  CHECK(out[0].y_max == 1.0f);
  CHECK_FALSE(has_bad);
}

TEST_CASE("meter bar in dB") {
  CHECK(meter_bar_fraction(0.0f, MeterScale::Db) == 0.0f);
  CHECK(meter_bar_fraction(0.001f, MeterScale::Db) == doctest::Approx(0.0).epsilon(0.0001));
  CHECK(meter_bar_fraction(0.0316228f, MeterScale::Db) == doctest::Approx(30.0 / 66.0));
  CHECK(meter_bar_fraction(1.0f, MeterScale::Db) == doctest::Approx(60.0 / 66.0));
  CHECK(meter_bar_fraction(-1.0f, MeterScale::Db) == doctest::Approx(60.0 / 66.0));
  CHECK(meter_bar_fraction(1.9952623f, MeterScale::Db) == doctest::Approx(1.0));
  CHECK(meter_bar_fraction(8.0f, MeterScale::Db) == 1.0f);
  CHECK(meter_bar_fraction(kNan, MeterScale::Db) == 0.0f);
}

TEST_CASE("meter bar plain") {
  CHECK(meter_bar_fraction(0.0f, MeterScale::Plain) == 0.0f);
  CHECK(meter_bar_fraction(0.5f, MeterScale::Plain) == 0.5f);
  CHECK(meter_bar_fraction(-0.5f, MeterScale::Plain) == 0.5f);
  CHECK(meter_bar_fraction(2.0f, MeterScale::Plain) == 1.0f);
  CHECK(meter_bar_fraction(kNan, MeterScale::Plain) == 0.0f);
}

TEST_CASE("meter dB text") {
  CHECK(meter_format_level(1.0f, MeterScale::Db) == "0.0 dB");
  CHECK(meter_format_level(0.5f, MeterScale::Db) == "-6.0 dB");
  CHECK(meter_format_level(0.70710678f, MeterScale::Db) == "-3.0 dB");
  CHECK(meter_format_level(2.0f, MeterScale::Db) == "6.0 dB");
  CHECK(meter_format_level(0.000002f, MeterScale::Db) == "-114.0 dB");
  CHECK(meter_format_level(0.0000005f, MeterScale::Db) == "-INF");
  CHECK(meter_format_level(0.0f, MeterScale::Db) == "-INF");
}

TEST_CASE("meter plain text has four decimals") {
  CHECK(meter_format_level(1.0f, MeterScale::Plain) == "1.0000");
  CHECK(meter_format_level(0.70710678f, MeterScale::Plain) == "0.7071");
  CHECK(meter_format_level(2.0f, MeterScale::Plain) == "2.0000");
  CHECK(meter_format_value(-0.5f) == "-0.5000");
  CHECK(meter_format_value(0.0f) == "0.0000");
}

TEST_CASE("meter clips only above full scale") {
  CHECK_FALSE(meter_is_clipping(0.0f));
  CHECK_FALSE(meter_is_clipping(1.0f));
  CHECK(meter_is_clipping(std::nextafter(1.0f, 2.0f)));
  CHECK(meter_is_clipping(2.0f));
}

TEST_CASE("meter holds a peak for its time and then falls") {
  MeterHoldState state;
  meter_update_hold(state, 0.8f, 1.0, 0.1, 0u);
  for (int i = 0; i < 5; ++i) meter_update_hold(state, 0.1f, 1.0, 0.1, 0u);
  CHECK(state.hold_peak == 0.8f);
  for (int i = 0; i < 6; ++i) meter_update_hold(state, 0.1f, 1.0, 0.1, 0u);
  CHECK(state.hold_peak == 0.1f);
}

TEST_CASE("meter hold timer restarts on an equal peak") {
  MeterHoldState state;
  meter_update_hold(state, 0.8f, 1.0, 0.1, 0u);
  meter_update_hold(state, 0.1f, 1.0, 0.9, 0u);
  meter_update_hold(state, 0.8f, 1.0, 0.05, 0u);
  meter_update_hold(state, 0.1f, 1.0, 0.9, 0u);
  CHECK(state.hold_peak == 0.8f);
  meter_update_hold(state, 0.1f, 1.0, 0.2, 0u);
  CHECK(state.hold_peak == 0.1f);
}

TEST_CASE("meter counts bad samples until reset") {
  MeterHoldState state;
  meter_update_hold(state, 0.8f, 1.0, 0.1, 2u);
  meter_update_hold(state, 0.1f, 1.0, 0.1, 1u);
  CHECK(state.bad_count == 3u);
  CHECK(state.hold_peak == 0.8f);
  meter_reset_hold(state, 0.1f);
  CHECK(state.hold_peak == 0.1f);
  CHECK(state.bad_count == 0u);
}
