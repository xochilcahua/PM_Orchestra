// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/analyze/measure.h>
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "analog_osc/analog_osc.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::analog_osc::AnalogOsc;

namespace {

constexpr double kPi = 3.141592653589793;
constexpr float kSr = 48000.0f;

double note_for_freq(double hz) { return 69.0 + 12.0 * std::log2(hz / 440.0); }

LaneSignals constant_sig(int frames, float v) {
  return LaneSignals(1, std::vector<float>(size_t(frames), v));
}

template <class F>
LaneSignals signal_of(int frames, F fn) {
  LaneSignals s(1, std::vector<float>(size_t(frames)));
  for (int i = 0; i < frames; ++i) s[0][size_t(i)] = float(fn(i));
  return s;
}

struct Sweep {
  float coarse_min_note = 0.0f;
};

bool write_alias(const std::string& dir, const char* name, double hz, float shape, float pw,
                 const LaneSignals* sync_sig, double alias_f0) {
  constexpr int kFrames = 96000;
  ModuleRig rig = ModuleRig::of<AnalogOsc>(RigConfig{.lanes = 1, .block = 16, .sample_rate = kSr});
  rig.set_param(AnalogOsc::kCoarse, constant_sig(kFrames, 0.0f));
  rig.set_param(AnalogOsc::kFine, constant_sig(kFrames, 0.0f));
  rig.set_param(AnalogOsc::kShape, constant_sig(kFrames, shape));
  rig.set_param(AnalogOsc::kPulseWidth, constant_sig(kFrames, pw));
  rig.set_param(AnalogOsc::kFmAmount, constant_sig(kFrames, 1.0f));
  rig.set_param(AnalogOsc::kUnison, constant_sig(kFrames, 0.0f));
  rig.set_param(AnalogOsc::kDetune, constant_sig(kFrames, 10.0f));
  rig.set_inlet(AnalogOsc::kPitch, constant_sig(kFrames, float(note_for_freq(hz))));
  if (sync_sig) rig.set_inlet(AnalogOsc::kSync, *sync_sig);
  const auto r = rig.run(kFrames);
  const double a = pmo::analyze::alias_level_db(r.outlets[size_t(AnalogOsc::kOut)][0], double(kSr),
                                                  alias_f0);
  std::printf("%s f0=%.3f alias_db=%.3f\n", name, alias_f0, a);
  (void)dir;
  return std::isfinite(a);
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  const std::string dir = argv[1];
  {
    constexpr int kFrames = 192000;
    LaneSignals pitch = signal_of(kFrames, [&](int i) {
      const double t = double(i) / double(kFrames);
      return note_for_freq(20.0 * std::pow(12000.0 / 20.0, t));
    });
    ModuleRig rig = ModuleRig::of<AnalogOsc>(RigConfig{.lanes = 1, .block = 16, .sample_rate = kSr});
    rig.set_param(AnalogOsc::kCoarse, constant_sig(kFrames, 0.0f));
    rig.set_param(AnalogOsc::kFine, constant_sig(kFrames, 0.0f));
    rig.set_param(AnalogOsc::kShape, constant_sig(kFrames, 0.0f));
    rig.set_param(AnalogOsc::kPulseWidth, constant_sig(kFrames, 0.5f));
    rig.set_param(AnalogOsc::kFmAmount, constant_sig(kFrames, 1.0f));
    rig.set_param(AnalogOsc::kUnison, constant_sig(kFrames, 0.0f));
    rig.set_param(AnalogOsc::kDetune, constant_sig(kFrames, 10.0f));
    rig.set_inlet(AnalogOsc::kPitch, pitch);
    if (!rig.run(kFrames).write_wav(dir + "/analog_osc_saw_sweep.wav", AnalogOsc::kOut)) return 1;
  }
  {
    constexpr int kFrames = 192000;
    LaneSignals pw_sig = signal_of(kFrames, [&](int i) {
      const double t = double(i) / double(kFrames);
      return 0.05 + 0.9 * t;
    });
    ModuleRig rig = ModuleRig::of<AnalogOsc>(RigConfig{.lanes = 1, .block = 16, .sample_rate = kSr});
    rig.set_param(AnalogOsc::kCoarse, constant_sig(kFrames, 0.0f));
    rig.set_param(AnalogOsc::kFine, constant_sig(kFrames, 0.0f));
    rig.set_param(AnalogOsc::kShape, constant_sig(kFrames, 1.0f));
    rig.set_param(AnalogOsc::kPulseWidth, pw_sig);
    rig.set_param(AnalogOsc::kFmAmount, constant_sig(kFrames, 1.0f));
    rig.set_param(AnalogOsc::kUnison, constant_sig(kFrames, 0.0f));
    rig.set_param(AnalogOsc::kDetune, constant_sig(kFrames, 10.0f));
    rig.set_inlet(AnalogOsc::kPitch, constant_sig(kFrames, float(note_for_freq(200.0))));
    if (!rig.run(kFrames).write_wav(dir + "/analog_osc_pwm_sweep.wav", AnalogOsc::kOut)) return 1;
  }
  {
    constexpr int kFrames = 192000;
    double master_phase = 0.0;
    LaneSignals sync_sig(1, std::vector<float>(size_t(kFrames)));
    LaneSignals pitch(1, std::vector<float>(size_t(kFrames)));
    for (int i = 0; i < kFrames; ++i) {
      const double t = double(i) / double(kFrames);
      const double f0 = 100.0 * std::pow(1000.0 / 100.0, t);
      sync_sig[0][size_t(i)] = float(master_phase);
      pitch[0][size_t(i)] = float(note_for_freq(f0 * 3.7));
      master_phase += f0 / double(kSr);
      master_phase -= std::floor(master_phase);
    }
    ModuleRig rig = ModuleRig::of<AnalogOsc>(RigConfig{.lanes = 1, .block = 16, .sample_rate = kSr});
    rig.set_param(AnalogOsc::kCoarse, constant_sig(kFrames, 0.0f));
    rig.set_param(AnalogOsc::kFine, constant_sig(kFrames, 0.0f));
    rig.set_param(AnalogOsc::kShape, constant_sig(kFrames, 0.0f));
    rig.set_param(AnalogOsc::kPulseWidth, constant_sig(kFrames, 0.5f));
    rig.set_param(AnalogOsc::kFmAmount, constant_sig(kFrames, 1.0f));
    rig.set_param(AnalogOsc::kUnison, constant_sig(kFrames, 0.0f));
    rig.set_param(AnalogOsc::kDetune, constant_sig(kFrames, 10.0f));
    rig.set_inlet(AnalogOsc::kPitch, pitch);
    rig.set_inlet(AnalogOsc::kSync, sync_sig);
    if (!rig.run(kFrames).write_wav(dir + "/analog_osc_sync_sweep.wav", AnalogOsc::kOut)) return 1;
  }
  {
    constexpr int kFrames = 96000;
    LaneSignals fm = signal_of(kFrames, [&](int i) {
      return std::sin(2.0 * kPi * 440.0 * double(i) / double(kSr));
    });
    ModuleRig rig = ModuleRig::of<AnalogOsc>(RigConfig{.lanes = 1, .block = 16, .sample_rate = kSr});
    rig.set_param(AnalogOsc::kCoarse, constant_sig(kFrames, 0.0f));
    rig.set_param(AnalogOsc::kFine, constant_sig(kFrames, 0.0f));
    rig.set_param(AnalogOsc::kShape, constant_sig(kFrames, 0.0f));
    rig.set_param(AnalogOsc::kPulseWidth, constant_sig(kFrames, 0.5f));
    rig.set_param(AnalogOsc::kFmAmount, constant_sig(kFrames, 2.0f));
    rig.set_param(AnalogOsc::kUnison, constant_sig(kFrames, 0.0f));
    rig.set_param(AnalogOsc::kDetune, constant_sig(kFrames, 10.0f));
    rig.set_inlet(AnalogOsc::kPitch, constant_sig(kFrames, float(note_for_freq(440.0))));
    rig.set_inlet(AnalogOsc::kFm, fm);
    if (!rig.run(kFrames).write_wav(dir + "/analog_osc_tzfm.wav", AnalogOsc::kOut)) return 1;
  }
  {
    constexpr int kFrames = 96000;
    ModuleRig rig = ModuleRig::of<AnalogOsc>(RigConfig{.lanes = 1, .block = 16, .sample_rate = kSr});
    rig.set_param(AnalogOsc::kCoarse, constant_sig(kFrames, 0.0f));
    rig.set_param(AnalogOsc::kFine, constant_sig(kFrames, 0.0f));
    rig.set_param(AnalogOsc::kShape, constant_sig(kFrames, 0.0f));
    rig.set_param(AnalogOsc::kPulseWidth, constant_sig(kFrames, 0.5f));
    rig.set_param(AnalogOsc::kFmAmount, constant_sig(kFrames, 1.0f));
    rig.set_param(AnalogOsc::kUnison, constant_sig(kFrames, 6.0f));
    rig.set_param(AnalogOsc::kDetune, constant_sig(kFrames, 20.0f));
    rig.set_inlet(AnalogOsc::kPitch, constant_sig(kFrames, float(note_for_freq(1000.0))));
    if (!rig.run(kFrames).write_wav(dir + "/analog_osc_unison7.wav", AnalogOsc::kOut)) return 1;
  }
  std::printf("alias measurements (pmo-analyze definition)\n");
  if (!write_alias(dir, "saw_2003hz", 2003.0, 0.0f, 0.5f, nullptr, 2003.0)) return 1;
  if (!write_alias(dir, "saw_4997hz", 4997.0, 0.0f, 0.5f, nullptr, 4997.0)) return 1;
  if (!write_alias(dir, "saw_10007hz", 10007.0, 0.0f, 0.5f, nullptr, 10007.0)) return 1;
  if (!write_alias(dir, "square_2003hz", 2003.0, 1.0f, 0.5f, nullptr, 2003.0)) return 1;
  if (!write_alias(dir, "square_4997hz", 4997.0, 1.0f, 0.5f, nullptr, 4997.0)) return 1;
  if (!write_alias(dir, "square_10007hz", 10007.0, 1.0f, 0.5f, nullptr, 10007.0)) return 1;
  {
    constexpr int kFrames = 96000;
    LaneSignals sync_sig = signal_of(kFrames, [&](int i) {
      const double p = double(i) * 997.0 / double(kSr);
      return p - std::floor(p);
    });
    if (!write_alias(dir, "sync_slave3691_master997", 3691.0, 0.0f, 0.5f, &sync_sig, 997.0)) return 1;
  }
  return 0;
}
