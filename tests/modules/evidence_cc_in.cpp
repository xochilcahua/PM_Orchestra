// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <string>
#include <vector>

#include "cc_in/cc_in.h"

using pmo::cc_in_block::CcIn;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  constexpr int kFrames = 4800;
  const int out = pmo::index_of(CcIn::info.outlets, "out");
  const int cc = pmo::index_of(CcIn::info.params, "cc");
  const int channel = pmo::index_of(CcIn::info.params, "channel");
  const int resolution = pmo::index_of(CcIn::info.params, "resolution");
  const int smooth = pmo::index_of(CcIn::info.params, "smooth");
  if (out < 0 || cc < 0 || channel < 0 || resolution < 0 || smooth < 0) return 1;
  ModuleRig rig = ModuleRig::of<CcIn>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  rig.set_param(cc, LaneSignals(1, std::vector<float>(size_t(kFrames), 11.0f)));
  rig.set_param(channel, LaneSignals(1, std::vector<float>(size_t(kFrames), 0.0f)));
  rig.set_param(resolution, LaneSignals(1, std::vector<float>(size_t(kFrames), 0.0f)));
  rig.set_param(smooth, LaneSignals(1, std::vector<float>(size_t(kFrames), 0.005f)));
  if (!rig.run(kFrames).write_wav(std::string(argv[1]) + "/cc_in_rest.wav", out)) return 1;
  return 0;
}
