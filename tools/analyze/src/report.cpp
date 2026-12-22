// SPDX-License-Identifier: GPL-3.0-or-later
#include <pmo/analyze/report.h>

#include <cmath>
#include <cstdio>
#include <optional>
#include <string>
#include <vector>

namespace pmo::analyze {

namespace {

void num(std::string& s, double v) {
  if (!std::isfinite(v)) { s += "null"; return; }
  char b[64];
  std::snprintf(b, sizeof b, "%.10g", v == 0.0 ? 0.0 : v);
  s += b;
}

void idx(std::string& s, const std::optional<size_t>& v) { s += v ? std::to_string(*v) : std::string("null"); }

}

std::string report_json(const Audio& au, const PeakOptions& po, double silence_db, double f0_given) {
  const size_t frames = au.channels.empty() ? 0 : au.channels[0].size();
  std::string j = "{\n";
  j += "  \"sample_rate\": "; num(j, au.sample_rate);
  j += ",\n  \"num_channels\": " + std::to_string(au.channels.size());
  j += ",\n  \"num_frames\": " + std::to_string(frames);
  j += ",\n  \"channels\": [";
  for (size_t c = 0; c < au.channels.size(); ++c) {
    const auto& x = au.channels[c];
    const Levels lv = measure_levels(x);
    const ScanResult sc = scan_non_finite(x);
    const SilenceResult sil = detect_silence_onset(x, silence_db);
    double f0 = kNaN, alias = kNaN;
    std::vector<Peak> peaks;
    if (!sil.silent) {
      if (f0_given > 0.0) f0 = f0_given;
      else if (const F0Result r = estimate_f0(x, au.sample_rate); r.valid) f0 = r.hz;
      if (std::isfinite(f0)) alias = alias_level_db(x, au.sample_rate, f0);
      peaks = find_peaks(x, au.sample_rate, po);
    }
    j += c ? ",\n    {" : "\n    {";
    j += "\"index\": " + std::to_string(c);
    j += ", \"rms\": "; num(j, lv.rms);
    j += ", \"peak\": "; num(j, lv.peak);
    j += ", \"dc_mean\": "; num(j, dc_mean(x));
    j += ", \"nan_count\": " + std::to_string(sc.nan_count);
    j += ", \"pos_inf_count\": " + std::to_string(sc.pos_inf_count);
    j += ", \"neg_inf_count\": " + std::to_string(sc.neg_inf_count);
    j += ", \"denormal_count\": " + std::to_string(sc.denormal_count);
    j += ", \"first_nan\": "; idx(j, sc.first_nan);
    j += ", \"first_pos_inf\": "; idx(j, sc.first_pos_inf);
    j += ", \"first_neg_inf\": "; idx(j, sc.first_neg_inf);
    j += ", \"first_denormal\": "; idx(j, sc.first_denormal);
    j += std::string(", \"silent\": ") + (sil.silent ? "true" : "false");
    j += ", \"onset_sample\": "; idx(j, sil.onset_sample);
    j += ", \"f0_hz\": "; num(j, f0);
    j += ", \"alias_db\": "; num(j, alias);
    j += ", \"peaks\": [";
    for (size_t p = 0; p < peaks.size(); ++p) {
      j += p ? ", {" : "{";
      j += "\"freq_hz\": "; num(j, peaks[p].freq_hz);
      j += ", \"level_db\": "; num(j, peaks[p].level_db);
      j += ", \"onset_db\": "; num(j, peaks[p].onset_db);
      j += ", \"t60_s\": "; num(j, peaks[p].t60_s);
      j += "}";
    }
    j += "]}";
  }
  j += au.channels.empty() ? "]\n}\n" : "\n  ]\n}\n";
  return j;
}

bool write_report_spectrogram(const std::string& path, const Audio& au, const SpectrogramOptions& options,
                              std::string* err) {
  const size_t frames = au.channels.empty() ? 0 : au.channels[0].size();
  std::vector<float> mix(frames, 0.0f);
  for (const auto& ch : au.channels)
    for (size_t i = 0; i < frames; ++i) mix[i] += std::isfinite(ch[i]) ? ch[i] : 0.0f;
  if (!au.channels.empty())
    for (auto& v : mix) v /= float(au.channels.size());
  return write_spectrogram_png(path, mix, au.sample_rate, options, err);
}

}
