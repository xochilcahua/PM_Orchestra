// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <string>
#include <vector>

#include "random/random.h"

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
  using pmo::random_block::Random;
  const int out = pmo::index_of(Random::info.outlets, "out");
  const int model = pmo::index_of(Random::info.params, "model");
  const int rate = pmo::index_of(Random::info.params, "rate");
  const int amount = pmo::index_of(Random::info.params, "amount");
  const int length = pmo::index_of(Random::info.params, "length");
  const int change = pmo::index_of(Random::info.params, "change");
  if (out < 0 || model < 0 || rate < 0 || amount < 0 || length < 0 || change < 0) return 1;
  ModuleRig rig =
      ModuleRig::of<Random>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f, .seed = 7});
  rig.set_param(model, constant(kFrames, 1.0f));
  rig.set_param(rate, constant(kFrames, 12.0f));
  rig.set_param(amount, constant(kFrames, 1.0f));
  rig.set_param(length, constant(kFrames, 8.0f));
  rig.set_param(change, constant(kFrames, 0.0f));
  if (!rig.run(kFrames).write_wav(std::string(argv[1]) + "/random_smooth.wav", out)) return 1;
  return 0;
}
