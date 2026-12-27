// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <string>
#include <vector>

#include "quantizer/quantizer.h"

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
  using pmo::quantizer_block::Quantizer;
  const int in = pmo::index_of(Quantizer::info.inlets, "in");
  const int out = pmo::index_of(Quantizer::info.outlets, "out");
  const int scale = pmo::index_of(Quantizer::info.params, "scale");
  const int root = pmo::index_of(Quantizer::info.params, "root");
  const int transpose = pmo::index_of(Quantizer::info.params, "transpose");
  if (in < 0 || out < 0 || scale < 0 || root < 0 || transpose < 0) return 1;
  ModuleRig rig =
      ModuleRig::of<Quantizer>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  rig.set_inlet(in, ramp(kFrames, 48.0f, 72.0f));
  rig.set_param(scale, constant(kFrames, 1.0f));
  rig.set_param(root, constant(kFrames, 0.0f));
  rig.set_param(transpose, constant(kFrames, 0.0f));
  if (!rig.run(kFrames).write_wav(std::string(argv[1]) + "/quantizer_major.wav", out)) return 1;
  return 0;
}
