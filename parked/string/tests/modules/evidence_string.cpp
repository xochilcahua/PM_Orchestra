// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/analyze/measure.h>
#include <pmo/analyze/wav.h>
#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "../support/parallel.h"
#include "string/string.h"
#include "string_solve.h"

using pmo::string::String;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;

namespace {

constexpr double kPi = 3.14159265358979323846264338327950288;

float note_for_hz(double hz) { return float(69.0 + 12.0 * std::log2(hz / 440.0)); }
double hz_for_note(float note) { return 440.0 * std::pow(2.0, (double(note) - 69.0) / 12.0); }
double cents(double measured, double expected) { return 1200.0 * std::log2(measured / expected); }

LaneSignals constant(int lanes, int frames, float value) {
  return LaneSignals(size_t(lanes), std::vector<float>(size_t(frames), value));
}

LaneSignals impulse(int lanes, int frames) {
  LaneSignals input(size_t(lanes), std::vector<float>(size_t(frames), 0.0f));
  for (int lane = 0; lane < lanes; ++lane) input[size_t(lane)][0] = 1.0f;
  return input;
}

void set_common(ModuleRig& rig, int lanes, int frames, const std::vector<double>& frequencies,
                float decay, float brightness, float position, int ends) {
  LaneSignals pitch{size_t(lanes), std::vector<float>(size_t(frames))};
  for (int lane = 0; lane < lanes; ++lane)
    std::fill(pitch[size_t(lane)].begin(), pitch[size_t(lane)].end(),
              note_for_hz(frequencies[size_t(lane)]));
  rig.set_param(String::kPitch, pitch);
  rig.set_param(String::kDecay, constant(lanes, frames, decay));
  rig.set_param(String::kBrightness, constant(lanes, frames, brightness));
  rig.set_param(String::kPosition, constant(lanes, frames, position));
  rig.set_param(String::kEnds, constant(lanes, frames, float(ends)));
}

pmo::analyze::F0Result measure_pitch(const std::vector<float>& x, double sample_rate,
                                      double expected) {
  const auto estimate = pmo::analyze::estimate_f0(x, sample_rate);
  if (estimate.valid) return estimate;
  pmo::analyze::PeakOptions options;
  options.min_level_db = -90.0;
  options.max_peaks = 256;
  const auto peaks = pmo::analyze::find_peaks(x, sample_rate, options);
  const pmo::analyze::Peak* nearest = nullptr;
  for (const auto& peak : peaks)
    if (!nearest || std::abs(peak.freq_hz - expected) < std::abs(nearest->freq_hz - expected))
      nearest = &peak;
  if (nearest) return {true, nearest->freq_hz};
  return {};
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
  const auto estimate = measure_pitch(x, result.sample_rate, expected);
  pmo::analyze::PeakOptions options;
  options.min_level_db = -100.0;
  options.max_peaks = 256;
  options.measure_t60 = true;
  const auto peaks = pmo::analyze::find_peaks(x, result.sample_rate, options);
  const pmo::analyze::Peak* fundamental = nullptr;
  for (const auto& peak : peaks)
    if (!fundamental || std::abs(peak.freq_hz - expected) < std::abs(fundamental->freq_hz - expected))
      fundamental = &peak;
  const double t60 = fundamental ? fundamental->t60_s : pmo::analyze::kNaN;
  char t60_text[32];
  if (std::isfinite(t60))
    std::snprintf(t60_text, sizeof(t60_text), "%.10g", t60);
  else
    std::snprintf(t60_text, sizeof(t60_text), "null");
  char json[1024];
  if (estimate.valid) {
    std::snprintf(json, sizeof(json),
                  "{\n  \"sample_rate\": %.1f,\n  \"num_frames\": %d,\n"
                  "  \"f0_hz\": %.10g,\n  \"f0_cents\": %.10g,\n  \"t60_s\": %s\n}\n",
                  double(result.sample_rate), result.frames, estimate.hz,
                  cents(estimate.hz, expected), t60_text);
  } else {
    std::snprintf(json, sizeof(json),
                  "{\n  \"sample_rate\": %.1f,\n  \"num_frames\": %d,\n"
                  "  \"f0_hz\": null,\n  \"f0_cents\": null,\n  \"t60_s\": %s\n}\n",
                  double(result.sample_rate), result.frames, t60_text);
  }
  std::FILE* file = std::fopen((base + ".json").c_str(), "w");
  if (!file) return false;
  const bool json_ok = std::fputs(json, file) >= 0 && std::fclose(file) == 0;
  std::string error;
  return json_ok && pmo::analyze::write_spectrogram_png(base + ".png", x, result.sample_rate,
                                                        small_spectrogram(), &error);
}

bool write_case(const std::string& dir, const std::string& name, double f0, float brightness,
                int ends) {
  constexpr int kFrames = 48000;
  ModuleRig rig = ModuleRig::of<String>(
      RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f, .seed = 35});
  rig.set_inlet(String::kIn, impulse(1, kFrames));
  set_common(rig, 1, kFrames, {f0}, 2.0f, brightness, 0.5f, ends);
  const RigResult result = rig.run(kFrames);
  const std::string base = dir + "/" + name;
  return write_audio(base + ".wav", result) && write_measurement(base, result, f0);
}

bool write_position_sweep(const std::string& dir) {
  constexpr int kFrames = 2 * 48000;
  ModuleRig rig = ModuleRig::of<String>(
      RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f, .seed = 35});
  rig.set_inlet(String::kIn, impulse(1, kFrames));
  set_common(rig, 1, kFrames, {220.0}, 2.0f, 10.0f, 0.5f, 0);
  LaneSignals position(1, std::vector<float>(size_t(kFrames)));
  for (int i = 0; i < kFrames; ++i)
    position[0][size_t(i)] = float(0.02 + 0.48 * double(i) / double(kFrames - 1));
  rig.set_param(String::kPosition, position);
  const RigResult result = rig.run(kFrames);
  const std::string base = dir + "/string_position_sweep";
  return write_audio(base + ".wav", result) && write_measurement(base, result, 220.0);
}

struct TuningTask {
  float fs = 48000.0f;
  float decay = 2.0f;
  float brightness = 10.0f;
  int first = 28;
  int count = 0;
  std::vector<double> frequencies;
  std::vector<double> measured;
  std::vector<char> valid;
};

bool write_tuning(const std::string& dir) {
  const float brightness_values[] = {1.0f, 2.0f, 3.0f, 8.0f, 10.0f, 30.0f, 100.0f};
  const float decay_values[] = {0.5f, 2.0f, 20.0f};
  std::vector<TuningTask> tasks;
  for (float fs : {48000.0f, 96000.0f}) {
    for (float decay : decay_values) {
      for (float brightness : brightness_values) {
        for (int first = 28; first <= 107; first += 16) {
          TuningTask task;
          task.fs = fs;
          task.decay = decay;
          task.brightness = brightness;
          task.first = first;
          task.count = std::min(first + 16, 108) - first;
          for (int note = first; note < std::min(first + 16, 108); ++note)
            task.frequencies.push_back(hz_for_note(float(note)));
          tasks.push_back(std::move(task));
        }
      }
    }
  }
  pmot::parallel_for(int(tasks.size()), [&](int index) {
    TuningTask& task = tasks[size_t(index)];
    const int lanes = task.count;
    const int frames = int(task.fs);
    ModuleRig rig = ModuleRig::of<String>(
        RigConfig{.lanes = lanes, .block = 16, .sample_rate = task.fs, .seed = 35});
    rig.set_inlet(String::kIn, impulse(lanes, frames));
    set_common(rig, lanes, frames, task.frequencies, task.decay, task.brightness, 0.5f, 0);
    const RigResult result = rig.run(frames);
    task.measured.assign(size_t(lanes), 0.0);
    task.valid.assign(size_t(lanes), 0);
    for (int lane = 0; lane < lanes; ++lane) {
      const double f0 = task.frequencies[size_t(lane)];
      const auto estimate =
          measure_pitch(result.outlets[size_t(String::kLeft)][size_t(lane)], task.fs, f0);
      if (estimate.valid) {
        task.measured[size_t(lane)] = estimate.hz;
        task.valid[size_t(lane)] = 1;
      }
    }
  });
  std::FILE* file = std::fopen((dir + "/tuning.txt").c_str(), "w");
  if (!file) return false;
  std::fprintf(file, "sample_rate midi target_hz decay brightness loss_db measured_hz error_cents\n");
  bool ok = true;
  for (const TuningTask& task : tasks) {
    for (int lane = 0; lane < task.count; ++lane) {
      const double f0 = task.frequencies[size_t(lane)];
      pmot::string_solve::Still still;
      still.sample_rate = task.fs;
      still.f0 = f0;
      still.decay = task.decay;
      still.brightness = task.brightness;
      const double loss = pmot::string_solve::solve(still).loss_db;
      const int note = task.first + lane;
      if (task.valid[size_t(lane)]) {
        std::fprintf(file, "%.0f %d %.10g %.3g %.3g %.8f %.10g %.8f\n",
                     double(task.fs), note, f0, double(task.decay), double(task.brightness), loss,
                     task.measured[size_t(lane)], cents(task.measured[size_t(lane)], f0));
      } else {
        std::fprintf(file, "%.0f %d %.10g %.3g %.3g %.8f nan nan\n", double(task.fs), note, f0,
                     double(task.decay), double(task.brightness), loss);
        ok = false;
      }
    }
  }
  return std::fclose(file) == 0 && ok;
}

bool write_bench(const std::string& dir) {
  constexpr int kFrames = 48000;
  ModuleRig rig = ModuleRig::of<String>(
      RigConfig{.lanes = 16, .block = 16, .sample_rate = 48000.0f, .seed = 35});
  LaneSignals input(16, std::vector<float>(size_t(kFrames)));
  for (int lane = 0; lane < 16; ++lane)
    for (int i = 0; i < kFrames; ++i)
      input[size_t(lane)][size_t(i)] = float(0.1 * std::sin(2.0 * kPi * 1000.0 * i / 48000.0));
  rig.set_inlet(String::kIn, input);
  set_common(rig, 16, kFrames, std::vector<double>(16, 440.0), 2.0f, 10.0f, 0.25f, 0);
  const double ns = rig.bench(1.0);
  std::FILE* file = std::fopen((dir + "/bench.txt").c_str(), "w");
  if (!file) return false;
  std::fprintf(file, "BENCH string ns_per_lane_second=%.1f percent_one_core_per_voice=%.5f\n",
               ns, ns / 1.0e7);
  for (float fs : {48000.0f, 96000.0f, 192000.0f}) {
    String string;
    string.prepare(pmo::Setup{fs, 16});
    std::fprintf(file, "MEMORY string sample_rate=%.0f delay_bytes_per_lane=%zu\n",
                 double(fs), string.delay_buffer_bytes());
  }
  return std::fclose(file) == 0;
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  const std::string dir = argv[1];
  bool ok = true;
  for (double f0 : {55.0, 220.0, 880.0, 3520.0}) {
    for (float brightness : {3.0f, 10.0f, 100.0f}) {
      char name[128];
      std::snprintf(name, sizeof(name), "string_%d_b%d", int(f0), int(brightness));
      ok = write_case(dir, name, f0, brightness, 0) && ok;
    }
    char name[128];
    std::snprintf(name, sizeof(name), "string_open_%d_b10", int(f0));
    ok = write_case(dir, name, f0, 10.0f, 1) && ok;
  }
  ok = write_position_sweep(dir) && ok;
  ok = write_tuning(dir) && ok;
  ok = write_bench(dir) && ok;
  return ok ? 0 : 1;
}
