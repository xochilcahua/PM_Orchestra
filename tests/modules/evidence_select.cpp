// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <string>
#include <vector>

#include "select/select.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

namespace {

LaneSignals sine(int frames, double freq) {
  LaneSignals s(1, std::vector<float>(size_t(frames), 0.0f));
  for (int i = 0; i < frames; ++i)
    s[0][size_t(i)] = float(std::sin(2.0 * 3.141592653589793 * freq * i / 48000.0));
  return s;
}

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
  using pmo::select_block::Select;
  const int in1 = pmo::index_of(Select::info.inlets, "in1");
  const int in2 = pmo::index_of(Select::info.inlets, "in2");
  const int out = pmo::index_of(Select::info.outlets, "out");
  const int sel = pmo::index_of(Select::info.params, "select");
  const int model = pmo::index_of(Select::info.params, "model");
  if (in1 < 0 || in2 < 0 || out < 0 || sel < 0 || model < 0) return 1;
  ModuleRig rig = ModuleRig::of<Select>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  rig.set_inlet(in1, sine(kFrames, 220.0));
  rig.set_inlet(in2, sine(kFrames, 440.0));
  rig.set_param(sel, ramp(kFrames, 1.0f, 2.0f));
  rig.set_param(model, constant(kFrames, 1.0f));
  if (!rig.run(kFrames).write_wav(std::string(argv[1]) + "/select_blend.wav", out)) return 1;
  return 0;
}
