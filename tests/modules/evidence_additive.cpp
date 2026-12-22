// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <string>
#include <vector>

#include "additive/additive.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

namespace {

constexpr float kSr = 48000.0f;

LaneSignals constant(int frames, float value) {
  return LaneSignals(1, std::vector<float>(size_t(frames), value));
}

float note_for_freq(double freq) { return float(69.0 + 12.0 * std::log2(freq / 440.0)); }

bool write_named(const std::string& dir, const char* name, float pitch, float centroid, float slope,
                 float bumps, int outlet) {
  constexpr int kFrames = 96000;
  ModuleRig rig = ModuleRig::of<pmo::additive::Additive>(
      RigConfig{.lanes = 1, .block = 16, .sample_rate = kSr, .seed = 29});
  rig.set_inlet(pmo::additive::Additive::kPitch, constant(kFrames, pitch));
  rig.set_param(pmo::additive::Additive::kModel, constant(kFrames, 0.0f));
  rig.set_param(pmo::additive::Additive::kCentroid, constant(kFrames, centroid));
  rig.set_param(pmo::additive::Additive::kSlope, constant(kFrames, slope));
  rig.set_param(pmo::additive::Additive::kBumps, constant(kFrames, bumps));
  rig.set_param(pmo::additive::Additive::kHarmonics, constant(kFrames, 24.0f));
  rig.set_param(pmo::additive::Additive::kCoarse, constant(kFrames, 0.0f));
  rig.set_param(pmo::additive::Additive::kFine, constant(kFrames, 0.0f));
  return rig.run(kFrames).write_wav(dir + "/" + name, outlet);
}

bool write_sweep(const std::string& dir, const char* name, int param, float lo, float hi) {
  constexpr int kFrames = 96000;
  ModuleRig rig = ModuleRig::of<pmo::additive::Additive>(
      RigConfig{.lanes = 1, .block = 16, .sample_rate = kSr, .seed = 29});
  rig.set_inlet(pmo::additive::Additive::kPitch, constant(kFrames, note_for_freq(110.0)));
  rig.set_param(pmo::additive::Additive::kModel, constant(kFrames, 0.0f));
  rig.set_param(pmo::additive::Additive::kCentroid, constant(kFrames, 0.5f));
  rig.set_param(pmo::additive::Additive::kSlope, constant(kFrames, 0.5f));
  rig.set_param(pmo::additive::Additive::kBumps, constant(kFrames, 0.25f));
  rig.set_param(pmo::additive::Additive::kHarmonics, constant(kFrames, 24.0f));
  rig.set_param(pmo::additive::Additive::kCoarse, constant(kFrames, 0.0f));
  rig.set_param(pmo::additive::Additive::kFine, constant(kFrames, 0.0f));
  LaneSignals sig(1, std::vector<float>(size_t(kFrames)));
  for (int i = 0; i < kFrames; ++i)
    sig[0][size_t(i)] = lo + (hi - lo) * float(i) / float(kFrames - 1);
  rig.set_param(param, sig);
  return rig.run(kFrames).write_wav(dir + "/" + name, pmo::additive::Additive::kOut);
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  const std::string dir = argv[1];
  bool ok = true;
  using A = pmo::additive::Additive;
  ok = write_sweep(dir, "additive_centroid_sweep.wav", A::kCentroid, 0.0f, 1.0f) && ok;
  ok = write_sweep(dir, "additive_slope_sweep.wav", A::kSlope, 0.0f, 1.0f) && ok;
  ok = write_sweep(dir, "additive_bumps_sweep.wav", A::kBumps, 0.0f, 1.0f) && ok;
  {
    constexpr int kFrames = 96000;
    ModuleRig rig = ModuleRig::of<A>(RigConfig{.lanes = 1, .block = 16, .sample_rate = kSr, .seed = 29});
    LaneSignals pitch(1, std::vector<float>(size_t(kFrames)));
    for (int i = 0; i < kFrames; ++i) {
      const double t = double(i) / double(kFrames - 1);
      pitch[0][size_t(i)] = note_for_freq(50.0 * std::pow(12000.0 / 50.0, t));
    }
    rig.set_inlet(A::kPitch, pitch);
    rig.set_param(A::kModel, constant(kFrames, 0.0f));
    rig.set_param(A::kCentroid, constant(kFrames, 0.5f));
    rig.set_param(A::kSlope, constant(kFrames, 0.5f));
    rig.set_param(A::kBumps, constant(kFrames, 0.25f));
    rig.set_param(A::kHarmonics, constant(kFrames, 24.0f));
    rig.set_param(A::kCoarse, constant(kFrames, 0.0f));
    rig.set_param(A::kFine, constant(kFrames, 0.0f));
    ok = rig.run(kFrames).write_wav(dir + "/additive_pitch_sweep.wav", A::kOut) && ok;
  }
  ok = write_named(dir, "additive_drawbar_aux.wav", note_for_freq(110.0), 0.5f, 0.05f, 0.0f, A::kAux) && ok;
  return ok ? 0 : 1;
}
