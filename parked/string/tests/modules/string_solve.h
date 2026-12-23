// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <utility>
#include <vector>

namespace pmot::string_solve {

using cd = std::complex<double>;

constexpr double kPi = 3.14159265358979323846264338327950288;

struct Still {
  double sample_rate = 48000.0;
  double f0 = 220.0;
  double decay = 2.0;
  double brightness = 8.0;
  double position = 0.25;
  bool open = false;
  double dispersion = 0.0;
};

inline cd lagrange(cd z, double delay) {
  const int order = delay < 2.0 ? 4 : 6;
  const int whole = int(std::floor(delay));
  const int first = order == 4 ? whole - 1 : whole - 2;
  cd sum = 0.0;
  for (int i = 0; i < order; ++i) {
    double weight = 1.0;
    for (int j = 0; j < order; ++j)
      if (j != i) weight *= (delay - double(first + j)) / double(i - j);
    sum += weight * std::pow(z, -double(first + i));
  }
  return sum;
}

struct Loop {
  Still still;
  bool corrected = true;
  double p = 0.0;
  double pole = 0.0;
  double gain = 0.0;
  double delay_a = 0.0;
  double delay_b = 0.0;
  double ring = 0.0;
  double c = 0.0;
  double keep = 1.0;
  double mean_rate = 0.0;
  double asked_gain = 0.0;
  double loss_db = 0.0;

  cd loss(cd z) const { return (1.0 - p) / (1.0 - p / z); }
  cd blocker(cd z) const { return 0.5 * (1.0 + pole) * (1.0 - 1.0 / z) / (1.0 - pole / z); }
  cd all_pass(cd z) const {
    if (ring == 0.0) return 1.0;
    const cd inner = keep * lagrange(z, ring - 1.0) / z;
    return (inner - c) / (1.0 - c * inner);
  }
  cd far(cd z) const {
    return (still.open ? 1.0 : -1.0) * all_pass(z) * lagrange(z, delay_a) / z;
  }
  cd near(cd z) const {
    return gain * loss(z) * blocker(z) * lagrange(z, delay_b) / z;
  }
  cd output(cd z) const {
    const cd edge = (1.0 - 1.0 / z) / (1.0 - (1.0 - mean_rate) / z);
    const cd f = far(z), n = near(z);
    return -edge * edge * n * (1.0 + f) / (1.0 + n * f);
  }

  cd pole_near(cd log_z) const {
    const auto error = [&](cd v) {
      const cd z = std::exp(v);
      return 1.0 + near(z) * far(z);
    };
    for (int i = 0; i < 100; ++i) {
      const cd e = error(log_z);
      const cd slope = (error(log_z + 1.0e-7) - e) / 1.0e-7;
      const cd step = e / slope;
      log_z -= step;
      if (std::abs(step) < 1.0e-13) break;
    }
    return log_z;
  }
  double mode_hz(double seed_hz, double* t60 = nullptr) const {
    const cd v = pole_near(cd(-6.9 / (still.decay * still.sample_rate),
                              2.0 * kPi * seed_hz / still.sample_rate));
    if (t60) *t60 = -std::log(1000.0) / (v.real() * still.sample_rate);
    return v.imag() * still.sample_rate / (2.0 * kPi);
  }
};

inline Loop solve(const Still& s, bool corrected = true) {
  Loop loop;
  loop.still = s;
  loop.corrected = corrected;
  const double cutoff = s.brightness * s.f0;
  const double limit = 0.48 * s.sample_rate;
  const double x = 2.0 - std::cos(2.0 * kPi * std::min(cutoff, limit) / s.sample_rate);
  loop.p = x - std::sqrt(x * x - 1.0);
  if (cutoff > limit) loop.p *= std::pow(limit / cutoff, 2.0);
  loop.pole = 1.0 - 2.0 * kPi * (s.f0 / 200.0) / s.sample_rate;
  loop.mean_rate = 2.0 * kPi * (s.open ? s.f0 : 0.5 * s.f0) / s.sample_rate;

  const double theta = 2.0 * kPi * s.f0 / s.sample_rate;
  const cd unit = std::polar(1.0, theta);
  const double trip = s.sample_rate / s.f0 / (s.open ? 2.0 : 1.0);
  const double lag_filters =
      corrected ? -(std::arg(loop.loss(unit)) + std::arg(loop.blocker(unit))) / theta : 0.0;
  double total = trip - lag_filters - 2.0;

  double slower = 0.0;
  if (s.dispersion > 0.0) {
    const double d = s.dispersion;
    loop.c = -0.618 * d / (0.15 + d);
    const double length = 0.475 * d * (2.0 - d) * trip;
    const double space = std::max(0.0, total - 2.0);
    loop.ring = std::max(2.0, std::min({length + 1.0, space, 0.5 * s.sample_rate / s.f0}));
    const auto lag = [&](double w) {
      return w * loop.ring +
             2.0 * std::atan2(loop.c * std::sin(w * loop.ring), 1.0 - loop.c * std::cos(w * loop.ring));
    };
    const double share = std::min(1.0, length) * std::min(1.0, 0.5 * space);
    if (share < 1.0) {
      const double wanted = share * lag(theta);
      double low = -1.0, high = 0.0;
      for (int i = 0; i < 200; ++i) {
        loop.c = 0.5 * (low + high);
        (lag(theta) < wanted ? low : high) = loop.c;
      }
    }
    loop.keep = 1.0 - 0.002 * std::pow(std::max(0.0, 1.0 - 5.0 * (1.0 - loop.c * loop.c)), 2.0);
    total -= lag(theta) / theta;
    slower = (lag(theta * 1.0001) - lag(theta * 0.9999)) / (theta * 0.0002) - lag(theta) / theta;
  }
  loop.delay_a = std::clamp(total * s.position, 1.0, total - 1.0);
  loop.delay_b = total - loop.delay_a;

  const double wanted = std::pow(10.0, -3.0 * (trip + slower) / (s.sample_rate * s.decay));
  const double loss = std::abs(loop.loss(unit));
  const double gain = std::min(1.0, wanted / loss);
  loop.asked_gain = gain;
  loop.loss_db = -20.0 * std::log10(gain * loss);
  loop.gain = std::min(1.0, gain / std::abs(loop.blocker(unit)));
  return loop;
}

inline void inverse_transform(std::vector<cd>& x) {
  const size_t n = x.size();
  for (size_t i = 1, j = 0; i < n; ++i) {
    size_t bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) std::swap(x[i], x[j]);
  }
  for (size_t length = 2; length <= n; length <<= 1) {
    for (size_t k = 0; k < length / 2; ++k) {
      const cd turn = std::polar(1.0, 2.0 * kPi * double(k) / double(length));
      for (size_t i = k; i < n; i += length) {
        const cd a = x[i], b = x[i + length / 2] * turn;
        x[i] = a + b;
        x[i + length / 2] = a - b;
      }
    }
  }
  for (cd& v : x) v /= double(n);
}

inline std::vector<double> impulse_response(const Loop& loop, size_t frames) {
  size_t n = 1;
  while (n < 2 * frames) n <<= 1;
  const double radius = std::pow(1.0e6, 1.0 / double(n));
  std::vector<cd> x(n);
  for (size_t k = 0; k < n; ++k)
    x[k] = loop.output(std::polar(radius, 2.0 * kPi * double(k) / double(n)));
  inverse_transform(x);
  std::vector<double> out(frames);
  for (size_t i = 0; i < frames; ++i) out[i] = x[i].real() * std::pow(radius, double(i));
  return out;
}

}
