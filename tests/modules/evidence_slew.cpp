// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <string>
#include <vector>

#include "slew/slew.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

namespace {

LaneSignals steps(int frames) {
  LaneSignals s(1, std::vector<float>(size_t(frames), 0.0f));
  for (int i = 0; i < frames; ++i) s[0][size_t(i)] = ((i / 12000) % 2 == 0) ? 1.0f : -1.0f;
  return s;
}

LaneSignals constant(int frames, float v) {
  return LaneSignals(1, std::vector<float>(size_t(frames), v));
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  constexpr int kFrames = 48000;
  using pmo::slew::Slew;
  const int in = pmo::index_of(Slew::info.inlets, "in");
  const int out = pmo::index_of(Slew::info.outlets, "out");
  const int model = pmo::index_of(Slew::info.params, "model");
  const int rise = pmo::index_of(Slew::info.params, "rise");
  const int fall = pmo::index_of(Slew::info.params, "fall");
  if (in < 0 || out < 0 || model < 0 || rise < 0 || fall < 0) return 1;
  ModuleRig rig = ModuleRig::of<Slew>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  rig.set_inlet(in, steps(kFrames));
  rig.set_param(model, constant(kFrames, 1.0f));
  rig.set_param(rise, constant(kFrames, 0.05f));
  rig.set_param(fall, constant(kFrames, 0.1f));
  if (!rig.run(kFrames).write_wav(std::string(argv[1]) + "/slew_smooth.wav", out)) return 1;
  return 0;
}
