// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <string>
#include <vector>

#include "gate_length/gate_length.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

namespace {

LaneSignals constant(int frames, float v) {
  return LaneSignals(1, std::vector<float>(size_t(frames), v));
}

LaneSignals triggers(int frames, int period) {
  LaneSignals s(1, std::vector<float>(size_t(frames), 0.0f));
  for (int i = 0; i < frames; i += period) s[0][size_t(i)] = 1.0f;
  return s;
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  constexpr int kFrames = 48000;
  using pmo::gate_length_block::GateLength;
  const int in = pmo::index_of(GateLength::info.inlets, "in");
  const int out = pmo::index_of(GateLength::info.outlets, "out");
  const int model = pmo::index_of(GateLength::info.params, "model");
  const int length = pmo::index_of(GateLength::info.params, "length");
  if (in < 0 || out < 0 || model < 0 || length < 0) return 1;
  ModuleRig rig =
      ModuleRig::of<GateLength>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  rig.set_inlet(in, triggers(kFrames, 12000));
  rig.set_param(model, constant(kFrames, 0.0f));
  rig.set_param(length, constant(kFrames, 0.1f));
  if (!rig.run(kFrames).write_wav(std::string(argv[1]) + "/gate_length_fixed.wav", out)) return 1;
  return 0;
}
