// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <string>
#include <vector>

#include "chance/chance.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

namespace {

LaneSignals gates(int frames, int period) {
  LaneSignals s(1, std::vector<float>(size_t(frames), 0.0f));
  for (int i = 0; i < frames; ++i) s[0][size_t(i)] = (i % period < period / 2) ? 1.0f : 0.0f;
  return s;
}

LaneSignals constant(int frames, float v) {
  return LaneSignals(1, std::vector<float>(size_t(frames), v));
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  constexpr int kFrames = 48000;
  using pmo::chance::Chance;
  const int in = pmo::index_of(Chance::info.inlets, "in");
  const int out = pmo::index_of(Chance::info.outlets, "out");
  const int chance = pmo::index_of(Chance::info.params, "chance");
  if (in < 0 || out < 0 || chance < 0) return 1;
  ModuleRig rig = ModuleRig::of<Chance>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f, .seed = 42});
  rig.set_inlet(in, gates(kFrames, 480));
  rig.set_param(chance, constant(kFrames, 0.5f));
  if (!rig.run(kFrames).write_wav(std::string(argv[1]) + "/chance_pass.wav", out)) return 1;
  return 0;
}
