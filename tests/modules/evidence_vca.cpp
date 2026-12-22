// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "vca/vca.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

namespace {

LaneSignals sine(int frames, double freq) {
  LaneSignals s(1, std::vector<float>(size_t(frames)));
  for (int i = 0; i < frames; ++i)
    s[0][size_t(i)] = float(std::sin(2.0 * 3.141592653589793 * freq * i / 48000.0));
  return s;
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  constexpr int kFrames = 48000;
  ModuleRig rig = ModuleRig::of<pmo::vca::Vca>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  rig.set_inlet(pmo::vca::Vca::kIn, sine(kFrames, 1000.0));
  rig.set_param(pmo::vca::Vca::kGain, sine(kFrames, 100.0));
  if (!rig.run(kFrames).write_wav(std::string(argv[1]) + "/vca_ringmod.wav", pmo::vca::Vca::kOut)) return 1;
  return 0;
}
