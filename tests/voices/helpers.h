// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "engine/t13.h"
#include "sha256.h"
#include "support/process.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace voices_test {

using t13::Build;
using t13::Options;
using t13::Scratch;
using t13::Stereo;
using t13::first_difference;
using t13::kPi;
using t13::read_audio;
using t13::slurp;
using t13::spit;

inline std::string fixture(const std::string& rel) {
  return std::string(PMO_VOICES_FIXTURES) + "/" + rel;
}

inline std::string fq(const std::string& path) { return "\"" + path + "\""; }

inline int run_command(const std::string& exe, const std::string& args, const std::string& out,
                       const std::string& err) {
  return pmo_test::run_process(pmo_test::split_args(fq(exe) + " " + args), out, err);
}

inline int run_render_test(const std::string& args, const std::string& out = "/dev/null",
                           const std::string& err = "/dev/null") {
  return run_command(PMO_RENDER_TEST_EXE, args, out, err);
}

inline int run_render_real(const std::string& args, const std::string& out = "/dev/null",
                           const std::string& err = "/dev/null") {
  return run_command(PMO_RENDER_EXE, args, out, err);
}

inline int run_analyze(const std::string& wav, const std::string& out, const std::string& err,
                       const std::string& extra = "") {
  return run_command(PMO_ANALYZE_EXE, fq(wav) + " " + extra, out, err);
}

inline std::string render_case(const Scratch& tmp, const std::string& name, double seconds,
                               const std::string& outName, const std::string& extra = "",
                               const std::string& notesName = {}, const std::string& errName = {}) {
  const std::string patch = fixture("cases/" + name + ".json");
  const std::string notes = notesName.empty() ? fixture("cases/" + name + ".notes.txt")
                                              : fixture("cases/" + notesName);
  const std::string out = tmp(outName);
  const std::string err = errName.empty() ? tmp(outName + ".err") : tmp(errName);
  std::string args = fq(patch) + " " + fq(notes) + " --seconds " + std::to_string(seconds) +
                     " --rate 48000 --out " + fq(out);
  if (!extra.empty()) args += " " + extra;
  REQUIRE_MESSAGE(run_render_test(args, "/dev/null", err) == 0, slurp(err));
  return out;
}

inline nlohmann::json analyze(const Scratch& tmp, const std::string& wav,
                              const std::string& extra = "") {
  const std::string out = tmp("analysis.json");
  const std::string err = tmp("analysis.err");
  REQUIRE_MESSAGE(run_analyze(wav, out, err, extra) == 0, slurp(err));
  return nlohmann::json::parse(slurp(out));
}

inline size_t last_nonzero(const std::vector<float>& x) {
  for (size_t i = x.size(); i > 0; --i)
    if (x[i - 1] != 0.0f) return i - 1;
  return size_t(-1);
}

inline double rms_range(const std::vector<float>& x, size_t from, size_t count) {
  if (from >= x.size()) return 0.0;
  const size_t n = std::min(count, x.size() - from);
  double s = 0.0;
  for (size_t i = 0; i < n; ++i) s += double(x[from + i]) * double(x[from + i]);
  return std::sqrt(s / double(n));
}

inline double max_abs_range(const std::vector<float>& x, size_t from, size_t count) {
  double m = 0.0;
  if (from >= x.size()) return 0.0;
  const size_t n = std::min(count, x.size() - from);
  for (size_t i = 0; i < n; ++i) m = std::max(m, double(std::fabs(x[from + i])));
  return m;
}

inline bool all_finite(const std::vector<float>& x) {
  for (float v : x)
    if (!std::isfinite(v)) return false;
  return true;
}

inline double high_band_energy_db(const std::vector<float>& x, double rate, double cutoff_hz) {
  size_t n = 1;
  while (n < x.size()) n <<= 1;
  std::vector<std::complex<double>> a(n);
  for (size_t i = 0; i < x.size(); ++i) {
    const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * double(i) / double(x.size() - 1));
    a[i] = std::complex<double>(double(x[i]) * w, 0.0);
  }
  for (size_t i = 1, j = 0; i < n; ++i) {
    size_t bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) std::swap(a[i], a[j]);
  }
  for (size_t len = 2; len <= n; len <<= 1) {
    const double ang = -2.0 * kPi / double(len);
    const std::complex<double> wlen(std::cos(ang), std::sin(ang));
    for (size_t i = 0; i < n; i += len) {
      std::complex<double> w(1.0, 0.0);
      for (size_t j = 0; j < len / 2; ++j) {
        const std::complex<double> u = a[i + j];
        const std::complex<double> v = a[i + j + len / 2] * w;
        a[i + j] = u + v;
        a[i + j + len / 2] = u - v;
        w *= wlen;
      }
    }
  }
  const size_t first = size_t(std::ceil(cutoff_hz * double(n) / rate));
  double total = 0.0, high = 0.0;
  for (size_t i = 0; i <= n / 2; ++i) {
    const double e = std::norm(a[i]);
    total += e;
    if (i >= first) high += e;
  }
  if (total <= 0.0) return -300.0;
  return 10.0 * std::log10(std::max(high / total, 1e-300));
}

}
