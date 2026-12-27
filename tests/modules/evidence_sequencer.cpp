// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <string>
#include <vector>

#include "sequencer/sequencer.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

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
  using pmo::sequencer_block::Sequencer;
  const int clock = pmo::index_of(Sequencer::info.inlets, "clock");
  const int reset = pmo::index_of(Sequencer::info.inlets, "reset");
  const int value = pmo::index_of(Sequencer::info.outlets, "value");
  const int gate = pmo::index_of(Sequencer::info.outlets, "gate");
  const int model = pmo::index_of(Sequencer::info.params, "model");
  const int steps = pmo::index_of(Sequencer::info.params, "steps");
  const int gate_len = pmo::index_of(Sequencer::info.params, "gate_length");
  const int offset = pmo::index_of(Sequencer::info.params, "offset");
  if (clock < 0 || reset < 0 || value < 0 || gate < 0 || model < 0 || steps < 0 || gate_len < 0 ||
      offset < 0)
    return 1;
  ModuleRig rig =
      ModuleRig::of<Sequencer>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  rig.set_inlet(clock, pulses(kFrames, 3000));
  rig.set_inlet(reset, constant(kFrames, 0.0f));
  rig.set_param(model, constant(kFrames, 0.0f));
  rig.set_param(steps, constant(kFrames, 4.0f));
  rig.set_param(gate_len, constant(kFrames, 0.5f));
  rig.set_param(offset, constant(kFrames, 0.0f));
  rig.set_data(
      R"({"steps":[{"value":0,"gate":true,"length":1},{"value":4,"gate":true,"length":2},{"value":7,"gate":false,"length":1},{"value":12,"gate":true,"length":1},{"value":0,"gate":true,"length":1},{"value":0,"gate":true,"length":1},{"value":0,"gate":true,"length":1},{"value":0,"gate":true,"length":1},{"value":0,"gate":true,"length":1},{"value":0,"gate":true,"length":1},{"value":0,"gate":true,"length":1},{"value":0,"gate":true,"length":1},{"value":0,"gate":true,"length":1},{"value":0,"gate":true,"length":1},{"value":0,"gate":true,"length":1},{"value":0,"gate":true,"length":1}]})");
  const RigResult result = rig.run(kFrames);
  const std::string dir = argv[1];
  if (!result.write_wav(dir + "/sequencer_value.wav", value)) return 1;
  if (!result.write_wav(dir + "/sequencer_gate.wav", gate)) return 1;
  return 0;
}
