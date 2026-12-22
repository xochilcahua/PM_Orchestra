// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/analyze/wav.h>
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "delay/delay.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

namespace {

constexpr double kPi = 3.141592653589793;

float note_for_hz(double hz) { return float(69.0 + 12.0 * std::log2(hz / 440.0)); }

LaneSignals pluck(int frames, double freq) {
  LaneSignals s(1, std::vector<float>(size_t(frames), 0.0f));
  for (int i = 0; i < frames; ++i) {
    const double t = double(i) / 48000.0;
    const double env = std::exp(-t * 3.0);
    double v = 0.0;
    for (int h = 1; h <= 5; ++h)
      v += std::sin(2.0 * kPi * freq * double(h) * t) / double(h) * std::exp(-t * double(h));
    s[0][size_t(i)] = float(0.7 * env * v);
  }
  return s;
}

LaneSignals sine_lanes(int frames, double freq) {
  LaneSignals s(1, std::vector<float>(size_t(frames)));
  for (int i = 0; i < frames; ++i)
    s[0][size_t(i)] = float(0.7 * std::sin(2.0 * kPi * freq * double(i) / 48000.0));
  return s;
}

LaneSignals noise_lanes(int frames, uint64_t seed) {
  LaneSignals s(1, std::vector<float>(size_t(frames)));
  uint64_t x = seed;
  for (int i = 0; i < frames; ++i) {
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    s[0][size_t(i)] = float(double(x >> 11) / double(1ull << 53) * 2.0 - 1.0);
  }
  return s;
}

LaneSignals const_sig(int frames, float v) {
  return LaneSignals(1, std::vector<float>(size_t(frames), v));
}

bool write_result(const std::string& path, const pmo::testing::RigResult& r) {
  pmo::analyze::Audio audio;
  audio.sample_rate = 48000.0;
  audio.channels = {r.outlets[pmo::delay::Delay::kLeft][0], r.outlets[pmo::delay::Delay::kRight][0]};
  std::string err;
  if (!pmo::analyze::write_wav(path, audio, pmo::analyze::WavFormat::Float32, &err)) {
    std::fprintf(stderr, "%s\n", err.c_str());
    return false;
  }
  return true;
}

ModuleRig make_rig(int) {
  return ModuleRig::of<pmo::delay::Delay>(
      RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
}

void set_common(ModuleRig& rig, int frames, float model, float time, float sync, float division,
                float feedback, float drive, float mix) {
  rig.set_param(pmo::delay::Delay::kModel, const_sig(frames, model));
  rig.set_param(pmo::delay::Delay::kTime, const_sig(frames, time));
  rig.set_param(pmo::delay::Delay::kSync, const_sig(frames, sync));
  rig.set_param(pmo::delay::Delay::kDivision, const_sig(frames, division));
  rig.set_param(pmo::delay::Delay::kFeedback, const_sig(frames, feedback));
  rig.set_param(pmo::delay::Delay::kLowCut, const_sig(frames, note_for_hz(500.0)));
  rig.set_param(pmo::delay::Delay::kHighCut, const_sig(frames, note_for_hz(2000.0)));
  rig.set_param(pmo::delay::Delay::kDrive, const_sig(frames, drive));
  rig.set_param(pmo::delay::Delay::kMix, const_sig(frames, mix));
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  const std::string dir = argv[1];
  bool ok = true;
  {
    constexpr int kFrames = 96000;
    ModuleRig rig = make_rig(kFrames);
    set_common(rig, kFrames, 0.0f, 0.25f, 0.0f, 7.0f, 0.5f, 0.3f, 0.7f);
    rig.set_inlet(pmo::delay::Delay::kLeft, pluck(kFrames, 220.0));
    rig.set_inlet(pmo::delay::Delay::kRight, pluck(kFrames, 330.0));
    ok = write_result(dir + "/delay_stereo_pluck.wav", rig.run(kFrames)) && ok;
  }
  {
    constexpr int kFrames = 96000;
    ModuleRig rig = make_rig(kFrames);
    set_common(rig, kFrames, 1.0f, 0.25f, 0.0f, 7.0f, 0.5f, 0.3f, 0.7f);
    rig.set_inlet(pmo::delay::Delay::kLeft, pluck(kFrames, 220.0));
    rig.set_inlet(pmo::delay::Delay::kRight, const_sig(kFrames, 0.0f));
    ok = write_result(dir + "/delay_pingpong_pluck.wav", rig.run(kFrames)) && ok;
  }
  {
    constexpr int kFrames = 96000;
    ModuleRig rig = make_rig(kFrames);
    set_common(rig, kFrames, 0.0f, 0.25f, 1.0f, 7.0f, 0.5f, 0.3f, 0.7f);
    rig.set_inlet(pmo::delay::Delay::kLeft, pluck(kFrames, 220.0));
    rig.set_inlet(pmo::delay::Delay::kRight, pluck(kFrames, 330.0));
    rig.set_transport([](int block) {
      return pmo::Transport{120.0, double(block) * 16.0 * 2.0 / 48000.0, true};
    });
    ok = write_result(dir + "/delay_synced_120.wav", rig.run(kFrames)) && ok;
  }
  {
    constexpr int kFrames = 96000;
    ModuleRig rig = make_rig(kFrames);
    set_common(rig, kFrames, 0.0f, 0.1f, 0.0f, 7.0f, 0.3f, 0.2f, 0.8f);
    LaneSignals t(1, std::vector<float>(size_t(kFrames)));
    for (int i = 0; i < kFrames; ++i) t[0][size_t(i)] = i < 24000 ? 0.1f : 0.3f;
    rig.set_param(pmo::delay::Delay::kTime, t);
    rig.set_inlet(pmo::delay::Delay::kLeft, sine_lanes(kFrames, 440.0));
    rig.set_inlet(pmo::delay::Delay::kRight, sine_lanes(kFrames, 440.0));
    ok = write_result(dir + "/delay_glide.wav", rig.run(kFrames)) && ok;
  }
  {
    constexpr int kFrames = 96000;
    ModuleRig rig = make_rig(kFrames);
    set_common(rig, kFrames, 0.0f, 0.25f, 0.0f, 7.0f, 1.1f, 1.0f, 0.8f);
    rig.set_inlet(pmo::delay::Delay::kLeft, noise_lanes(kFrames, 1234567));
    rig.set_inlet(pmo::delay::Delay::kRight, noise_lanes(kFrames, 7654321));
    ok = write_result(dir + "/delay_max_feedback.wav", rig.run(kFrames)) && ok;
  }
  return ok ? 0 : 1;
}
