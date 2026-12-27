// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <string>
#include <vector>

#include "divider/divider.h"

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
  using pmo::divider_block::Divider;
  const int clock = pmo::index_of(Divider::info.inlets, "clock");
  const int reset = pmo::index_of(Divider::info.inlets, "reset");
  const int out = pmo::index_of(Divider::info.outlets, "out");
  const int model = pmo::index_of(Divider::info.params, "model");
  const int amount = pmo::index_of(Divider::info.params, "amount");
  const int offset = pmo::index_of(Divider::info.params, "offset");
  if (clock < 0 || reset < 0 || out < 0 || model < 0 || amount < 0 || offset < 0) return 1;
  ModuleRig rig = ModuleRig::of<Divider>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  rig.set_inlet(clock, pulses(kFrames, 6000));
  rig.set_inlet(reset, constant(kFrames, 0.0f));
  rig.set_param(model, constant(kFrames, 1.0f));
  rig.set_param(amount, constant(kFrames, 3.0f));
  rig.set_param(offset, constant(kFrames, 0.0f));
  if (!rig.run(kFrames).write_wav(std::string(argv[1]) + "/divider_multiply.wav", out)) return 1;
  return 0;
}
