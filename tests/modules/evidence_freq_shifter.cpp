// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <string>
#include <vector>

#include "freq_shifter/freq_shifter.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

namespace {

LaneSignals harmonic_tone(int frames) {
  LaneSignals s(1, std::vector<float>(size_t(frames), 0.0f));
  for (int h = 1; h <= 6; ++h) {
    const double f = 220.0 * double(h);
    const double a = 0.5 / double(h);
    for (int i = 0; i < frames; ++i)
      s[0][size_t(i)] = float(double(s[0][size_t(i)]) + a * std::sin(2.0 * 3.141592653589793 * f * double(i) / 48000.0));
  }
  return s;
}

LaneSignals const_sig(int frames, float v) {
  return LaneSignals(1, std::vector<float>(size_t(frames), v));
}

bool render(const std::string& dir, const std::string& name, float shift, float fb, int outlet, const LaneSignals* shift_sig = nullptr) {
  constexpr int kFrames = 3 * 48000;
  const LaneSignals in = harmonic_tone(kFrames);
  ModuleRig rig = ModuleRig::of<pmo::freq_shifter::FreqShifter>(RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  rig.set_inlet(pmo::freq_shifter::FreqShifter::kIn, in);
  if (shift_sig)
    rig.set_param(pmo::freq_shifter::FreqShifter::kShift, *shift_sig);
  else
    rig.set_param(pmo::freq_shifter::FreqShifter::kShift, const_sig(kFrames, shift));
  rig.set_param(pmo::freq_shifter::FreqShifter::kFeedback, const_sig(kFrames, fb));
  rig.set_param(pmo::freq_shifter::FreqShifter::kMix, const_sig(kFrames, 1.0f));
  return rig.run(kFrames).write_wav(dir + "/" + name, outlet);
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  const std::string dir = argv[1];
  constexpr int kFrames = 3 * 48000;
  LaneSignals sweep(1, std::vector<float>(size_t(kFrames)));
  for (int i = 0; i < kFrames; ++i) sweep[0][size_t(i)] = float(-1000.0 + 2000.0 * double(i) / double(kFrames - 1));
  if (!render(dir, "freqshift_tone_up7.wav", 7.0f, 0.0f, pmo::freq_shifter::FreqShifter::kUp)) return 1;
  if (!render(dir, "freqshift_tone_minus200.wav", -200.0f, 0.0f, pmo::freq_shifter::FreqShifter::kUp)) return 1;
  if (!render(dir, "freqshift_feedback_riser.wav", 10.0f, 0.8f, pmo::freq_shifter::FreqShifter::kUp)) return 1;
  if (!render(dir, "freqshift_sweep.wav", 0.0f, 0.0f, pmo::freq_shifter::FreqShifter::kUp, &sweep)) return 1;
  return 0;
}
