// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "chorus/chorus.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

namespace {

LaneSignals saw_chord(int frames) {
  LaneSignals s(1, std::vector<float>(size_t(frames), 0.0f));
  const double freqs[3] = {220.0, 261.63, 329.63};
  for (double f : freqs) {
    for (int i = 0; i < frames; ++i) {
      const double ph = std::fmod(f * double(i) / 48000.0, 1.0);
      s[0][size_t(i)] = float(double(s[0][size_t(i)]) + 0.3 * (2.0 * ph - 1.0));
    }
  }
  return s;
}

LaneSignals noise_sig(int frames) {
  LaneSignals s(1, std::vector<float>(size_t(frames)));
  uint64_t x = 88172645463325252ull;
  for (int i = 0; i < frames; ++i) {
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    s[0][size_t(i)] = float((double(x >> 11) / double(1ull << 53) * 2.0 - 1.0) * 0.5);
  }
  return s;
}

LaneSignals const_sig(int frames, float v) {
  return LaneSignals(1, std::vector<float>(size_t(frames), v));
}

bool render(const std::string& dir, const std::string& name, float model, const LaneSignals& in) {
  constexpr int kFrames = 3 * 48000;
  ModuleRig rig = ModuleRig::of<pmo::chorus::Chorus>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  rig.set_inlet(pmo::chorus::Chorus::kInLeft, in);
  rig.set_param(pmo::chorus::Chorus::kModel, const_sig(kFrames, model));
  rig.set_param(pmo::chorus::Chorus::kRate, const_sig(kFrames, 0.3f));
  rig.set_param(pmo::chorus::Chorus::kAmount, const_sig(kFrames, 0.6f));
  rig.set_param(pmo::chorus::Chorus::kDelay, const_sig(kFrames, 0.004f));
  rig.set_param(pmo::chorus::Chorus::kFeedback, const_sig(kFrames, 0.3f));
  rig.set_param(pmo::chorus::Chorus::kMix, const_sig(kFrames, 0.5f));
  return rig.run(kFrames).write_wav(dir + "/" + name, pmo::chorus::Chorus::kLeft);
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  const std::string dir = argv[1];
  constexpr int kFrames = 3 * 48000;
  const LaneSignals saw = saw_chord(kFrames);
  const LaneSignals noise = noise_sig(kFrames);
  struct M { const char* name; float model; };
  for (const M& m : {M{"chorus", 0.0f}, M{"ensemble", 1.0f}, M{"flanger", 2.0f}, M{"vibrato", 3.0f}}) {
    if (!render(dir, std::string(m.name) + "_saw.wav", m.model, saw)) return 1;
    if (!render(dir, std::string(m.name) + "_noise.wav", m.model, noise)) return 1;
  }
  return 0;
}
