// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/testing/module_rig.h>

#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "envelope/envelope.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

namespace {

LaneSignals gate_pattern(int frames) {
  LaneSignals gate(1, std::vector<float>(size_t(frames), 0.0f));
  const std::pair<double, double> notes[] = {{0.10, 0.55}, {0.70, 1.10}, {1.45, 1.48}};
  for (auto [on, off] : notes)
    for (int i = int(on * 48000.0); i < int(off * 48000.0); ++i) gate[0][size_t(i)] = 1.0f;
  return gate;
}

LaneSignals constant(int frames, float v) {
  return LaneSignals(1, std::vector<float>(size_t(frames), v));
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  constexpr int kFrames = 96000;
  const LaneSignals gate = gate_pattern(kFrames);
  const std::pair<float, const char*> curves[] = {{-1.0f, "n1"}, {0.0f, "0"}, {1.0f, "p1"}};
  for (auto [curve, suffix] : curves) {
    ModuleRig rig = ModuleRig::of<pmo::envelope::Envelope>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
    rig.set_inlet(pmo::envelope::Envelope::kGate, gate);
    rig.set_param(pmo::envelope::Envelope::kDelay, constant(kFrames, 0.0f));
    rig.set_param(pmo::envelope::Envelope::kAttack, constant(kFrames, 0.010f));
    rig.set_param(pmo::envelope::Envelope::kDecay, constant(kFrames, 0.080f));
    rig.set_param(pmo::envelope::Envelope::kSustain, constant(kFrames, 0.5f));
    rig.set_param(pmo::envelope::Envelope::kRelease, constant(kFrames, 0.200f));
    rig.set_param(pmo::envelope::Envelope::kAttackCurve, constant(kFrames, curve));
    rig.set_param(pmo::envelope::Envelope::kDecayCurve, constant(kFrames, curve));
    rig.set_param(pmo::envelope::Envelope::kReleaseCurve, constant(kFrames, curve));
    rig.set_param(pmo::envelope::Envelope::kVelocityAmount, constant(kFrames, 1.0f));
    const std::string path = std::string(argv[1]) + "/envelope_curve_" + suffix + ".wav";
    if (!rig.run(kFrames).write_wav(path, pmo::envelope::Envelope::kOut)) {
      std::fprintf(stderr, "failed to write %s\n", path.c_str());
      return 1;
    }
  }
  return 0;
}
