// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <string>
#include <vector>

#include "function/function.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

namespace {

LaneSignals ramp(int frames, float lo, float hi) {
  LaneSignals s(1, std::vector<float>(size_t(frames), 0.0f));
  for (int i = 0; i < frames; ++i)
    s[0][size_t(i)] = lo + (hi - lo) * float(i) / float(frames - 1);
  return s;
}

LaneSignals constant(int frames, float v) {
  return LaneSignals(1, std::vector<float>(size_t(frames), v));
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  constexpr int kFrames = 48000;
  using pmo::function_block::Function;
  const int in = pmo::index_of(Function::info.inlets, "in");
  const int out = pmo::index_of(Function::info.outlets, "out");
  const int model = pmo::index_of(Function::info.params, "model");
  if (in < 0 || out < 0 || model < 0) return 1;
  ModuleRig rig = ModuleRig::of<Function>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  rig.set_inlet(in, ramp(kFrames, -4.0f, 4.0f));
  rig.set_param(model, constant(kFrames, 6.0f));
  if (!rig.run(kFrames).write_wav(std::string(argv[1]) + "/function_atan.wav", out)) return 1;
  return 0;
}
