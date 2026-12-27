// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <vector>

#include "string/string.h"
#include "string_modulation.h"
#include "strike/strike.h"
#include "support/parallel.h"

using pmo::string::String;
using pmo::strike::Strike;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

namespace {

constexpr double kPi = 3.14159265358979323846264338327950288;

float note_for_hz(double hz) { return float(69.0 + 12.0 * std::log2(hz / 440.0)); }

LaneSignals constant_signal(int frames, float value) {
  return LaneSignals{std::vector<float>(size_t(frames), value)};
}

std::vector<float> hann_pluck(int frames, double sample_rate, double peak) {
  const int length = int(std::lround(0.002 * sample_rate));
  std::vector<float> x(size_t(frames), 0.0f);
  for (int i = 0; i < length && i < frames; ++i)
    x[size_t(i)] = float(peak * 0.5 * (1.0 - std::cos(2.0 * kPi * double(i) / double(length - 1))));
  return x;
}

std::vector<float> strike_pluck(int frames, double sample_rate, double peak) {
  ModuleRig rig = ModuleRig::of<Strike>(
      RigConfig{.lanes = 1, .block = 16, .sample_rate = float(sample_rate), .seed = 35});
  rig.set_inlet(Strike::kGate, LaneSignals{std::vector<float>(size_t(frames), 1.0f)});
  rig.set_param(Strike::kModel, constant_signal(frames, 1.0f));
  rig.set_param(Strike::kHardness, constant_signal(frames, 69.0f));
  rig.set_param(Strike::kVelocityToHardness, constant_signal(frames, 0.0f));
  rig.set_param(Strike::kLength, constant_signal(frames, 0.01f));
  rig.set_param(Strike::kLevel, constant_signal(frames, 1.0f));
  std::vector<float> x = rig.run(frames).outlets[size_t(Strike::kOut)][0];
  for (float& v : x) v *= float(peak);
  return x;
}

std::vector<float> render_string(const std::vector<float>& input, double hz, float decay,
                                 float brightness, float position, float glide,
                                 const std::vector<float>* brightness_curve = nullptr) {
  const int frames = int(input.size());
  ModuleRig rig = ModuleRig::of<String>(
      RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f, .seed = 35});
  rig.set_inlet(String::kIn, LaneSignals{input});
  rig.set_param(String::kPitch, constant_signal(frames, note_for_hz(hz)));
  rig.set_param(String::kDecay, constant_signal(frames, decay));
  if (brightness_curve)
    rig.set_param(String::kBrightness, LaneSignals{*brightness_curve});
  else
    rig.set_param(String::kBrightness, constant_signal(frames, brightness));
  rig.set_param(String::kPosition, constant_signal(frames, position));
  rig.set_param(String::kEnds, constant_signal(frames, 0.0f));
  rig.set_param(String::kDispersion, constant_signal(frames, 0.0f));
  rig.set_param(String::kTensionGlide, constant_signal(frames, glide));
  return rig.run(frames).outlets[size_t(String::kLeft)][0];
}

void fft(std::vector<std::complex<double>>& a) {
  const size_t n = a.size();
  for (size_t i = 1, j = 0; i < n; ++i) {
    size_t bit = n >> 1;
    for (; (j & bit) != 0; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) std::swap(a[i], a[j]);
  }
  for (size_t len = 2; len <= n; len <<= 1) {
    const double angle = -2.0 * kPi / double(len);
    for (size_t i = 0; i < n; i += len) {
      for (size_t k = 0; k < len / 2; ++k) {
        const std::complex<double> w = std::polar(1.0, angle * double(k));
        const std::complex<double> u = a[i + k];
        const std::complex<double> v = a[i + k + len / 2] * w;
        a[i + k] = u + v;
        a[i + k + len / 2] = u - v;
      }
    }
  }
}

std::array<double, 2> buzz_level(const std::vector<float>& y) {
  constexpr int kStart = 4800;
  constexpr int kLength = 4800;
  constexpr size_t kN = 8192;
  std::vector<std::complex<double>> a(kN);
  for (int i = 0; i < kLength; ++i) {
    const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * (double(i) + 0.5) / double(kLength));
    a[size_t(i)] = double(y[size_t(kStart + i)]) * w;
  }
  fft(a);
  double all = 0.0, e2 = 0.0, e5 = 0.0;
  for (size_t k = 1; k < kN / 2; ++k) {
    const double p = std::norm(a[k]);
    const double f = double(k) * 48000.0 / double(kN);
    all += p;
    if (f >= 2000.0) e2 += p;
    if (f >= 5000.0) e5 += p;
  }
  return {10.0 * std::log10(std::max(e2, 1.0e-300) / std::max(all, 1.0e-300)),
          10.0 * std::log10(std::max(e5, 1.0e-300) / std::max(all, 1.0e-300))};
}

struct BuzzReference {
  int kind;
  double hz;
  float decay;
  float glide;
  double above2k;
  double above5k;
};

constexpr BuzzReference kBuzzReferences[] = {
    {0, 55.0, 1.0f, 0.30f, -83.670, -107.300},
    {0, 55.0, 1.0f, 0.60f, -77.510, -101.320},
    {0, 55.0, 1.0f, 1.00f, -73.030, -97.210},
    {0, 55.0, 8.0f, 0.30f, -73.170, -96.760},
    {0, 55.0, 8.0f, 0.60f, -66.420, -90.880},
    {0, 55.0, 8.0f, 1.00f, -62.540, -87.550},
    {0, 110.0, 1.0f, 0.30f, -78.740, -104.300},
    {0, 110.0, 1.0f, 0.60f, -72.540, -97.950},
    {0, 110.0, 1.0f, 1.00f, -67.670, -93.350},
    {0, 110.0, 8.0f, 0.30f, -66.450, -92.220},
    {0, 110.0, 8.0f, 0.60f, -59.230, -84.860},
    {0, 110.0, 8.0f, 1.00f, -54.160, -80.240},
    {0, 220.0, 1.0f, 0.30f, -71.760, -97.520},
    {0, 220.0, 1.0f, 0.60f, -65.760, -91.460},
    {0, 220.0, 1.0f, 1.00f, -60.200, -87.020},
    {0, 220.0, 8.0f, 0.30f, -61.850, -86.230},
    {0, 220.0, 8.0f, 0.60f, -52.830, -79.710},
    {0, 220.0, 8.0f, 1.00f, -46.890, -75.060},
    {0, 440.0, 1.0f, 0.30f, -61.440, -102.440},
    {0, 440.0, 1.0f, 0.60f, -60.730, -96.380},
    {0, 440.0, 1.0f, 1.00f, -59.740, -91.850},
    {0, 440.0, 8.0f, 0.30f, -60.370, -91.140},
    {0, 440.0, 8.0f, 0.60f, -58.110, -84.870},
    {0, 440.0, 8.0f, 1.00f, -55.460, -80.220},
    {1, 55.0, 1.0f, 0.30f, -86.780, -137.560},
    {1, 55.0, 1.0f, 0.60f, -86.780, -133.560},
    {1, 55.0, 1.0f, 1.00f, -86.760, -129.800},
    {1, 55.0, 8.0f, 0.30f, -87.710, -132.250},
    {1, 55.0, 8.0f, 0.60f, -87.710, -126.500},
    {1, 55.0, 8.0f, 1.00f, -87.700, -122.040},
    {1, 110.0, 1.0f, 0.30f, -79.040, -136.870},
    {1, 110.0, 1.0f, 0.60f, -78.980, -133.640},
    {1, 110.0, 1.0f, 1.00f, -78.900, -130.100},
    {1, 110.0, 8.0f, 0.30f, -79.760, -131.080},
    {1, 110.0, 8.0f, 0.60f, -79.580, -125.570},
    {1, 110.0, 8.0f, 1.00f, -79.330, -121.290},
    {1, 220.0, 1.0f, 0.30f, -63.330, -130.270},
    {1, 220.0, 1.0f, 0.60f, -63.340, -125.390},
    {1, 220.0, 1.0f, 1.00f, -63.350, -121.280},
    {1, 220.0, 8.0f, 0.30f, -64.010, -120.150},
    {1, 220.0, 8.0f, 0.60f, -64.040, -114.150},
    {1, 220.0, 8.0f, 1.00f, -64.060, -109.750},
    {1, 440.0, 1.0f, 0.30f, -40.350, -127.060},
    {1, 440.0, 1.0f, 0.60f, -40.320, -122.050},
    {1, 440.0, 1.0f, 1.00f, -40.280, -117.980},
    {1, 440.0, 8.0f, 0.30f, -40.720, -117.970},
    {1, 440.0, 8.0f, 0.60f, -40.660, -112.040},
    {1, 440.0, 8.0f, 1.00f, -40.580, -107.520},
};

double largest_jump(const std::vector<float>& y, int first, int last) {
  double most = 0.0;
  for (int i = first + 1; i < last; ++i)
    most = std::max(most, std::abs(double(y[size_t(i)]) - double(y[size_t(i - 1)])));
  return most;
}

}

TEST_CASE("string quality: Tension Glide buzz stays within 3 dB of the legacy Lagrange string") {
  constexpr double kNotes[] = {55.0, 110.0, 220.0, 440.0};
  constexpr float kDecays[] = {1.0f, 8.0f};
  constexpr float kGlides[] = {0.3f, 0.6f, 1.0f};
  constexpr float kPeaks[] = {0.1f, 0.5f, 1.0f};
  struct Task {
    int kind = 0;
    double hz = 0.0;
    float decay = 0.0f;
    float glide = 0.0f;
    float peak = 0.0f;
    double above2k = -300.0;
    double above5k = -300.0;
  };
  std::vector<Task> tasks;
  for (int kind = 0; kind < 2; ++kind)
    for (double hz : kNotes)
      for (float decay : kDecays)
        for (float glide : kGlides)
          for (float peak : kPeaks) tasks.push_back({kind, hz, decay, glide, peak});
  std::vector<std::vector<float>> strike_cache(3);
  for (int p = 0; p < 3; ++p) strike_cache[size_t(p)] = strike_pluck(48000, 48000.0, kPeaks[p]);
  std::vector<std::vector<float>> hann_cache(3);
  for (int p = 0; p < 3; ++p) hann_cache[size_t(p)] = hann_pluck(48000, 48000.0, kPeaks[p]);
  pmot::parallel_for(int(tasks.size()), [&](int index) {
    Task& t = tasks[size_t(index)];
    int p = 0;
    while (kPeaks[p] != t.peak) ++p;
    const std::vector<float>& input = t.kind == 0 ? hann_cache[size_t(p)] : strike_cache[size_t(p)];
    const auto y = render_string(input, t.hz, t.decay, 16.0f, 0.13f, t.glide);
    const auto level = buzz_level(y);
    t.above2k = level[0];
    t.above5k = level[1];
  });
  double worst2 = -1000.0, worst5 = -1000.0;
  for (const Task& t : tasks) {
    const BuzzReference* ref = nullptr;
    for (const BuzzReference& r : kBuzzReferences)
      if (r.kind == t.kind && r.hz == t.hz && r.decay == t.decay && r.glide == t.glide) ref = &r;
    REQUIRE(ref != nullptr);
    CAPTURE(t.kind);
    CAPTURE(t.hz);
    CAPTURE(t.decay);
    CAPTURE(t.glide);
    CAPTURE(t.peak);
    CAPTURE(t.above2k);
    CAPTURE(t.above5k);
    CAPTURE(ref->above2k);
    CAPTURE(ref->above5k);
    CHECK(t.above2k <= ref->above2k + 3.0);
    CHECK(t.above5k <= ref->above5k + 3.0);
    worst2 = std::max(worst2, t.above2k - ref->above2k);
    worst5 = std::max(worst5, t.above5k - ref->above5k);
  }
  std::printf("BUZZ_SWEEP cases=%zu worst_over_legacy_db=%.3f,%.3f\n", tasks.size(), worst2, worst5);
}

TEST_CASE("string quality: Brightness steps do not jump more than twice the 50 ms before") {
  constexpr int kFrames = 48000;
  constexpr int kStep = 9600;
  constexpr float kPairs[3][2] = {{4.0f, 30.0f}, {30.0f, 4.0f}, {8.0f, 16.0f}};
  const std::vector<float> input = hann_pluck(kFrames, 48000.0, 0.73);
  for (const auto& pair : kPairs) {
    std::vector<float> brightness(size_t(kFrames), pair[0]);
    for (int i = kStep; i < kFrames; ++i) brightness[size_t(i)] = pair[1];
    const auto y = render_string(input, 55.0, 2.0f, pair[0], 0.25f, 0.0f, &brightness);
    const double before = largest_jump(y, kStep - 2400, kStep);
    const double after = largest_jump(y, kStep, kFrames);
    CAPTURE(pair[0]);
    CAPTURE(pair[1]);
    CAPTURE(before);
    CAPTURE(after);
    CHECK(after <= 2.0 * before);
  }
}


namespace {

double projected_f0(const std::vector<float>& x, int start, int window, double expected) {
  double best = 0.0;
  double best_frequency = 0.0;
  for (double f = expected * 0.99; f <= expected * 1.01; f += expected * 0.00005) {
    double re = 0.0;
    double im = 0.0;
    for (int i = 0; i < window; ++i) {
      const double phase = 2.0 * kPi * f * double(i) / 48000.0;
      re += double(x[size_t(start + i)]) * std::cos(phase);
      im -= double(x[size_t(start + i)]) * std::sin(phase);
    }
    const double amplitude = re * re + im * im;
    if (amplitude > best) {
      best = amplitude;
      best_frequency = f;
    }
  }
  return best_frequency;
}

double cents(double measured, double expected) { return 1200.0 * std::log2(measured / expected); }

struct Partial {
  double phase = 0.0;
  double level = 0.0;
};

Partial partial_at(const std::vector<float>& x, int start, int length, double turns_per_sample) {
  double re = 0.0, im = 0.0, weight = 0.0;
  for (int i = 0; i < length; ++i) {
    const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * (double(i) + 0.5) / double(length));
    const double angle = 2.0 * kPi * turns_per_sample * double(start + i);
    re += w * double(x[size_t(start + i)]) * std::cos(angle);
    im -= w * double(x[size_t(start + i)]) * std::sin(angle);
    weight += w;
  }
  return {std::atan2(im, re), 2.0 * std::hypot(re, im) / weight};
}

double hz_near(const std::vector<float>& x, int start, int length, int hop, double hz) {
  for (int round = 0; round < 8; ++round) {
    const double f = hz / 48000.0;
    double turn = partial_at(x, start + hop, length, f).phase - partial_at(x, start, length, f).phase;
    turn -= 2.0 * kPi * std::round(turn / (2.0 * kPi));
    hz += turn / (2.0 * kPi) * 48000.0 / double(hop);
  }
  return hz;
}

double t60_of(const std::vector<float>& x, double sample_rate, double hz) {
  const int length = int(std::lround(6.0 * sample_rate / hz));
  const int hop = length / 6;
  double st = 0.0, sy = 0.0, stt = 0.0, sty = 0.0, n = 0.0, top = -300.0;
  std::vector<double> levels;
  for (int start = 0; start + length <= int(x.size()); start += hop) {
    levels.push_back(20.0 * std::log10(partial_at(x, start, length, hz / sample_rate).level + 1e-15));
    top = std::max(top, levels.back());
  }
  for (size_t i = 0; i < levels.size(); ++i) {
    if (levels[i] < top - 45.0 || levels[i] > top - 1.0) continue;
    const double t = double(i) * double(hop) / sample_rate;
    st += t;
    sy += levels[i];
    stt += t * t;
    sty += t * levels[i];
    n += 1.0;
  }
  if (n < 3.0) return 0.0;
  return -60.0 / ((n * sty - st * sy) / (n * stt - st * st));
}

LaneSignals curve(int frames, const std::function<float(int)>& value) {
  std::vector<float> x(static_cast<size_t>(frames));
  for (int i = 0; i < frames; ++i) x[size_t(i)] = value(i);
  return LaneSignals{std::move(x)};
}

}

TEST_CASE("string quality: tuning stays within one cent") {
  struct Task {
    double hz = 0.0;
    float brightness = 0.0f;
    double measured = 0.0;
  };
  std::vector<Task> tasks;
  for (double hz : {55.0, 110.0, 220.0, 440.0, 880.0})
    for (float brightness : {8.0f, 100.0f}) tasks.push_back({hz, brightness, 0.0});
  constexpr int kFrames = 24000;
  const std::vector<float> input = hann_pluck(kFrames, 48000.0, 0.73);
  pmot::parallel_for(int(tasks.size()), [&](int index) {
    Task& t = tasks[size_t(index)];
    const auto y = render_string(input, t.hz, 2.0f, t.brightness, 0.25f, 0.0f);
    t.measured = projected_f0(y, 4800, 8192, t.hz);
  });
  for (const Task& t : tasks) {
    const double error = cents(t.measured, t.hz);
    CAPTURE(t.hz);
    CAPTURE(t.brightness);
    CAPTURE(t.measured);
    CAPTURE(error);
    CHECK(std::abs(error) <= 1.0);
  }
}

TEST_CASE("string quality: T60 stays within three percent of Decay") {
  struct Task {
    double hz = 0.0;
    float decay = 0.0f;
    double measured = 0.0;
  };
  std::vector<Task> tasks;
  for (double hz : {55.0, 110.0, 220.0, 440.0, 880.0, 1760.0})
    for (float decay : {0.5f, 2.0f}) tasks.push_back({hz, decay, 0.0});
  const std::vector<float> input = hann_pluck(int(2.0 * 48000.0), 48000.0, 0.73);
  pmot::parallel_for(int(tasks.size()), [&](int index) {
    Task& t = tasks[size_t(index)];
    const int frames = int(float(t.decay) * 48000.0f * 1.5f) / 16 * 16;
    std::vector<float> x(size_t(frames), 0.0f);
    for (int i = 0; i < int(input.size()) && i < frames; ++i) x[size_t(i)] = input[size_t(i)];
    const auto y = render_string(x, t.hz, t.decay, 30.0f, 0.25f, 0.0f);
    t.measured = t60_of(y, 48000.0, t.hz);
  });
  for (const Task& t : tasks) {
    const double error = std::abs(t.measured / double(t.decay) - 1.0);
    CAPTURE(t.hz);
    CAPTURE(t.decay);
    CAPTURE(t.measured);
    CAPTURE(error);
    CHECK(error <= 0.03);
  }
}

TEST_CASE("string quality: Tension Glide stays at or below 100 cents and its onset matches") {
  constexpr int kFrames = 24000;
  std::vector<float> input(size_t(kFrames), 0.0f);
  input[0] = 1.0f;
  const auto y = render_string(input, 440.0, 2.0f, 30.0f, 0.25f, 1.0f);
  const double onset = cents(hz_near(y, 0, 480, 480, 440.0), 440.0);
  CAPTURE(onset);
  CHECK(onset >= 0.0);
  CHECK(onset <= 100.0);
  CHECK(std::abs(onset - 37.25) <= 10.0);
}

TEST_CASE("string quality: blocks 1 to 64 are bit-identical under modulation") {
  constexpr int kFrames = 8192;
  std::vector<float> input(size_t(kFrames), 0.0f);
  input[0] = 0.73f;
  std::vector<std::vector<float>> outputs;
  for (int block : {1, 2, 4, 8, 16, 32, 64}) {
    ModuleRig rig = ModuleRig::of<String>(
        RigConfig{.lanes = 1, .block = block, .sample_rate = 48000.0f, .seed = 35});
    rig.set_inlet(String::kIn, LaneSignals{input});
    rig.set_param(String::kPitch, curve(kFrames, [](int i) {
      return float(69.0 + 0.4 * std::sin(2.0 * kPi * 3.0 * double(i) / 48000.0));
    }));
    rig.set_param(String::kDecay, curve(kFrames, [](int i) {
      return float(1.5 + 0.5 * std::cos(2.0 * kPi * 2.0 * double(i) / 48000.0));
    }));
    rig.set_param(String::kBrightness, curve(kFrames, [](int i) {
      return float(20.0 + 8.0 * std::sin(2.0 * kPi * 5.0 * double(i) / 48000.0));
    }));
    rig.set_param(String::kPosition, curve(kFrames, [](int i) {
      return float(0.25 + 0.1 * std::sin(2.0 * kPi * 1.5 * double(i) / 48000.0));
    }));
    rig.set_param(String::kEnds, constant_signal(kFrames, 0.0f));
    rig.set_param(String::kDispersion, curve(kFrames, [](int i) {
      return float(0.3 + 0.2 * std::sin(2.0 * kPi * 4.0 * double(i) / 48000.0));
    }));
    rig.set_param(String::kTensionGlide, curve(kFrames, [](int i) {
      return float(0.5 + 0.4 * std::sin(2.0 * kPi * 2.5 * double(i) / 48000.0));
    }));
    outputs.push_back(rig.run(kFrames).outlets[size_t(String::kLeft)][0]);
  }
  for (size_t k = 1; k < outputs.size(); ++k) {
    CAPTURE(k);
    CHECK(outputs[k].size() == outputs[0].size());
    CHECK(std::memcmp(outputs[k].data(), outputs[0].data(),
                      outputs[0].size() * sizeof(float)) == 0);
  }
}

TEST_CASE("string quality: stored energy never rises over 2,000 random silent renders") {
  constexpr int kSettings = 2000;
  pmot::string_modulation::Generator generate(235);
  std::vector<pmot::string_modulation::Setting> settings;
  for (int i = 0; i < kSettings; ++i) settings.push_back(generate.setting());
  std::vector<double> rises(settings.size(), 0.0);
  std::vector<double> left(settings.size(), 0.0);
  pmot::parallel_for(kSettings, [&](int index) {
    using namespace pmot::string_modulation;
    const Setting& s = settings[size_t(index)];
    constexpr int kBlock = 16;
    const int frames = int(2.0 * s.sample_rate) / kBlock * kBlock;
    std::array<std::vector<float>, kParams> signals;
    for (int p = 0; p < kParams; ++p) signals[size_t(p)] = movement(s, p, frames);
    String string;
    string.prepare(pmo::Setup{float(s.sample_rate), kBlock});
    std::array<pmo::LaneBits, kParams> steady = {};
    pmo::GroupSignals group;
    group.frames = kBlock;
    group.steady = steady.data();
    std::array<float, kBlock> in = {};
    std::array<float, 2 * kBlock> out;
    std::array<float, kParams * kBlock> params;
    double before = -1.0, first = 0.0;
    in[0] = 1.0f;
    for (int start = 0; start < frames; start += kBlock) {
      for (int p = 0; p < kParams; ++p) {
        std::copy_n(signals[size_t(p)].begin() + start, kBlock, params.begin() + p * kBlock);
        steady[size_t(p)] = s.move[size_t(p)].depth == 0.0 && start > 0 ? pmo::kAllLanes : 0;
      }
      string.process(pmo::LaneIo(group, 0, start == 0, in.data(), params.data(), out.data(), kBlock));
      in[0] = 0.0f;
      const double energy = string.stored_energy();
      if (before > 1.0e-14) rises[size_t(index)] = std::max(rises[size_t(index)], energy / before - 1.0);
      if (double(start) >= 0.5 * s.sample_rate) before = energy;
      if (start == 0) first = energy;
    }
    left[size_t(index)] = first > 0.0 ? before / first : 0.0;
  });
  double worst = 0.0;
  for (size_t i = 0; i < settings.size(); ++i) {
    CAPTURE(pmot::string_modulation::describe(settings[i]));
    CAPTURE(rises[i]);
    CAPTURE(left[i]);
    CHECK(rises[i] <= 1.0e-6);
    CHECK(left[i] <= 0.9);
    worst = std::max(worst, rises[i]);
  }
  std::printf("STORED_ENERGY_2000 renders=%d worst_rise_per_block=%.3g\n", kSettings, worst);
}
