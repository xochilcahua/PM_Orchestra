// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <string>
#include <vector>

#include "values/values.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

namespace {

LaneSignals ramp(int frames, float lo, float hi) {
  LaneSignals s(1, std::vector<float>(size_t(frames), 0.0f));
  for (int i = 0; i < frames; ++i)
    s[0][size_t(i)] = lo + (hi - lo) * float(i) / float(frames - 1);
  return s;
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  constexpr int kFrames = 48000;
  using pmo::values::Values;
  const int v1 = pmo::index_of(Values::info.params, "value1");
  const int out1 = pmo::index_of(Values::info.outlets, "out1");
  if (v1 < 0 || out1 < 0) return 1;
  ModuleRig rig = ModuleRig::of<Values>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  rig.set_param(v1, ramp(kFrames, -1.0f, 1.0f));
  if (!rig.run(kFrames).write_wav(std::string(argv[1]) + "/values_ramp.wav", out1)) return 1;
  return 0;
}
