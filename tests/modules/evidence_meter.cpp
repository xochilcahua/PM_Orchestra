// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <string>
#include <vector>

#include "meter/meter.h"

using pmo::meter_block::Meter;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  constexpr int kFrames = 4800;
  const int in = pmo::index_of(Meter::info.inlets, "in");
  const int out = pmo::index_of(Meter::info.outlets, "out");
  if (in < 0 || out < 0) return 1;
  LaneSignals sig(1, std::vector<float>(size_t(kFrames), 0.0f));
  for (int i = 0; i < kFrames; ++i)
    sig[0][size_t(i)] = float(0.5 * std::sin(2.0 * 3.141592653589793 * 100.0 * double(i) / 48000.0));
  ModuleRig rig = ModuleRig::of<Meter>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  rig.set_inlet(in, sig);
  if (!rig.run(kFrames).write_wav(std::string(argv[1]) + "/meter_pass.wav", out)) return 1;
  return 0;
}
