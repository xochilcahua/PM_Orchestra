// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <string>
#include <vector>

#include "counter/counter.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

namespace {

LaneSignals constant(int frames, float v) {
  return LaneSignals(1, std::vector<float>(size_t(frames), v));
}

LaneSignals pulses(int frames, int period) {
  LaneSignals s(1, std::vector<float>(size_t(frames), 0.0f));
  for (int i = 0; i < frames; i += period) s[0][size_t(i)] = 1.0f;
  return s;
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  constexpr int kFrames = 48000;
  using pmo::counter_block::Counter;
  const int up = pmo::index_of(Counter::info.inlets, "up");
  const int down = pmo::index_of(Counter::info.inlets, "down");
  const int reset = pmo::index_of(Counter::info.inlets, "reset");
  const int out = pmo::index_of(Counter::info.outlets, "out");
  const int length = pmo::index_of(Counter::info.params, "length");
  const int step = pmo::index_of(Counter::info.params, "step");
  const int limit = pmo::index_of(Counter::info.params, "limit");
  if (up < 0 || down < 0 || reset < 0 || out < 0 || length < 0 || step < 0 || limit < 0) return 1;
  ModuleRig rig = ModuleRig::of<Counter>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  rig.set_inlet(up, pulses(kFrames, 1500));
  rig.set_inlet(down, constant(kFrames, 0.0f));
  rig.set_inlet(reset, constant(kFrames, 0.0f));
  rig.set_param(length, constant(kFrames, 8.0f));
  rig.set_param(step, constant(kFrames, 0.1f));
  rig.set_param(limit, constant(kFrames, 0.0f));
  if (!rig.run(kFrames).write_wav(std::string(argv[1]) + "/counter_out.wav", out)) return 1;
  return 0;
}
