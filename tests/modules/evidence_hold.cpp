// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <string>
#include <vector>

#include "hold/hold.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

namespace {

LaneSignals sine(int frames, double freq) {
  LaneSignals s(1, std::vector<float>(size_t(frames)));
  for (int i = 0; i < frames; ++i)
    s[0][size_t(i)] = float(std::sin(2.0 * 3.141592653589793 * freq * i / 48000.0));
  return s;
}

LaneSignals pulse(int frames, int period) {
  LaneSignals s(1, std::vector<float>(size_t(frames), 0.0f));
  for (int i = 0; i < frames; ++i) s[0][size_t(i)] = (i % period == 0) ? 1.0f : 0.0f;
  return s;
}

LaneSignals constant(int frames, float v) {
  return LaneSignals(1, std::vector<float>(size_t(frames), v));
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  constexpr int kFrames = 48000;
  using pmo::hold::Hold;
  const int in = pmo::index_of(Hold::info.inlets, "in");
  const int trig = pmo::index_of(Hold::info.inlets, "trigger");
  const int out = pmo::index_of(Hold::info.outlets, "out");
  const int model = pmo::index_of(Hold::info.params, "model");
  if (in < 0 || trig < 0 || out < 0 || model < 0) return 1;
  ModuleRig rig = ModuleRig::of<Hold>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  rig.set_inlet(in, sine(kFrames, 220.0));
  rig.set_inlet(trig, pulse(kFrames, 240));
  rig.set_param(model, constant(kFrames, 0.0f));
  if (!rig.run(kFrames).write_wav(std::string(argv[1]) + "/hold_sample.wav", out)) return 1;
  return 0;
}
