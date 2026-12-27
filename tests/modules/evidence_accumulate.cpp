// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <string>
#include <vector>

#include "accumulate/accumulate.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

namespace {

LaneSignals constant(int frames, float v) {
  return LaneSignals(1, std::vector<float>(size_t(frames), v));
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  constexpr int kFrames = 48000;
  using pmo::accumulate::Accumulate;
  const int in = pmo::index_of(Accumulate::info.inlets, "in");
  const int reset = pmo::index_of(Accumulate::info.inlets, "reset");
  const int out = pmo::index_of(Accumulate::info.outlets, "out");
  const int model = pmo::index_of(Accumulate::info.params, "model");
  const int limit = pmo::index_of(Accumulate::info.params, "limit");
  const int low = pmo::index_of(Accumulate::info.params, "low");
  const int high = pmo::index_of(Accumulate::info.params, "high");
  if (in < 0 || reset < 0 || out < 0 || model < 0 || limit < 0 || low < 0 || high < 0) return 1;
  ModuleRig rig = ModuleRig::of<Accumulate>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  rig.set_inlet(in, constant(kFrames, 5.0f));
  rig.set_inlet(reset, constant(kFrames, 0.0f));
  rig.set_param(model, constant(kFrames, 0.0f));
  rig.set_param(limit, constant(kFrames, 1.0f));
  rig.set_param(low, constant(kFrames, -1.0f));
  rig.set_param(high, constant(kFrames, 1.0f));
  if (!rig.run(kFrames).write_wav(std::string(argv[1]) + "/accumulate_wrap.wav", out)) return 1;
  return 0;
}
