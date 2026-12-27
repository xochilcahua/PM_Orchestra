// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include <pmo/analyze/measure.h>
#include <pmo/denormals.h>
#include <pmo/module_instance.h>
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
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
constexpr double kBuzzHighBandGainMinDb = 6.0;
constexpr double kBuzzStepDropMaxDb = 1.0;
constexpr double kBuzzLevel110MaxDeltaDb = 6.0;
constexpr double kBuzzLevelHighMaxDropDb = 25.0;
constexpr double kBuzzTuningMaxCents = 5.0;
constexpr double kBuzzRampEdgeMaxRatio = 0.05;
constexpr double kBuzzT60OvershootMax = 0.05;
constexpr double kBuzzEnergyRiseMax = 1.0e-6;
constexpr double kBuzzSwellMinDb = 3.0;
constexpr double kBuzzFadeMinDb = 3.0;
constexpr double kBuzzCpuEstimatePercent = 0.10;
constexpr double kBuzzCpuCeilingNs = 5.0e6;

int param_index(const char* id) {
  const int index = pmo::index_of(String::info.params, id);
  REQUIRE(index >= 0);
  return index;
}

float note_for_hz(double hz) { return float(69.0 + 12.0 * std::log2(hz / 440.0)); }
double cents_of(double measured, double expected) { return 1200.0 * std::log2(measured / expected); }

std::vector<float> noise_burst(int frames, double sample_rate, double seconds, float amplitude,
                               uint32_t seed) {
  std::vector<float> x(static_cast<size_t>(frames), 0.0f);
  const int length = std::min(frames, int(std::lround(seconds * sample_rate)));
  std::mt19937 rng(seed);
  std::uniform_real_distribution<float> dist(-amplitude, amplitude);
  for (int i = 0; i < length; ++i) {
    const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * double(i) / double(std::max(1, length - 1)));
    x[size_t(i)] = float(double(dist(rng)) * w);
  }
  return x;
}

std::vector<float> hann_burst(int frames, double sample_rate, double seconds, float peak) {
  std::vector<float> x(static_cast<size_t>(frames), 0.0f);
  const int length = std::min(frames, int(std::lround(seconds * sample_rate)));
  for (int i = 0; i < length; ++i) {
    const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * double(i) / double(std::max(1, length - 1)));
    x[size_t(i)] = float(double(peak) * w);
  }
  return x;
}

std::vector<float> single_impulse(int frames, float amplitude = 1.0f) {
  std::vector<float> x(static_cast<size_t>(frames), 0.0f);
  if (frames > 0) x[0] = amplitude;
  return x;
}

struct BuzzParams {
  double f0 = 220.0;
  float decay = 2.0f;
  float brightness = 8.0f;
  float position = 0.25f;
  int ends = 0;
  float dispersion = 0.0f;
  float glide = 0.0f;
  float buzz = 0.0f;
  float sample_rate = 48000.0f;
  int block = 16;
};

RigResult render_buzz(const BuzzParams& p, const std::vector<float>& input,
                      const std::vector<float>* buzz_curve = nullptr) {
  const int frames = int(input.size());
  ModuleRig rig = ModuleRig::of<String>(
      RigConfig{.lanes = 1, .block = p.block, .sample_rate = p.sample_rate, .seed = 35});
  rig.set_inlet(String::kIn, LaneSignals{input});
  rig.set_param(param_index("pitch"), const_lanes(1, frames, note_for_hz(p.f0)));
  rig.set_param(param_index("decay"), const_lanes(1, frames, p.decay));
  rig.set_param(param_index("brightness"), const_lanes(1, frames, p.brightness));
  rig.set_param(param_index("position"), const_lanes(1, frames, p.position));
  rig.set_param(param_index("ends"), const_lanes(1, frames, float(p.ends)));
  rig.set_param(param_index("dispersion"), const_lanes(1, frames, p.dispersion));
  rig.set_param(param_index("tension_glide"), const_lanes(1, frames, p.glide));
  if (buzz_curve)
    rig.set_param(param_index("buzz"), LaneSignals{*buzz_curve});
  else
    rig.set_param(param_index("buzz"), const_lanes(1, frames, p.buzz));
  rig.set_param(param_index("bow_speed"), const_lanes(1, frames, 0.0f));
  rig.set_param(param_index("bow_force"), const_lanes(1, frames, 0.0f));
  return rig.run(frames);
}

void radix2_fft(std::vector<std::complex<double>>& a) {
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

struct BandMetrics {
  double high_share_db = -300.0;
  double rms = 0.0;
};

BandMetrics measure_band(const std::vector<float>& x, double sample_rate, int start, int length,
                         double cutoff_hz) {
  const int end = std::min(int(x.size()), start + length);
  const int span = std::max(0, end - start);
  double sum_sq = 0.0;
  for (int i = start; i < end; ++i) sum_sq += double(x[size_t(i)]) * double(x[size_t(i)]);
  const double rms = span > 0 ? std::sqrt(sum_sq / double(span)) : 0.0;

  constexpr size_t kFft = 4096;
  const int hop = int(kFft / 2);
  double total_energy = 0.0;
  double high_energy = 0.0;
  std::vector<std::complex<double>> buf(kFft);
  int windows = 0;
  for (int pos = start; pos + int(kFft) <= end; pos += hop) {
    for (size_t i = 0; i < kFft; ++i) {
      const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * (double(i) + 0.5) / double(kFft));
      buf[i] = double(x[size_t(pos + int(i))]) * w;
    }
    radix2_fft(buf);
    for (size_t k = 1; k < kFft / 2; ++k) {
      const double p = std::norm(buf[k]);
      const double f = double(k) * sample_rate / double(kFft);
      total_energy += p;
      if (f >= cutoff_hz) high_energy += p;
    }
    ++windows;
  }
  if (windows == 0 && span > 0) {
    std::fill(buf.begin(), buf.end(), std::complex<double>(0.0, 0.0));
    const int n = std::min(span, int(kFft));
    for (int i = 0; i < n; ++i) {
      const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * (double(i) + 0.5) / double(n));
      buf[size_t(i)] = double(x[size_t(start + i)]) * w;
    }
    radix2_fft(buf);
    for (size_t k = 1; k < kFft / 2; ++k) {
      const double p = std::norm(buf[k]);
      const double f = double(k) * sample_rate / double(kFft);
      total_energy += p;
      if (f >= cutoff_hz) high_energy += p;
    }
  }
  const double ratio = high_energy / std::max(total_energy, 1.0e-300);
  return {10.0 * std::log10(std::max(ratio, 1.0e-30)), rms};
}

double window_rms(const std::vector<float>& x, int start, int length) {
  const int end = std::min(int(x.size()), start + length);
  if (end <= start) return 0.0;
  double sum_sq = 0.0;
  for (int i = start; i < end; ++i) sum_sq += double(x[size_t(i)]) * double(x[size_t(i)]);
  return std::sqrt(sum_sq / double(end - start));
}

struct Partial {
  double phase = 0.0;
  double level = 0.0;
};

Partial partial_at(const std::vector<float>& x, int start, int length, double turns_per_sample) {
  double re = 0.0;
  double im = 0.0;
  double weight = 0.0;
  for (int i = 0; i < length; ++i) {
    const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * (double(i) + 0.5) / double(length));
    const double angle = 2.0 * kPi * turns_per_sample * double(start + i);
    re += w * double(x[size_t(start + i)]) * std::cos(angle);
    im -= w * double(x[size_t(start + i)]) * std::sin(angle);
    weight += w;
  }
  return {std::atan2(im, re), 2.0 * std::hypot(re, im) / weight};
}

double refined_hz(const std::vector<float>& x, double sample_rate, int start, int length, int hop,
                  double hz) {
  for (int round = 0; round < 8; ++round) {
    const double f = hz / sample_rate;
    double turn = partial_at(x, start + hop, length, f).phase -
                  partial_at(x, start, length, f).phase;
    turn -= 2.0 * kPi * std::round(turn / (2.0 * kPi));
    hz += turn / (2.0 * kPi) * sample_rate / double(hop);
  }
  return hz;
}

double peak_between(const std::vector<float>& x, int first, int last) {
  double peak = 0.0;
  for (int i = first; i < last; ++i) peak = std::max(peak, std::fabs(double(x[size_t(i)])));
  return peak;
}

double third_difference_peak(const std::vector<float>& x, int first, int last) {
  double most = 0.0;
  for (int i = std::max(3, first); i < last; ++i) {
    const double d3 = double(x[size_t(i)]) - 3.0 * double(x[size_t(i - 1)]) +
                      3.0 * double(x[size_t(i - 2)]) - double(x[size_t(i - 3)]);
    most = std::max(most, std::fabs(d3));
  }
  return most;
}

std::vector<float> without_subsonics(const std::vector<float>& x, double sample_rate) {
  const double keep = std::exp(-2.0 * kPi * 20.0 / sample_rate);
  std::vector<float> y(x);
  for (int pass = 0; pass < 2; ++pass) {
    double last_in = 0.0;
    double last_out = 0.0;
    for (float& v : y) {
      const double in = double(v);
      last_out = in - last_in + keep * last_out;
      last_in = in;
      v = float(last_out);
    }
  }
  return y;
}

double t60_to_minus80_db(const std::vector<float>& x, double sample_rate) {
  const int win = std::max(64, int(std::lround(0.025 * sample_rate)));
  const int count = int(x.size()) / win;
  if (count < 4) return 0.0;
  std::vector<double> db(static_cast<size_t>(count), -300.0);
  double top = -300.0;
  int top_index = 0;
  for (int w = 0; w < count; ++w) {
    double sum_sq = 0.0;
    for (int i = 0; i < win; ++i) {
      const double v = double(x[size_t(w * win + i)]);
      sum_sq += v * v;
    }
    const double rms = std::sqrt(sum_sq / double(win));
    db[size_t(w)] = 20.0 * std::log10(std::max(rms, 1.0e-15));
    if (db[size_t(w)] > top) {
      top = db[size_t(w)];
      top_index = w;
    }
  }
  int last_above = top_index;
  for (int w = top_index; w < count; ++w) {
    if (db[size_t(w)] > top - 80.0) last_above = w;
  }
  const double t80 = double(last_above - top_index + 1) * double(win) / sample_rate;
  return t80 * (60.0 / 80.0);
}

}

TEST_CASE("string buzz: Parameter metadata matches specification") {
  const int idx = param_index("buzz");
  const pmo::ParamInfo& p = String::info.params[size_t(idx)];
  CHECK(std::string(p.id) == "buzz");
  CHECK(std::string(p.label) == "Buzz");
  CHECK(p.min == doctest::Approx(0.0f));
  CHECK(p.max == doctest::Approx(1.0f));
  CHECK(p.def == doctest::Approx(0.0f));
  CHECK(p.unit == pmo::Unit::Plain);
  CHECK(p.curve == pmo::Curve::middle(0.25f));
}

TEST_CASE("string buzz: off is bit-exact and returning through zero replays nothing") {
  constexpr int kFrames = 4 * 48000;
  BuzzParams p;
  p.f0 = 220.0;
  p.decay = 0.3f;
  p.brightness = 8.0f;
  p.position = 0.25f;
  p.buzz = 0.0f;

  const auto off_a = render_buzz(p, single_impulse(kFrames));
  const auto off_b = render_buzz(p, single_impulse(kFrames));
  require_bit_exact(off_a.outlets[size_t(String::kLeft)], off_b.outlets[size_t(String::kLeft)]);
  require_bit_exact(off_a.outlets[size_t(String::kLeft)], off_a.outlets[size_t(String::kRight)]);

  std::vector<float> buzz_curve(static_cast<size_t>(kFrames), 0.0f);
  for (int i = 0; i < 4800; ++i) buzz_curve[size_t(i)] = 1.0f;
  for (int i = 96000; i < kFrames; ++i) buzz_curve[size_t(i)] = 1.0f;
  const auto y = render_buzz(p, single_impulse(kFrames), &buzz_curve).outlets[size_t(String::kLeft)][0];
  require_clean(y);
  const double pluck = peak_between(y, 0, 4800);
  const double after = peak_between(y, 96000, kFrames);
  CAPTURE(pluck);
  CAPTURE(after);
  CHECK(after <= 1.0e-5 * pluck);
}

TEST_CASE("string buzz: high-band energy rises after 0.6 s and level stays within bounds over 1.2 s") {
  constexpr int kFrames = 57600;
  constexpr int kWinStart = 28800;
  constexpr int kWinLen = 28800;
  const std::vector<float> burst = noise_burst(kFrames, 48000.0, 0.015, 0.8f, 42u);
  const std::array<float, 5> levels = {0.0f, 0.25f, 0.5f, 0.75f, 1.0f};

  for (double hz : {110.0, 220.0, 440.0}) {
    std::array<BandMetrics, 5> metrics{};
    std::array<double, 5> full_rms{};
    for (size_t i = 0; i < levels.size(); ++i) {
      BuzzParams p;
      p.f0 = hz;
      p.decay = 2.0f;
      p.brightness = 8.0f;
      p.position = 0.25f;
      p.buzz = levels[i];
      const auto res = render_buzz(p, burst);
      const auto& x = res.outlets[size_t(String::kLeft)][0];
      require_clean(x);
      metrics[i] = measure_band(x, 48000.0, kWinStart, kWinLen, 4000.0);
      full_rms[i] = window_rms(x, 0, kFrames);
    }
    CAPTURE(hz);
    for (size_t i = 1; i < levels.size(); ++i) {
      CAPTURE(levels[i - 1]);
      CAPTURE(levels[i]);
      CAPTURE(metrics[i - 1].high_share_db);
      CAPTURE(metrics[i].high_share_db);
      CHECK(metrics[i].high_share_db >= metrics[i - 1].high_share_db - kBuzzStepDropMaxDb);
    }
    const double gain_db = metrics[4].high_share_db - metrics[0].high_share_db;
    CAPTURE(gain_db);
    CHECK(gain_db >= kBuzzHighBandGainMinDb);
    for (size_t i = 1; i < levels.size(); ++i) {
      const double rms_delta_db =
          20.0 * std::log10(std::max(full_rms[i], 1.0e-30) / std::max(full_rms[0], 1.0e-30));
      CAPTURE(levels[i]);
      CAPTURE(rms_delta_db);
      if (hz <= 110.0) {
        CHECK(std::fabs(rms_delta_db) <= kBuzzLevel110MaxDeltaDb);
      } else {
        CHECK(rms_delta_db >= -kBuzzLevelHighMaxDropDb);
        CHECK(rms_delta_db <= kBuzzLevel110MaxDeltaDb);
      }
    }
  }
}

TEST_CASE("string buzz: high partials swell at 0.3 s relative to off and fade with the level") {
  constexpr int kFrames = 3 * 48000;
  const std::vector<float> smooth = hann_burst(kFrames, 48000.0, 0.004, 0.9f);
  BuzzParams p_on;
  p_on.f0 = 220.0;
  p_on.decay = 1.2f;
  p_on.brightness = 8.0f;
  p_on.position = 0.25f;
  p_on.buzz = 1.0f;
  BuzzParams p_off = p_on;
  p_off.buzz = 0.0f;

  const auto y_on = render_buzz(p_on, smooth).outlets[size_t(String::kLeft)][0];
  const auto y_off = render_buzz(p_off, smooth).outlets[size_t(String::kLeft)][0];
  require_clean(y_on);
  require_clean(y_off);

  const double attack_rel = measure_band(y_on, 48000.0, 0, 1920, 4000.0).high_share_db -
                            measure_band(y_off, 48000.0, 0, 1920, 4000.0).high_share_db;
  const double at_03s_rel = measure_band(y_on, 48000.0, 12000, 4800, 4000.0).high_share_db -
                            measure_band(y_off, 48000.0, 12000, 4800, 4000.0).high_share_db;
  CAPTURE(attack_rel);
  CAPTURE(at_03s_rel);
  CHECK(at_03s_rel >= attack_rel + kBuzzSwellMinDb);

  const std::vector<float> quiet = hann_burst(48000, 48000.0, 0.004, 0.01f);
  const std::vector<float> loud = hann_burst(48000, 48000.0, 0.004, 0.9f);
  const auto loud_on = render_buzz(p_on, loud).outlets[size_t(String::kLeft)][0];
  const auto loud_off = render_buzz(p_off, loud).outlets[size_t(String::kLeft)][0];
  const auto quiet_on = render_buzz(p_on, quiet).outlets[size_t(String::kLeft)][0];
  const auto quiet_off = render_buzz(p_off, quiet).outlets[size_t(String::kLeft)][0];
  const double loud_boost = measure_band(loud_on, 48000.0, 12000, 4800, 4000.0).high_share_db -
                            measure_band(loud_off, 48000.0, 12000, 4800, 4000.0).high_share_db;
  const double quiet_boost = measure_band(quiet_on, 48000.0, 12000, 4800, 4000.0).high_share_db -
                             measure_band(quiet_off, 48000.0, 12000, 4800, 4000.0).high_share_db;
  CAPTURE(loud_boost);
  CAPTURE(quiet_boost);
  CHECK(loud_boost > quiet_boost + kBuzzFadeMinDb);
}

TEST_CASE("string buzz: stored energy never rises over 240 random renders including audio-rate Buzz") {
  constexpr int kRenders = 240;
  constexpr int kBlock = 16;
  const int n_params = int(String::info.params.size());
  const int p_pitch = param_index("pitch");
  const int p_decay = param_index("decay");
  const int p_bright = param_index("brightness");
  const int p_pos = param_index("position");
  const int p_ends = param_index("ends");
  const int p_disp = param_index("dispersion");
  const int p_glide = param_index("tension_glide");
  const int p_buzz = param_index("buzz");
  const int p_bspeed = param_index("bow_speed");
  const int p_bforce = param_index("bow_force");

  std::vector<double> rises(kRenders, 0.0);
  std::vector<double> left(kRenders, 0.0);
  std::vector<int> bad(kRenders, 0);

  pmot::parallel_for(kRenders, [&](int index) {
    const pmo::DenormalGuard guard;
    std::mt19937_64 rng(0xB0220000ull + uint64_t(index));
    std::uniform_real_distribution<double> u01(0.0, 1.0);
    constexpr std::array<double, 4> kRates = {44100.0, 48000.0, 96000.0, 192000.0};
    const double fs = kRates[size_t(index % 4)];
    const int frames = int(1.5 * fs) / kBlock * kBlock;

    const double f0 = 45.0 * std::pow(40.0, u01(rng));
    std::vector<double> base(static_cast<size_t>(n_params), 0.0);
    base[size_t(p_pitch)] = 69.0 + 12.0 * std::log2(f0 / 440.0);
    base[size_t(p_decay)] = u01(rng) < 0.5 ? 60.0 : 0.5 * std::pow(120.0, u01(rng));
    base[size_t(p_bright)] = u01(rng) < 0.4 ? 100.0 : std::pow(100.0, u01(rng));
    base[size_t(p_pos)] = 0.02 + 0.48 * u01(rng);
    base[size_t(p_ends)] = double(index % 2);
    base[size_t(p_disp)] = u01(rng) < 0.3 ? 0.0 : u01(rng);
    base[size_t(p_glide)] = u01(rng) < 0.4 ? 0.0 : u01(rng);
    base[size_t(p_buzz)] = u01(rng);
    base[size_t(p_bspeed)] = 0.0;
    base[size_t(p_bforce)] = 0.0;

    std::vector<double> freq(static_cast<size_t>(n_params), 0.0);
    std::vector<double> depth(static_cast<size_t>(n_params), 0.0);
    std::vector<int> shape(static_cast<size_t>(n_params), 0);
    const std::array<int, 7> movable = {p_pitch, p_decay, p_bright, p_pos, p_disp, p_glide, p_buzz};
    for (int p : movable) {
      if (p != p_buzz && u01(rng) < 0.65) continue;
      const double lo = double(String::info.params[size_t(p)].min);
      const double hi = double(String::info.params[size_t(p)].max);
      freq[size_t(p)] = 2.0 * std::pow(4000.0, u01(rng));
      depth[size_t(p)] = 0.5 * (hi - lo) * u01(rng);
      shape[size_t(p)] = int(rng() % 3);
    }

    String module;
    module.prepare(pmo::Setup{float(fs), kBlock});
    std::vector<pmo::LaneBits> steady(size_t(n_params), 0);
    pmo::GroupSignals group{};
    group.frames = kBlock;
    group.steady = steady.data();
    std::array<float, kBlock> in = {};
    std::array<float, 2 * kBlock> out = {};
    std::vector<float> params(size_t(n_params * kBlock), 0.0f);
    double before = -1.0;
    double first = 0.0;
    in[0] = 1.0f;

    for (int start = 0; start < frames; start += kBlock) {
      for (int p = 0; p < n_params; ++p) {
        const double lo = double(String::info.params[size_t(p)].min);
        const double hi = double(String::info.params[size_t(p)].max);
        for (int k = 0; k < kBlock; ++k) {
          double v = base[size_t(p)];
          if (depth[size_t(p)] > 0.0) {
            const double t = freq[size_t(p)] * double(start + k) / fs;
            const double phase = t - std::floor(t);
            const double w = shape[size_t(p)] == 0 ? std::sin(2.0 * kPi * phase)
                             : shape[size_t(p)] == 1 ? (phase < 0.5 ? 1.0 : -1.0)
                                                     : (2.0 * u01(rng) - 1.0);
            v = std::clamp(v + depth[size_t(p)] * w, lo, hi);
          }
          params[size_t(p * kBlock + k)] = float(v);
        }
        steady[size_t(p)] = depth[size_t(p)] == 0.0 && start > 0 ? pmo::kAllLanes : 0;
      }
      module.process(pmo::LaneIo(group, 0, start == 0, in.data(), params.data(), out.data(), kBlock));
      in[0] = 0.0f;
      for (float y : out) {
        if (!std::isfinite(y)) bad[size_t(index)] = 1;
      }
      const double energy = module.stored_energy();
      if (!std::isfinite(energy)) bad[size_t(index)] = 1;
      if (before > 1.0e-14)
        rises[size_t(index)] = std::max(rises[size_t(index)], energy / before - 1.0);
      if (double(start) >= 0.3 * fs) before = energy;
      if (start == 0) first = energy;
    }
    left[size_t(index)] = first > 0.0 ? before / first : 0.0;
  });

  double worst = 0.0;
  for (int i = 0; i < kRenders; ++i) {
    CAPTURE(i);
    CAPTURE(rises[size_t(i)]);
    CAPTURE(left[size_t(i)]);
    CHECK(bad[size_t(i)] == 0);
    CHECK(rises[size_t(i)] <= kBuzzEnergyRiseMax);
    CHECK(left[size_t(i)] <= 0.95);
    worst = std::max(worst, rises[size_t(i)]);
  }
  std::printf("BUZZ_STORED_ENERGY renders=%d worst_rise_per_block=%.3g\n", kRenders, worst);
}

TEST_CASE("string buzz: T60 to minus 80 dB never exceeds Decay by more than five percent") {
  struct Task {
    double hz = 220.0;
    int ends = 0;
    float brightness = 10.0f;
    float decay = 2.0f;
    int seconds = 4;
    double measured = 0.0;
    bool clean = true;
  };
  std::vector<Task> tasks;
  for (double hz : {110.0, 220.0, 440.0, 880.0, 1760.0})
    for (int ends : {0, 1})
      for (float brightness : {3.0f, 10.0f, 100.0f})
        tasks.push_back({hz, ends, brightness, 2.0f, 4, 0.0, true});
  for (double hz : {110.0, 440.0, 1760.0})
    for (int ends : {0, 1})
      tasks.push_back({hz, ends, 100.0f, 20.0f, 60, 0.0, true});

  pmot::parallel_for(int(tasks.size()), [&](int i) {
    Task& t = tasks[size_t(i)];
    BuzzParams p;
    p.f0 = t.hz;
    p.decay = t.decay;
    p.brightness = t.brightness;
    p.position = 0.25f;
    p.ends = t.ends;
    p.buzz = 1.0f;
    const int frames = t.seconds * 48000;
    const auto res = render_buzz(p, single_impulse(frames));
    const auto& x = res.outlets[size_t(String::kLeft)][0];
    const auto scan = pmo::analyze::scan_non_finite(x);
    t.clean = scan.nan_count == 0 && scan.pos_inf_count == 0 && scan.neg_inf_count == 0 &&
              scan.denormal_count == 0;
    t.measured = t60_to_minus80_db(without_subsonics(x, 48000.0), 48000.0);
  });

  for (const Task& t : tasks) {
    CAPTURE(t.hz);
    CAPTURE(t.ends);
    CAPTURE(t.brightness);
    CAPTURE(t.decay);
    CAPTURE(t.measured);
    CHECK(t.clean);
    CHECK(t.measured <= (1.0 + kBuzzT60OvershootMax) * double(t.decay));
  }
}

TEST_CASE("string buzz: tuning holds within five cents across frequencies and Buzz levels") {
  struct Task {
    double hz = 220.0;
    float buzz = 0.0f;
    double error = 0.0;
  };
  std::vector<Task> tasks;
  for (double hz : {110.0, 220.0, 440.0, 880.0, 1760.0})
    for (float buzz : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f}) tasks.push_back({hz, buzz, 0.0});

  pmot::parallel_for(int(tasks.size()), [&](int i) {
    Task& t = tasks[size_t(i)];
    BuzzParams p;
    p.f0 = t.hz;
    p.decay = 2.0f;
    p.brightness = 12.0f;
    p.position = 0.25f;
    p.buzz = t.buzz;
    constexpr int kFrames = 48000;
    const auto x = render_buzz(p, single_impulse(kFrames)).outlets[size_t(String::kLeft)][0];
    const double measured = refined_hz(x, 48000.0, 9600, 8192, 200, t.hz);
    t.error = cents_of(measured, t.hz);
  });

  for (const Task& t : tasks) {
    CAPTURE(t.hz);
    CAPTURE(t.buzz);
    CAPTURE(t.error);
    CHECK(std::fabs(t.error) <= kBuzzTuningMaxCents);
  }
}

TEST_CASE("string buzz: ramping Buzz has no click and blocks 1 and 64 are bit-identical") {
  constexpr int kFrames = 48000;
  BuzzParams p;
  p.f0 = 220.0;
  p.decay = 2.0f;
  p.brightness = 8.0f;
  p.position = 0.25f;

  std::vector<float> ramp(static_cast<size_t>(kFrames), 0.0f);
  for (int i = 12000; i < kFrames; ++i)
    ramp[size_t(i)] = float(std::clamp(double(i - 12000) / 2400.0, 0.0, 1.0));
  const auto y = render_buzz(p, hann_burst(kFrames, 48000.0, 0.003, 0.8f), &ramp)
                     .outlets[size_t(String::kLeft)][0];
  require_clean(y);
  const double pre_peak = peak_between(y, 9600, 12000);
  const double edge = third_difference_peak(y, 12000, 15000);
  CAPTURE(pre_peak);
  CAPTURE(edge);
  REQUIRE(pre_peak > 1.0e-3);
  CHECK(edge / pre_peak <= kBuzzRampEdgeMaxRatio);

  std::vector<float> stepped(static_cast<size_t>(kFrames), 0.0f);
  for (int i = 0; i < kFrames; ++i) stepped[size_t(i)] = ((i / 1024) % 2) ? 1.0f : 0.0f;
  BuzzParams p1 = p;
  p1.block = 1;
  BuzzParams p64 = p;
  p64.block = 64;
  const auto in = single_impulse(kFrames);
  const auto out1 = render_buzz(p1, in, &stepped).outlets[size_t(String::kLeft)];
  const auto out64 = render_buzz(p64, in, &stepped).outlets[size_t(String::kLeft)];
  require_bit_exact(out1, out64);
}

TEST_CASE("string buzz: sample rates 44.1, 48, 96 and 192 kHz stay tuned, bright and clean") {
  for (float fs : {44100.0f, 48000.0f, 96000.0f, 192000.0f}) {
    const int frames = int(std::lround(1.25 * double(fs))) / 16 * 16;
    const auto burst = noise_burst(frames, double(fs), 0.015, 0.8f, 99u);
    BuzzParams off;
    off.f0 = 220.0;
    off.decay = 2.0f;
    off.brightness = 8.0f;
    off.position = 0.25f;
    off.buzz = 0.0f;
    off.sample_rate = fs;
    BuzzParams on = off;
    on.buzz = 1.0f;

    const auto x_off = render_buzz(off, burst).outlets[size_t(String::kLeft)][0];
    const auto x_on = render_buzz(on, burst).outlets[size_t(String::kLeft)][0];
    require_clean(x_off);
    require_clean(x_on);

    const int start = int(std::lround(0.6 * double(fs)));
    const int len = int(std::lround(0.6 * double(fs)));
    const BandMetrics m_off = measure_band(x_off, double(fs), start, len, 1000.0);
    const BandMetrics m_on = measure_band(x_on, double(fs), start, len, 1000.0);
    const int fft_len = int(std::lround(0.2 * double(fs)));
    const int hop = int(std::lround(0.005 * double(fs)));
    const double err_cents = cents_of(refined_hz(x_on, double(fs), start, fft_len, hop, 220.0), 220.0);

    CAPTURE(fs);
    CAPTURE(m_off.high_share_db);
    CAPTURE(m_on.high_share_db);
    CAPTURE(err_cents);
    CHECK(m_on.high_share_db >= m_off.high_share_db + kBuzzHighBandGainMinDb);
    CHECK(std::fabs(err_cents) <= kBuzzTuningMaxCents);
  }
}

TEST_CASE("string buzz: CPU bench at 48 kHz block 16 and 16 Lanes") {
  constexpr int kFrames = 48000;
  ModuleRig rig = ModuleRig::of<String>(
      RigConfig{.lanes = 16, .block = 16, .sample_rate = 48000.0f, .seed = 35});
  rig.set_inlet(String::kIn, sine_lanes(16, kFrames, 1000.0, 48000.0, 0.1));
  rig.set_param(param_index("pitch"), const_lanes(16, kFrames, 69.0f));
  rig.set_param(param_index("decay"), const_lanes(16, kFrames, 2.0f));
  rig.set_param(param_index("brightness"), const_lanes(16, kFrames, 8.0f));
  rig.set_param(param_index("position"), const_lanes(16, kFrames, 0.25f));
  rig.set_param(param_index("ends"), const_lanes(16, kFrames, 0.0f));
  rig.set_param(param_index("dispersion"), const_lanes(16, kFrames, 0.0f));
  rig.set_param(param_index("tension_glide"), const_lanes(16, kFrames, 0.0f));
  rig.set_param(param_index("buzz"), const_lanes(16, kFrames, 1.0f));
  rig.set_param(param_index("bow_speed"), const_lanes(16, kFrames, 0.0f));
  rig.set_param(param_index("bow_force"), const_lanes(16, kFrames, 0.0f));
  const double ns = rig.bench(1.0);
  const double pct = percent_of_one_core(ns);
  std::printf("BENCH string_buzz ns_per_lane_second=%.1f percent_one_core_per_voice=%.5f "
              "estimate=%.2f\n",
              ns, pct, kBuzzCpuEstimatePercent);
  CHECK(std::isfinite(ns));
  CHECK(ns > 0.0);
#ifndef PMO_MODULE_CHECKS_SANITIZED
  CHECK(ns <= kBuzzCpuCeilingNs);
#endif
}
