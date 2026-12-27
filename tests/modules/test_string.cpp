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

LaneSignals step(int lanes, int frames) {
  return LaneSignals(size_t(lanes), std::vector<float>(size_t(frames), 1.0f));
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

double measure_f0(const std::vector<float>& x, double sample_rate, double expected) {
  const auto estimate = pmo::analyze::estimate_f0(x, sample_rate);
  if (estimate.valid) return estimate.hz;
  pmo::analyze::PeakOptions options;
  options.min_level_db = -90.0;
  options.max_peaks = 256;
  const auto peaks = pmo::analyze::find_peaks(x, sample_rate, options);
  const auto* peak = nearest_peak(peaks, expected);
  REQUIRE(peak != nullptr);
  return peak->freq_hz;
}

double direct_t60(const std::vector<float>& x, double sample_rate, double expected) {
  const int count = std::max(8, int(std::lround(sample_rate / expected)));
  const int step = std::max(1, count / 2);
  std::vector<double> times;
  std::vector<double> levels;
  for (size_t start = size_t(count); start + size_t(count) <= x.size(); start += size_t(step)) {
    double re = 0.0;
    double im = 0.0;
    double weight = 0.0;
    for (int j = 0; j < count; ++j) {
      const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * (double(j) + 0.5) / double(count));
      const double phase = 2.0 * kPi * expected * double(start + size_t(j)) / sample_rate;
      const double v = w * double(x[start + size_t(j)]);
      re += v * std::cos(phase);
      im -= v * std::sin(phase);
      weight += w;
    }
    const double amplitude = 2.0 * std::sqrt(re * re + im * im) / weight;
    times.push_back((double(start) + 0.5 * double(count)) / sample_rate);
    levels.push_back(20.0 * std::log10(std::max(amplitude, 1.0e-30)));
  }
  REQUIRE(times.size() >= 2);
  const double top = *std::max_element(levels.begin(), levels.end());
  double st = 0.0;
  double sy = 0.0;
  double stt = 0.0;
  double sty = 0.0;
  int used = 0;
  for (size_t i = 0; i < times.size(); ++i) {
    if (levels[i] < top - 25.0) continue;
    st += times[i];
    sy += levels[i];
    stt += times[i] * times[i];
    sty += times[i] * levels[i];
    ++used;
  }
  REQUIRE(used >= 2);
  const double slope = (double(used) * sty - st * sy) /
                       (double(used) * stt - st * st);
  REQUIRE(slope < 0.0);
  return -60.0 / slope;
}

double measure_t60(const std::vector<float>& x, double sample_rate, double expected,
                   double from_db = 0.0, double to_db = -50.0) {
  pmo::analyze::PeakOptions options;
  options.min_level_db = -100.0;
  options.max_peaks = 256;
  options.measure_t60 = true;
  options.t60_from_db = from_db;
  options.t60_to_db = to_db;
  const auto peaks = pmo::analyze::find_peaks(x, sample_rate, options);
  const auto* peak = nearest_peak(peaks, expected);
  if (peak != nullptr && std::isfinite(peak->t60_s)) return peak->t60_s;
  return direct_t60(x, sample_rate, expected);
}

void check_relative(double actual, double expected) {
  CHECK(std::abs(actual - expected) <= 1.0e-6 * std::abs(expected));
}

double cents(double measured, double expected) {
  return 1200.0 * std::log2(measured / expected);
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

double mode_level(const std::vector<float>& x, double sample_rate, double hz) {
  pmo::analyze::PeakOptions options;
  options.min_level_db = -100.0;
  options.max_peaks = 256;
  const auto peaks = pmo::analyze::find_peaks(x, sample_rate, options);
  const auto* peak = nearest_peak(peaks, hz);
  if (peak == nullptr || std::abs(cents(peak->freq_hz, hz)) > 12.0) return -100.0;
  return std::isfinite(peak->onset_db) ? peak->onset_db : peak->level_db;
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

TEST_CASE("string: ports, Parameter ranges and scalar form match Part 1") {
  REQUIRE(String::info.inlets.size() == 1);
  CHECK(std::string(String::info.inlets[0].id) == "in");
  REQUIRE(String::info.outlets.size() == 2);
  CHECK(std::string(String::info.outlets[size_t(String::kLeft)].id) == "left");
  CHECK(std::string(String::info.outlets[size_t(String::kRight)].id) == "right");
  REQUIRE(String::info.params.size() == 10);
  struct Expected {
    const char* id;
    float min;
    float max;
    float def;
    pmo::Unit unit;
    pmo::Curve curve;
  };
  const Expected expected[] = {
      {"pitch", 0.0f, 127.0f, 69.0f, pmo::Unit::Semitones, pmo::Curve{}},
      {"decay", 0.01f, 60.0f, 2.0f, pmo::Unit::Seconds, pmo::Curve::middle(2.0f)},
      {"brightness", 1.0f, 100.0f, 8.0f, pmo::Unit::Plain, pmo::Curve::logarithmic()},
      {"position", 0.02f, 0.5f, 0.25f, pmo::Unit::Plain, pmo::Curve{}},
      {"ends", 0.0f, 1.0f, 0.0f, pmo::Unit::Choice, pmo::Curve{}},
      {"dispersion", 0.0f, 1.0f, 0.0f, pmo::Unit::Plain, pmo::Curve{}},
      {"tension_glide", 0.0f, 1.0f, 0.0f, pmo::Unit::Plain, pmo::Curve{}},
      {"buzz", 0.0f, 1.0f, 0.0f, pmo::Unit::Plain, pmo::Curve::middle(0.25f)},
      {"bow_speed", -1.0f, 1.0f, 0.0f, pmo::Unit::Plain, pmo::Curve::two_sided(0.25f)},
      {"bow_force", 0.0f, 1.0f, 0.0f, pmo::Unit::Plain, pmo::Curve::middle(0.25f)}};
  for (size_t i = 0; i < sizeof(expected) / sizeof(expected[0]); ++i) {
    const auto& actual = String::info.params[i];
    CAPTURE(i);
    CHECK(std::string(actual.id) == expected[i].id);
    CHECK(actual.min == doctest::Approx(expected[i].min));
    CHECK(actual.max == doctest::Approx(expected[i].max));
    CHECK(actual.def == doctest::Approx(expected[i].def));
    CHECK(actual.unit == expected[i].unit);
    CHECK(actual.curve == expected[i].curve);
  }
  CHECK(String::kDispersion == 5);
  CHECK(String::kTensionGlide == 6);
  const auto& ends = String::info.params[size_t(String::kEnds)];
  REQUIRE(ends.options.size() == 2);
  CHECK(std::string(ends.options[0]) == "Fixed");
  CHECK(std::string(ends.options[1]) == "Open");
  CHECK(pmo::entry_of<String>().form == pmo::Form::Scalar);
}

TEST_CASE("string: worked tuning example in double precision") {
  const auto t = pmo::string::tune_string(48000.0f, f4(440.0f), f4(10.0f), false);
  check_relative(double(t.p[0]), 0.5708330);
  check_relative(double(t.loss_magnitude[0]), 0.9949002);
  check_relative(double(t.pd_loss[0]), 1.3238629);
  check_relative(double(t.dc_pole[0]), 0.9997120);
  check_relative(double(t.pd_dc[0]), -0.0867996);
  check_relative(double(pmo::string::loop_gain(t, 48000.0f, f4(2.0f), t.trip)[0]), 0.9972669);
  check_relative(double(t.loop_delay[0]), 107.8538458);
}

TEST_CASE("string: tuning coefficients stay finite and gain never exceeds one at every extreme") {
  for (float fs : {44100.0f, 48000.0f, 96000.0f, 192000.0f}) {
    for (float f0 : {8.1757989f, 20.0f, 41.0f, 440.0f, 4000.0f, 12543.853951f}) {
      for (float decay : {0.01f, 2.0f, 60.0f}) {
        for (float brightness : {1.0f, 8.0f, 100.0f}) {
          CAPTURE(fs);
          CAPTURE(f0);
          CAPTURE(decay);
          CAPTURE(brightness);
          const auto t = pmo::string::tune_string(fs, f4(f0), f4(brightness), false);
          const float gain = pmo::string::loop_gain(t, fs, f4(decay), t.trip)[0];
          for (f4 value : {t.p, t.one_minus_p, t.loss_magnitude, t.pd_loss, t.dc_pole, t.dc_radius,
                           t.dc_magnitude, t.pd_dc, t.loop_delay})
            CHECK(std::isfinite(value[0]));
          CHECK(t.p[0] >= 0.0f);
          CHECK(t.one_minus_p[0] > 0.0f);
          CHECK(t.p[0] + t.one_minus_p[0] == doctest::Approx(1.0).epsilon(1.0e-6));
          CHECK(gain > 0.0f);
          CHECK(gain <= 1.0f);
          CHECK(t.loop_delay[0] > 2.0f);
        }
      }
    }
  }
}

TEST_CASE("string: a loop without the filter corrections is 19 to 34 cents flat while corrected tuning is active") {
  for (double f0 : {440.0, 880.0}) {
    Spec spec;
    spec.f0 = f0;
    spec.brightness = 8.0f;
    constexpr int kFrames = 48000;
    const RigResult corrected = run_string<String>({spec}, 48000.0f, kFrames, impulse(1, kFrames));
    const double corrected_cents = cents(
        measure_f0(corrected.outlets[size_t(String::kLeft)][0], 48000.0, f0), f0);
    const double uncorrected_cents = cents(solve_still(48000.0, spec, false).mode_hz(f0), f0);
    CAPTURE(f0);
    CAPTURE(corrected_cents);
    CAPTURE(uncorrected_cents);
    CHECK(std::abs(corrected_cents) <= 1.0);
    CHECK(uncorrected_cents >= -34.0);
    CHECK(uncorrected_cents <= -19.0);
  }
}

TEST_CASE("string: fundamental T60 matches Decay where the requested gain is below one") {
  for (double f0 : {55.0, 110.0, 220.0, 440.0, 880.0}) {
    for (float brightness : {10.0f, 30.0f, 100.0f}) {
      for (float decay : {0.1f, 0.5f, 2.0f}) {
        Spec spec;
        spec.f0 = f0;
        spec.decay = decay;
        spec.brightness = brightness;
        const double gain = solve_still(48000.0, spec).asked_gain;
        if (!(gain < 1.0)) continue;
        const int frames = int(std::ceil(std::max(0.3, double(decay) * 1.5) * 48000.0 / 16.0)) * 16;
        const RigResult result = run_string({spec}, 48000.0f, frames, impulse(1, frames));
        CAPTURE(f0);
        CAPTURE(brightness);
        CAPTURE(decay);
        const double measured = measure_t60(result.outlets[size_t(String::kLeft)][0], 48000.0, f0);
        CAPTURE(gain);
        CAPTURE(measured);
        CHECK(std::abs(measured - double(decay)) <= 0.05 * double(decay));
      }
    }
  }
}

TEST_CASE("string: T60 at 1760 Hz and 0.5 seconds is within ten percent at Brightness 30 and 100") {
  for (float brightness : {30.0f, 100.0f}) {
    Spec spec;
    spec.f0 = 1760.0;
    spec.decay = 0.5f;
    spec.brightness = brightness;
    constexpr int kFrames = 48000;
    const RigResult result = run_string({spec}, 48000.0f, kFrames, impulse(1, kFrames));
    const double measured = measure_t60(result.outlets[size_t(String::kLeft)][0], 48000.0, 1760.0);
    CAPTURE(brightness);
    CAPTURE(measured);
    CHECK(std::abs(measured - 0.5) <= 0.05);
  }
}

TEST_CASE("string: T60 never exceeds Decay by five percent outside the accurate region") {
  const std::array<double, 4> frequencies = {55.0, 880.0, 1760.0, 3500.0};
  const std::array<float, 3> brightness_values = {1.0f, 8.0f, 10.0f};
  const std::array<float, 3> decay_values = {0.05f, 0.5f, 4.0f};
  for (double f0 : frequencies) {
    for (float brightness : brightness_values) {
      for (float decay : decay_values) {
        Spec spec;
        spec.f0 = f0;
        spec.decay = decay;
        spec.brightness = brightness;
        const int frames = int(std::ceil(std::max(0.3, std::min(2.0, double(decay) * 1.1)) * 48000.0 / 16.0)) * 16;
        const RigResult result = run_string({spec}, 48000.0f, frames, impulse(1, frames));
        CAPTURE(f0);
        CAPTURE(brightness);
        CAPTURE(decay);
        const double measured = measure_t60(result.outlets[size_t(String::kLeft)][0], 48000.0, f0,
                                            0.0, decay < 0.2f ? -30.0 : -20.0);
        CAPTURE(measured);
        CHECK(measured <= 1.05 * double(decay));
        if (f0 == 3500.0) {
          const double floor_t60 =
              brightness <= 1.0f ? 0.003 : std::min(0.5 * double(decay), 0.5 * 884.0 / f0);
          CHECK(measured >= floor_t60);
        }
      }
    }
  }
}

TEST_CASE("string: Brightness 8 gain limiting gives the documented longest T60") {
  for (double f0 : {110.0, 220.0, 440.0}) {
    Spec spec;
    spec.f0 = f0;
    spec.decay = 60.0f;
    spec.brightness = 8.0f;
    constexpr int kFrames = 6 * 48000;
    const RigResult result = run_string({spec}, 48000.0f, kFrames, impulse(1, kFrames));
    const double longest = measure_t60(result.outlets[size_t(String::kLeft)][0], 48000.0, f0);
    CAPTURE(f0);
    CAPTURE(longest);
    CHECK(solve_still(48000.0, spec).asked_gain == 1.0);
    CHECK(std::abs(longest - 884.0 / f0) <= 0.05 * (884.0 / f0));
  }
}

TEST_CASE("string: DC step is below minus 80 dBFS two seconds later") {
  for (double f0 : {110.0, 220.0, 440.0, 880.0}) {
    for (float brightness : {1.0f, 10.0f, 100.0f}) {
      for (float decay : {0.01f, 2.0f, 60.0f}) {
        for (int ends : {0, 1}) {
          Spec spec;
          spec.f0 = f0;
          spec.decay = decay;
          spec.brightness = brightness;
          spec.ends = ends;
          constexpr int kFrames = 3 * 48000;
          const RigResult result = run_string({spec}, 48000.0f, kFrames, step(1, kFrames));
          const auto tail = std::span<const float>(result.outlets[size_t(String::kLeft)][0])
                                .subspan(2 * 48000, 48000);
          const double mean = std::abs(pmo::analyze::dc_mean(tail));
          CAPTURE(f0);
          CAPTURE(brightness);
          CAPTURE(decay);
          CAPTURE(ends);
          CAPTURE(mean);
          CHECK(mean < 1.0e-4);
        }
      }
    }
  }
}

TEST_CASE("string: Fixed ends contain every Mode") {
  Spec spec;
  spec.f0 = 220.0;
  spec.brightness = 100.0f;
  spec.position = 0.18f;
  constexpr int kFrames = 2 * 48000;
  const RigResult result = run_string({spec}, 48000.0f, kFrames, impulse(1, kFrames));
  const auto& x = result.outlets[size_t(String::kLeft)][0];
  for (int mode = 1; mode <= 6; ++mode) {
    const double level = mode_level(x, 48000.0, 220.0 * mode);
    CAPTURE(mode);
    CAPTURE(level);
    CHECK(level > -70.0);
  }
}

TEST_CASE("string: Open ends suppress even Modes by 30 dB below their odd neighbours") {
  for (double f0 : {220.0, 880.0}) {
    Spec spec;
    spec.f0 = f0;
    spec.brightness = 100.0f;
    spec.position = 0.2f;
    spec.ends = 1;
    constexpr int kFrames = 2 * 48000;
    const RigResult result = run_string({spec}, 48000.0f, kFrames, impulse(1, kFrames));
    const auto& x = result.outlets[size_t(String::kLeft)][0];
    for (int mode = 2; mode <= 6; mode += 2) {
      const double even = mode_level(x, 48000.0, f0 * mode);
      const double lower = mode_level(x, 48000.0, f0 * (mode - 1));
      const double upper = mode_level(x, 48000.0, f0 * (mode + 1));
      const double neighbour = std::max(lower, upper);
      CAPTURE(f0);
      CAPTURE(mode);
      CAPTURE(even);
      CAPTURE(neighbour);
      CHECK(even <= neighbour - 30.0);
    }
  }
}

TEST_CASE("string: Open ends keep sounding f0 within one cent at semitone steps") {
  for (float fs : {48000.0f, 96000.0f}) {
    for (int first = 28; first <= 93; first += 16) {
      std::vector<Spec> specs;
      for (int note = first; note < std::min(first + 16, 94); ++note) {
        Spec spec;
        spec.f0 = hz_for_note(float(note));
        spec.brightness = (note & 1) ? 10.0f : 100.0f;
        spec.ends = 1;
        specs.push_back(spec);
      }
      const int frames = int(1.0 * fs);
      const RigResult result = run_string(specs, fs, frames, impulse(int(specs.size()), frames));
      for (size_t l = 0; l < specs.size(); ++l) {
        const double measured = measure_f0(result.outlets[size_t(String::kLeft)][l], fs, specs[l].f0);
        const double error = std::abs(cents(measured, specs[l].f0));
        CAPTURE(fs);
        CAPTURE(specs[l].f0);
        CAPTURE(measured);
        CAPTURE(error);
        CHECK(error <= 1.0);
      }
    }
  }
}

TEST_CASE("string: Position one half suppresses even Modes 30 dB below Position one quarter") {
  Spec centre;
  centre.f0 = 220.0;
  centre.brightness = 100.0f;
  centre.position = 0.5f;
  Spec quarter = centre;
  quarter.position = 0.25f;
  constexpr int kFrames = 2 * 48000;
  const RigResult a = run_string({centre}, 48000.0f, kFrames, impulse(1, kFrames));
  const RigResult b = run_string({quarter}, 48000.0f, kFrames, impulse(1, kFrames));
  const auto& centre_x = a.outlets[size_t(String::kLeft)][0];
  const auto& quarter_x = b.outlets[size_t(String::kLeft)][0];
  for (int mode : {2, 6}) {
    const double at_centre = mode_level(centre_x, 48000.0, 220.0 * mode);
    const double at_quarter = mode_level(quarter_x, 48000.0, 220.0 * mode);
    CAPTURE(mode);
    CAPTURE(at_centre);
    CAPTURE(at_quarter);
    CHECK(at_centre <= at_quarter - 30.0);
  }
}

TEST_CASE("string: Left and Right are bit-identical") {
  for (int ends : {0, 1}) {
    Spec spec;
    spec.ends = ends;
    spec.brightness = 100.0f;
    spec.position = 0.37f;
    constexpr int kFrames = 48000;
    const RigResult result = run_string({spec}, 48000.0f, kFrames, impulse(1, kFrames, 97));
    require_bit_exact(result.outlets[size_t(String::kLeft)],
                      result.outlets[size_t(String::kRight)]);
  }
}

TEST_CASE("string: delay buffers are prepared for 20 Hz and their size is reported") {
  for (const auto& expected : std::array<std::pair<float, size_t>, 3>{{
           {48000.0f, 32768}, {96000.0f, 65536}, {192000.0f, 131072}}}) {
    String string;
    string.prepare(pmo::Setup{expected.first, 16});
    CAPTURE(expected.first);
    CHECK(string.delay_buffer_bytes() == expected.second);
    std::printf("MEMORY string sample_rate=%.0f delay_bytes_per_lane=%zu\n",
                double(expected.first), string.delay_buffer_bytes());
  }
}

TEST_CASE("string: every Parameter corner is finite, bounded and not growing for 60 seconds") {
  constexpr int kFrames = 60 * 48000;
  int corner_count = 0;
  for (int ends : {0, 1}) {
    for (float pitch : {0.0f, 127.0f}) {
      for (float decay : {0.01f, 60.0f}) {
        for (float brightness : {1.0f, 100.0f}) {
          for (float position : {0.02f, 0.5f}) {
            const double f0 = hz_for_note(pitch);
            Spec spec;
            spec.f0 = f0;
            spec.decay = decay;
            spec.brightness = brightness;
            spec.position = position;
            spec.ends = ends;
            LaneSignals in = impulse(1, kFrames);
            const RigResult result = run_string({spec}, 48000.0f, kFrames, in);
            CAPTURE(ends);
            CAPTURE(pitch);
            CAPTURE(decay);
            CAPTURE(brightness);
            CAPTURE(position);
            check_stable_and_not_growing(result);
            ++corner_count;
          }
        }
      }
    }
  }
  CHECK(corner_count == 32);
}

TEST_CASE("string: audio-rate Pitch and Position remain stable and not growing for 60 seconds") {
  constexpr int kFrames = 60 * 48000;
  for (int ends : {0, 1}) {
    ModuleRig rig = ModuleRig::of<String>(
        RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f, .seed = 35});
    rig.set_inlet(String::kIn, impulse(1, kFrames));
    LaneSignals pitch(1, std::vector<float>(size_t(kFrames)));
    LaneSignals position(1, std::vector<float>(size_t(kFrames)));
    for (int i = 0; i < kFrames; ++i) {
      pitch[0][size_t(i)] = float(63.5 + 63.5 * std::sin(2.0 * kPi * 997.0 * i / 48000.0));
      position[0][size_t(i)] = float(0.26 + 0.24 * std::sin(2.0 * kPi * 1151.0 * i / 48000.0 + 0.7));
    }
    rig.set_param(String::kPitch, pitch);
    rig.set_param(String::kDecay, const_lanes(1, kFrames, 60.0f));
    rig.set_param(String::kBrightness, const_lanes(1, kFrames, 100.0f));
    rig.set_param(String::kPosition, position);
    rig.set_param(String::kEnds, const_lanes(1, kFrames, float(ends)));
    const RigResult result = rig.run(kFrames);
    CAPTURE(ends);
    check_stable_and_not_growing(result);
  }
}

TEST_CASE("string: full-scale impulse train peak stays at or below four at every Parameter corner") {
  constexpr int kFrames = 60 * 48000;
  for (int ends : {0, 1}) {
    for (float pitch : {0.0f, 127.0f}) {
      for (float decay : {0.01f, 60.0f}) {
        for (float brightness : {1.0f, 100.0f}) {
          for (float position : {0.02f, 0.5f}) {
            Spec spec;
            spec.f0 = hz_for_note(pitch);
            spec.decay = decay;
            spec.brightness = brightness;
            spec.position = position;
            spec.ends = ends;
            const RigResult result = run_string({spec}, 48000.0f, kFrames, impulse(1, kFrames, 37));
            CAPTURE(ends);
            CAPTURE(pitch);
            CAPTURE(decay);
            CAPTURE(brightness);
            CAPTURE(position);
            require_stable(result, 4.0);
          }
        }
      }
    }
  }
}

TEST_CASE("string: resetting one Lane leaves every other Lane bit-identical") {
  check_reset_one_lane_leaves_others_bit_identical<String>();
}

TEST_CASE("string: max silent frames covers the current string period") {
  constexpr int kFrames = 48000;
  ModuleRig rig = ModuleRig::of<String>(
      RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  rig.set_inlet(String::kIn, impulse(1, kFrames));
  rig.set_param(String::kPitch, const_lanes(1, kFrames, 69.0f));
  rig.set_param(String::kDecay, const_lanes(1, kFrames, 2.0f));
  rig.set_param(String::kBrightness, const_lanes(1, kFrames, 10.0f));
  rig.set_param(String::kPosition, const_lanes(1, kFrames, 0.25f));
  (void)rig.run(kFrames);
  CHECK(rig.max_silent_frames() >= 100);
  CHECK(rig.max_silent_frames() <= 112);
}

TEST_CASE("string: CPU bench at 48 kHz block 16 and 16 Lanes is within 0.5 percent per Voice") {
  constexpr int kFrames = 48000;
  ModuleRig rig = ModuleRig::of<String>(
      RigConfig{.lanes = 16, .block = 16, .sample_rate = 48000.0f, .seed = 35});
  rig.set_inlet(String::kIn, sine_lanes(16, kFrames, 1000.0, 48000.0, 0.1));
  rig.set_param(String::kPitch, const_lanes(16, kFrames, 69.0f));
  rig.set_param(String::kDecay, const_lanes(16, kFrames, 2.0f));
  rig.set_param(String::kBrightness, const_lanes(16, kFrames, 10.0f));
  rig.set_param(String::kPosition, const_lanes(16, kFrames, 0.25f));
  rig.set_param(String::kEnds, const_lanes(16, kFrames, 0.0f));
  const double ns = rig.bench(1.0);
  std::printf("BENCH string ns_per_lane_second=%.1f percent_one_core_per_voice=%.5f\n",
              ns, percent_of_one_core(ns));
  CHECK(std::isfinite(ns));
  CHECK(ns > 0.0);
#ifndef PMO_MODULE_CHECKS_SANITIZED
  CHECK(ns <= 5.0e6);
#endif
}
