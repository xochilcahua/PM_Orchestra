// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "eq/eq.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

namespace {

struct XorShift {
  uint64_t s;
  uint32_t next() {
    s ^= s << 13;
    s ^= s >> 7;
    s ^= s << 17;
    return uint32_t(s >> 32);
  }
};

float note_from_hz(double hz) { return float(69.0 + 12.0 * (std::log(hz / 440.0) / std::log(2.0))); }

bool write_setting(const std::string& dir, const std::string& name, float low_gain,
                   float bell1_gain, float bell2_gain, float high_gain, bool stereo) {
  constexpr int kFrames = 480000;
  LaneSignals in(1, std::vector<float>(size_t(kFrames)));
  XorShift rng{0x9e3779b97f4a7c15ull};
  for (int i = 0; i < kFrames; ++i)
    in[0][size_t(i)] = float(int(rng.next() % 2000001u) - 1000000) * 1.0e-6f;
  ModuleRig rig = ModuleRig::of<pmo::eq::Eq>(
      RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f, .seed = 29});
  rig.set_inlet(pmo::eq::Eq::kLeftIn, in);
  if (stereo) rig.set_inlet(pmo::eq::Eq::kRightIn, in);
  auto param = [&](int p, float v) {
    rig.set_param(p, LaneSignals(1, std::vector<float>(size_t(kFrames), v)));
  };
  param(pmo::eq::Eq::kLowFreq, note_from_hz(120.0));
  param(pmo::eq::Eq::kLowGain, low_gain);
  param(pmo::eq::Eq::kBell1Freq, note_from_hz(600.0));
  param(pmo::eq::Eq::kBell1Gain, bell1_gain);
  param(pmo::eq::Eq::kBell1Q, 1.4f);
  param(pmo::eq::Eq::kBell2Freq, note_from_hz(2800.0));
  param(pmo::eq::Eq::kBell2Gain, bell2_gain);
  param(pmo::eq::Eq::kBell2Q, 0.9f);
  param(pmo::eq::Eq::kHighFreq, note_from_hz(8000.0));
  param(pmo::eq::Eq::kHighGain, high_gain);
  const pmo::testing::RigResult r = rig.run(kFrames);
  return r.write_wav(dir + "/" + name, stereo ? pmo::eq::Eq::kLeftOut : pmo::eq::Eq::kLeftOut);
}

double dtft_db(const std::vector<float>& h, double f, double fs) {
  constexpr double kPi = 3.14159265358979323846;
  const double w = 2.0 * kPi * f / fs;
  const double sre = std::cos(w), sim = -std::sin(w);
  double pre = 1.0, pim = 0.0, are = 0.0, aim = 0.0;
  for (size_t i = 0; i < h.size(); ++i) {
    are += double(h[i]) * pre;
    aim += double(h[i]) * pim;
    const double nre = pre * sre - pim * sim;
    pim = pre * sim + pim * sre;
    pre = nre;
    if ((i & 1023) == 1023) {
      const double m = std::sqrt(pre * pre + pim * pim);
      if (m > 0.0) {
        pre /= m;
        pim /= m;
      }
    }
  }
  const double mag = std::sqrt(are * are + aim * aim);
  return 20.0 * std::log10(std::max(mag, 1.0e-300));
}

bool write_magnitude(const std::string& dir) {
  constexpr int kFrames = 262144;
  LaneSignals in(1, std::vector<float>(size_t(kFrames), 0.0f));
  in[0][0] = 1.0f;
  const struct {
    const char* name;
    float low_gain, bell1_gain, bell2_gain, high_gain;
  } settings[] = {{"boost", 9.0f, -7.0f, 8.0f, -6.0f}, {"cut", -10.0f, 11.0f, -11.0f, 7.0f}};
  std::FILE* fp = std::fopen((dir + "/eq_magnitude.txt").c_str(), "wb");
  if (!fp) return false;
  bool ok = true;
  for (const auto& s : settings) {
    ModuleRig rig = ModuleRig::of<pmo::eq::Eq>(
        RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f, .seed = 29});
    rig.set_inlet(pmo::eq::Eq::kLeftIn, in);
    auto param = [&](int p, float v) {
      rig.set_param(p, LaneSignals(1, std::vector<float>(size_t(kFrames), v)));
    };
    param(pmo::eq::Eq::kLowFreq, note_from_hz(120.0));
    param(pmo::eq::Eq::kLowGain, s.low_gain);
    param(pmo::eq::Eq::kBell1Freq, note_from_hz(600.0));
    param(pmo::eq::Eq::kBell1Gain, s.bell1_gain);
    param(pmo::eq::Eq::kBell1Q, 1.4f);
    param(pmo::eq::Eq::kBell2Freq, note_from_hz(2800.0));
    param(pmo::eq::Eq::kBell2Gain, s.bell2_gain);
    param(pmo::eq::Eq::kBell2Q, 0.9f);
    param(pmo::eq::Eq::kHighFreq, note_from_hz(8000.0));
    param(pmo::eq::Eq::kHighGain, s.high_gain);
    const pmo::testing::RigResult r = rig.run(kFrames);
    const std::vector<float>& h = r.outlets[size_t(pmo::eq::Eq::kLeftOut)][0];
    for (double f = 20.0; f <= 20000.0; f *= 1.2589254117941673) {
      std::fprintf(fp, "%s left %.1f %.4f\n", s.name, f, dtft_db(h, f, 48000.0));
    }
  }
  ok = std::fclose(fp) == 0 && ok;
  return ok;
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  const std::string dir = argv[1];
  bool ok = true;
  ok = write_setting(dir, "eq_boost.wav", 9.0f, -7.0f, 8.0f, -6.0f, false) && ok;
  ok = write_setting(dir, "eq_cut.wav", -10.0f, 11.0f, -11.0f, 7.0f, false) && ok;
  ok = write_setting(dir, "eq_flat.wav", 0.0f, 0.0f, 0.0f, 0.0f, false) && ok;
  ok = write_magnitude(dir) && ok;
  return ok ? 0 : 1;
}
