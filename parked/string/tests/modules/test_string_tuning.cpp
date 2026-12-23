// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/analyze/measure.h>
#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdio>
#include <span>
#include <string>
#include <vector>

#include "module_checks.h"
#include "string/string.h"
#include "string_solve.h"
#include "support/parallel.h"

using namespace pmot::module_checks;
using pmo::f4;
using pmo::string::String;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr double kPi = 3.14159265358979323846264338327950288;

struct Spec {
  double f0 = 440.0;
  float decay = 2.0f;
  float brightness = 10.0f;
  float position = 0.5f;
  int ends = 0;
};

float note_for_hz(double hz) { return float(69.0 + 12.0 * std::log2(hz / 440.0)); }

double hz_for_note(float note) { return 440.0 * std::pow(2.0, (double(note) - 69.0) / 12.0); }

LaneSignals impulse(int lanes, int frames, int period = 0) {
  LaneSignals in(size_t(lanes), std::vector<float>(size_t(frames), 0.0f));
  for (int l = 0; l < lanes; ++l) {
    if (period == 0) {
      in[size_t(l)][0] = 1.0f;
    } else {
      for (int i = 0; i < frames; i += period)
        in[size_t(l)][size_t(i)] = ((i / period) & 1) ? -1.0f : 1.0f;
    }
  }
  return in;
}

template <class M = String>
RigResult run_string(const std::vector<Spec>& specs, float sample_rate, int frames,
                     const LaneSignals& input, int block = 16) {
  const int lanes = int(specs.size());
  ModuleRig rig = ModuleRig::of<M>(
      RigConfig{.lanes = lanes, .block = block, .sample_rate = sample_rate, .seed = 35});
  rig.set_inlet(String::kIn, input);
  LaneSignals pitch{size_t(lanes), std::vector<float>(size_t(frames))};
  LaneSignals decay{size_t(lanes), std::vector<float>(size_t(frames))};
  LaneSignals brightness{size_t(lanes), std::vector<float>(size_t(frames))};
  LaneSignals position{size_t(lanes), std::vector<float>(size_t(frames))};
  LaneSignals ends{size_t(lanes), std::vector<float>(size_t(frames))};
  for (int l = 0; l < lanes; ++l) {
    std::fill(pitch[size_t(l)].begin(), pitch[size_t(l)].end(), note_for_hz(specs[size_t(l)].f0));
    std::fill(decay[size_t(l)].begin(), decay[size_t(l)].end(), specs[size_t(l)].decay);
    std::fill(brightness[size_t(l)].begin(), brightness[size_t(l)].end(), specs[size_t(l)].brightness);
    std::fill(position[size_t(l)].begin(), position[size_t(l)].end(), specs[size_t(l)].position);
    std::fill(ends[size_t(l)].begin(), ends[size_t(l)].end(), float(specs[size_t(l)].ends));
  }
  rig.set_param(String::kPitch, pitch);
  rig.set_param(String::kDecay, decay);
  rig.set_param(String::kBrightness, brightness);
  rig.set_param(String::kPosition, position);
  rig.set_param(String::kEnds, ends);
  return rig.run(frames);
}

const pmo::analyze::Peak* nearest_peak(const std::vector<pmo::analyze::Peak>& peaks, double hz) {
  const pmo::analyze::Peak* best = nullptr;
  for (const auto& peak : peaks) {
    if (!best || std::abs(peak.freq_hz - hz) < std::abs(best->freq_hz - hz)) best = &peak;
  }
  return best;
}

double cents(double measured, double expected) {
  return 1200.0 * std::log2(measured / expected);
}

bool measure_f0_quiet(const std::vector<float>& x, double sample_rate, double expected,
                      double& hz) {
  const auto estimate = pmo::analyze::estimate_f0(x, sample_rate);
  if (estimate.valid && std::abs(1200.0 * std::log2(estimate.hz / expected)) <= 15.0) {
    hz = estimate.hz;
    return true;
  }
  pmo::analyze::PeakOptions options;
  options.min_level_db = -90.0;
  options.max_peaks = 256;
  const auto peaks = pmo::analyze::find_peaks(x, sample_rate, options);
  const auto* peak = nearest_peak(peaks, expected);
  if (peak != nullptr && std::abs(1200.0 * std::log2(peak->freq_hz / expected)) <= 15.0) {
    hz = peak->freq_hz;
    return true;
  }
  const double center = 1200.0 * std::log2(expected);
  const int points = 601;
  double best = -1.0;
  double best_hz = 0.0;
  for (int k = 0; k < points; ++k) {
    const double cents_value = center - 15.0 + 30.0 * double(k) / double(points - 1);
    const double f = std::exp2(cents_value / 1200.0);
    const double w = 2.0 * kPi * f / sample_rate;
    double re = 0.0;
    double im = 0.0;
    for (size_t n = 0; n < x.size(); ++n) {
      const double taper =
          0.5 - 0.5 * std::cos(2.0 * kPi * (double(n) + 0.5) / double(x.size()));
      const double v = taper * double(x[n]);
      re += v * std::cos(w * double(n));
      im -= v * std::sin(w * double(n));
    }
    const double power = re * re + im * im;
    if (power > best) {
      best = power;
      best_hz = f;
    }
  }
  if (best <= 0.0) return false;
  hz = best_hz;
  return true;
}

pmot::string_solve::Loop solve_still(double sample_rate, const Spec& spec, bool corrected = true) {
  pmot::string_solve::Still still;
  still.sample_rate = sample_rate;
  still.f0 = spec.f0;
  still.decay = double(spec.decay);
  still.brightness = double(spec.brightness);
  still.position = double(spec.position);
  still.open = spec.ends != 0;
  return pmot::string_solve::solve(still, corrected);
}

struct TuningTask {
  float fs = 48000.0f;
  int ends = 0;
  float position = 0.5f;
  float decay = 2.0f;
  float brightness = 10.0f;
  std::vector<Spec> specs;
  std::vector<double> measured;
  std::vector<char> valid;
};

void execute_tuning_task(TuningTask& task) {
  const int lanes = int(task.specs.size());
  const int frames = int(task.fs);
  const RigResult result =
      run_string(task.specs, task.fs, frames, impulse(lanes, frames));
  task.measured.assign(size_t(lanes), 0.0);
  task.valid.assign(size_t(lanes), 0);
  for (int lane = 0; lane < lanes; ++lane) {
    const auto& x = result.outlets[size_t(String::kLeft)][size_t(lane)];
    task.valid[size_t(lane)] =
        measure_f0_quiet(x, task.fs, task.specs[size_t(lane)].f0, task.measured[size_t(lane)]);
  }
}

void check_tuning_task(const TuningTask& task, double& worst_low, double& worst_high) {
  for (size_t lane = 0; lane < task.specs.size(); ++lane) {
    const Spec& current = task.specs[lane];
    CAPTURE(task.fs);
    CAPTURE(task.ends);
    CAPTURE(task.position);
    CAPTURE(current.f0);
    CAPTURE(current.decay);
    CAPTURE(current.brightness);
    CAPTURE(task.measured[lane]);
    REQUIRE(task.valid[lane]);
    const double error = std::abs(cents(task.measured[lane], current.f0));
    CAPTURE(error);
    const auto loop = solve_still(task.fs, current);
    const double loss_db = loop.loss_db;
    CAPTURE(loss_db);
    if (loss_db > 0.5) {
      const double pole = loop.mode_hz(current.f0);
      const double pole_error = std::abs(cents(task.measured[lane], pole));
      CAPTURE(pole);
      CAPTURE(pole_error);
      worst_low = std::max(worst_low, error);
      CHECK(error <= 12.0);
      CHECK(pole_error <= 0.2);
    } else if (current.f0 <= 1760.0) {
      worst_low = std::max(worst_low, error);
      CHECK(error <= 1.0);
    } else {
      worst_high = std::max(worst_high, error);
      CHECK(error <= 4.0);
    }
  }
}

TuningTask make_tuning_task(float fs, int ends, float position, float decay, float brightness,
                            int first, int last) {
  TuningTask task;
  task.fs = fs;
  task.ends = ends;
  task.position = position;
  task.decay = decay;
  task.brightness = brightness;
  for (int note = first; note < last; ++note) {
    Spec spec;
    spec.f0 = hz_for_note(float(note));
    spec.decay = decay;
    spec.brightness = brightness;
    spec.position = position;
    spec.ends = ends;
    task.specs.push_back(spec);
  }
  return task;
}

}

TEST_CASE("string: measured tuning at semitone steps from 41 Hz to 4 kHz at 48 and 96 kHz") {
  const std::array<float, 7> brightness_values = {1.0f, 2.0f, 3.0f, 8.0f, 10.0f, 30.0f, 100.0f};
  const std::array<float, 3> decay_values = {0.5f, 2.0f, 20.0f};
  std::vector<TuningTask> tasks;
  for (float fs : {48000.0f, 96000.0f})
    for (float decay : decay_values)
      for (float brightness : brightness_values)
        for (int first = 28; first <= 107; first += 16)
          tasks.push_back(
              make_tuning_task(fs, 0, 0.5f, decay, brightness, first, std::min(first + 16, 108)));
  pmot::parallel_for(int(tasks.size()), [&](int i) { execute_tuning_task(tasks[size_t(i)]); });
  double worst_low = 0.0;
  double worst_high = 0.0;
  for (const TuningTask& task : tasks) check_tuning_task(task, worst_low, worst_high);
  std::printf("TUNING worst_low_cents=%.6f worst_high_cents=%.6f\n", worst_low, worst_high);
}

TEST_CASE("string: measured tuning table holds at every Position and both Ends") {
  const std::array<float, 2> brightness_values = {2.0f, 100.0f};
  const std::array<float, 3> decay_values = {0.5f, 2.0f, 20.0f};
  const std::array<float, 5> position_values = {0.02f, 0.05f, 0.18f, 0.25f, 0.5f};
  std::vector<TuningTask> tasks;
  for (float fs : {48000.0f, 96000.0f}) {
    for (int ends : {0, 1}) {
      for (float position : position_values) {
        if (ends == 0 && position == 0.5f) continue;
        for (float decay : decay_values) {
          for (float brightness : brightness_values) {
            for (int first = 28; first <= 107; first += 16)
              tasks.push_back(make_tuning_task(fs, ends, position, decay, brightness, first,
                                               std::min(first + 16, 108)));
          }
        }
      }
    }
  }
  pmot::parallel_for(int(tasks.size()), [&](int i) { execute_tuning_task(tasks[size_t(i)]); });
  double worst_low = 0.0;
  double worst_high = 0.0;
  for (const TuningTask& task : tasks) check_tuning_task(task, worst_low, worst_high);
  std::printf("TUNING_POSITIONS worst_low_cents=%.6f worst_high_cents=%.6f\n",
              worst_low, worst_high);
}
