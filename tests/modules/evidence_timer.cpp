// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <string>
#include <vector>

#include "timer/timer.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  constexpr int kFrames = 48000;
  using pmo::timer_block::Timer;
  const int start_in = pmo::index_of(Timer::info.inlets, "start");
  const int running = pmo::index_of(Timer::info.outlets, "running");
  if (start_in < 0 || running < 0) return 1;
  LaneSignals start(1, std::vector<float>(size_t(kFrames), 0.0f));
  for (int i = 0; i < kFrames; i += 12000) start[0][size_t(i)] = 1.0f;
  ModuleRig rig = ModuleRig::of<Timer>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  rig.set_inlet(start_in, start);
  if (!rig.run(kFrames).write_wav(std::string(argv[1]) + "/timer_elapsed.wav", running)) return 1;
  return 0;
}
