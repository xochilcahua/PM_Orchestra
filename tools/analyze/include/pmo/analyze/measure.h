// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace pmo::analyze {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

struct Levels { double rms = 0.0; double peak = 0.0; };
Levels measure_levels(std::span<const float> x);

struct ScanResult {
  size_t nan_count = 0, pos_inf_count = 0, neg_inf_count = 0, denormal_count = 0;
  std::optional<size_t> first_nan, first_pos_inf, first_neg_inf, first_denormal;
};
ScanResult scan_non_finite(std::span<const float> x);

double dc_mean(std::span<const float> x);

struct SilenceResult { bool silent = false; std::optional<size_t> onset_sample; };
SilenceResult detect_silence_onset(std::span<const float> x, double threshold_db = -90.0);

struct F0Result { bool valid = false; double hz = 0.0; };
F0Result estimate_f0(std::span<const float> x, double sample_rate);

struct PeakOptions {
  double min_level_db = -80.0;
  size_t max_peaks = 64;
  bool measure_t60 = false;
  double t60_from_db = 0.0;
  double t60_to_db = -50.0;
};
struct Peak {
  double freq_hz = 0.0;
  double level_db = 0.0;
  double t60_s = kNaN;
  double onset_db = kNaN;
};
std::vector<Peak> find_peaks(std::span<const float> x, double sample_rate, const PeakOptions& opt = {});

double alias_level_db(std::span<const float> x, double sample_rate, double f0_hz = 0.0);

struct SpectrogramOptions {
  int width = 1024;
  int height = 512;
  double min_hz = 20.0;
  double min_db = -100.0;
  double max_db = 0.0;
};
bool write_spectrogram_png(const std::string& path, std::span<const float> x, double sample_rate,
                           const SpectrogramOptions& opt = {}, std::string* err = nullptr);

}
