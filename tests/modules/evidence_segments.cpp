// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <string>
#include <vector>

#include "segments/segments.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

namespace {

LaneSignals constant(int frames, float v) {
  return LaneSignals(1, std::vector<float>(size_t(frames), v));
}

LaneSignals gate_signal(int frames, int rise, int fall) {
  LaneSignals s(1, std::vector<float>(size_t(frames), 0.0f));
  for (int i = rise; i < fall && i < frames; ++i) s[0][size_t(i)] = 1.0f;
  return s;
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  constexpr int kFrames = 48000;
  using pmo::segments_block::Segments;
  const int gate = pmo::index_of(Segments::info.inlets, "gate");
  const int velocity = pmo::index_of(Segments::info.inlets, "velocity");
  const int out = pmo::index_of(Segments::info.outlets, "out");
  const int model = pmo::index_of(Segments::info.params, "model");
  const int rate = pmo::index_of(Segments::info.params, "rate");
  const int velocity_amount = pmo::index_of(Segments::info.params, "velocity_amount");
  if (gate < 0 || velocity < 0 || out < 0 || model < 0 || rate < 0 || velocity_amount < 0) return 1;
  ModuleRig rig =
      ModuleRig::of<Segments>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  rig.set_inlet(gate, gate_signal(kFrames, 480, 24000));
  rig.set_inlet(velocity, constant(kFrames, 0.85f));
  rig.set_param(model, constant(kFrames, 1.0f));
  rig.set_param(rate, constant(kFrames, 1.0f));
  rig.set_param(velocity_amount, constant(kFrames, 0.5f));
  if (!rig.run(kFrames).write_wav(std::string(argv[1]) + "/segments_sustain.wav", out)) return 1;
  return 0;
}
