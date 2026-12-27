// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <string>
#include <vector>

#include "comb/comb.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

namespace {

LaneSignals burst(int frames, int len, uint64_t seed) {
  LaneSignals s(1, std::vector<float>(size_t(frames), 0.0f));
  uint64_t x = seed;
  for (int i = 0; i < len && i < frames; ++i) {
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    s[0][size_t(i)] = float(double(x >> 11) / double(1ull << 53) * 2.0 - 1.0) * 0.5f;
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
  using pmo::comb::Comb;
  const int in = pmo::index_of(Comb::info.inlets, "in");
  const int out = pmo::index_of(Comb::info.outlets, "out");
  const int model = pmo::index_of(Comb::info.params, "model");
  const int pitch = pmo::index_of(Comb::info.params, "pitch");
  const int feedback = pmo::index_of(Comb::info.params, "feedback");
  if (in < 0 || out < 0 || model < 0 || pitch < 0 || feedback < 0) return 1;
  ModuleRig rig = ModuleRig::of<Comb>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  rig.set_inlet(in, burst(kFrames, 128, 12345));
  rig.set_param(model, constant(kFrames, 1.0f));
  rig.set_param(pitch, constant(kFrames, 57.0f));
  rig.set_param(feedback, constant(kFrames, 0.96f));
  if (!rig.run(kFrames).write_wav(std::string(argv[1]) + "/comb_pluck.wav", out)) return 1;
  return 0;
}
