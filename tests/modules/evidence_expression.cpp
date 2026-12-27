// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <string>
#include <vector>

#include "expression/expression.h"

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
  using pmo::expression_block::Expression;
  const int a = pmo::index_of(Expression::info.inlets, "a");
  const int b = pmo::index_of(Expression::info.inlets, "b");
  const int c = pmo::index_of(Expression::info.inlets, "c");
  const int d = pmo::index_of(Expression::info.inlets, "d");
  const int out = pmo::index_of(Expression::info.outlets, "out");
  const int x = pmo::index_of(Expression::info.params, "x");
  const int y = pmo::index_of(Expression::info.params, "y");
  if (a < 0 || b < 0 || c < 0 || d < 0 || out < 0 || x < 0 || y < 0) return 1;
  ModuleRig rig =
      ModuleRig::of<Expression>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  rig.set_inlet(a, sine(kFrames, 220.0));
  rig.set_inlet(b, sine(kFrames, 330.0));
  rig.set_inlet(c, constant(kFrames, 0.25f));
  rig.set_inlet(d, constant(kFrames, 0.0f));
  rig.set_param(x, constant(kFrames, 0.5f));
  rig.set_param(y, constant(kFrames, 0.0f));
  rig.set_data("{\"expr\":\"a * sin(b * tau * x) + c * a\"}");
  if (!rig.run(kFrames).write_wav(std::string(argv[1]) + "/expression_formula.wav", out)) return 1;
  return 0;
}
