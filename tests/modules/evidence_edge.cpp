// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <string>
#include <vector>

#include "edge/edge.h"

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

LaneSignals constant(int frames, float v) {
  return LaneSignals(1, std::vector<float>(size_t(frames), v));
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  constexpr int kFrames = 48000;
  using pmo::edge::Edge;
  const int in = pmo::index_of(Edge::info.inlets, "in");
  const int rise = pmo::index_of(Edge::info.outlets, "rise");
  const int thr = pmo::index_of(Edge::info.params, "threshold");
  const int amt = pmo::index_of(Edge::info.params, "amount");
  if (in < 0 || rise < 0 || thr < 0 || amt < 0) return 1;
  ModuleRig rig = ModuleRig::of<Edge>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  rig.set_inlet(in, sine(kFrames, 100.0));
  rig.set_param(thr, constant(kFrames, 0.5f));
  rig.set_param(amt, constant(kFrames, 0.1f));
  if (!rig.run(kFrames).write_wav(std::string(argv[1]) + "/edge_rise.wav", rise)) return 1;
  return 0;
}
