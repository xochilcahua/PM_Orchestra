// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace pmot {

constexpr double kPi = 3.14159265358979323846;
constexpr double kLn1000 = 6.90775527898213705205;

inline double db_to_amp(double db) { return std::pow(10.0, db / 20.0); }
inline double amp_to_db(double a) { return 20.0 * std::log10(a); }
inline double cents(double measured_hz, double expected_hz) {
  return 1200.0 * std::log2(measured_hz / expected_hz);
}

struct Partial {
  double hz;
  double amp;
  double phase = 0.0;
  double t60 = 0.0;
};

inline std::vector<float> render(const std::vector<Partial>& partials, double sr, double seconds) {
  const size_t n = size_t(std::llround(sr * seconds));
  std::vector<float> out(n);
  for (size_t i = 0; i < n; ++i) {
    const double t = double(i) / sr;
    double s = 0.0;
    for (const auto& p : partials) {
      const double env = p.t60 > 0.0 ? p.amp * std::exp(-t * kLn1000 / p.t60) : p.amp;
      s += env * std::sin(2.0 * kPi * p.hz * t + p.phase);
    }
    out[i] = float(s);
  }
  return out;
}

inline std::vector<float> sine(double hz, double amp, double sr, double seconds) {
  return render({{hz, amp}}, sr, seconds);
}

inline std::vector<float> saw_like(double f0, int n_harm, double sr, double seconds) {
  std::vector<Partial> p;
  for (int k = 1; k <= n_harm; ++k) p.push_back({f0 * k, 0.5 / k});
  return render(p, sr, seconds);
}

inline std::string tmp_path(const std::string& name) {
  auto dir = std::filesystem::temp_directory_path() / "pmo_analyze_tests";
  std::filesystem::create_directories(dir);
  return (dir / name).string();
}

inline void add_noise(std::vector<float>& x, double rms, uint64_t seed) {
  uint64_t s = seed * 0x9E3779B97F4A7C15ull + 0x1234567ull;
  auto next = [&s]() {
    s ^= s >> 12; s ^= s << 25; s ^= s >> 27;
    return double((s * 0x2545F4914F6CDD1Dull) >> 11) / 9007199254740992.0;
  };
  for (size_t i = 0; i < x.size(); i += 2) {
    const double u1 = 1.0 - next(), u2 = next();
    const double r = std::sqrt(-2.0 * std::log(u1));
    x[i] += float(rms * r * std::cos(2.0 * kPi * u2));
    if (i + 1 < x.size()) x[i + 1] += float(rms * r * std::sin(2.0 * kPi * u2));
  }
}

struct KarplusStrong { std::vector<float> x; double true_f0; };
inline KarplusStrong karplus_strong(double f_nominal, double sr, double seconds, int burst) {
  const int N = int(std::llround(sr / f_nominal - 0.5));
  std::vector<float> d(size_t(N), 0.0f), y(size_t(std::llround(sr * seconds)));
  for (int i = 0; i < burst && i < N; ++i) d[size_t(i)] = 0.8f;
  double prev = 0.0;
  for (size_t i = 0; i < y.size(); ++i) {
    const double v = d[i % size_t(N)];
    y[i] = float(v);
    d[i % size_t(N)] = float(0.5 * (v + prev) * 0.999);
    prev = v;
  }
  return {y, sr / (double(N) + 0.5)};
}

inline std::vector<float> pulse_train(double f, double sr, double seconds, double top_hz) {
  std::vector<Partial> p;
  const int K = int(top_hz / f);
  for (int k = 1; k <= K; ++k) p.push_back({f * k, 0.9 / K, kPi / 2});
  return render(p, sr, seconds);
}

template <class V>
inline bool has_freq(const V& peaks, double hz, double tol_cents) {
  for (const auto& p : peaks) if (std::abs(cents(p.freq_hz, hz)) <= tol_cents) return true;
  return false;
}

}
