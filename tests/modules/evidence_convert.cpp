// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <string>
#include <vector>

#include "convert/convert.h"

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

LaneSignals constant(int frames, float v) {
  return LaneSignals(1, std::vector<float>(size_t(frames), v));
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  constexpr int kFrames = 48000;
  using pmo::convert::Convert;
  const int in = pmo::index_of(Convert::info.inlets, "in");
  const int out = pmo::index_of(Convert::info.outlets, "out");
  const int model = pmo::index_of(Convert::info.params, "model");
  if (in < 0 || out < 0 || model < 0) return 1;
  ModuleRig rig = ModuleRig::of<Convert>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  rig.set_inlet(in, ramp(kFrames, 36.0f, 84.0f));
  rig.set_param(model, constant(kFrames, 0.0f));
  if (!rig.run(kFrames).write_wav(std::string(argv[1]) + "/convert_note_to_hz.wav", out)) return 1;
  return 0;
}
