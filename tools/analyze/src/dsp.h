// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <pocketfft_hdronly.h>

#include <cmath>
#include <complex>
#include <cstddef>
#include <vector>

namespace pmo::analyze::detail {

constexpr double kPi = 3.14159265358979323846;
constexpr double kKaiserBeta = 14.0;

inline double bessel_i0(double x) {
  const double q = 0.25 * x * x;
  double term = 1.0, sum = 1.0;
  for (int k = 1; k < 200; ++k) {
    term *= q / (double(k) * double(k));
    sum += term;
    if (term < 1e-17 * sum) break;
  }
  return sum;
}

inline std::vector<double> kaiser(size_t n, double beta = kKaiserBeta) {
  std::vector<double> w(n, 1.0);
  if (n < 2) return w;
  const double d = bessel_i0(beta);
  for (size_t i = 0; i < n; ++i) {
    const double r = 2.0 * double(i) / double(n - 1) - 1.0;
    const double a = 1.0 - r * r;
    w[i] = bessel_i0(beta * std::sqrt(a > 0.0 ? a : 0.0)) / d;
  }
  return w;
}

inline size_t next_pow2(size_t n) {
  size_t p = 1;
  while (p < n) p <<= 1;
  return p;
}

inline std::vector<std::complex<double>> rfft(const std::vector<double>& in, size_t nfft) {
  std::vector<double> buf(nfft, 0.0);
  std::copy(in.begin(), in.end(), buf.begin());
  std::vector<std::complex<double>> out(nfft / 2 + 1);
  pocketfft::r2c(pocketfft::shape_t{nfft}, pocketfft::stride_t{ptrdiff_t(sizeof(double))},
                 pocketfft::stride_t{ptrdiff_t(sizeof(std::complex<double>))}, size_t(0), pocketfft::FORWARD,
                 buf.data(), out.data(), 1.0);
  return out;
}

}
