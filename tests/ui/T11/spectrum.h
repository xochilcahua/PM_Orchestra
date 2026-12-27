// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cmath>
#include <complex>
#include <numbers>
#include <vector>

namespace graphictest {

inline double note_hz(double note) { return 440.0 * std::pow(2.0, (note - 69.0) / 12.0); }

inline double magnitude_db(const std::vector<float>& impulse_response, double hz, double rate, double level = 1.0) {
  std::complex<double> sum = 0.0;
  const std::complex<double> turn = std::polar(1.0, -2.0 * std::numbers::pi * hz / rate);
  std::complex<double> at = 1.0;
  for (float x : impulse_response) {
    sum += double(x) * at;
    at *= turn;
  }
  return 20.0 * std::log10(std::max(std::abs(sum) / level, 1e-9));
}

}
