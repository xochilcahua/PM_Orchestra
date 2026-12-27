// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <string>
#include <vector>

#include "mid_side/mid_side.h"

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

LaneSignals constant(int frames, float v) {
  return LaneSignals(1, std::vector<float>(size_t(frames), v));
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  constexpr int kFrames = 48000;
  using pmo::mid_side_block::MidSide;
  const int a = pmo::index_of(MidSide::info.inlets, "a");
  const int b = pmo::index_of(MidSide::info.inlets, "b");
  const int out_a = pmo::index_of(MidSide::info.outlets, "out_a");
  const int model = pmo::index_of(MidSide::info.params, "model");
  const int width = pmo::index_of(MidSide::info.params, "width");
  if (a < 0 || b < 0 || out_a < 0 || model < 0 || width < 0) return 1;
  ModuleRig rig =
      ModuleRig::of<MidSide>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  rig.set_inlet(a, sine(kFrames, 220.0));
  rig.set_inlet(b, sine(kFrames, 330.0));
  rig.set_param(model, constant(kFrames, 0.0f));
  rig.set_param(width, constant(kFrames, 1.0f));
  if (!rig.run(kFrames).write_wav(std::string(argv[1]) + "/mid_side_mid.wav", out_a)) return 1;
  return 0;
}
