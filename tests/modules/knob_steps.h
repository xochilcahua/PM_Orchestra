// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

namespace pmot::knob_steps {

inline std::vector<double> band_power(const std::vector<float>& x, size_t begin, double sample_rate) {
  constexpr size_t kSize = 8192;
  constexpr double kPi = 3.141592653589793;
  const int bands = int(std::floor(3.0 * std::log2(std::min(18000.0, sample_rate * 0.45) / 40.0))) + 1;
  std::vector<double> power(size_t(bands), 0.0);
  int windows = 0;
  std::vector<std::complex<double>> bins(kSize);
  for (size_t start = begin; start + kSize <= x.size(); start += kSize / 2) {
    for (size_t i = 0; i < kSize; ++i)
      bins[i] = double(x[start + i]) * (0.5 - 0.5 * std::cos(2.0 * kPi * double(i) / double(kSize)));
    for (size_t i = 1, j = 0; i < kSize; ++i) {
      size_t bit = kSize >> 1;
      for (; j & bit; bit >>= 1) j ^= bit;
      j ^= bit;
      if (i < j) std::swap(bins[i], bins[j]);
    }
    for (size_t len = 2; len <= kSize; len <<= 1) {
      const std::complex<double> root = std::polar(1.0, -2.0 * kPi / double(len));
      for (size_t i = 0; i < kSize; i += len) {
        std::complex<double> w = 1.0;
        for (size_t k = 0; k < len / 2; ++k) {
          const std::complex<double> u = bins[i + k], v = bins[i + k + len / 2] * w;
          bins[i + k] = u + v;
          bins[i + k + len / 2] = u - v;
          w *= root;
        }
      }
    }
    for (size_t i = 1; i < kSize / 2; ++i) {
      const double f = double(i) * sample_rate / double(kSize);
      if (f < 40.0) continue;
      const int band = int(3.0 * std::log2(f / 40.0));
      if (band < bands) power[size_t(band)] += std::norm(bins[i]);
    }
    ++windows;
  }
  for (double& p : power) p /= std::max(windows, 1) * double(kSize) * double(kSize) * 3.0 / 32.0;
  return power;
}

inline double level_db(const std::vector<float>& x, size_t begin = 0) {
  double sum = 0.0;
  for (size_t i = begin; i < x.size(); ++i) sum += double(x[i]) * double(x[i]);
  return 10.0 * std::log10(sum / double(x.size() - begin) + 1e-20);
}

inline double spectral_change_db(const std::vector<double>& a, const std::vector<double>& b) {
  const double top = std::max(*std::max_element(a.begin(), a.end()), *std::max_element(b.begin(), b.end()));
  const double floor = top * 1e-6 + 1e-20;
  double sum = 0.0;
  int used = 0;
  for (size_t i = 0; i < a.size(); ++i) {
    if (std::max(a[i], b[i]) <= floor) continue;
    sum += std::abs(10.0 * std::log10((a[i] + floor) / (b[i] + floor)));
    ++used;
  }
  return used ? sum / used : 0.0;
}

}
