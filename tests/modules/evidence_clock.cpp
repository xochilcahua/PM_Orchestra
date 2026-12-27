// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <string>
#include <vector>

#include "clock/clock.h"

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
  using pmo::clock_block::Clock;
  const int out = pmo::index_of(Clock::info.outlets, "out");
  const int sync = pmo::index_of(Clock::info.params, "sync");
  const int rate = pmo::index_of(Clock::info.params, "rate");
  const int swing = pmo::index_of(Clock::info.params, "swing");
  if (out < 0 || sync < 0 || rate < 0 || swing < 0) return 1;
  ModuleRig rig = ModuleRig::of<Clock>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  rig.set_param(sync, constant(kFrames, 0.0f));
  rig.set_param(rate, constant(kFrames, 8.0f));
  rig.set_param(swing, constant(kFrames, 1.0f / 3.0f));
  if (!rig.run(kFrames).write_wav(std::string(argv[1]) + "/clock_swing.wav", out)) return 1;
  return 0;
}
