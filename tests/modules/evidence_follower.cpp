// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <string>
#include <vector>

#include "follower/follower.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

namespace {

LaneSignals burst(int frames) {
  LaneSignals s(1, std::vector<float>(size_t(frames), 0.0f));
  for (int i = 0; i < frames / 2; ++i)
    s[0][size_t(i)] = float(std::sin(2.0 * 3.141592653589793 * 220.0 * i / 48000.0));
  return s;
}

LaneSignals constant(int frames, float v) {
  return LaneSignals(1, std::vector<float>(size_t(frames), v));
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  constexpr int kFrames = 48000;
  using pmo::follower_block::Follower;
  const int in = pmo::index_of(Follower::info.inlets, "in");
  const int out = pmo::index_of(Follower::info.outlets, "out");
  const int model = pmo::index_of(Follower::info.params, "model");
  const int attack = pmo::index_of(Follower::info.params, "attack");
  const int release = pmo::index_of(Follower::info.params, "release");
  const int gain = pmo::index_of(Follower::info.params, "gain");
  if (in < 0 || out < 0 || model < 0 || attack < 0 || release < 0 || gain < 0) return 1;
  ModuleRig rig =
      ModuleRig::of<Follower>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  rig.set_inlet(in, burst(kFrames));
  rig.set_param(model, constant(kFrames, 1.0f));
  rig.set_param(attack, constant(kFrames, 0.005f));
  rig.set_param(release, constant(kFrames, 0.1f));
  rig.set_param(gain, constant(kFrames, 1.0f));
  if (!rig.run(kFrames).write_wav(std::string(argv[1]) + "/follower_rms.wav", out)) return 1;
  return 0;
}
