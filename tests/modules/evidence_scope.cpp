// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <string>
#include <vector>

#include "scope/scope.h"

using pmo::scope_block::Scope;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  constexpr int kFrames = 4800;
  const int in = pmo::index_of(Scope::info.inlets, "in");
  const int out = pmo::index_of(Scope::info.outlets, "out");
  if (in < 0 || out < 0) return 1;
  LaneSignals sig(1, std::vector<float>(size_t(kFrames), 0.0f));
  for (int i = 0; i < kFrames; ++i)
    sig[0][size_t(i)] = float(0.5 * std::sin(2.0 * 3.141592653589793 * 440.0 * double(i) / 48000.0));
  ModuleRig rig = ModuleRig::of<Scope>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  rig.set_inlet(in, sig);
  if (!rig.run(kFrames).write_wav(std::string(argv[1]) + "/scope_pass.wav", out)) return 1;
  return 0;
}
