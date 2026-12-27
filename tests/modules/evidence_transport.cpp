// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <string>

#include "transport/transport.h"

using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  constexpr int kFrames = 48000;
  using pmo::transport_block::Transport;
  const int phase = pmo::index_of(Transport::info.outlets, "phase");
  if (phase < 0) return 1;
  ModuleRig rig = ModuleRig::of<Transport>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  rig.set_transport([](int block) {
    return pmo::Transport{120.0, double(block * 16) * 2.0 / 48000.0, true};
  });
  if (!rig.run(kFrames).write_wav(std::string(argv[1]) + "/transport_phase.wav", phase)) return 1;
  return 0;
}
