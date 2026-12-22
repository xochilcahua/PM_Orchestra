// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/testing/module_rig.h>

#include <string>
#include <vector>

#include "voice_mix/voice_mix.h"

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  pmo::testing::LaneSignals left(1, std::vector<float>(4800, 0.5f));
  pmo::testing::LaneSignals right(1, std::vector<float>(4800, 0.5f));
  pmo::testing::LaneSignals pan(1, std::vector<float>(4800, 0.0f));
  pmo::testing::ModuleRig rig = pmo::testing::ModuleRig::of<pmo::voice_mix::VoiceMix>(
      pmo::testing::RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  rig.set_inlet(pmo::voice_mix::VoiceMix::kLeft, left);
  rig.set_inlet(pmo::voice_mix::VoiceMix::kRight, right);
  rig.set_inlet(pmo::voice_mix::VoiceMix::kPan, pan);
  const auto r = rig.run(4800);
  if (!r.write_wav(std::string(argv[1]) + "/voice_mix_left.wav", pmo::voice_mix::VoiceMix::kLeft)) return 1;
  return 0;
}
