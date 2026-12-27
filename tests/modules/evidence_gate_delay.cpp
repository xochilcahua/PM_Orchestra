// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <string>
#include <vector>

#include "gate_delay/gate_delay.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

namespace {

LaneSignals constant(int frames, float v) {
  return LaneSignals(1, std::vector<float>(size_t(frames), v));
}

LaneSignals gates(int frames, int period, int width) {
  LaneSignals s(1, std::vector<float>(size_t(frames), 0.0f));
  for (int i = 0; i < frames; ++i) s[0][size_t(i)] = (i % period < width) ? 1.0f : 0.0f;
  return s;
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  constexpr int kFrames = 48000;
  using pmo::gate_delay_block::GateDelay;
  const int in = pmo::index_of(GateDelay::info.inlets, "in");
  const int out = pmo::index_of(GateDelay::info.outlets, "out");
  const int time = pmo::index_of(GateDelay::info.params, "time");
  if (in < 0 || out < 0 || time < 0) return 1;
  ModuleRig rig =
      ModuleRig::of<GateDelay>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  rig.set_inlet(in, gates(kFrames, 12000, 2400));
  rig.set_param(time, constant(kFrames, 0.1f));
  if (!rig.run(kFrames).write_wav(std::string(argv[1]) + "/gate_delay.wav", out)) return 1;
  return 0;
}
