// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <pmo/analyze/measure.h>
#include <pmo/dsp/svf.h>
#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <vector>

#include "module_checks.h"
#include "string/string.h"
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

LaneSignals constant(int lanes, int frames, float value) {
  return LaneSignals(size_t(lanes), std::vector<float>(size_t(frames), value));
}

template <class M = String>
RigResult run_string(const Settings& spec, int frames, const LaneSignals& input,
                     float sample_rate = 48000.0f) {
  ModuleRig rig = ModuleRig::of<M>(
      RigConfig{.lanes = 1, .block = 16, .sample_rate = sample_rate, .seed = 51});
  rig.set_inlet(M::kIn, input);
  rig.set_param(M::kPitch, constant(1, frames, note_for_hz(spec.f0)));
  rig.set_param(M::kDecay, constant(1, frames, spec.decay));
  rig.set_param(M::kBrightness, constant(1, frames, spec.brightness));
  rig.set_param(M::kPosition, constant(1, frames, spec.position));
  rig.set_param(M::kEnds, constant(1, frames, float(spec.ends)));
  rig.set_param(M::kDispersion, constant(1, frames, spec.dispersion));
  rig.set_param(M::kTensionGlide, constant(1, frames, spec.glide));
  return rig.run(frames);
}

double measured_f0(const std::vector<float>& x, double sample_rate, double expected) {
  pmo::analyze::PeakOptions options;
  options.min_level_db = -90.0;
  options.max_peaks = 256;
  const auto peaks = pmo::analyze::find_peaks(x, sample_rate, options);
  const pmo::analyze::Peak* nearest = nullptr;
  for (const auto& peak : peaks)
    if (!nearest || std::abs(peak.freq_hz - expected) < std::abs(nearest->freq_hz - expected))
      nearest = &peak;
  if (nearest) return nearest->freq_hz;
  const auto estimate = pmo::analyze::estimate_f0(x, sample_rate);
  REQUIRE(estimate.valid);
  return estimate.hz;
}

std::vector<double> glide_track(float amplitude, float glide) {
  Settings spec;
  spec.glide = glide;
  constexpr int kFrames = 2 * 48000;
  const RigResult result = run_string(spec, kFrames, impulse(1, kFrames, amplitude));
  const auto& x = result.outlets[size_t(String::kLeft)][0];
  std::vector<double> track;
  constexpr int kWindow = 2048;
  for (int start = 0; start + kWindow <= kFrames; start += kWindow) {
    const std::vector<float> window(x.begin() + start, x.begin() + start + kWindow);
    const double hz = measured_f0(window, 48000.0, spec.f0);
    track.push_back(cents(hz, spec.f0));
  }
  return track;
}

struct StabilityStats {
  bool clean = true;
  double peak = 0.0;
  bool not_growing = true;
  double worst_peak_ratio = 0.0;
  double worst_rms_ratio = 0.0;
};

StabilityStats summarize_stability(const RigResult& result, double peak_bound, bool growth) {
  StabilityStats stats;
  for (const auto& outlet : result.outlets) {
    const double peak = peak_abs(outlet);
    stats.peak = std::max(stats.peak, peak);
    for (const auto& lane : outlet) {
      const auto scan = pmo::analyze::scan_non_finite(lane);
      if (scan.nan_count != 0 || scan.pos_inf_count != 0 || scan.neg_inf_count != 0 ||
          scan.denormal_count != 0)
        stats.clean = false;
      if (growth) {
        const size_t quarter = lane.size() / 4;
        const auto early = pmo::analyze::measure_levels(
            std::span<const float>(lane).subspan(quarter, quarter));
        const auto late = pmo::analyze::measure_levels(
            std::span<const float>(lane).subspan(3 * quarter, quarter));
        const double peak_ratio = early.peak > 0.0 ? late.peak / early.peak : 0.0;
        const double rms_ratio = early.rms > 0.0 ? late.rms / early.rms : 0.0;
        stats.worst_peak_ratio = std::max(stats.worst_peak_ratio, peak_ratio);
        stats.worst_rms_ratio = std::max(stats.worst_rms_ratio, rms_ratio);
        if (late.peak > early.peak * 1.001 + 1.0e-7 ||
            late.rms > early.rms * 1.001 + 1.0e-7)
          stats.not_growing = false;
      }
    }
  }
  if (stats.peak > peak_bound) stats.clean = false;
  return stats;
}

void check_stable_and_not_growing(const RigResult& result) {
  require_stable(result, 4.0);
  for (size_t outlet = 0; outlet < result.outlets.size(); ++outlet) {
    for (const auto& lane : result.outlets[outlet]) {
      const size_t quarter = lane.size() / 4;
      const auto early = pmo::analyze::measure_levels(
          std::span<const float>(lane).subspan(quarter, quarter));
      const auto late = pmo::analyze::measure_levels(
          std::span<const float>(lane).subspan(3 * quarter, quarter));
      CHECK(late.peak <= early.peak * 1.001 + 1.0e-7);
      CHECK(late.rms <= early.rms * 1.001 + 1.0e-7);
    }
  }
}

}

TEST_CASE("string extended: Dispersion and Tension Glide Parameter ranges") {
  const auto& dispersion = String::info.params[size_t(String::kDispersion)];
  CHECK(dispersion.min == 0.0f);
  CHECK(dispersion.max == 1.0f);
  CHECK(dispersion.def == 0.0f);
  const auto& glide = String::info.params[size_t(String::kTensionGlide)];
  CHECK(glide.min == 0.0f);
  CHECK(glide.max == 1.0f);
  CHECK(glide.def == 0.0f);
}

TEST_CASE("string extended: dispersion all-pass coefficient and phase lag match double reference") {
  for (double fs : {48000.0, 96000.0}) {
    for (double f0 : {110.0, 220.0, 880.0}) {
      for (double d : {0.25, 0.5, 0.75, 1.0}) {
        const double period = fs / f0;
        const double theta = 2.0 * kPi / period;
        const auto tuning = pmo::string::tune_dispersion(
            pmo::f4(float(theta)), pmo::f4(float(period)), pmo::f4(float(d)),
            pmo::f4(float(period - 6.0)));
        const double c = -0.618 * d / (0.15 + d);
        const double delay = std::min(0.475 * d * (2.0 - d) * period + 1.0, 0.5 * period);
        const double turn = theta * delay;
        const auto lag = [&](double angle) {
          return angle + 2.0 * std::atan2(c * std::sin(angle), 1.0 - c * std::cos(angle));
        };
        const double group = (lag(turn + 1.0e-5) - lag(turn - 1.0e-5)) / 2.0e-5 * delay;
        CAPTURE(fs);
        CAPTURE(f0);
        CAPTURE(d);
        CHECK(double(tuning.coefficient[0]) == doctest::Approx(c).epsilon(1.0e-6));
        CHECK(double(tuning.delay[0]) == doctest::Approx(delay).epsilon(1.0e-6));
        CHECK(double(tuning.phase_delay[0]) == doctest::Approx(lag(turn) / theta).epsilon(1.0e-6));
        CHECK(double(tuning.group_delay[0]) == doctest::Approx(group).epsilon(1.0e-5));
      }
    }
  }
}

TEST_CASE("string extended: full-scale Tension Glide starts sharp and settles monotonically to Pitch") {
  const auto track = glide_track(1.0f, 1.0f);
  REQUIRE(track.size() >= 4);
  CAPTURE(track[0]);
  CHECK(track[0] >= 10.0);
  CHECK(track[0] <= 100.0);
  for (size_t i = 1; i < track.size(); ++i) CHECK(track[i] <= track[i - 1] + 0.01);
  CHECK(std::abs(track.back()) <= 1.0);
}

TEST_CASE("string extended: minus 40 dBFS pluck starts within two cents with maximum Tension Glide") {
  const auto track = glide_track(0.01f, 1.0f);
  REQUIRE(!track.empty());
  CAPTURE(track[0]);
  CHECK(std::abs(track[0]) <= 2.0);
}

TEST_CASE("string extended: Open ends keep fundamental T60 within five percent of Decay") {
  for (double f0 : {110.0, 220.0, 440.0, 880.0}) {
    for (float decay : {0.5f, 2.0f}) {
      Settings spec;
      spec.f0 = f0;
      spec.decay = decay;
      spec.brightness = 30.0f;
      spec.ends = 1;
      const int frames = int(std::ceil(double(decay) * 1.5 * 48000.0 / 16.0)) * 16;
      const RigResult result = run_string(spec, frames, impulse(1, frames));
      const auto& x = result.outlets[size_t(String::kLeft)][0];
      pmo::analyze::PeakOptions options;
      options.min_level_db = -100.0;
      options.max_peaks = 256;
      options.measure_t60 = true;
      const auto peaks = pmo::analyze::find_peaks(x, 48000.0, options);
      const pmo::analyze::Peak* fundamental = nullptr;
      for (const auto& peak : peaks)
        if (!fundamental || std::abs(peak.freq_hz - f0) < std::abs(fundamental->freq_hz - f0))
          fundamental = &peak;
      REQUIRE(fundamental != nullptr);
      REQUIRE(std::isfinite(fundamental->t60_s));
      CAPTURE(f0);
      CAPTURE(decay);
      CAPTURE(fundamental->t60_s);
      CHECK(std::abs(fundamental->t60_s - double(decay)) <= 0.05 * double(decay));
    }
  }
}

TEST_CASE("string extended: every new Parameter corner is stable and not growing for 60 seconds") {
  constexpr int kFrames = 60 * 48000;
  std::vector<Settings> corners;
  for (int ends : {0, 1}) {
    for (float pitch : {0.0f, 127.0f}) {
      for (float decay : {0.01f, 60.0f}) {
        for (float brightness : {1.0f, 100.0f}) {
          for (float position : {0.02f, 0.5f}) {
            for (float dispersion : {0.0f, 1.0f}) {
              for (float glide : {0.0f, 1.0f}) {
                Settings spec;
                spec.f0 = 440.0 * std::pow(2.0, (double(pitch) - 69.0) / 12.0);
                spec.decay = decay;
                spec.brightness = brightness;
                spec.position = position;
                spec.ends = ends;
                spec.dispersion = dispersion;
                spec.glide = glide;
                corners.push_back(spec);
              }
            }
          }
        }
      }
    }
  }
  struct CornerStats {
    StabilityStats quiet;
    StabilityStats driven;
  };
  std::vector<CornerStats> results(corners.size());
  pmot::parallel_for(int(corners.size()), [&](int index) {
    const Settings& spec = corners[size_t(index)];
    const RigResult quiet = run_string(spec, kFrames, impulse(1, kFrames));
    const RigResult driven = run_string(spec, kFrames, impulse(1, kFrames, 1.0f, 37));
    results[size_t(index)].quiet = summarize_stability(quiet, 4.0, true);
    results[size_t(index)].driven = summarize_stability(driven, 4.0, false);
  });
  for (size_t index = 0; index < corners.size(); ++index) {
    const Settings& spec = corners[index];
    const CornerStats& stats = results[index];
    CAPTURE(spec.ends);
    CAPTURE(spec.f0);
    CAPTURE(spec.decay);
    CAPTURE(spec.brightness);
    CAPTURE(spec.position);
    CAPTURE(spec.dispersion);
    CAPTURE(spec.glide);
    CAPTURE(stats.quiet.peak);
    CAPTURE(stats.driven.peak);
    CAPTURE(stats.quiet.worst_peak_ratio);
    CAPTURE(stats.quiet.worst_rms_ratio);
    CHECK(stats.quiet.clean);
    CHECK(stats.quiet.not_growing);
    CHECK(stats.driven.clean);
  }
  CHECK(corners.size() == 128);
}

TEST_CASE("string extended: audio-rate Pitch, Position, Dispersion and Tension Glide stay stable") {
  for (float fs : {48000.0f, 96000.0f}) {
    const int kFrames = 60 * int(fs);
    for (int ends : {0, 1}) {
      ModuleRig rig = ModuleRig::of<String>(
          RigConfig{.lanes = 1, .block = 16, .sample_rate = fs, .seed = 51});
      rig.set_inlet(String::kIn, impulse(1, kFrames));
      LaneSignals pitch(1, std::vector<float>(size_t(kFrames)));
      LaneSignals position(1, std::vector<float>(size_t(kFrames)));
      LaneSignals dispersion(1, std::vector<float>(size_t(kFrames)));
      LaneSignals glide(1, std::vector<float>(size_t(kFrames)));
      for (int i = 0; i < kFrames; ++i) {
        const double t = double(i) / double(fs);
        pitch[0][size_t(i)] = float(63.5 + 63.5 * std::sin(2.0 * kPi * 997.0 * t));
        position[0][size_t(i)] = float(0.26 + 0.24 * std::sin(2.0 * kPi * 1151.0 * t + 0.7));
        dispersion[0][size_t(i)] = float(0.5 + 0.5 * std::sin(2.0 * kPi * 1301.0 * t + 1.2));
        glide[0][size_t(i)] = float(0.5 + 0.5 * std::sin(2.0 * kPi * 1511.0 * t + 2.9));
      }
      rig.set_param(String::kPitch, pitch);
      rig.set_param(String::kDecay, constant(1, kFrames, 60.0f));
      rig.set_param(String::kBrightness, constant(1, kFrames, 100.0f));
      rig.set_param(String::kPosition, position);
      rig.set_param(String::kEnds, constant(1, kFrames, float(ends)));
      rig.set_param(String::kDispersion, dispersion);
      rig.set_param(String::kTensionGlide, glide);
      const RigResult result = rig.run(kFrames);
      CAPTURE(fs);
      CAPTURE(ends);
      check_stable_and_not_growing(result);
    }
  }
}

TEST_CASE("string extended: one string with every feature on stays within 0.5 percent CPU per Voice") {
  constexpr int kFrames = 48000;
  ModuleRig rig = ModuleRig::of<String>(
      RigConfig{.lanes = 16, .block = 16, .sample_rate = 48000.0f, .seed = 51});
  rig.set_inlet(String::kIn, sine_lanes(16, kFrames, 1000.0, 48000.0, 0.1));
  rig.set_param(String::kPitch, constant(16, kFrames, 69.0f));
  rig.set_param(String::kDecay, constant(16, kFrames, 2.0f));
  rig.set_param(String::kBrightness, constant(16, kFrames, 10.0f));
  rig.set_param(String::kPosition, constant(16, kFrames, 0.25f));
  rig.set_param(String::kEnds, constant(16, kFrames, 1.0f));
  rig.set_param(String::kDispersion, constant(16, kFrames, 1.0f));
  rig.set_param(String::kTensionGlide, constant(16, kFrames, 1.0f));
  const double ns = rig.bench(1.0);
  std::printf("BENCH string_extended ns_per_lane_second=%.1f percent_one_core_per_voice=%.5f\n",
              ns, percent_of_one_core(ns));
  CHECK(std::isfinite(ns));
  CHECK(ns > 0.0);
#ifndef PMO_MODULE_CHECKS_SANITIZED
  CHECK(ns <= 5.0e6);
#endif
}
