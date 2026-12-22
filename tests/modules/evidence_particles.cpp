// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <string>
#include <vector>

#include "particles/particles.h"

using pmo::particles::Particles;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr int kBlock = 16;
constexpr double kPi = 3.141592653589793;

bool write_case(const std::string& dir, const std::string& name, float sr, int frames,
                float density, float decay, float grain, float grain_decay, const LaneSignals& shake) {
  ModuleRig rig = ModuleRig::of<Particles>(
      RigConfig{.lanes = 1, .block = kBlock, .sample_rate = sr, .seed = 19});
  rig.set_inlet(Particles::kShake, shake);
  rig.set_param(Particles::kDensity, LaneSignals(1, std::vector<float>(size_t(frames), density)));
  rig.set_param(Particles::kDecay, LaneSignals(1, std::vector<float>(size_t(frames), decay)));
  rig.set_param(Particles::kGrain, LaneSignals(1, std::vector<float>(size_t(frames), grain)));
  rig.set_param(Particles::kGrainDecay,
                LaneSignals(1, std::vector<float>(size_t(frames), grain_decay)));
  rig.set_param(Particles::kLevel, LaneSignals(1, std::vector<float>(size_t(frames), 1.0f)));
  const RigResult r = rig.run(frames);
  return r.write_wav(dir + "/" + name, Particles::kOut);
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  const std::string dir = argv[1];
  constexpr float kPresetSr = 44100.0f;
  constexpr int kPresetFrames = 88208;
  const LaneSignals steady = LaneSignals(1, std::vector<float>(size_t(kPresetFrames), 1.0f));
  constexpr int kShakeFrames = 3 * 48000;
  LaneSignals envelope(1, std::vector<float>(size_t(kShakeFrames), 0.0f));
  for (int i = 0; i < kShakeFrames; ++i) {
    const double t = double(i) / 48000.0;
    double v = 0.0;
    for (int n = 0; n < 3; ++n) {
      const double onset = 0.15 + 1.0 * double(n);
      const double u = (t - onset) / 0.35;
      if (u >= 0.0 && u <= 1.0) v += std::sin(kPi * u) * (0.7 + 0.15 * double(n));
    }
    envelope[0][size_t(i)] = float(v);
  }
  bool ok = true;
  ok = write_case(dir, "particles_maraca.wav", kPresetSr, kPresetFrames, 1090.37f, 0.157f, 0.65f,
                  0.0025f, steady) && ok;
  ok = write_case(dir, "particles_cabasa.wav", kPresetSr, kPresetFrames, 30568.0f, 0.052f, 0.65f,
                  0.0015f, steady) && ok;
  ok = write_case(dir, "particles_tambourine.wav", kPresetSr, kPresetFrames, 1400.0f, 0.104f, 0.65f,
                  0.0030f, steady) && ok;
  ok = write_case(dir, "particles_sleigh_bells.wav", kPresetSr, kPresetFrames, 1400.0f, 0.261f,
                  0.65f, 0.0050f, steady) && ok;
  ok = write_case(dir, "particles_bamboo.wav", kPresetSr, kPresetFrames, 52.0f, 1.57f, 0.65f, 0.0040f,
                  steady) && ok;
  ok = write_case(dir, "particles_shake_envelope.wav", 48000.0f, kShakeFrames, 1000.0f, 0.2f, 0.5f,
                  0.005f, envelope) && ok;
  return ok ? 0 : 1;
}
