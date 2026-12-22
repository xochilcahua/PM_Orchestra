// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/analyze/measure.h>
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <cstdio>
#include <span>
#include <string>
#include <vector>

#include "blown/blown.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;
using pmo::blown::Blown;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr float kSr = 48000.0f;
constexpr int kFrames = 144000;

float note_for_hz(double hz) { return float(69.0 + 12.0 * std::log2(hz / 440.0)); }

LaneSignals constant(int frames, float v) {
  return LaneSignals(1, std::vector<float>(size_t(frames), v));
}

struct RunSpec {
  int model = 0;
  double hz = 440.0;
  float breath = 1.0f;
  float noise = 0.02f;
  float tension = 0.5f;
  float taper = 0.35f;
  float brightness = 10.0f;
  const LaneSignals* breath_sig = nullptr;
  const LaneSignals* taper_sig = nullptr;
  float fs = kSr;
};

RigResult run(const RunSpec& s, int frames) {
  ModuleRig rig = ModuleRig::of<Blown>(
      RigConfig{.lanes = 1, .block = 16, .sample_rate = s.fs, .seed = 29});
  rig.set_inlet(Blown::kIn, constant(frames, 0.0f));
  rig.set_param(Blown::kModel, constant(frames, float(s.model)));
  rig.set_param(Blown::kPitch, constant(frames, note_for_hz(s.hz)));
  rig.set_param(Blown::kBreath,
                s.breath_sig ? *s.breath_sig : constant(frames, s.breath));
  rig.set_param(Blown::kBreathNoise, constant(frames, s.noise));
  rig.set_param(Blown::kTension, constant(frames, s.tension));
  rig.set_param(Blown::kTaper, s.taper_sig ? *s.taper_sig : constant(frames, s.taper));
  rig.set_param(Blown::kBrightness, constant(frames, s.brightness));
  rig.set_param(Blown::kLevel, constant(frames, 1.0f));
  return rig.run(frames);
}

bool write_tone(const std::string& dir, const char* name, int model, double hz) {
  LaneSignals breath(1, std::vector<float>(size_t(kFrames), 0.0f));
  const int attack = int(kSr * 0.2f);
  const int release = int(kSr * 0.5f);
  for (int i = 0; i < kFrames; ++i) {
    double env = 1.0;
    if (i < attack) env = 0.5 - 0.5 * std::cos(kPi * double(i) / double(attack));
    if (i >= kFrames - release) {
      env = 0.5 - 0.5 * std::cos(kPi * double(kFrames - 1 - i) / double(release));
    }
    breath[0][size_t(i)] = float(env);
  }
  RunSpec s;
  s.model = model;
  s.hz = hz;
  s.breath_sig = &breath;
  return run(s, kFrames).write_wav(dir + "/" + name, Blown::kOut);
}

bool write_taper_sweep(const std::string& dir) {
  LaneSignals taper(1, std::vector<float>(size_t(kFrames), 0.0f));
  for (int i = 0; i < kFrames; ++i) {
    const double u = double(i) / double(kFrames - 1);
    taper[0][size_t(i)] = float(0.5 - 0.45 * u);
  }
  RunSpec s;
  s.model = 0;
  s.hz = 220.0;
  s.breath = 1.0f;
  s.taper_sig = &taper;
  return run(s, kFrames).write_wav(dir + "/blown_reed_taper_sweep.wav", Blown::kOut);
}

bool write_lip_breath_sweep(const std::string& dir) {
  LaneSignals breath(1, std::vector<float>(size_t(kFrames), 0.0f));
  for (int i = 0; i < kFrames; ++i) {
    const double u = double(i) / double(kFrames - 1);
    breath[0][size_t(i)] = float(0.2 + 1.0 * u);
  }
  RunSpec s;
  s.model = 2;
  s.hz = 440.0;
  s.breath_sig = &breath;
  return run(s, kFrames).write_wav(dir + "/blown_lip_breath_sweep.wav", Blown::kOut);
}

bool write_tuning(const std::string& dir) {
  std::FILE* fp = std::fopen((dir + "/tuning.txt").c_str(), "wb");
  if (!fp) return false;
  std::fprintf(fp, "model rate_hz target_hz breath taper measured_hz cents onset_s\n");
  const float rates[3] = {32000.0f, 48000.0f, 96000.0f};
  const double freqs_reed[] = {55.0, 110.0, 220.0, 440.0, 880.0, 1760.0};
  const double freqs_lip[] = {55.0, 110.0, 220.0, 440.0, 880.0};
  const char* names[3] = {"Reed", "Jet", "Lip"};
  for (int model = 0; model < 3; ++model) {
    for (float fs : rates) {
      const int n = int(fs * 2.5f);
      const double* freqs = model == 2 ? freqs_lip : freqs_reed;
      const int count = model == 2 ? 5 : 6;
      for (int fi = 0; fi < count; ++fi) {
        const double hz = freqs[fi];
        RunSpec s;
        s.model = model;
        s.hz = hz;
        s.fs = fs;
        const RigResult r = run(s, n);
        const std::vector<float>& x = r.outlets[size_t(Blown::kOut)][0];
        const pmo::analyze::F0Result f =
            pmo::analyze::estimate_f0(std::span<const float>(x.data() + int(fs * 0.5f),
                                                             x.size() - size_t(int(fs * 0.5f))),
                                      fs);
        const pmo::analyze::SilenceResult onset =
            pmo::analyze::detect_silence_onset(std::span<const float>(x), -90.0);
        const double f0 = f.valid ? f.hz : std::nan("");
        const double cents = f.valid ? 1200.0 * std::log2(f0 / hz) : std::nan("");
        const double onset_s =
            onset.onset_sample ? double(*onset.onset_sample) / double(fs) : -1.0;
        std::fprintf(fp, "%s %.0f %.0f 1.0 0.35 %.4f %.2f %.4f\n", names[model], double(fs),
                     hz, f0, cents, onset_s);
      }
    }
  }
  const bool ok = std::fclose(fp) == 0;
  return ok;
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  const std::string dir = argv[1];
  bool ok = true;
  const char* names[3] = {"reed", "jet", "lip"};
  const double freqs[3] = {110.0, 440.0, 1760.0};
  for (int model = 0; model < 3; ++model) {
    for (double hz : freqs) {
      char name[64];
      std::snprintf(name, sizeof(name), "blown_%s_%.0f.wav", names[model], hz);
      ok = write_tone(dir, name, model, hz) && ok;
    }
  }
  ok = write_taper_sweep(dir) && ok;
  ok = write_lip_breath_sweep(dir) && ok;
  ok = write_tuning(dir) && ok;
  return ok ? 0 : 1;
}
