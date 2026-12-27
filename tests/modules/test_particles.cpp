// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/analyze/measure.h>
#include <pmo/rng.h>
#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "module_checks.h"
#include "particles/particles.h"

using namespace pmot::module_checks;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;
using pmo::particles::Particles;

namespace {

constexpr float kSr = 48000.0f;
constexpr int kBlock = 16;
constexpr double kLn1000 = 6.907755278982137;

struct Params {
  float density = 1000.0f;
  float decay = 0.2f;
  float grain = 0.5f;
  float grain_decay = 0.005f;
  float level = 1.0f;
};

ModuleRig make_rig(int lanes, float sr = kSr, uint64_t seed = 17) {
  return ModuleRig::of<Particles>(
      RigConfig{.lanes = lanes, .block = kBlock, .sample_rate = sr, .seed = seed});
}

void set_params(ModuleRig& rig, int lanes, int frames, const Params& p) {
  rig.set_param(Particles::kDensity, const_lanes(lanes, frames, p.density));
  rig.set_param(Particles::kDecay, const_lanes(lanes, frames, p.decay));
  rig.set_param(Particles::kGrain, const_lanes(lanes, frames, p.grain));
  rig.set_param(Particles::kGrainDecay, const_lanes(lanes, frames, p.grain_decay));
  rig.set_param(Particles::kLevel, const_lanes(lanes, frames, p.level));
}

RigResult run_particles(int lanes, int frames, float sr, const Params& p, const LaneSignals& shake,
                        uint64_t seed = 123) {
  ModuleRig rig = make_rig(lanes, sr, seed);
  rig.set_inlet(Particles::kShake, shake);
  set_params(rig, lanes, frames, p);
  return rig.run(frames);
}

RigResult run_const_shake(int frames, float sr, const Params& p, float shake_value = 1.0f,
                          uint64_t seed = 123) {
  return run_particles(1, frames, sr, p, const_lanes(1, frames, shake_value), seed);
}

int rounded_frames(double seconds, float sr) {
  const int raw = int(std::lround(seconds * double(sr)));
  return ((raw + kBlock - 1) / kBlock) * kBlock;
}

long count_random_changes(const std::vector<float>& random_out) {
  long count = 0;
  if (!random_out.empty() && pmot::bits(random_out[0]) != pmot::bits(0.0f)) ++count;
  for (size_t i = 1; i < random_out.size(); ++i)
    if (pmot::bits(random_out[i]) != pmot::bits(random_out[i - 1])) ++count;
  return count;
}

double expected_collisions(int frames, float density, float sr) {
  return double(frames) * (1.0 - std::exp(-double(density) / double(sr)));
}

double fitted_t60(const std::vector<double>& x, const std::vector<double>& y, double sr) {
  const double n = double(x.size());
  double sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0;
  for (size_t i = 0; i < x.size(); ++i) {
    sx += x[i];
    sy += y[i];
    sxx += x[i] * x[i];
    sxy += x[i] * y[i];
  }
  const double slope = (n * sxy - sx * sy) / (n * sxx - sx * sx);
  return -std::log(1000.0) / (slope * sr);
}

}

TEST_CASE("particles: ports and Parameters match the ticket") {
  REQUIRE(Particles::info.inlets.size() == 1);
  CHECK(std::string(Particles::info.inlets[Particles::kShake].id) == "shake");
  CHECK(std::string(Particles::info.inlets[Particles::kShake].label) == "Shake");
  REQUIRE(Particles::info.outlets.size() == 2);
  CHECK(std::string(Particles::info.outlets[Particles::kOut].id) == "out");
  CHECK(std::string(Particles::info.outlets[Particles::kOut].label) == "Out");
  CHECK(std::string(Particles::info.outlets[Particles::kRandom].id) == "random");
  CHECK(std::string(Particles::info.outlets[Particles::kRandom].label) == "Random");
  REQUIRE(Particles::info.params.size() == 5);
  const auto& density = Particles::info.params[Particles::kDensity];
  CHECK(std::string(density.id) == "density");
  CHECK(std::string(density.label) == "Density");
  CHECK(density.min == 1.0f);
  CHECK(density.max == 40000.0f);
  CHECK(density.def == 1000.0f);
  CHECK(density.unit == pmo::Unit::Plain);
  CHECK(density.curve == pmo::Curve::middle(300.0f));
  const auto& decay = Particles::info.params[Particles::kDecay];
  CHECK(std::string(decay.id) == "decay");
  CHECK(std::string(decay.label) == "Decay");
  CHECK(decay.min == 0.01f);
  CHECK(decay.max == 10.0f);
  CHECK(decay.def == 0.2f);
  CHECK(decay.unit == pmo::Unit::Seconds);
  CHECK(decay.curve == pmo::Curve::logarithmic());
  const auto& grain = Particles::info.params[Particles::kGrain];
  CHECK(std::string(grain.id) == "grain");
  CHECK(std::string(grain.label) == "Grain");
  CHECK(grain.min == 0.0f);
  CHECK(grain.max == 1.0f);
  CHECK(grain.def == 0.5f);
  CHECK(grain.unit == pmo::Unit::Plain);
  CHECK(grain.curve == pmo::Curve::linear());
  const auto& grain_decay = Particles::info.params[Particles::kGrainDecay];
  CHECK(std::string(grain_decay.id) == "grain_decay");
  CHECK(std::string(grain_decay.label) == "Grain Decay");
  CHECK(grain_decay.min == 0.001f);
  CHECK(grain_decay.max == 0.05f);
  CHECK(grain_decay.def == 0.005f);
  CHECK(grain_decay.unit == pmo::Unit::Seconds);
  CHECK(grain_decay.curve == pmo::Curve::logarithmic());
  const auto& level = Particles::info.params[Particles::kLevel];
  CHECK(std::string(level.id) == "level");
  CHECK(std::string(level.label) == "Level");
  CHECK(level.min == 0.0f);
  CHECK(level.max == 2.0f);
  CHECK(level.def == 1.0f);
  CHECK(level.unit == pmo::Unit::Plain);
}

TEST_CASE("particles: collision count matches fs*(1-exp(-Density/fs)) at 48 kHz") {
  constexpr int kFrames = 480000;
  for (float density : {10.0f, 100.0f, 1000.0f, 20000.0f, 40000.0f}) {
    Params p;
    p.density = density;
    p.decay = 10.0f;
    p.grain = 0.0f;
    const RigResult r = run_const_shake(kFrames, kSr, p, 1.0f, 4242);
    const long count = count_random_changes(r.outlets[Particles::kRandom][0]);
    const double expected = expected_collisions(kFrames, density, kSr);
    CAPTURE(density);
    CAPTURE(count);
    CAPTURE(expected);
    CHECK(std::fabs(double(count) - expected) <= 4.0 * std::sqrt(expected));
    if (density == 1000.0f) {
      CAPTURE(count);
      CHECK(std::fabs(double(count) - 9897.0) <= 398.0);
    }
  }
}

TEST_CASE("particles: same Density gives the formula count at 44.1 and 96 kHz") {
  for (float sr : {44100.0f, 96000.0f}) {
    const int frames = rounded_frames(10.0, sr);
    for (float density : {10.0f, 100.0f, 1000.0f, 20000.0f, 40000.0f}) {
      Params p;
      p.density = density;
      p.decay = 10.0f;
      p.grain = 0.0f;
      const RigResult r = run_const_shake(frames, sr, p, 1.0f, 4242);
      const long count = count_random_changes(r.outlets[Particles::kRandom][0]);
      const double expected = expected_collisions(frames, density, sr);
      CAPTURE(sr);
      CAPTURE(density);
      CAPTURE(count);
      CAPTURE(expected);
      CHECK(std::fabs(double(count) - expected) <= 4.0 * std::sqrt(expected));
    }
  }
}

TEST_CASE("particles: energy T60 is within 2 percent of Decay after Shake drops to zero") {
  for (float decay : {0.01f, 0.1f, 1.0f, 10.0f}) {
    constexpr int kPre = 4800;
    const int tail = int(std::ceil(double(decay) * double(kSr) * 1.1)) + 32;
    const int frames = ((kPre + tail + kBlock - 1) / kBlock) * kBlock;
    LaneSignals shake(1, std::vector<float>(size_t(frames), 0.0f));
    for (int i = 0; i < kPre; ++i) shake[0][size_t(i)] = 1.0f;
    Params p;
    p.density = 20000.0f;
    p.decay = decay;
    p.grain = 0.0f;
    p.grain_decay = 0.005f;
    const RigResult r = run_particles(1, frames, kSr, p, shake, 777);
    const std::vector<float>& out = r.outlets[Particles::kOut][0];
    const std::vector<float>& rnd = r.outlets[Particles::kRandom][0];
    std::vector<double> xs;
    std::vector<double> ys;
    double first = 0.0;
    for (int i = kPre; i < frames; ++i) {
      const bool hit = pmot::bits(rnd[size_t(i)]) != pmot::bits(rnd[size_t(i - 1)]);
      if (!hit) continue;
      const double v = std::fabs(double(out[size_t(i)]));
      if (!(v > 0.0)) continue;
      if (first == 0.0) first = v;
      if (v < first * 1.0e-4) break;
      xs.push_back(double(i - kPre));
      ys.push_back(std::log(v));
    }
    CAPTURE(decay);
    CAPTURE(xs.size());
    REQUIRE(xs.size() >= 10);
    const double measured = fitted_t60(xs, ys, double(kSr));
    CAPTURE(measured);
    CHECK(std::fabs(measured - double(decay)) <= 0.02 * double(decay));
  }
}

TEST_CASE("particles: energy follows max(E*decay, |Shake|) with absolute Shake") {
  constexpr int kFrames = 8192;
  LaneSignals shake(1, std::vector<float>(size_t(kFrames), 0.0f));
  for (int i = 0; i < kFrames; ++i) {
    const double t = double(i) / double(kSr);
    double v = 0.0;
    if ((i / 600) % 4 == 0)
      v = -0.45 + 0.10 * std::sin(2.0 * 3.141592653589793 * 13.0 * t);
    else if ((i / 600) % 4 == 1)
      v = 0.0;
    else if ((i / 600) % 4 == 2)
      v = 0.85 * std::sin(2.0 * 3.141592653589793 * 31.0 * t);
    else
      v = -0.9;
    shake[0][size_t(i)] = float(v);
  }
  Params p;
  p.density = 20000.0f;
  p.decay = 0.05f;
  p.grain = 0.0f;
  p.grain_decay = 0.005f;
  const RigResult r = run_particles(1, kFrames, kSr, p, shake, 909);
  const std::vector<float>& out = r.outlets[Particles::kOut][0];
  const std::vector<float>& rnd = r.outlets[Particles::kRandom][0];
  const double decay = std::exp(-kLn1000 / (double(p.decay) * double(kSr)));
  std::vector<double> expected(static_cast<size_t>(kFrames));
  double energy = 0.0;
  for (int i = 0; i < kFrames; ++i) {
    energy = std::max(energy * decay, std::fabs(double(shake[0][size_t(i)])));
    expected[size_t(i)] = energy;
  }
  double lo = 1.0e30, hi = 0.0;
  int ratio_count = 0;
  int negative_hits = 0;
  for (int i = 1; i < kFrames; ++i) {
    if (pmot::bits(rnd[size_t(i)]) == pmot::bits(rnd[size_t(i - 1)])) continue;
    const double e = expected[size_t(i)];
    if (e < 1.0e-3) continue;
    const double ratio = double(out[size_t(i)]) / e;
    lo = std::min(lo, ratio);
    hi = std::max(hi, ratio);
    ++ratio_count;
    if (shake[0][size_t(i)] < -0.05f) {
      ++negative_hits;
      CHECK(out[size_t(i)] > 0.0f);
    }
  }
  CAPTURE(ratio_count);
  CAPTURE(negative_hits);
  REQUIRE(ratio_count > 100);
  REQUIRE(negative_hits > 10);
  CHECK(hi > 0.0);
  CHECK((hi - lo) <= 1.0e-4 * hi);
  const double normalization = 1.0 / std::sqrt(1.0 + double(p.density) * double(p.grain_decay));
  CAPTURE(lo);
  CAPTURE(hi);
  CAPTURE(normalization);
  CHECK(std::fabs(hi - normalization) <= 1.0e-4 * normalization);
}

TEST_CASE("particles: Random is uniform in [-1, 1], centered, held between collisions and changes at collision") {
  constexpr int kFrames = 48000;
  Params p;
  p.density = 20000.0f;
  p.decay = 10.0f;
  p.grain = 0.0f;
  const RigResult r = run_const_shake(kFrames, kSr, p, 1.0f, 31337);
  const std::vector<float>& rnd = r.outlets[Particles::kRandom][0];
  const std::vector<float>& out = r.outlets[Particles::kOut][0];
  std::vector<float> values;
  values.reserve(5000);
  for (size_t i = 1; i < rnd.size() && values.size() < 5000; ++i) {
    if (pmot::bits(rnd[i]) == pmot::bits(rnd[i - 1])) continue;
    values.push_back(rnd[i]);
  }
  REQUIRE(values.size() == 5000);
  double sum = 0.0;
  double sum_sq = 0.0;
  for (float v : values) {
    CHECK(v >= -1.0f);
    CHECK(v <= 1.0f);
    sum += double(v);
    sum_sq += double(v) * double(v);
  }
  const double mean = sum / double(values.size());
  const double variance = sum_sq / double(values.size()) - mean * mean;
  CAPTURE(mean);
  CAPTURE(variance);
  CHECK(std::fabs(mean) <= 0.05);
  CHECK(std::fabs(variance - 1.0 / 3.0) <= 0.05);

  long collisions = 0;
  for (size_t i = 1; i < rnd.size(); ++i) {
    const bool changed = pmot::bits(rnd[i]) != pmot::bits(rnd[i - 1]);
    const bool impulse = out[i] != 0.0f;
    if (changed) ++collisions;
    CAPTURE(i);
    REQUIRE(changed == impulse);
    if (!changed) CHECK(out[i] == 0.0f);
  }
  CAPTURE(collisions);
  CHECK(collisions > 10000);
}

TEST_CASE("particles: presets reproduce STK densities at 44.1 kHz") {
  struct Preset {
    const char* name;
    float density;
    float decay;
    double rate;
  };
  const Preset presets[] = {
      {"maraca", 1090.37f, 0.157f, 1077.0},
      {"cabasa", 30568.0f, 0.052f, 22050.0},
      {"tambourine", 1400.0f, 0.104f, 1378.0},
      {"sleigh_bells", 1400.0f, 0.261f, 1378.0},
      {"bamboo", 52.0f, 1.57f, 52.0},
  };
  constexpr float kPresetSr = 44100.0f;
  const int frames = rounded_frames(10.0, kPresetSr);
  const double seconds = double(frames) / double(kPresetSr);
  for (const Preset& preset : presets) {
    Params p;
    p.density = preset.density;
    p.decay = preset.decay;
    p.grain = 0.0f;
    const RigResult r = run_const_shake(frames, kPresetSr, p, 1.0f, 5150);
    const long count = count_random_changes(r.outlets[Particles::kRandom][0]);
    const double expected = preset.rate * seconds;
    CAPTURE(preset.name);
    CAPTURE(count);
    CAPTURE(expected);
    CHECK(std::fabs(double(count) - expected) <= 4.0 * std::sqrt(expected));
  }
}

TEST_CASE("particles: the same seed is bit-identical and different Lanes differ") {
  constexpr int kFrames = 48000;
  Params p;
  p.density = 1000.0f;
  p.decay = 0.2f;
  p.grain = 0.6f;
  p.grain_decay = 0.005f;
  p.level = 1.0f;
  LaneSignals shake(2, std::vector<float>(size_t(kFrames), 0.0f));
  for (int l = 0; l < 2; ++l)
    for (int i = 0; i < kFrames; ++i)
      shake[size_t(l)][size_t(i)] = 0.6f + 0.3f * float(std::sin(0.001 * double(i * (l + 1))));
  const RigResult a = run_particles(2, kFrames, kSr, p, shake, 888);
  const RigResult b = run_particles(2, kFrames, kSr, p, shake, 888);
  require_bit_exact(a.outlets[Particles::kOut], b.outlets[Particles::kOut]);
  require_bit_exact(a.outlets[Particles::kRandom], b.outlets[Particles::kRandom]);
  long diff_out = 0;
  long diff_random = 0;
  for (int i = 0; i < kFrames; ++i) {
    if (pmot::bits(a.outlets[Particles::kOut][0][size_t(i)]) !=
        pmot::bits(a.outlets[Particles::kOut][1][size_t(i)]))
      ++diff_out;
    if (pmot::bits(a.outlets[Particles::kRandom][0][size_t(i)]) !=
        pmot::bits(a.outlets[Particles::kRandom][1][size_t(i)]))
      ++diff_random;
  }
  CAPTURE(diff_out);
  CAPTURE(diff_random);
  CHECK(diff_out > 100);
  CHECK(diff_random > 10);
}

TEST_CASE("particles: output is normalised by sqrt(1 + Density*GrainDecay)") {
  constexpr int kFrames = 96000;
  for (float density : {10.0f, 1000.0f, 40000.0f}) {
    for (float grain_decay : {0.001f, 0.005f, 0.05f}) {
      for (float level : {0.5f, 1.0f, 2.0f}) {
        Params p;
        p.density = density;
        p.decay = 10.0f;
        p.grain = 0.0f;
        p.grain_decay = grain_decay;
        p.level = level;
        const RigResult r = run_const_shake(kFrames, kSr, p, 1.0f, 606);
        const std::vector<float>& rnd = r.outlets[Particles::kRandom][0];
        const std::vector<float>& out = r.outlets[Particles::kOut][0];
        const double expected =
            double(level) / std::sqrt(1.0 + double(density) * double(grain_decay));
        long hits = 0;
        double worst = 0.0;
        for (size_t i = 1; i < rnd.size(); ++i) {
          if (pmot::bits(rnd[i]) == pmot::bits(rnd[i - 1])) continue;
          ++hits;
          worst = std::max(worst, std::fabs(double(out[i]) - expected));
        }
        CAPTURE(density);
        CAPTURE(grain_decay);
        CAPTURE(level);
        CAPTURE(hits);
        CAPTURE(worst);
        REQUIRE(hits > 0);
        CHECK(worst <= 1.0e-4 * expected);
      }
    }
  }
}

TEST_CASE("particles: Grain blends impulse to noise and Grain Decay sets the burst T60") {
  constexpr int kFrames = 48000;
  Params p;
  p.density = 1000.0f;
  p.decay = 10.0f;
  p.grain_decay = 0.005f;
  p.grain = 0.0f;
  const RigResult r0 = run_const_shake(kFrames, kSr, p, 1.0f, 2718);
  p.grain = 0.35f;
  const RigResult rm = run_const_shake(kFrames, kSr, p, 1.0f, 2718);
  p.grain = 1.0f;
  const RigResult r1 = run_const_shake(kFrames, kSr, p, 1.0f, 2718);
  const std::vector<float>& out0 = r0.outlets[Particles::kOut][0];
  const std::vector<float>& outm = rm.outlets[Particles::kOut][0];
  const std::vector<float>& out1 = r1.outlets[Particles::kOut][0];
  const std::vector<float>& rnd = r0.outlets[Particles::kRandom][0];
  double worst = 0.0;
  long tail_noise = 0;
  long sparse = 0;
  for (size_t i = 1; i < out0.size(); ++i) {
    const double expected = 0.65 * double(out0[i]) + 0.35 * double(out1[i]);
    worst = std::max(worst, std::fabs(double(outm[i]) - expected));
    const bool changed = pmot::bits(rnd[i]) != pmot::bits(rnd[i - 1]);
    if (!changed && out1[i] != 0.0f) ++tail_noise;
    if (!changed && out0[i] != 0.0f) ++sparse;
  }
  CAPTURE(worst);
  CAPTURE(tail_noise);
  CAPTURE(sparse);
  CHECK(worst <= 1.0e-6);
  CHECK(tail_noise > 1000);
  CHECK(sparse == 0);

  for (float grain_decay : {0.001f, 0.005f, 0.05f}) {
    constexpr int kBurstFrames = 480000;
    Params b;
    b.density = 1.0f;
    b.decay = 10.0f;
    b.grain = 1.0f;
    b.grain_decay = grain_decay;
    b.level = 1.0f;
    const RigResult r = run_const_shake(kBurstFrames, kSr, b, 1.0f, 1618);
    const std::vector<float>& out = r.outlets[Particles::kOut][0];
    const std::vector<float>& random = r.outlets[Particles::kRandom][0];
    int start = -1;
    double first = 0.0;
    for (int i = 1; i < kBurstFrames; ++i) {
      if (pmot::bits(random[size_t(i)]) == pmot::bits(random[size_t(i - 1)])) continue;
      if (std::fabs(double(out[size_t(i)])) > 0.05) {
        start = i;
        first = out[size_t(i)];
        break;
      }
    }
    CAPTURE(grain_decay);
    REQUIRE(start >= 0);
    const int samples = std::min(int(std::ceil(0.5 * double(grain_decay) * double(kSr))), 200) + 8;
    std::vector<double> xs;
    std::vector<double> ys;
    for (int k = 0; k < samples && size_t(start + k) < out.size(); ++k) {
      const double v = std::fabs(double(out[size_t(start + k)]));
      if (!(v > 0.0)) break;
      xs.push_back(double(k));
      ys.push_back(std::log(v));
    }
    REQUIRE(xs.size() >= 8);
    double slope_num = 0.0, slope_den = 0.0, mx = 0.0, my = 0.0;
    for (size_t i = 0; i < xs.size(); ++i) {
      mx += xs[i];
      my += ys[i];
    }
    mx /= double(xs.size());
    my /= double(xs.size());
    for (size_t i = 0; i < xs.size(); ++i) {
      slope_num += (xs[i] - mx) * (ys[i] - my);
      slope_den += (xs[i] - mx) * (xs[i] - mx);
    }
    const double slope = slope_num / slope_den;
    const double measured = -std::log(1000.0) / (slope * double(kSr));
    CAPTURE(measured);
    CAPTURE(first);
    CHECK(std::fabs(measured - double(grain_decay)) <= 0.01 * double(grain_decay));
  }
}

TEST_CASE("particles: max_silent_frames reports mean collision gap times 5") {
  for (float density : {1.0f, 10.0f, 100.0f, 1000.0f, 20000.0f, 40000.0f}) {
    constexpr int kFrames = 32;
    ModuleRig rig = make_rig(1, kSr, 919);
    rig.set_inlet(Particles::kShake, const_lanes(1, kFrames, 1.0f));
    Params p;
    p.density = density;
    set_params(rig, 1, kFrames, p);
    rig.run(kFrames);
    const int got = rig.max_silent_frames();
    const double p_hit = 1.0 - std::exp(-double(density) / double(kSr));
    const double expected = 5.0 / p_hit;
    CAPTURE(density);
    CAPTURE(got);
    CAPTURE(expected);
    CHECK(std::fabs(double(got) - expected) <= 1.0);
  }
}

TEST_CASE("particles: Shake 1 at maximum Density for 60 s stays bounded and clean") {
  constexpr int kFrames = 60 * 48000;
  Params p;
  p.density = 40000.0f;
  p.decay = 10.0f;
  p.grain = 1.0f;
  p.grain_decay = 0.05f;
  p.level = 1.0f;
  const RigResult r = run_const_shake(kFrames, kSr, p, 1.0f, 4040);
  const double peak = require_stable(r, 2.0 * double(p.level));
  CAPTURE(peak);
  CHECK(peak <= 2.0 * double(p.level));
}

TEST_CASE("particles: peak is at most 2*Level at every Density") {
  constexpr int kFrames = 24000;
  for (float density : {1.0f, 10.0f, 37.0f, 100.0f, 1000.0f, 5000.0f, 20000.0f, 30568.0f, 40000.0f}) {
    for (float grain : {0.0f, 0.5f, 1.0f}) {
      for (float grain_decay : {0.001f, 0.005f, 0.05f}) {
        Params p;
        p.density = density;
        p.decay = 0.2f;
        p.grain = grain;
        p.grain_decay = grain_decay;
        p.level = 1.0f;
        const RigResult r = run_const_shake(kFrames, kSr, p, 1.0f, 7070);
        const double peak = require_stable(r, 2.0 * double(p.level));
        CAPTURE(density);
        CAPTURE(grain);
        CAPTURE(grain_decay);
        CAPTURE(peak);
        CHECK(peak <= 2.0 * double(p.level));
      }
    }
  }
}

TEST_CASE("particles: audio-rate Shake, Density, Decay and Grain stay finite and clean") {
  constexpr int kFrames = 240000;
  ModuleRig rig = make_rig(1, kSr, 303);
  LaneSignals shake(1, std::vector<float>(size_t(kFrames)));
  LaneSignals density(1, std::vector<float>(size_t(kFrames)));
  LaneSignals decay(1, std::vector<float>(size_t(kFrames)));
  LaneSignals grain(1, std::vector<float>(size_t(kFrames)));
  LaneSignals grain_decay(1, std::vector<float>(size_t(kFrames)));
  for (int i = 0; i < kFrames; ++i) {
    const double t = double(i) / double(kSr);
    const double slow = 2.0 * 3.141592653589793 * 3.0 * t;
    const double fast = 2.0 * 3.141592653589793 * 137.0 * t;
    shake[0][size_t(i)] = float(std::sin(slow) * std::sin(2.0 * 3.141592653589793 * 53.0 * t));
    density[0][size_t(i)] = float(1.0 + 39999.0 * (0.5 + 0.5 * std::sin(fast)));
    decay[0][size_t(i)] = float(0.01 * std::exp(std::log(1000.0) * (0.5 + 0.5 * std::sin(fast * 0.73))));
    grain[0][size_t(i)] = float(0.5 + 0.5 * std::sin(fast * 0.41));
    grain_decay[0][size_t(i)] =
        float(0.001 * std::exp(std::log(50.0) * (0.5 + 0.5 * std::sin(fast * 0.29))));
  }
  rig.set_inlet(Particles::kShake, shake);
  rig.set_param(Particles::kDensity, density);
  rig.set_param(Particles::kDecay, decay);
  rig.set_param(Particles::kGrain, grain);
  rig.set_param(Particles::kGrainDecay, grain_decay);
  rig.set_param(Particles::kLevel, const_lanes(1, kFrames, 1.0f));
  const RigResult r = rig.run(kFrames);
  const double peak = require_stable(r, 64.0);
  CAPTURE(peak);
  for (const auto& outlet : r.outlets)
    for (const auto& lane : outlet) require_clean(lane);
}

TEST_CASE("particles: collision probability matches 1-exp(-Density/fs) across the range") {
  for (float sr : {44100.0f, 48000.0f, 96000.0f}) {
    for (float y : {0.0001f, 0.001f, 0.01f, 0.02f, 0.04f, 0.055f, 0.0624f}) {
      const float density = y * sr;
      const double expected = -std::expm1(-double(density) / double(sr));
      const float got = pmo::particles::collision_probability(density, sr);
      CAPTURE(sr);
      CAPTURE(density);
      CAPTURE(got);
      CAPTURE(expected);
      CHECK(std::fabs(double(got) - expected) <= 1.0e-6 * expected);
    }
    for (float density : {3000.0f, 5000.0f, 10000.0f, 20000.0f, 30568.0f, 40000.0f}) {
      const double expected = -std::expm1(-double(density) / double(sr));
      const float got = pmo::particles::collision_probability(density, sr);
      CAPTURE(sr);
      CAPTURE(density);
      CAPTURE(got);
      CAPTURE(expected);
      CHECK(std::fabs(double(got) - expected) <= 5.0e-5 * expected);
    }
  }
}

TEST_CASE("particles: default max_silent_frames matches default Density before any block") {
  ModuleRig rig = make_rig(1, kSr, 17);
  const int got = rig.max_silent_frames();
  const double expected = 5.0 / (1.0 - std::exp(-1000.0 / double(kSr)));
  CAPTURE(got);
  CAPTURE(expected);
  CHECK(std::fabs(double(got) - expected) <= 1.0);
}

TEST_CASE("particles: a collision writes the RNG Random value and adds energy times noise to the grain") {
  constexpr int kFrames = 512;
  Params p;
  p.density = 1000.0f;
  p.decay = 10.0f;
  p.grain = 1.0f;
  p.grain_decay = 0.005f;
  p.level = 1.0f;
  const uint64_t seed = 12345;
  const RigResult r = run_const_shake(kFrames, kSr, p, 1.0f, seed);
  pmo::Rng rng;
  rng.seed(seed, 0, 0);
  const double probability = -std::expm1(-double(p.density) / double(kSr));
  const double decay = std::exp(-kLn1000 / (double(p.decay) * double(kSr)));
  const double grain_decay = std::exp(-kLn1000 / (double(p.grain_decay) * double(kSr)));
  const double norm = 1.0 / std::sqrt(1.0 + double(p.density) * double(p.grain_decay));
  double energy = 0.0;
  double grain = 0.0;
  float random = 0.0f;
  double worst = 0.0;
  long hits = 0;
  for (int i = 0; i < kFrames; ++i) {
    const float collision_draw = rng.uniform();
    const float random_draw = rng.uniform_signed();
    const float noise_draw = rng.uniform_signed();
    energy = std::max(energy * decay, 1.0);
    grain = grain * grain_decay;
    if (double(collision_draw) < probability) {
      random = random_draw;
      grain = grain + energy * double(noise_draw);
      ++hits;
    }
    const double expected_out = grain * norm * double(p.level);
    CHECK(pmot::same(r.outlets[Particles::kRandom][0][size_t(i)], random));
    worst = std::max(worst, std::fabs(double(r.outlets[Particles::kOut][0][size_t(i)]) - expected_out));
  }
  CAPTURE(hits);
  CAPTURE(worst);
  CHECK(hits > 0);
  CHECK(worst <= 2.0e-4);
}

TEST_CASE("particles: CPU bench at 48 kHz, block 16, Release, 16 Lanes is within 0.5 percent per Voice") {
  constexpr int kFrames = 48000;
  for (float density : {1000.0f, 40000.0f}) {
    ModuleRig rig = make_rig(16, kSr, 41);
    rig.set_inlet(Particles::kShake, const_lanes(16, kFrames, 1.0f));
    Params p;
    p.density = density;
    p.decay = 10.0f;
    p.grain = 1.0f;
    p.grain_decay = 0.005f;
    p.level = 1.0f;
    set_params(rig, 16, kFrames, p);
    const double ns = rig.bench(1.0);
    const double percent = percent_of_one_core(ns);
    std::printf("BENCH particles density=%.0f ns_per_lane_second=%.1f percent_one_core_per_voice=%.5f\n",
                double(density), ns, percent);
    CHECK(std::isfinite(ns));
    CHECK(ns > 0.0);
#ifndef PMO_MODULE_CHECKS_SANITIZED
    CHECK(percent <= 0.5);
#endif
  }
}
