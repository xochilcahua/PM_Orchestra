// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "one_pole/one_pole.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

namespace {

LaneSignals noise(int frames) {
  LaneSignals s(1, std::vector<float>(size_t(frames), 0.0f));
  uint32_t x = 123456789u;
  for (int i = 0; i < frames; ++i) {
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s[0][size_t(i)] = float(int(x % 20001u) - 10000) * 1.0e-4f;
  }
  return s;
}

LaneSignals constant(int frames, float v) {
  return LaneSignals(1, std::vector<float>(size_t(frames), v));
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  constexpr int kFrames = 48000;
  using pmo::one_pole_block::OnePole;
  const int in = pmo::index_of(OnePole::info.inlets, "in");
  const int out = pmo::index_of(OnePole::info.outlets, "out");
  const int model = pmo::index_of(OnePole::info.params, "model");
  const int cutoff = pmo::index_of(OnePole::info.params, "cutoff");
  if (in < 0 || out < 0 || model < 0 || cutoff < 0) return 1;
  ModuleRig rig =
      ModuleRig::of<OnePole>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  rig.set_inlet(in, noise(kFrames));
  rig.set_param(model, constant(kFrames, 0.0f));
  rig.set_param(cutoff, constant(kFrames, 84.0f));
  if (!rig.run(kFrames).write_wav(std::string(argv[1]) + "/one_pole_lp.wav", out)) return 1;
  return 0;
}
