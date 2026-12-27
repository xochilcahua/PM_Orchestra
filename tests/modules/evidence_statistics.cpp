// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <string>
#include <vector>

#include "statistics/statistics.h"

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
  using pmo::statistics::Statistics;
  const int in = pmo::index_of(Statistics::info.inlets, "in");
  const int out = pmo::index_of(Statistics::info.outlets, "out");
  const int model = pmo::index_of(Statistics::info.params, "model");
  const int window = pmo::index_of(Statistics::info.params, "window");
  if (in < 0 || out < 0 || model < 0 || window < 0) return 1;
  ModuleRig rig = ModuleRig::of<Statistics>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  rig.set_inlet(in, sine(kFrames, 110.0));
  rig.set_param(model, constant(kFrames, 2.0f));
  rig.set_param(window, constant(kFrames, 0.01f));
  if (!rig.run(kFrames).write_wav(std::string(argv[1]) + "/statistics_highest.wav", out)) return 1;
  return 0;
}
