// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/analyze/measure.h>
#include <pmo/analyze/wav.h>
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <random>
#include <span>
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

int param_index(const char* id) { return pmo::index_of(String::info.params, id); }
float note_for_hz(double hz) { return float(69.0 + 12.0 * std::log2(hz / 440.0)); }
double cents_of(double measured, double expected) { return 1200.0 * std::log2(measured / expected); }

LaneSignals constant(int lanes, int frames, float value) {
  return LaneSignals(size_t(lanes), std::vector<float>(size_t(frames), value));
}

std::vector<float> noise_burst(int frames, double sample_rate, double seconds, float amplitude,
                               uint32_t seed) {
  std::vector<float> x(static_cast<size_t>(frames), 0.0f);
  const int length = std::min(frames, int(std::lround(seconds * sample_rate)));
  std::mt19937 rng(seed);
  std::uniform_real_distribution<float> dist(-amplitude, amplitude);
  for (int i = 0; i < length; ++i) {
    const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * double(i) / double(std::max(1, length - 1)));
    x[size_t(i)] = float(double(dist(rng)) * w);
  }
  return x;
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

void radix2_fft(std::vector<std::complex<double>>& a) {
  const size_t n = a.size();
  for (size_t i = 1, j = 0; i < n; ++i) {
    size_t bit = n >> 1;
    for (; (j & bit) != 0; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) std::swap(a[i], a[j]);
  }
  for (size_t len = 2; len <= n; len <<= 1) {
    const double angle = -2.0 * kPi / double(len);
    for (size_t i = 0; i < n; i += len) {
      for (size_t k = 0; k < len / 2; ++k) {
        const std::complex<double> w = std::polar(1.0, angle * double(k));
        const std::complex<double> u = a[i + k];
        const std::complex<double> v = a[i + k + len / 2] * w;
        a[i + k] = u + v;
        a[i + k + len / 2] = u - v;
      }
    }
  }
}

double high_band_share_db(const std::vector<float>& x, double sample_rate, int start, int length,
                          double cutoff_hz) {
  constexpr size_t kFft = 4096;
  const int end = std::min(int(x.size()), start + length);
  double total = 0.0;
  double high = 0.0;
  std::vector<std::complex<double>> buf(kFft);
  for (int pos = start; pos + int(kFft) <= end; pos += int(kFft / 2)) {
    for (size_t i = 0; i < kFft; ++i) {
      const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * (double(i) + 0.5) / double(kFft));
      buf[i] = double(x[size_t(pos + int(i))]) * w;
    }
    radix2_fft(buf);
    for (size_t k = 1; k < kFft / 2; ++k) {
      const double p = std::norm(buf[k]);
      const double f = double(k) * sample_rate / double(kFft);
      total += p;
      if (f >= cutoff_hz) high += p;
    }
  }
  return 10.0 * std::log10(std::max(high / std::max(total, 1.0e-300), 1.0e-30));
}

struct ClipConfig {
  double f0 = 220.0;
  float decay = 2.0f;
  float brightness = 8.0f;
  float position = 0.25f;
  float buzz = 0.0f;
  float bow_speed = 0.0f;
  float bow_force = 0.0f;
  float sample_rate = 48000.0f;
  int frames = 96000;
  bool bowed_envelope = false;
  bool pluck_noise = false;
};

RigResult render_clip(const ClipConfig& cfg) {
  ModuleRig rig = ModuleRig::of<String>(
      RigConfig{.lanes = 1, .block = 16, .sample_rate = cfg.sample_rate, .seed = 45});
  if (cfg.pluck_noise)
    rig.set_inlet(String::kIn,
                  LaneSignals{noise_burst(cfg.frames, double(cfg.sample_rate), 0.015, 0.8f, 45u)});
  else
    rig.set_inlet(String::kIn, constant(1, cfg.frames, 0.0f));

  rig.set_param(param_index("pitch"), constant(1, cfg.frames, note_for_hz(cfg.f0)));
  rig.set_param(param_index("decay"), constant(1, cfg.frames, cfg.decay));
  rig.set_param(param_index("brightness"), constant(1, cfg.frames, cfg.brightness));
  rig.set_param(param_index("position"), constant(1, cfg.frames, cfg.position));
  rig.set_param(param_index("ends"), constant(1, cfg.frames, 0.0f));
  rig.set_param(param_index("dispersion"), constant(1, cfg.frames, 0.0f));
  rig.set_param(param_index("tension_glide"), constant(1, cfg.frames, 0.0f));
  rig.set_param(param_index("buzz"), constant(1, cfg.frames, cfg.buzz));
  rig.set_param(param_index("bow_speed"), constant(1, cfg.frames, cfg.bow_speed));

  if (cfg.bowed_envelope) {
    std::vector<float> force(size_t(cfg.frames), 0.0f);
    const int ramp = int(std::lround(0.02 * double(cfg.sample_rate)));
    const int hold_end = int(std::lround(1.5 * double(cfg.sample_rate)));
    for (int i = 0; i < cfg.frames; ++i) {
      if (i < ramp)
        force[size_t(i)] = cfg.bow_force * float(i) / float(std::max(1, ramp));
      else if (i < hold_end)
        force[size_t(i)] = cfg.bow_force;
      else if (i < hold_end + ramp)
        force[size_t(i)] = cfg.bow_force * float(hold_end + ramp - i) / float(std::max(1, ramp));
    }
    rig.set_param(param_index("bow_force"), LaneSignals{std::move(force)});
  } else {
    rig.set_param(param_index("bow_force"), constant(1, cfg.frames, cfg.bow_force));
  }
  return rig.run(cfg.frames);
}

bool append_spectrum(std::FILE* table, const std::string& name, const RigResult& res,
                     double expected_f0, int win_start, int win_len) {
  const auto& x = res.outlets[size_t(String::kLeft)][0];
  const size_t start = size_t(std::min(win_start, int(x.size())));
  const size_t len = size_t(std::min(win_len, int(x.size()) - int(start)));
  const std::span<const float> slice(x.data() + start, len);
  const auto levels = pmo::analyze::measure_levels(slice);
  const auto est = pmo::analyze::estimate_f0(slice, res.sample_rate);
  const double high_db = high_band_share_db(x, res.sample_rate, int(start), int(len), 4000.0);

  pmo::analyze::PeakOptions opts;
  opts.min_level_db = -90.0;
  opts.max_peaks = 16;
  const auto peaks = pmo::analyze::find_peaks(slice, res.sample_rate, opts);

  std::fprintf(table, "\n=== %s (target_f0=%.2f Hz, fs=%.0f) ===\n", name.c_str(), expected_f0,
               double(res.sample_rate));
  if (est.valid)
    std::fprintf(table, "f0_hz=%.4f f0_cents=%.3f rms=%.6f peak=%.6f high_4k_share_db=%.3f\n",
                 est.hz, cents_of(est.hz, expected_f0), levels.rms, levels.peak, high_db);
  else
    std::fprintf(table, "f0_hz=none f0_cents=nan rms=%.6f peak=%.6f high_4k_share_db=%.3f\n",
                 levels.rms, levels.peak, high_db);
  std::fprintf(table, "  peak_idx  freq_hz     level_db   ratio_f0   harmonic_cents\n");
  for (size_t i = 0; i < peaks.size(); ++i) {
    const double ratio = peaks[i].freq_hz / expected_f0;
    const double nearest = std::max(1.0, std::round(ratio));
    const double hc = cents_of(peaks[i].freq_hz, nearest * expected_f0);
    std::fprintf(table, "  %2zu        %9.3f   %8.3f   %8.4f   %+8.3f\n", i + 1, peaks[i].freq_hz,
                 peaks[i].level_db, ratio, hc);
  }
  return true;
}

bool write_clip(const std::string& dir, std::FILE* table, const std::string& name,
                const ClipConfig& cfg, int win_start, int win_len) {
  const RigResult res = render_clip(cfg);
  const std::string base = dir + "/" + name;
  std::string err;
  const bool wav_ok = write_audio(base + ".wav", res);
  const bool png_ok = pmo::analyze::write_spectrogram_png(
      base + ".png", res.outlets[size_t(String::kLeft)][0], res.sample_rate, small_spectrogram(),
      &err);
  const bool tab_ok = append_spectrum(table, name, res, cfg.f0, win_start, win_len);
  return wav_ok && png_ok && tab_ok;
}

bool write_buzz_aliasing(const std::string& dir) {
  std::FILE* file = std::fopen((dir + "/buzz_aliasing.txt").c_str(), "w");
  if (!file) return false;
  std::fprintf(file, "f0_hz alias_48k_db alias_192k_db high4k_48k_db high4k_192k_db\n");
  for (double f0 : {440.0, 1760.0}) {
    ClipConfig c48;
    c48.f0 = f0;
    c48.decay = 2.0f;
    c48.brightness = 8.0f;
    c48.position = 0.25f;
    c48.buzz = 1.0f;
    c48.sample_rate = 48000.0f;
    c48.frames = 96000;
    c48.pluck_noise = true;

    ClipConfig c192 = c48;
    c192.sample_rate = 192000.0f;
    c192.frames = 384000;

    const auto x48 = render_clip(c48).outlets[size_t(String::kLeft)][0];
    const auto x192 = render_clip(c192).outlets[size_t(String::kLeft)][0];

    const std::span<const float> s48(x48.data() + 9600, 38400);
    const std::span<const float> s192(x192.data() + 38400, 153600);
    const double a48 = pmo::analyze::alias_level_db(s48, 48000.0, f0);
    const double a192 = pmo::analyze::alias_level_db(s192, 192000.0, f0);
    const double h48 = high_band_share_db(x48, 48000.0, 9600, 38400, 4000.0);
    const double h192 = high_band_share_db(x192, 192000.0, 38400, 153600, 4000.0);
    std::fprintf(file, "%.1f %.3f %.3f %.3f %.3f\n", f0, a48, a192, h48, h192);
  }
  return std::fclose(file) == 0;
}

bool write_bench(const std::string& dir) {
  constexpr int kFrames = 48000;
  std::FILE* file = std::fopen((dir + "/bench.txt").c_str(), "w");
  if (!file) return false;

  auto run_bench = [&](const char* label, float buzz, float speed, float force) {
    ModuleRig rig = ModuleRig::of<String>(
        RigConfig{.lanes = 16, .block = 16, .sample_rate = 48000.0f, .seed = 45});
    LaneSignals input(16, std::vector<float>(size_t(kFrames), 0.0f));
    if (force == 0.0f) {
      for (int l = 0; l < 16; ++l)
        for (int i = 0; i < kFrames; ++i)
          input[size_t(l)][size_t(i)] = float(0.1 * std::sin(2.0 * kPi * 1000.0 * i / 48000.0));
    }
    rig.set_inlet(String::kIn, input);
    rig.set_param(param_index("pitch"), constant(16, kFrames, 69.0f));
    rig.set_param(param_index("decay"), constant(16, kFrames, 2.0f));
    rig.set_param(param_index("brightness"), constant(16, kFrames, 8.0f));
    rig.set_param(param_index("position"), constant(16, kFrames, 0.127f));
    rig.set_param(param_index("ends"), constant(16, kFrames, 0.0f));
    rig.set_param(param_index("dispersion"), constant(16, kFrames, 0.0f));
    rig.set_param(param_index("tension_glide"), constant(16, kFrames, 0.0f));
    rig.set_param(param_index("buzz"), constant(16, kFrames, buzz));
    rig.set_param(param_index("bow_speed"), constant(16, kFrames, speed));
    rig.set_param(param_index("bow_force"), constant(16, kFrames, force));
    const double ns = rig.bench(1.0);
    std::fprintf(file, "BENCH %s ns_per_lane_second=%.1f percent_one_core_per_voice=%.5f\n",
                 label, ns, ns / 1.0e7);
  };

  run_bench("string_buzz", 1.0f, 0.0f, 0.0f);
  run_bench("string_bow", 0.0f, 0.25f, 0.6f);
  run_bench("string_bow_buzz", 1.0f, 0.25f, 0.6f);
  return std::fclose(file) == 0;
}

}

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  if (param_index("buzz") < 0 || param_index("bow_speed") < 0 || param_index("bow_force") < 0)
    return 1;
  const std::string dir = argv[1];
  std::FILE* table = std::fopen((dir + "/spectrum_table.txt").c_str(), "w");
  if (!table) return 1;

  bool ok = true;
  for (float buzz : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f}) {
    ClipConfig cfg;
    cfg.f0 = 220.0;
    cfg.decay = 2.0f;
    cfg.brightness = 8.0f;
    cfg.position = 0.25f;
    cfg.buzz = buzz;
    cfg.frames = 96000;
    cfg.pluck_noise = true;
    char name[64];
    std::snprintf(name, sizeof(name), "string_buzz_220_%.2f", double(buzz));
    ok = write_clip(dir, table, name, cfg, 9600, 38400) && ok;
  }

  for (double f0 : {110.0, 220.0, 440.0, 880.0}) {
    ClipConfig cfg;
    cfg.f0 = f0;
    cfg.decay = 4.0f;
    cfg.brightness = 12.0f;
    cfg.position = 0.127f;
    cfg.bow_speed = 0.25f;
    cfg.bow_force = 0.6f;
    cfg.frames = 96000;
    cfg.bowed_envelope = true;
    char name[64];
    std::snprintf(name, sizeof(name), "string_bow_%d", int(f0));
    ok = write_clip(dir, table, name, cfg, 24000, 48000) && ok;
  }

  for (float speed : {0.1f, 0.25f, 0.5f}) {
    ClipConfig cfg;
    cfg.f0 = 220.0;
    cfg.decay = 4.0f;
    cfg.brightness = 12.0f;
    cfg.position = 0.127f;
    cfg.bow_speed = speed;
    cfg.bow_force = 0.7f;
    cfg.frames = 96000;
    cfg.bowed_envelope = true;
    char name[64];
    std::snprintf(name, sizeof(name), "string_bow_220_speed_%.2f", double(speed));
    ok = write_clip(dir, table, name, cfg, 24000, 48000) && ok;
  }

  for (float force : {0.5f, 0.7f, 0.9f}) {
    ClipConfig cfg;
    cfg.f0 = 220.0;
    cfg.decay = 4.0f;
    cfg.brightness = 12.0f;
    cfg.position = 0.127f;
    cfg.bow_speed = 0.25f;
    cfg.bow_force = force;
    cfg.frames = 96000;
    cfg.bowed_envelope = true;
    char name[64];
    std::snprintf(name, sizeof(name), "string_bow_220_force_%.2f", double(force));
    ok = write_clip(dir, table, name, cfg, 24000, 48000) && ok;
  }

  for (float buzz : {0.5f, 1.0f}) {
    ClipConfig cfg;
    cfg.f0 = 220.0;
    cfg.decay = 4.0f;
    cfg.brightness = 12.0f;
    cfg.position = 0.127f;
    cfg.buzz = buzz;
    cfg.bow_speed = 0.25f;
    cfg.bow_force = 0.6f;
    cfg.frames = 96000;
    cfg.bowed_envelope = true;
    char name[64];
    std::snprintf(name, sizeof(name), "string_bow_buzz_220_%.2f", double(buzz));
    ok = write_clip(dir, table, name, cfg, 24000, 48000) && ok;
  }

  ok = (std::fclose(table) == 0) && ok;
  ok = write_buzz_aliasing(dir) && ok;
  ok = write_bench(dir) && ok;
  return ok ? 0 : 1;
}
