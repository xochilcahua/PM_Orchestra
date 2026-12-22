// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <string>
#include <vector>

#include "strike/strike.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

namespace {

constexpr int kFrames = 24000;
constexpr float kSr = 48000.0f;

double note_for_hz(double hz) { return 69.0 + 12.0 * std::log2(hz / 440.0); }

LaneSignals constant(int lanes, int frames, float v) {
  return LaneSignals(size_t(lanes), std::vector<float>(size_t(frames), v));
}

bool render_case(const std::string& dir, const std::string& name, float model, double hardness_hz,
                 float velocity) {
  ModuleRig rig = ModuleRig::of<pmo::strike::Strike>(
      RigConfig{.lanes = 1, .block = 16, .sample_rate = kSr, .seed = 79});
  LaneSignals gate(1, std::vector<float>(size_t(kFrames), 0.0f));
  for (int i = 0; i < 480; ++i) gate[0][size_t(i)] = 1.0f;
  rig.set_inlet(pmo::strike::Strike::kGate, gate);
  rig.set_inlet(pmo::strike::Strike::kVelocity, constant(1, kFrames, velocity));
  rig.set_param(pmo::strike::Strike::kModel, constant(1, kFrames, model));
  rig.set_param(pmo::strike::Strike::kHardness,
                constant(1, kFrames, float(note_for_hz(hardness_hz))));
  rig.set_param(pmo::strike::Strike::kVelocityToHardness, constant(1, kFrames, 0.0f));
  rig.set_param(pmo::strike::Strike::kLength, constant(1, kFrames, 0.01f));
  rig.set_param(pmo::strike::Strike::kLevel, constant(1, kFrames, 1.0f));
  return rig.run(kFrames).write_wav(dir + "/" + name, pmo::strike::Strike::kOut);
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  const std::string dir = argv[1];
  const char* model_names[3] = {"mallet", "pluck", "burst"};
  const double hardness_values[3] = {200.0, 1000.0, 8000.0};
  const char* hardness_names[3] = {"h200", "h1000", "h8000"};
  const float velocity_values[3] = {0.25f, 0.6f, 1.0f};
  const char* velocity_names[3] = {"v025", "v060", "v100"};
  bool ok = true;
  for (int model = 0; model < 3; ++model) {
    for (int h = 0; h < 3; ++h) {
      for (int v = 0; v < 3; ++v) {
        const std::string name = std::string("strike_") + model_names[model] + "_" +
                                 hardness_names[h] + "_" + velocity_names[v] + ".wav";
        ok = render_case(dir, name, float(model), hardness_values[h], velocity_values[v]) && ok;
      }
    }
  }
  {
    ModuleRig rig = ModuleRig::of<pmo::strike::Strike>(
        RigConfig{.lanes = 1, .block = 16, .sample_rate = kSr, .seed = 79});
    LaneSignals gate(1, std::vector<float>(size_t(kFrames), 0.0f));
    for (int i = 0; i < 480; ++i) gate[0][size_t(i)] = 1.0f;
    rig.set_inlet(pmo::strike::Strike::kGate, gate);
    rig.set_inlet(pmo::strike::Strike::kVelocity, constant(1, kFrames, 1.0f));
    rig.set_param(pmo::strike::Strike::kModel, constant(1, kFrames, 1.0f));
    rig.set_param(pmo::strike::Strike::kHardness,
                  constant(1, kFrames, float(note_for_hz(1000.0))));
    rig.set_param(pmo::strike::Strike::kVelocityToHardness, constant(1, kFrames, 0.0f));
    rig.set_param(pmo::strike::Strike::kLength, constant(1, kFrames, 0.005f));
    rig.set_param(pmo::strike::Strike::kLevel, constant(1, kFrames, 1.0f));
    ok = rig.run(kFrames).write_wav(dir + "/strike_pluck_length5ms.wav",
                                    pmo::strike::Strike::kOut) &&
         ok;
  }
  return ok ? 0 : 1;
}
