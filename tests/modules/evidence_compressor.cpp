// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/testing/module_rig.h>

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "compressor/compressor.h"

using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;

namespace {

constexpr double kPi = 3.141592653589793;

LaneSignals constant(int frames, float v) {
  return LaneSignals(1, std::vector<float>(size_t(frames), v));
}

void set_all_bands(ModuleRig& rig, int frames, float lower_ratio) {
  const int params[][5] = {
      {pmo::compressor::Compressor::kLowUpperThreshold, pmo::compressor::Compressor::kLowUpperRatio,
       pmo::compressor::Compressor::kLowLowerThreshold, pmo::compressor::Compressor::kLowLowerRatio,
       pmo::compressor::Compressor::kLowGain},
      {pmo::compressor::Compressor::kMidUpperThreshold, pmo::compressor::Compressor::kMidUpperRatio,
       pmo::compressor::Compressor::kMidLowerThreshold, pmo::compressor::Compressor::kMidLowerRatio,
       pmo::compressor::Compressor::kMidGain},
      {pmo::compressor::Compressor::kHighUpperThreshold, pmo::compressor::Compressor::kHighUpperRatio,
       pmo::compressor::Compressor::kHighLowerThreshold, pmo::compressor::Compressor::kHighLowerRatio,
       pmo::compressor::Compressor::kHighGain}};
  for (const auto& p : params) {
    rig.set_param(p[0], constant(frames, -20.0f));
    rig.set_param(p[1], constant(frames, 4.0f));
    rig.set_param(p[2], constant(frames, -40.0f));
    rig.set_param(p[3], constant(frames, lower_ratio));
    rig.set_param(p[4], constant(frames, 0.0f));
  }
}

ModuleRig make_rig(int frames, float bands, const LaneSignals& left, const LaneSignals& sc, bool upward) {
  ModuleRig rig = ModuleRig::of<pmo::compressor::Compressor>(
      RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f});
  rig.set_inlet(pmo::compressor::Compressor::kLeft, left);
  if (!sc.empty()) rig.set_inlet(pmo::compressor::Compressor::kSidechain, sc);
  rig.set_param(pmo::compressor::Compressor::kBands, constant(frames, bands));
  set_all_bands(rig, frames, upward ? 2.0f : 1.0f);
  rig.set_param(pmo::compressor::Compressor::kAttack, constant(frames, 0.005f));
  rig.set_param(pmo::compressor::Compressor::kRelease, constant(frames, 0.08f));
  rig.set_param(pmo::compressor::Compressor::kInputGain, constant(frames, 0.0f));
  rig.set_param(pmo::compressor::Compressor::kOutputGain, constant(frames, 0.0f));
  rig.set_param(pmo::compressor::Compressor::kMix, constant(frames, 1.0f));
  return rig;
}

std::vector<float> drum_like(int frames) {
  std::vector<float> x(size_t(frames), 0.0f);
  for (int hit = 0; hit < 8; ++hit) {
    const int start = hit * 12000;
    for (int i = 0; i < 6000 && start + i < frames; ++i) {
      const double t = double(i) / 48000.0;
      const double env = std::exp(-t * 60.0);
      x[size_t(start + i)] = float(env * (0.9 * std::sin(2.0 * kPi * (90.0 - 40.0 * t) * t) +
                                          0.4 * std::sin(2.0 * kPi * 3000.0 * t) * std::exp(-t * 200.0) +
                                          0.3 * std::sin(2.0 * kPi * 700.0 * t)));
    }
    for (int i = 0; i < frames; ++i) {
      if (i >= start + 6000 && i < start + 12000)
        x[size_t(i)] = float(0.15 * std::sin(2.0 * kPi * 440.0 * double(i) / 48000.0));
    }
  }
  return x;
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  const std::string dir = argv[1];
  constexpr int kFrames = 96000;
  const std::vector<float> drum = drum_like(kFrames);
  {
    ModuleRig rig = make_rig(kFrames, 0.0f, LaneSignals{drum}, LaneSignals{}, false);
    if (!rig.run(kFrames).write_wav(dir + "/compressor_oneband_down.wav", pmo::compressor::Compressor::kLeftOut))
      return 1;
  }
  {
    ModuleRig rig = make_rig(kFrames, 1.0f, LaneSignals{drum}, LaneSignals{}, true);
    if (!rig.run(kFrames).write_wav(dir + "/compressor_threeband.wav", pmo::compressor::Compressor::kLeftOut))
      return 1;
  }
  {
    std::vector<std::string> lines;
    char buf[128];
    for (int level_db = -60; level_db <= 0; level_db += 3) {
      const double peak = std::pow(10.0, level_db / 20.0) * std::sqrt(2.0);
      std::vector<float> tone;
      tone.resize(size_t(kFrames));
      for (int i = 0; i < kFrames; ++i)
        tone[size_t(i)] = float(peak * std::sin(2.0 * kPi * 1000.0 * double(i) / 48000.0));
      ModuleRig rig = make_rig(kFrames, 0.0f, LaneSignals{tone}, LaneSignals{}, true);
      const auto result = rig.run(kFrames);
      const std::vector<float>& out = result.outlets[pmo::compressor::Compressor::kLeftOut][0];
      double sum = 0.0;
      for (size_t i = 48000; i < out.size(); ++i) sum += double(out[i]) * double(out[i]);
      const double rms_db = 10.0 * std::log10(sum / double(out.size() - 48000));
      std::snprintf(buf, sizeof(buf), "input_db=%.1f output_db=%.3f\n", double(level_db), rms_db);
      lines.push_back(buf);
    }
    std::FILE* f = std::fopen((dir + "/static_curve.txt").c_str(), "wb");
    if (!f) return 1;
    for (const std::string& line : lines) std::fputs(line.c_str(), f);
    std::fclose(f);
  }
  {
    std::vector<float> tone;
    std::vector<float> sc(size_t(kFrames), 0.0f);
    tone.resize(size_t(kFrames));
    for (int i = 0; i < kFrames; ++i) {
      tone[size_t(i)] = float(0.4 * std::sin(2.0 * kPi * 440.0 * double(i) / 48000.0));
      const int within = i % 24000;
      if (within < 6000) sc[size_t(i)] = float(0.9 * std::sin(2.0 * kPi * 1000.0 * double(i) / 48000.0));
    }
    ModuleRig rig = make_rig(kFrames, 0.0f, LaneSignals{tone}, LaneSignals{sc}, false);
    if (!rig.run(kFrames).write_wav(dir + "/compressor_sidechain.wav", pmo::compressor::Compressor::kLeftOut))
      return 1;
  }
  return 0;
}
