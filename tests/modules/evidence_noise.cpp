// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/testing/module_rig.h>

#include <string>

#include "noise/noise.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

namespace {

bool write_rig(const std::string& dir, const std::string& name, float colour, float density,
               float rate) {
  constexpr int kFrames = 480000;
  ModuleRig rig = ModuleRig::of<pmo::noise::Noise>(
      RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f, .seed = 19});
  rig.set_param(pmo::noise::Noise::kColor, LaneSignals(1, std::vector<float>(kFrames, colour)));
  rig.set_param(pmo::noise::Noise::kDensity, LaneSignals(1, std::vector<float>(kFrames, density)));
  rig.set_param(pmo::noise::Noise::kRate, LaneSignals(1, std::vector<float>(kFrames, rate)));
  rig.set_param(pmo::noise::Noise::kSeed, LaneSignals(1, std::vector<float>(kFrames, 12345.0f)));
  return rig.run(kFrames).write_wav(dir + "/" + name, pmo::noise::Noise::kOut);
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  const std::string dir = argv[1];
  const float rate_min = pmo::noise::Noise::info.params[size_t(pmo::noise::Noise::kRate)].min;
  bool ok = true;
  ok = write_rig(dir, "noise_violet.wav", 0.0f, 0.0f, rate_min) && ok;
  ok = write_rig(dir, "noise_white.wav", 1.0f, 0.0f, rate_min) && ok;
  ok = write_rig(dir, "noise_pink.wav", 2.0f, 0.0f, rate_min) && ok;
  ok = write_rig(dir, "noise_brown.wav", 3.0f, 0.0f, rate_min) && ok;
  ok = write_rig(dir, "noise_dust.wav", 1.0f, 100.0f, rate_min) && ok;
  ok = write_rig(dir, "noise_clocked.wav", 1.0f, 0.0f, 69.0f) && ok;
  return ok ? 0 : 1;
}
