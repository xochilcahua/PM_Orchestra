// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "operator/operator.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr float kSr = 48000.0f;

LaneSignals constant(int frames, float value) {
  return LaneSignals(1, std::vector<float>(size_t(frames), value));
}

LaneSignals sine_sig(int frames, double freq, double amp) {
  LaneSignals s(1, std::vector<float>(size_t(frames)));
  for (int i = 0; i < frames; ++i)
    s[0][size_t(i)] = float(amp * std::sin(2.0 * kPi * freq * double(i) / double(kSr)));
  return s;
}

float note_for_freq(double freq) { return float(69.0 + 12.0 * std::log2(freq / 440.0)); }

ModuleRig make_rig() {
  return ModuleRig::of<pmo::operator_mod::Operator>(
      RigConfig{.lanes = 1, .block = 16, .sample_rate = kSr, .seed = 23});
}

void set_common(ModuleRig& rig, int frames, float pitch) {
  rig.set_inlet(pmo::operator_mod::Operator::kPitch, constant(frames, pitch));
  rig.set_param(pmo::operator_mod::Operator::kRatio, constant(frames, 1.0f));
  rig.set_param(pmo::operator_mod::Operator::kFine, constant(frames, 0.0f));
  rig.set_param(pmo::operator_mod::Operator::kLevel, constant(frames, 1.0f));
  rig.set_param(pmo::operator_mod::Operator::kFeedback, constant(frames, 0.0f));
  rig.set_param(pmo::operator_mod::Operator::kWarpModel, constant(frames, 0.0f));
  rig.set_param(pmo::operator_mod::Operator::kWarpAmount, constant(frames, 0.0f));
  rig.set_param(pmo::operator_mod::Operator::kQuality, constant(frames, 0.0f));
}

bool write_beta(const std::string& dir, const char* name, float beta, float quality) {
  constexpr int kFrames = 96000;
  ModuleRig rig = make_rig();
  set_common(rig, kFrames, note_for_freq(1000.0));
  rig.set_inlet(pmo::operator_mod::Operator::kPm, sine_sig(kFrames, 100.0, double(beta)));
  rig.set_param(pmo::operator_mod::Operator::kQuality, constant(kFrames, quality));
  return rig.run(kFrames).write_wav(dir + "/" + name, pmo::operator_mod::Operator::kOut);
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  const std::string dir = argv[1];
  bool ok = true;
  char name[64];
  for (int b = 0; b <= 8; ++b) {
    std::snprintf(name, sizeof(name), "operator_beta_%d_1x.wav", b);
    ok = write_beta(dir, name, float(b), 0.0f) && ok;
    std::snprintf(name, sizeof(name), "operator_beta_%d_4x.wav", b);
    ok = write_beta(dir, name, float(b), 2.0f) && ok;
  }
  {
    constexpr int kFrames = 96000;
    ModuleRig mod = make_rig();
    set_common(mod, kFrames, note_for_freq(500.0));
    mod.set_param(pmo::operator_mod::Operator::kRatio, constant(kFrames, 2.0f));
    const auto rm = mod.run(kFrames);
    LaneSignals pm(1, std::vector<float>(size_t(kFrames)));
    for (int i = 0; i < kFrames; ++i)
      pm[0][size_t(i)] = 2.0f * rm.outlets[size_t(pmo::operator_mod::Operator::kOut)][0][size_t(i)];
    ModuleRig car = make_rig();
    set_common(car, kFrames, note_for_freq(1000.0));
    car.set_inlet(pmo::operator_mod::Operator::kPm, pm);
    car.set_param(pmo::operator_mod::Operator::kQuality, constant(kFrames, 2.0f));
    ok = car.run(kFrames).write_wav(dir + "/operator_stack.wav", pmo::operator_mod::Operator::kOut) && ok;
  }
  const float fbs[5] = {0.0f, 0.25f, 0.5f, 0.75f, 1.0f};
  const char* fb_names[5] = {"0", "025", "05", "075", "1"};
  for (int i = 0; i < 5; ++i) {
    constexpr int kFrames = 96000;
    ModuleRig rig = make_rig();
    set_common(rig, kFrames, note_for_freq(220.0));
    rig.set_param(pmo::operator_mod::Operator::kFeedback, constant(kFrames, fbs[i]));
    std::snprintf(name, sizeof(name), "operator_feedback_%s.wav", fb_names[i]);
    ok = rig.run(kFrames).write_wav(dir + "/" + name, pmo::operator_mod::Operator::kOut) && ok;
  }
  {
    const char* warp_names[5] = {"bend", "squeeze", "quantize", "sync", "pulse_width"};
    for (int m = 1; m <= 5; ++m) {
      constexpr int kFrames = 96000;
      ModuleRig rig = make_rig();
      set_common(rig, kFrames, note_for_freq(440.0));
      rig.set_param(pmo::operator_mod::Operator::kWarpModel, constant(kFrames, float(m)));
      rig.set_param(pmo::operator_mod::Operator::kWarpAmount, constant(kFrames, 1.0f));
      std::snprintf(name, sizeof(name), "operator_warp_%s.wav", warp_names[m - 1]);
      ok = rig.run(kFrames).write_wav(dir + "/" + name, pmo::operator_mod::Operator::kOut) && ok;
    }
  }
  return ok ? 0 : 1;
}
