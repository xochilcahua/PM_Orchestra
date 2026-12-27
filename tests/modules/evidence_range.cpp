// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <string>
#include <vector>

#include "range/range.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

namespace {

LaneSignals sine(int frames, double freq, double amp) {
  LaneSignals s(1, std::vector<float>(size_t(frames)));
  for (int i = 0; i < frames; ++i)
    s[0][size_t(i)] = float(amp * std::sin(2.0 * 3.141592653589793 * freq * i / 48000.0));
  return s;
}

LaneSignals constant(int frames, float v) {
  return LaneSignals(1, std::vector<float>(size_t(frames), v));
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  constexpr int kFrames = 48000;
  using pmo::range::Range;
  const int in = pmo::index_of(Range::info.inlets, "in");
  const int out = pmo::index_of(Range::info.outlets, "out");
  const int model = pmo::index_of(Range::info.params, "model");
  const int in_low = pmo::index_of(Range::info.params, "in_low");
  const int in_high = pmo::index_of(Range::info.params, "in_high");
  const int out_low = pmo::index_of(Range::info.params, "out_low");
  const int out_high = pmo::index_of(Range::info.params, "out_high");
  if (in < 0 || out < 0 || model < 0 || in_low < 0 || in_high < 0 || out_low < 0 || out_high < 0)
    return 1;
  ModuleRig rig = ModuleRig::of<Range>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  rig.set_inlet(in, sine(kFrames, 220.0, 2.5));
  rig.set_param(model, constant(kFrames, 3.0f));
  rig.set_param(in_low, constant(kFrames, -1.0f));
  rig.set_param(in_high, constant(kFrames, 1.0f));
  rig.set_param(out_low, constant(kFrames, -1.0f));
  rig.set_param(out_high, constant(kFrames, 1.0f));
  if (!rig.run(kFrames).write_wav(std::string(argv[1]) + "/range_fold.wav", out)) return 1;
  return 0;
}
