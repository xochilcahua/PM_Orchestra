// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <string>
#include <vector>

#include "table/table.h"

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

LaneSignals ramp(int frames, int period) {
  LaneSignals s(1, std::vector<float>(size_t(frames), 0.0f));
  for (int i = 0; i < frames; ++i) s[0][size_t(i)] = float(i % period) / float(period);
  return s;
}

LaneSignals constant(int frames, float v) {
  return LaneSignals(1, std::vector<float>(size_t(frames), v));
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  constexpr int kFrames = 48000;
  using pmo::table_block::Table;
  const int in = pmo::index_of(Table::info.inlets, "in");
  const int write = pmo::index_of(Table::info.inlets, "write");
  const int pos = pmo::index_of(Table::info.inlets, "position");
  const int out = pmo::index_of(Table::info.outlets, "out");
  const int model = pmo::index_of(Table::info.params, "model");
  const int length = pmo::index_of(Table::info.params, "length");
  const int pos_off = pmo::index_of(Table::info.params, "position_offset");
  const int read = pmo::index_of(Table::info.params, "read");
  if (in < 0 || write < 0 || pos < 0 || out < 0 || model < 0 || length < 0 || pos_off < 0 ||
      read < 0)
    return 1;
  ModuleRig rig =
      ModuleRig::of<Table>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  rig.set_inlet(in, sine(kFrames, 110.0));
  rig.set_inlet(write, constant(kFrames, 1.0f));
  rig.set_inlet(pos, ramp(kFrames, 4800));
  rig.set_param(model, constant(kFrames, 0.0f));
  rig.set_param(length, constant(kFrames, 0.1f));
  rig.set_param(pos_off, constant(kFrames, 0.0f));
  rig.set_param(read, constant(kFrames, 0.0f));
  if (!rig.run(kFrames).write_wav(std::string(argv[1]) + "/table_loop.wav", out)) return 1;
  return 0;
}
