// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <string>
#include <vector>

#include "crossfade/crossfade.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

namespace {

LaneSignals sine(int frames, double freq) {
  LaneSignals s(1, std::vector<float>(size_t(frames), 0.0f));
  for (int i = 0; i < frames; ++i)
    s[0][size_t(i)] = float(std::sin(2.0 * 3.141592653589793 * freq * i / 48000.0));
  return s;
}

LaneSignals ramp(int frames) {
  LaneSignals s(1, std::vector<float>(size_t(frames), 0.0f));
  for (int i = 0; i < frames; ++i) s[0][size_t(i)] = float(i) / float(frames - 1);
  return s;
}

LaneSignals constant(int frames, float v) {
  return LaneSignals(1, std::vector<float>(size_t(frames), v));
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  constexpr int kFrames = 48000;
  using pmo::crossfade_block::Crossfade;
  const int la = pmo::index_of(Crossfade::info.inlets, "left_a");
  const int ra = pmo::index_of(Crossfade::info.inlets, "right_a");
  const int lb = pmo::index_of(Crossfade::info.inlets, "left_b");
  const int rb = pmo::index_of(Crossfade::info.inlets, "right_b");
  const int left = pmo::index_of(Crossfade::info.outlets, "left");
  const int mix = pmo::index_of(Crossfade::info.params, "mix");
  const int model = pmo::index_of(Crossfade::info.params, "model");
  if (la < 0 || ra < 0 || lb < 0 || rb < 0 || left < 0 || mix < 0 || model < 0) return 1;
  ModuleRig rig =
      ModuleRig::of<Crossfade>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  rig.set_inlet(la, sine(kFrames, 220.0));
  rig.set_inlet(ra, sine(kFrames, 220.0));
  rig.set_inlet(lb, sine(kFrames, 440.0));
  rig.set_inlet(rb, sine(kFrames, 440.0));
  rig.set_param(mix, ramp(kFrames));
  rig.set_param(model, constant(kFrames, 0.0f));
  if (!rig.run(kFrames).write_wav(std::string(argv[1]) + "/crossfade_equal_power.wav", left))
    return 1;
  return 0;
}
