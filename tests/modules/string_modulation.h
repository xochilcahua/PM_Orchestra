// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

#include "string/string.h"

namespace pmot::string_modulation {

using pmo::string::String;

constexpr int kParams = int(String::info.params.size());
constexpr std::array<const char*, 5> kShapes = {"sine", "square", "noise", "saw", "steps"};

struct Movement {
  int shape = 0;
  double hz = 0.0;
  double depth = 0.0;
  double phase = 0.0;
};

struct Setting {
  double sample_rate = 48000.0;
  std::array<double, kParams> base = {57.0, 2.0, 8.0, 0.25, 0.0, 0.0, 0.0};
  std::array<Movement, kParams> move = {};
};

inline double low_of(int p) { return double(String::info.params[size_t(p)].min); }
inline double high_of(int p) { return double(String::info.params[size_t(p)].max); }

inline std::vector<float> movement(const Setting& s, int p, int frames) {
  constexpr double kTwoPi = 6.283185307179586476925286766559;
  const Movement& m = s.move[size_t(p)];
  std::vector<float> out(size_t(frames), float(s.base[size_t(p)]));
  if (m.depth == 0.0) return out;
  std::mt19937 random(uint32_t(17 + p));
  std::uniform_real_distribution<double> uniform(-1.0, 1.0);
  const int hold = std::max(1, int(s.sample_rate / m.hz));
  double held = 0.0;
  for (int i = 0; i < frames; ++i) {
    double turn = m.hz * double(i) / s.sample_rate + m.phase;
    turn -= std::floor(turn);
    double w = 0.0;
    switch (m.shape) {
      case 0: w = std::sin(kTwoPi * turn); break;
      case 1: w = turn < 0.5 ? 1.0 : -1.0; break;
      case 2: w = uniform(random); break;
      case 3: w = 2.0 * turn - 1.0; break;
      default:
        if (i % hold == 0) held = uniform(random);
        w = held;
    }
    out[size_t(i)] = float(std::clamp(s.base[size_t(p)] + m.depth * w, low_of(p), high_of(p)));
  }
  return out;
}

inline std::vector<float> render(const Setting& s, int frames, int block,
                                 const std::vector<float>& input) {
  using namespace pmo::testing;
  ModuleRig rig = ModuleRig::of<String>(
      RigConfig{.lanes = 1, .block = block, .sample_rate = float(s.sample_rate), .seed = 35});
  rig.set_inlet(String::kIn, {input});
  for (int p = 0; p < kParams; ++p) rig.set_param(p, {movement(s, p, frames)});
  return rig.run(frames).outlets[size_t(String::kLeft)][0];
}

inline std::vector<float> render_impulse(const Setting& s, int frames, int block = 16) {
  std::vector<float> input(size_t(frames), 0.0f);
  input[0] = 1.0f;
  return render(s, frames, block, input);
}

struct Verdict {
  bool finite = true;
  double peak = 0.0;
  double regrowth_db = -200.0;
  double final_db = 0.0;
};

inline Verdict judge(const std::vector<float>& x, double sample_rate) {
  constexpr double kFloor = 3.1622776601683795e-5;
  Verdict v;
  const size_t window = size_t(sample_rate / 2.0);
  double first = 0.0, quietest = 1.0e10, level = 0.0;
  for (size_t start = 0; start + window <= x.size(); start += window) {
    double power = 0.0;
    for (size_t i = start; i < start + window; ++i) {
      if (!std::isfinite(x[i])) {
        v.finite = false;
        return v;
      }
      v.peak = std::max(v.peak, double(std::fabs(x[i])));
      power += double(x[i]) * double(x[i]);
    }
    level = std::max(kFloor, std::sqrt(power / double(window)));
    if (start == 0) first = level;
    if (level > kFloor) v.regrowth_db = std::max(v.regrowth_db, 20.0 * std::log10(level / quietest));
    quietest = std::min(quietest, level);
  }
  v.final_db = level > kFloor ? 20.0 * std::log10(level / first) : -200.0;
  return v;
}

class Generator {
 public:
  explicit Generator(uint64_t seed, double slowest_hz = 0.5)
      : random_(seed), slowest_(slowest_hz) {}

  double uniform() { return std::uniform_real_distribution<double>(0.0, 1.0)(random_); }
  int pick(int count) { return int(random_() % uint64_t(count)); }

  Setting setting() {
    constexpr std::array<double, 3> kRates = {44100.0, 48000.0, 96000.0};
    Setting s;
    s.sample_rate = kRates[size_t(pick(3))];
    const double f0 = 40.0 * std::pow(50.0, uniform());
    s.base[String::kPitch] = 69.0 + 12.0 * std::log2(f0 / 440.0);
    s.base[String::kDecay] = uniform() < 0.5 ? 60.0 : 0.5 * std::pow(120.0, uniform());
    s.base[String::kBrightness] = uniform() < 0.4 ? 100.0 : std::pow(100.0, uniform());
    s.base[String::kPosition] = 0.02 + 0.48 * uniform();
    s.base[String::kEnds] = double(pick(2));
    s.base[String::kDispersion] = uniform() < 0.3 ? 0.0 : uniform();
    s.base[String::kTensionGlide] = uniform() < 0.4 ? 0.0 : uniform();
    const bool all = uniform() < 0.3;
    constexpr std::array<int, 6> kMovable = {String::kPitch,    String::kDecay,
                                             String::kBrightness, String::kPosition,
                                             String::kDispersion, String::kTensionGlide};
    const int chosen = kMovable[size_t(pick(6))];
    for (int p : kMovable) {
      if (!all && p != chosen && uniform() < 0.85) continue;
      Movement& m = s.move[size_t(p)];
      m.shape = pick(int(kShapes.size()));
      m.hz = std::max(slowest_, rate(f0));
      m.depth = (high_of(p) - low_of(p)) *
                (uniform() < 0.3 ? 0.5 : std::pow(10.0, -4.0 * uniform()));
      m.phase = uniform();
    }
    return s;
  }

  Setting neighbour(Setting s, double reach) {
    for (int p = 0; p < kParams; ++p) {
      if (p != String::kEnds && uniform() < 0.4) {
        const double span = high_of(p) - low_of(p);
        s.base[size_t(p)] = std::clamp(s.base[size_t(p)] + 0.1 * span * reach * (uniform() - 0.5),
                                       low_of(p), high_of(p));
      }
      Movement& m = s.move[size_t(p)];
      if (m.depth == 0.0) continue;
      if (uniform() < 0.3) m.depth *= std::exp(reach * (2.0 * uniform() - 1.0));
      if (uniform() < 0.3) 
        m.hz = std::max(slowest_, m.hz * std::exp(0.05 * reach * (2.0 * uniform() - 1.0)));
      if (uniform() < 0.3) m.phase = uniform();
      if (uniform() < 0.1) m.shape = pick(int(kShapes.size()));
    }
    return s;
  }

 private:
  double rate(double f0) {
    constexpr std::array<double, 9> kRatios = {0.25, 0.5, 1.0, 1.5, 2.0, 3.0, 4.0, 6.0, 8.0};
    const double q = uniform();
    if (q < 0.45) return std::min(10000.0, f0 * kRatios[size_t(pick(9))]);
    if (q < 0.65)
      return std::min(10000.0, f0 * kRatios[size_t(pick(9))] * (0.99 + 0.02 * uniform()));
    return slowest_ * std::pow(10000.0 / slowest_, uniform());
  }

  std::mt19937_64 random_;
  double slowest_;
};

inline std::string describe(const Setting& s) {
  std::string text = "fs=" + std::to_string(int(s.sample_rate));
  for (int p = 0; p < kParams; ++p) {
    char part[160];
    const Movement& m = s.move[size_t(p)];
    std::snprintf(part, sizeof(part), " %s=%.5g", String::info.params[size_t(p)].id,
                  s.base[size_t(p)]);
    text += part;
    if (m.depth == 0.0) continue;
    std::snprintf(part, sizeof(part), "(%s %.6gHz depth %.4g phase %.3f)",
                  kShapes[size_t(m.shape)], m.hz, m.depth, m.phase);
    text += part;
  }
  return text;
}

}
