// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/analyze/measure.h>
#include <pmo/analyze/wav.h>
#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "string/string.h"

using pmo::string::String;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr double kPi = 3.14159265358979323846264338327950288;

LaneSignals constant(int lanes, int frames, float value) {
  return LaneSignals(size_t(lanes), std::vector<float>(size_t(frames), value));
}

pmo::analyze::SpectrogramOptions small_spectrogram() {
  pmo::analyze::SpectrogramOptions options;
  options.width = 512;
  options.height = 256;
  return options;
}

bool write_audio(const std::string& path, const RigResult& result) {
  pmo::analyze::Audio audio;
  audio.sample_rate = result.sample_rate;
  audio.channels = {result.outlets[size_t(String::kLeft)][0],
                    result.outlets[size_t(String::kRight)][0]};
  std::string error;
  return pmo::analyze::write_wav(path, audio, pmo::analyze::WavFormat::Float32, &error);
}

bool write_measurement(const std::string& base, const RigResult& result, double expected) {
  const auto& x = result.outlets[size_t(String::kLeft)][0];
  pmo::analyze::PeakOptions options;
  options.min_level_db = -100.0;
  options.max_peaks = 256;
  options.measure_t60 = true;
  const auto peaks = pmo::analyze::find_peaks(x, result.sample_rate, options);
  const pmo::analyze::Peak* fundamental = nullptr;
  for (const auto& peak : peaks)
    if (!fundamental || std::abs(peak.freq_hz - expected) <
                            std::abs(fundamental->freq_hz - expected))
      fundamental = &peak;
  const auto estimate = pmo::analyze::estimate_f0(x, result.sample_rate);
  char f0_hz[64];
  char f0_cents[64];
  char t60[64];
  if (fundamental) {
    std::snprintf(f0_hz, sizeof(f0_hz), "%.10g", fundamental->freq_hz);
    std::snprintf(f0_cents, sizeof(f0_cents), "%.10g",
                  1200.0 * std::log2(fundamental->freq_hz / expected));
  } else if (estimate.valid) {
    std::snprintf(f0_hz, sizeof(f0_hz), "%.10g", estimate.hz);
    std::snprintf(f0_cents, sizeof(f0_cents), "%.10g",
                  1200.0 * std::log2(estimate.hz / expected));
  } else {
    std::snprintf(f0_hz, sizeof(f0_hz), "null");
    std::snprintf(f0_cents, sizeof(f0_cents), "null");
  }
  if (fundamental && std::isfinite(fundamental->t60_s))
    std::snprintf(t60, sizeof(t60), "%.10g", fundamental->t60_s);
  else
    std::snprintf(t60, sizeof(t60), "null");
  const size_t begin = 54000;
  const size_t span = 36000;
  std::vector<float> padded(3 * span, 0.0f);
  std::copy(x.begin() + std::ptrdiff_t(begin), x.begin() + std::ptrdiff_t(begin + span),
            padded.begin() + std::ptrdiff_t(span));
  const double alias = pmo::analyze::alias_level_db(padded, result.sample_rate, expected);
  char alias_db[64];
  std::snprintf(alias_db, sizeof(alias_db), "%.10g", alias);
  char json[640];
  std::snprintf(json, sizeof(json),
                "{\n  \"sample_rate\": %.1f,\n  \"num_frames\": %d,\n"
                "  \"f0_hz\": %s,\n  \"f0_cents\": %s,\n  \"t60_s\": %s,\n"
                "  \"alias_db\": %s\n}\n",
                double(result.sample_rate), result.frames, f0_hz, f0_cents, t60, alias_db);
  std::printf("%s alias_db=%.3f\n", base.c_str(), alias);
  std::FILE* file = std::fopen((base + ".json").c_str(), "w");
  if (!file) return false;
  const bool json_ok = std::fputs(json, file) >= 0 && std::fclose(file) == 0;
  std::string error;
  return json_ok && pmo::analyze::write_spectrogram_png(base + ".png", x, result.sample_rate,
                                                        small_spectrogram(), &error);
}

RigResult render(const std::string& dir, const std::string& name, float dispersion,
                 float glide, int frames) {
  ModuleRig rig = ModuleRig::of<String>(
      RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f, .seed = 51});
  LaneSignals input(1, std::vector<float>(size_t(frames), 0.0f));
  input[0][0] = 1.0f;
  rig.set_inlet(String::kIn, input);
  rig.set_param(String::kPitch, constant(1, frames, 57.0f));
  rig.set_param(String::kDecay, constant(1, frames, 2.0f));
  rig.set_param(String::kBrightness, constant(1, frames, 100.0f));
  rig.set_param(String::kPosition, constant(1, frames, 0.18f));
  rig.set_param(String::kEnds, constant(1, frames, 0.0f));
  rig.set_param(String::kDispersion, constant(1, frames, dispersion));
  rig.set_param(String::kTensionGlide, constant(1, frames, glide));
  const RigResult result = rig.run(frames);
  if (!write_audio(dir + "/" + name + ".wav", result)) return {};
  if (!write_measurement(dir + "/" + name, result, 220.0)) return {};
  return result;
}

bool write_bench(const std::string& dir) {
  constexpr int kFrames = 48000;
  ModuleRig rig = ModuleRig::of<String>(
      RigConfig{.lanes = 16, .block = 16, .sample_rate = 48000.0f, .seed = 51});
  LaneSignals input(16, std::vector<float>(size_t(kFrames)));
  for (int lane = 0; lane < 16; ++lane)
    for (int i = 0; i < kFrames; ++i)
      input[size_t(lane)][size_t(i)] =
          float(0.1 * std::sin(2.0 * kPi * 1000.0 * i / 48000.0));
  rig.set_inlet(String::kIn, input);
  rig.set_param(String::kPitch, constant(16, kFrames, 69.0f));
  rig.set_param(String::kDecay, constant(16, kFrames, 2.0f));
  rig.set_param(String::kBrightness, constant(16, kFrames, 10.0f));
  rig.set_param(String::kPosition, constant(16, kFrames, 0.25f));
  rig.set_param(String::kEnds, constant(16, kFrames, 1.0f));
  rig.set_param(String::kDispersion, constant(16, kFrames, 1.0f));
  rig.set_param(String::kTensionGlide, constant(16, kFrames, 1.0f));
  const double ns = rig.bench(1.0);
  std::FILE* file = std::fopen((dir + "/bench.txt").c_str(), "w");
  if (!file) return false;
  std::fprintf(file,
               "BENCH string_part4 ns_per_lane_second=%.1f percent_one_core_per_voice=%.5f\n",
               ns, ns / 1.0e7);
  return std::fclose(file) == 0;
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  const std::string dir = argv[1];
  bool ok = true;
  for (float dispersion : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f}) {
    char name[128];
    std::snprintf(name, sizeof(name), "string_dispersion_%.2f", double(dispersion));
    const RigResult result = render(dir, name, dispersion, 0.0f, 96000);
    ok = result.frames == 96000 && ok;
  }
  for (float glide : {0.0f, 0.5f, 1.0f}) {
    char name[128];
    std::snprintf(name, sizeof(name), "string_tension_glide_%.2f", double(glide));
    const RigResult result = render(dir, name, 0.0f, glide, 96000);
    ok = result.frames == 96000 && ok;
  }
  ok = write_bench(dir) && ok;
  return ok ? 0 : 1;
}
