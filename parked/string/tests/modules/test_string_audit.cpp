// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <pmo/analyze/measure.h>
#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <vector>

#include "module_checks.h"
#include "string/string.h"
#include "string_solve.h"
#include "support/parallel.h"

using namespace pmot::module_checks;
using pmo::string::String;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr double kPi = 3.14159265358979323846264338327950288;

struct Settings {
  double f0 = 220.0;
  float decay = 2.0f;
  float brightness = 100.0f;
  float position = 0.5f;
  int ends = 0;
  float dispersion = 0.0f;
  float glide = 0.0f;
};

float note_for_hz(double hz) { return float(69.0 + 12.0 * std::log2(hz / 440.0)); }
double cents(double measured, double expected) { return 1200.0 * std::log2(measured / expected); }

LaneSignals constant(int lanes, int frames, float value) {
  return LaneSignals(size_t(lanes), std::vector<float>(size_t(frames), value));
}

LaneSignals impulse(int lanes, int frames, float amplitude = 1.0f, int period = 0) {
  LaneSignals input(size_t(lanes), std::vector<float>(size_t(frames), 0.0f));
  for (int lane = 0; lane < lanes; ++lane) {
    if (period == 0) {
      input[size_t(lane)][0] = amplitude;
    } else {
      for (int i = 0; i < frames; i += period)
        input[size_t(lane)][size_t(i)] = ((i / period) & 1) ? -amplitude : amplitude;
    }
  }
  return input;
}

template <class M = String>
RigResult run_string(const Settings& spec, int frames, const LaneSignals& input,
                     float sample_rate = 48000.0f) {
  ModuleRig rig = ModuleRig::of<M>(
      RigConfig{.lanes = 1, .block = 16, .sample_rate = sample_rate, .seed = 35});
  rig.set_inlet(String::kIn, input);
  rig.set_param(String::kPitch, constant(1, frames, note_for_hz(spec.f0)));
  rig.set_param(String::kDecay, constant(1, frames, spec.decay));
  rig.set_param(String::kBrightness, constant(1, frames, spec.brightness));
  rig.set_param(String::kPosition, constant(1, frames, spec.position));
  rig.set_param(String::kEnds, constant(1, frames, float(spec.ends)));
  rig.set_param(String::kDispersion, constant(1, frames, spec.dispersion));
  rig.set_param(String::kTensionGlide, constant(1, frames, spec.glide));
  return rig.run(frames);
}

const pmo::analyze::Peak* nearest_peak(const std::vector<pmo::analyze::Peak>& peaks, double hz) {
  const pmo::analyze::Peak* best = nullptr;
  for (const auto& peak : peaks)
    if (!best || std::abs(peak.freq_hz - hz) < std::abs(best->freq_hz - hz)) best = &peak;
  return best;
}

std::vector<pmo::analyze::Peak> peaks_of(const std::vector<float>& x, double sample_rate) {
  pmo::analyze::PeakOptions options;
  options.min_level_db = -100.0;
  options.max_peaks = 256;
  options.measure_t60 = true;
  return pmo::analyze::find_peaks(x, sample_rate, options);
}

double projected_f0(const std::vector<float>& x, double sample_rate, double expected) {
  const int window = std::min(8192, int(x.size()));
  double best = 0.0;
  double best_frequency = 0.0;
  for (double f = expected * 0.98; f <= expected * 1.02; f += expected * 0.00005) {
    double re = 0.0;
    double im = 0.0;
    for (int i = 0; i < window; ++i) {
      const double phase = 2.0 * kPi * f * double(i) / sample_rate;
      re += double(x[size_t(i)]) * std::cos(phase);
      im -= double(x[size_t(i)]) * std::sin(phase);
    }
    const double amplitude = re * re + im * im;
    if (amplitude > best) {
      best = amplitude;
      best_frequency = f;
    }
  }
  return best_frequency;
}

double nearest_f0(const std::vector<float>& x, double sample_rate, double expected) {
  const auto peaks = peaks_of(x, sample_rate);
  const auto* peak = nearest_peak(peaks, expected);
  REQUIRE(peak != nullptr);
  return peak->freq_hz;
}

double robust_f0(const std::vector<float>& x, double sample_rate, double expected) {
  const double projected = projected_f0(x, sample_rate, expected);
  if (projected > 0.0) return projected;
  return nearest_f0(x, sample_rate, expected);
}

double projected_t60(const std::vector<float>& x, double sample_rate, double frequency) {
  const int window = std::max(8, int(std::lround(8.0 * sample_rate / frequency)));
  const int step = std::max(1, window / 2);
  std::vector<double> times;
  std::vector<double> levels;
  for (size_t start = 0; start + size_t(window) <= x.size(); start += size_t(step)) {
    double re = 0.0;
    double im = 0.0;
    double weight = 0.0;
    for (int i = 0; i < window; ++i) {
      const double taper = 0.5 - 0.5 * std::cos(2.0 * kPi * (double(i) + 0.5) / double(window));
      const double phase = 2.0 * kPi * frequency * double(start + size_t(i)) / sample_rate;
      const double value = taper * double(x[start + size_t(i)]);
      re += value * std::cos(phase);
      im -= value * std::sin(phase);
      weight += taper;
    }
    times.push_back((double(start) + 0.5 * double(window)) / sample_rate);
    levels.push_back(20.0 * std::log10(std::max(2.0 * std::sqrt(re * re + im * im) / weight,
                                                1.0e-30)));
  }
  const double top = *std::max_element(levels.begin(), levels.end());
  double st = 0.0;
  double sy = 0.0;
  double stt = 0.0;
  double sty = 0.0;
  int used = 0;
  for (size_t i = 0; i < times.size(); ++i) {
    if (levels[i] < top - 30.0) continue;
    st += times[i];
    sy += levels[i];
    stt += times[i] * times[i];
    sty += times[i] * levels[i];
    ++used;
  }
  REQUIRE(used >= 3);
  const double slope = (double(used) * sty - st * sy) / (double(used) * stt - st * st);
  REQUIRE(slope < 0.0);
  return -60.0 / slope;
}

pmot::string_solve::Loop solve_still(const Settings& spec) {
  pmot::string_solve::Still still;
  still.f0 = spec.f0;
  still.decay = double(spec.decay);
  still.brightness = double(spec.brightness);
  still.position = double(spec.position);
  still.open = spec.ends != 0;
  still.dispersion = double(spec.dispersion);
  return pmot::string_solve::solve(still);
}

}

TEST_CASE("string audit: Modes 2 to 12 match the exact loop solve and Mode 10 leaves harmonic 10") {
  std::array<double, 13> seeds = {};
  for (int mode = 1; mode <= 12; ++mode) seeds[size_t(mode)] = 220.0 * double(mode);
  double reached = 0.0;
  for (float dispersion : {0.0f, 0.1f, 0.25f, 0.5f, 0.75f, 1.0f}) {
    Settings spec;
    spec.decay = 4.0f;
    spec.dispersion = dispersion;
    constexpr int kFrames = 4 * 48000;
    const RigResult result = run_string(spec, kFrames, impulse(1, kFrames));
    const auto& x = result.outlets[size_t(String::kLeft)][0];
    const auto measured = peaks_of(x, 48000.0);
    const auto* measured_fundamental = nearest_peak(measured, spec.f0);
    REQUIRE(measured_fundamental != nullptr);
    while (reached < double(dispersion)) {
      reached = std::min(double(dispersion), reached + 0.001);
      Settings step = spec;
      step.dispersion = float(reached);
      const auto loop = solve_still(step);
      for (int mode = 1; mode <= 12; ++mode)
        seeds[size_t(mode)] = loop.mode_hz(seeds[size_t(mode)]);
    }
    const double exact_fundamental = seeds[1];
    for (int mode = 2; mode <= 12; ++mode) {
      const double exact = seeds[size_t(mode)];
      const double expected = measured_fundamental->freq_hz * (exact / exact_fundamental);
      const auto* peak = nearest_peak(measured, expected);
      REQUIRE(peak != nullptr);
      const double error = std::abs(cents(peak->freq_hz, expected));
      CAPTURE(dispersion);
      CAPTURE(mode);
      CAPTURE(expected);
      CAPTURE(peak->freq_hz);
      CAPTURE(error);
      CHECK(error <= 3.0);
    }
    if (dispersion >= 0.1f) {
      const double tenth_ratio = seeds[size_t(10)] / exact_fundamental;
      CAPTURE(dispersion);
      CAPTURE(tenth_ratio);
      CHECK(std::abs(cents(tenth_ratio, 10.0)) >= 50.0);
    }
  }
}

TEST_CASE("string audit: Dispersion tuning is within three cents for both Ends") {
  struct Task {
    float fs = 48000.0f;
    Settings spec;
    double error = 0.0;
  };
  std::vector<Task> tasks;
  for (float fs : {48000.0f, 96000.0f}) {
    for (int ends : {0, 1}) {
      for (double f0 : {41.2034, 55.0, 110.0, 220.0, 440.0, 880.0}) {
        for (float dispersion : {0.0f, 0.001f, 0.004f, 0.01f, 0.05f, 0.1f, 0.25f, 0.5f, 0.75f, 1.0f}) {
          Settings spec;
          spec.f0 = f0;
          spec.brightness = 10.0f;
          spec.ends = ends;
          spec.dispersion = dispersion;
          tasks.push_back({fs, spec, 0.0});
        }
      }
    }
  }
  pmot::parallel_for(int(tasks.size()), [&](int i) {
    Task& task = tasks[size_t(i)];
    const int frames = int(task.fs);
    const RigResult result = run_string(task.spec, frames, impulse(1, frames), task.fs);
    const double f0 = task.spec.f0;
    task.error =
        std::abs(cents(nearest_f0(result.outlets[size_t(String::kLeft)][0], task.fs, f0), f0));
  });
  double worst = 0.0;
  for (const Task& task : tasks) {
    CAPTURE(task.fs);
    CAPTURE(task.spec.ends);
    CAPTURE(task.spec.f0);
    CAPTURE(task.spec.dispersion);
    CAPTURE(task.error);
    CHECK(task.error <= 3.0);
    worst = std::max(worst, task.error);
  }
  std::printf("TUNING_DISPERSION worst_cents=%.6f\n", worst);
}

TEST_CASE("string audit: delay splitting gives the shortfall to the other segment") {
  const auto short_a = pmo::string::split_loop_delay(3.0f, 0.02f, 100.0f);
  CHECK(short_a.a == doctest::Approx(1.0));
  CHECK(short_a.b == doctest::Approx(2.0));
  const auto short_b = pmo::string::split_loop_delay(3.0f, 0.98f, 100.0f);
  CHECK(short_b.a == doctest::Approx(2.0));
  CHECK(short_b.b == doctest::Approx(1.0));
  const auto ordinary = pmo::string::split_loop_delay(100.0f, 0.25f, 100.0f);
  CHECK(ordinary.a == doctest::Approx(25.0));
  CHECK(ordinary.b == doctest::Approx(75.0));
}

TEST_CASE("string audit: Position and bends conserve the total loop delay") {
  for (int ends : {0, 1}) {
    for (float position : {0.02f, 0.05f, 0.18f, 0.25f, 0.5f}) {
      Settings spec;
      spec.f0 = 220.0;
      spec.brightness = 100.0f;
      spec.position = position;
      spec.ends = ends;
      constexpr int kFrames = 48000;
      const RigResult result = run_string(spec, kFrames, impulse(1, kFrames));
      const double measured =
          robust_f0(result.outlets[size_t(String::kLeft)][0], 48000.0, spec.f0);
      CAPTURE(ends);
      CAPTURE(position);
      CAPTURE(measured);
      CHECK(std::abs(cents(measured, spec.f0)) <= 2.0);
    }
  }
}

TEST_CASE("string audit: Tension Glide release tracks the string decay, three times off fails") {
  Settings spec;
  spec.f0 = 440.0;
  spec.decay = 0.2f;
  spec.brightness = 100.0f;
  spec.glide = 1.0f;
  constexpr int kFrames = 24000;
  const RigResult result = run_string(spec, kFrames, impulse(1, kFrames));
  const auto& x = result.outlets[size_t(String::kLeft)][0];
  const size_t starts[2] = {2880, 7680};
  double offsets[2] = {0.0, 0.0};
  for (int w = 0; w < 2; ++w) {
    const size_t begin = starts[size_t(w)];
    const std::vector<float> window(x.begin() + long(begin), x.begin() + long(begin + 2048));
    const double hz = projected_f0(window, 48000.0, spec.f0);
    REQUIRE(hz > 0.0);
    offsets[size_t(w)] = std::abs(cents(hz, spec.f0));
    CAPTURE(begin);
    CAPTURE(hz);
    CAPTURE(offsets[size_t(w)]);
  }
  CHECK(offsets[0] > 1.0);
  CHECK(offsets[0] <= 100.0);
  CHECK(offsets[1] / offsets[0] >= 0.06);
  CHECK(offsets[1] / offsets[0] <= 0.3);
  std::printf("GLIDE_RELEASE ratio=%.6f offsets=%.6f,%.6f\n",
              offsets[1] / offsets[0], offsets[0], offsets[1]);
}

TEST_CASE("string audit: Tension Glide follows the string level and starts below 100 cents") {
  Settings spec;
  spec.decay = 60.0f;
  spec.brightness = 100.0f;
  spec.glide = 1.0f;
  constexpr int kFrames = 10 * 48000;
  const RigResult result = run_string(spec, kFrames, impulse(1, kFrames));
  const auto& x = result.outlets[size_t(String::kLeft)][0];
  const double start = cents(nearest_f0(std::vector<float>(x.begin(), x.begin() + 8192),
                                        48000.0, spec.f0), spec.f0);
  const double late = cents(nearest_f0(std::vector<float>(x.begin() + 48000, x.begin() + 56192),
                                       48000.0, spec.f0), spec.f0);
  CAPTURE(start);
  CAPTURE(late);
  CHECK(start > 0.0);
  CHECK(start <= 100.0);
  CHECK(late > 1.0);
  CHECK(late < start);
  std::printf("GLIDE_LEVEL start_cents=%.6f late_cents=%.6f\n", start, late);
}

TEST_CASE("string audit: high Pitch T60 meets the real bounds at both Ends") {
  for (int ends : {0, 1}) {
    for (float brightness : {30.0f, 100.0f}) {
      for (double f0 : {1760.0, 3520.0}) {
        Settings spec;
        spec.f0 = f0;
        spec.decay = 0.5f;
        spec.brightness = brightness;
        spec.ends = ends;
        constexpr int kFrames = 2 * 48000;
        const RigResult result = run_string(spec, kFrames, impulse(1, kFrames));
        const auto& x = result.outlets[size_t(String::kLeft)][0];
        const double measured = projected_t60(x, 48000.0, f0);
        CAPTURE(ends);
        CAPTURE(brightness);
        CAPTURE(f0);
        CAPTURE(measured);
        std::printf("T60_HIGH ends=%d brightness=%.0f f0=%.0f t60=%.9f\n",
                    ends, double(brightness), f0, measured);
        if (f0 == 1760.0)
          CHECK(std::abs(measured - 0.5) <= 0.05);
        else
          CHECK(measured >= 0.25);
        CHECK(measured <= 0.525);
      }
    }
  }
}

TEST_CASE("string audit: reset clears the dispersion buffer") {
  for (float dispersion : {0.5f, 1.0f}) {
    Settings spec;
    spec.dispersion = dispersion;
    constexpr int kFrames = 48000;
    const RigResult before = run_string(spec, kFrames, impulse(1, kFrames));
    ModuleRig reset_rig = ModuleRig::of<String>(
        RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f, .seed = 35});
    reset_rig.set_inlet(String::kIn, impulse(1, kFrames, 1.0f, 97));
    reset_rig.set_param(String::kPitch, constant(1, kFrames, note_for_hz(spec.f0)));
    reset_rig.set_param(String::kDecay, constant(1, kFrames, spec.decay));
    reset_rig.set_param(String::kBrightness, constant(1, kFrames, spec.brightness));
    reset_rig.set_param(String::kPosition, constant(1, kFrames, spec.position));
    reset_rig.set_param(String::kEnds, constant(1, kFrames, float(spec.ends)));
    reset_rig.set_param(String::kDispersion, constant(1, kFrames, dispersion));
    reset_rig.set_param(String::kTensionGlide, constant(1, kFrames, 0.0f));
    (void)reset_rig.run(kFrames / 2);
    reset_rig.set_inlet(String::kIn, impulse(1, kFrames));
    const RigResult after = reset_rig.run(kFrames);
    require_bit_exact(before.outlets[size_t(String::kLeft)],
                      after.outlets[size_t(String::kLeft)]);
  }
}

TEST_CASE("string audit: Tension Glide is bit-identical at block 1 and 64") {
  Settings spec;
  spec.glide = 0.73f;
  constexpr int kFrames = 48000;
  LaneSignals glide_signal = constant(1, kFrames, spec.glide);
  for (int variant = 0; variant < 2; ++variant) {
    if (variant == 1) {
      for (int i = 0; i < kFrames; ++i)
        glide_signal[0][size_t(i)] =
            float(0.5 + 0.5 * std::sin(2.0 * kPi * 113.0 * double(i) / 48000.0 + 0.9));
    }
    ModuleRig block_one = ModuleRig::of<String>(
        RigConfig{.lanes = 1, .block = 1, .sample_rate = 48000.0f, .seed = 35});
    ModuleRig block_64 = ModuleRig::of<String>(
        RigConfig{.lanes = 1, .block = 64, .sample_rate = 48000.0f, .seed = 35});
    for (auto* rig : {&block_one, &block_64}) {
      rig->set_inlet(String::kIn, impulse(1, kFrames));
      rig->set_param(String::kPitch, constant(1, kFrames, note_for_hz(spec.f0)));
      rig->set_param(String::kDecay, constant(1, kFrames, spec.decay));
      rig->set_param(String::kBrightness, constant(1, kFrames, spec.brightness));
      rig->set_param(String::kPosition, constant(1, kFrames, spec.position));
      rig->set_param(String::kEnds, constant(1, kFrames, float(spec.ends)));
      rig->set_param(String::kDispersion, constant(1, kFrames, 0.0f));
      rig->set_param(String::kTensionGlide, glide_signal);
    }
    const RigResult one = block_one.run(kFrames);
    const RigResult many = block_64.run(kFrames);
    CAPTURE(variant);
    require_bit_exact(one.outlets[size_t(String::kLeft)], many.outlets[size_t(String::kLeft)]);
  }
}
