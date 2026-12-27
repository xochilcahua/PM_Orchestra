// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <pmo/dsp/svf.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

namespace pmo::testing {

struct SvfSection {
  double a1, a2, a3, m0, m1, m2;

  static SvfSection at(dsp::SvfMode mode, double note, double fs, double q, double gain_db) {
    using dsp::SvfMode;
    const double hz = 440.0 * std::pow(2.0, (note - 69.0) / 12.0);
    const double g = std::tan(std::numbers::pi * std::min(hz / fs, 0.499));
    const double amp = std::pow(10.0, gain_db / 40.0);
    const double k = mode == SvfMode::Bell ? 1.0 / (q * amp) : 1.0 / q;
    const double a1 = 1.0 / (1.0 + g * (g + k));
    SvfSection s{a1, g * a1, g * g * a1, 1.0, 0.0, 0.0};
    switch (mode) {
      case SvfMode::Lowpass: s.m0 = 0.0; s.m2 = 1.0; break;
      case SvfMode::Bandpass: s.m0 = 0.0; s.m1 = 1.0; break;
      case SvfMode::Highpass: s.m1 = -k; s.m2 = -1.0; break;
      case SvfMode::Notch: s.m1 = -k; break;
      case SvfMode::Peak: s.m1 = -k; s.m2 = -2.0; break;
      case SvfMode::Allpass: s.m1 = -2.0 * k; break;
      case SvfMode::Bell: s.m1 = k * (amp * amp - 1.0); break;
      case SvfMode::LowShelf: s.m1 = k * (amp - 1.0); s.m2 = amp * amp - 1.0; break;
      case SvfMode::HighShelf: s.m0 = amp * amp; s.m1 = k * (1.0 - amp) * amp; s.m2 = 1.0 - amp * amp; break;
    }
    return s;
  }
};

template <class SectionsAt>
double svf_worst_peak_at(int frame, const SectionsAt& sections_at) {
  std::vector<std::pair<double, double>> state(sections_at(frame).size());
  double sum = 0.0;
  double weight = 1.0;
  for (int n = frame; n >= 0; --n) {
    const std::vector<SvfSection> sections = sections_at(n);
    double held = 0.0;
    for (size_t s = sections.size(); s-- > 0;) {
      const SvfSection& c = sections[s];
      auto& [s1, s2] = state[s];
      const double p1 = weight * c.m1 + 2.0 * s1, p2 = weight * c.m2 + 2.0 * s2;
      weight = weight * c.m0 + p1 * c.a2 + p2 * c.a3;
      s1 = p1 * c.a1 + p2 * c.a2 - s1;
      s2 = -p1 * c.a2 + p2 * (1.0 - c.a3) - s2;
      held += std::fabs(s1) + std::fabs(s2);
    }
    sum += std::fabs(weight);
    weight = 0.0;
    if (held < 1e-4) break;
  }
  return sum;
}

template <class SectionsAt>
double svf_worst_peak(int frames, const SectionsAt& sections_at) {
  constexpr int kTimes = 499;
  double worst = 0.0;
  for (int i = 1; i <= kTimes; ++i)
    worst = std::max(worst, svf_worst_peak_at(int(double(frames - 1) * i / kTimes), sections_at));
  return 1.02 * worst;
}

}
