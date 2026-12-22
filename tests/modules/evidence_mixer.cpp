// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/analyze/wav.h>
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "mixer/mixer.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

namespace {

LaneSignals sine(int frames, double freq) {
  LaneSignals s(1, std::vector<float>(size_t(frames)));
  for (int i = 0; i < frames; ++i)
    s[0][size_t(i)] = float(std::sin(2.0 * 3.141592653589793 * freq * i / 48000.0));
  return s;
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  constexpr int kFrames = 96000;
  LaneSignals pan(1, std::vector<float>(size_t(kFrames)));
  for (int i = 0; i < kFrames; ++i) pan[0][size_t(i)] = float(-1.0 + 2.0 * i / (kFrames - 1));
  ModuleRig rig = ModuleRig::of<pmo::mixer::Mixer>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  rig.set_inlet(pmo::mixer::Mixer::kIn1L, sine(kFrames, 1000.0));
  rig.set_param(pmo::mixer::Mixer::kPan1, pan);
  const auto r = rig.run(kFrames);
  pmo::analyze::Audio audio;
  audio.sample_rate = 48000.0;
  audio.channels = {r.outlets[pmo::mixer::Mixer::kLeft][0], r.outlets[pmo::mixer::Mixer::kRight][0]};
  std::string err;
  if (!pmo::analyze::write_wav(std::string(argv[1]) + "/mixer_pansweep.wav", audio,
                               pmo::analyze::WavFormat::Float32, &err)) {
    std::fprintf(stderr, "%s\n", err.c_str());
    return 1;
  }
  return 0;
}
