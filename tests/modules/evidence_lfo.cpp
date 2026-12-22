// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/testing/module_rig.h>

#include <string>
#include <vector>

#include "lfo/lfo.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

namespace {

LaneSignals constant(int frames, float value) {
  return LaneSignals(1, std::vector<float>(size_t(frames), value));
}

bool write_shape(const std::string& dir, const char* name, float shape, int frames) {
  ModuleRig rig = ModuleRig::of<pmo::lfo::Lfo>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  rig.set_param(pmo::lfo::Lfo::kShape, constant(frames, shape));
  rig.set_param(pmo::lfo::Lfo::kRate, constant(frames, 2.0f));
  rig.set_param(pmo::lfo::Lfo::kSync, constant(frames, 0.0f));
  rig.set_param(pmo::lfo::Lfo::kDivision, constant(frames, 10.0f));
  rig.set_param(pmo::lfo::Lfo::kPhaseOffset, constant(frames, 0.0f));
  return rig.run(frames).write_wav(dir + "/lfo_" + name + ".wav", pmo::lfo::Lfo::kOut);
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  const std::string dir = argv[1];
  constexpr int kFrames = 96000;
  struct Named {
    const char* name;
    float shape;
  };
  const Named shapes[] = {{"sine", 0.0f},        {"triangle", 1.0f}, {"saw", 2.0f},
                          {"square", 3.0f},      {"sample_hold", 4.0f}, {"smooth_random", 5.0f}};
  for (const auto& s : shapes)
    if (!write_shape(dir, s.name, s.shape, kFrames)) return 1;
  ModuleRig rig = ModuleRig::of<pmo::lfo::Lfo>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f, .seed = 42});
  rig.set_param(pmo::lfo::Lfo::kShape, constant(kFrames, 0.0f));
  rig.set_param(pmo::lfo::Lfo::kRate, constant(kFrames, 1.0f));
  rig.set_param(pmo::lfo::Lfo::kSync, constant(kFrames, 1.0f));
  rig.set_param(pmo::lfo::Lfo::kDivision, constant(kFrames, 10.0f));
  rig.set_param(pmo::lfo::Lfo::kPhaseOffset, constant(kFrames, 0.0f));
  rig.set_transport([](int block) {
    return pmo::Transport{120.0, double(block) * 16.0 * 2.0 / 48000.0, true};
  });
  if (!rig.run(kFrames).write_wav(dir + "/lfo_synced.wav", pmo::lfo::Lfo::kOut)) return 1;
  return 0;
}
