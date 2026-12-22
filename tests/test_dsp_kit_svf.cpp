// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/dsp/svf.h>
#include <pmo/lanes.h>
#include <pmo/math.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

#include "support/dsp_common.h"

using pmo::f4;
using pmo::dsp::Svf;
using pmo::dsp::SvfMode;
using cd = std::complex<double>;

namespace {

struct ModeInfo { SvfMode mode; const char* name; bool uses_gain; };
const ModeInfo kModes[] = {
    {SvfMode::Lowpass, "lowpass", false},   {SvfMode::Highpass, "highpass", false},
    {SvfMode::Bandpass, "bandpass", false}, {SvfMode::Notch, "notch", false},
    {SvfMode::Peak, "peak", false},         {SvfMode::Allpass, "allpass", false},
    {SvfMode::Bell, "bell", true},          {SvfMode::LowShelf, "low shelf", true},
    {SvfMode::HighShelf, "high shelf", true}};

cd reference(SvfMode mode, double fs, double fc, double q, double gain_db, double f) {
  const double g = std::tan(pmot::kPi * fc / fs);
  const double A = std::pow(10.0, gain_db / 40.0);
  double k = 1.0 / q;
  if (mode == SvfMode::Bell) k = 1.0 / (q * A);
  const double omega = 2.0 * pmot::kPi * f / fs;
  const cd s = cd(0.0, std::tan(omega / 2.0) / g);
  const cd D = s * s + k * s + 1.0;
  switch (mode) {
    case SvfMode::Lowpass: return 1.0 / D;
    case SvfMode::Highpass: return s * s / D;
    case SvfMode::Bandpass: return s / D;
    case SvfMode::Notch: return (s * s + 1.0) / D;
    case SvfMode::Peak: return (s * s - 1.0) / D;
    case SvfMode::Allpass: return (s * s - k * s + 1.0) / D;
    case SvfMode::Bell: return (s * s + k * A * A * s + 1.0) / D;
    case SvfMode::LowShelf: return (s * s + k * A * s + A * A) / D;
    case SvfMode::HighShelf: return (A * A * s * s + k * A * s + 1.0) / D;
  }
  return 0.0;
}

cd dtft(const std::vector<float>& h, double f, double fs) {
  const double w = 2.0 * pmot::kPi * f / fs;
  const cd step(std::cos(w), -std::sin(w));
  cd ph(1.0, 0.0), acc(0.0, 0.0);
  for (size_t i = 0; i < h.size(); ++i) {
    acc += double(h[i]) * ph;
    ph *= step;
    if ((i & 1023) == 1023) ph /= std::abs(ph);
  }
  return acc;
}

struct Point { double fc, q; };

template <class T>
std::vector<std::vector<float>> impulse_responses(SvfMode mode, double fs, const Point* pts,
                                                 int count, double gain_db, size_t len) {
  Svf<T> svf;
  svf.prepare(float(fs));
  svf.set(mode, pmot::build<T>([&](int l) { return float(pts[std::min(l, count - 1)].fc); }),
          pmot::build<T>([&](int l) { return float(pts[std::min(l, count - 1)].q); }),
          T(float(gain_db)));
  std::vector<std::vector<float>> h(count, std::vector<float>(len));
  for (size_t n = 0; n < len; ++n) {
    const T y = svf.process(T(n == 0 ? 1.0f : 0.0f));
    for (int l = 0; l < count; ++l) h[l][n] = pmot::lane(y, l);
  }
  return h;
}

size_t response_length(SvfMode mode, double fs, double fc, double q, double gain_db) {
  const double g = std::tan(pmot::kPi * fc / fs);
  const double A = std::pow(10.0, gain_db / 40.0);
  const double k = (mode == SvfMode::Bell) ? 1.0 / (q * A) : 1.0 / q;
  double r;
  if (k < 2.0) {
    r = std::sqrt((1.0 - g * k + g * g) / (1.0 + g * k + g * g));
  } else {
    r = 0.0;
    const double root = std::sqrt(k * k - 4.0);
    for (double sgn : {-1.0, 1.0}) {
      const double x = g * (k + sgn * root) / 2.0;
      r = std::max(r, std::abs((1.0 - x) / (1.0 + x)));
    }
  }
  const double peak = std::max(1.0, q) * std::pow(10.0, std::abs(gain_db) / 20.0);
  const double tol = 1.15e-3 * 0.1;
  const double n = std::log(tol * (1.0 - r) / peak) / std::log(r);
  return size_t(std::min(std::max(n, 0.0) + 512.0, 1.2e6));
}

template <class T>
void run_response_checks(double* worst_db, double* worst_ap) {
  const double fss[] = {44100.0, 48000.0, 96000.0};
  const double qs[] = {0.5, 0.707, 5.0, 20.0};
  for (const ModeInfo& mi : kModes) {
    const double gains[] = {9.0, -9.0};
    const int ngains = mi.uses_gain ? 2 : 1;
    for (double fs : fss) {
      std::vector<Point> pts;
      for (double fc : {20.0, 1000.0, 10000.0, 0.45 * fs})
        for (double q : qs) pts.push_back({fc, q});
      for (int gi = 0; gi < ngains; ++gi) {
        const double gdb = mi.uses_gain ? gains[gi] : 0.0;
        for (size_t i = 0; i < pts.size(); i += pmot::kLanesOf<T>) {
          const int count = int(std::min<size_t>(pmot::kLanesOf<T>, pts.size() - i));
          size_t len = 0;
          for (int l = 0; l < count; ++l) len = std::max(len, response_length(mi.mode, fs, pts[i + l].fc, pts[i + l].q, gdb));
          const auto h = impulse_responses<T>(mi.mode, fs, &pts[i], count, gdb, len);
          for (int l = 0; l < count; ++l) {
            const Point p = pts[i + l];
            std::vector<double> probes;
            for (int e = -3; e <= 3; ++e) probes.push_back(p.fc * std::pow(2.0, e));
            probes.push_back(0.47 * fs);
            for (double f : probes) {
              if (f < 5.0 || f > 0.48 * fs) continue;
              const double ref_mag = std::abs(reference(mi.mode, fs, p.fc, p.q, gdb, f));
              if (ref_mag < 0.01) continue;
              const double meas_mag = std::abs(dtft(h[l], f, fs));
              const double err_db = std::abs(pmot::to_db(meas_mag) - pmot::to_db(ref_mag));
              if (mi.mode == SvfMode::Allpass) {
                *worst_ap = std::max(*worst_ap, std::abs(pmot::to_db(meas_mag)));
                CHECK_MESSAGE(std::abs(pmot::to_db(meas_mag)) <= 0.01,
                              mi.name << " fs=" << fs << " fc=" << p.fc << " Q=" << p.q
                                      << " f=" << f << ": allpass magnitude "
                                      << pmot::to_db(meas_mag) << " dB");
              }
              *worst_db = std::max(*worst_db, err_db);
              CHECK_MESSAGE(err_db <= 0.1, mi.name << " gain=" << gdb << " dB fs=" << fs
                                                   << " fc=" << p.fc << " Q=" << p.q << " f=" << f
                                                   << ": measured " << pmot::to_db(meas_mag)
                                                   << " dB, reference " << pmot::to_db(ref_mag)
                                                   << " dB");
            }
          }
        }
      }
    }
  }
}

}

TEST_CASE_TEMPLATE("svf: magnitude within 0.1 dB of the pre-warped bilinear response", T, float, f4) {
  double worst = 0, worst_ap = 0;
  run_response_checks<T>(&worst, &worst_ap);
  MESSAGE("worst magnitude error " << worst << " dB, worst allpass deviation " << worst_ap << " dB");
}

TEST_CASE_TEMPLATE("svf: process_taps gives the low-pass and band-pass outputs of process", T, float, f4) {
  Svf<T> taps;
  taps.prepare(48000.0f);
  taps.set(SvfMode::Lowpass, T(1000.0f), T(2.0f));
  Svf<T> bp;
  bp.prepare(48000.0f);
  bp.set(SvfMode::Bandpass, T(1000.0f), T(2.0f));
  for (int n = 0; n < 500; ++n) {
    const T x = T(float(n == 0 ? 1.0f : 0.25f * std::sin(0.01 * n)));
    const auto t = taps.process_taps(x);
    const T y = bp.process(x);
    for (int l = 0; l < pmot::kLanesOf<T>; ++l) {
      CHECK(pmot::lane(t.v1, l) == pmot::lane(y, l));
    }
  }
}

TEST_CASE_TEMPLATE("svf: reset restores the zero state; prepare makes it reusable", T, float, f4) {
  Svf<T> a;
  a.prepare(48000.0f);
  a.set(SvfMode::Lowpass, T(1000.0f), T(5.0f));
  std::vector<float> first, second;
  for (int n = 0; n < 200; ++n) first.push_back(pmot::lane(a.process(T(n == 0 ? 1.0f : 0.0f)), 0));
  for (int n = 0; n < 50; ++n) a.process(T(0.7f));
  a.reset();
  for (int n = 0; n < 200; ++n) second.push_back(pmot::lane(a.process(T(n == 0 ? 1.0f : 0.0f)), 0));
  CHECK(first == second);
}

template <class T>
static void modulation_run(SvfMode mode, double* peak, bool* finite) {
  constexpr double fs = 48000.0;
  const size_t n = size_t(60.0 * fs);
  Svf<T> svf;
  svf.prepare(float(fs));
  const double lo = 20.0, hi = 0.49 * fs;
  const double lfo = 100.0;
  double in_phase = 0.0;
  for (size_t i = 0; i < n; ++i) {
    in_phase += 2.0 * pmot::kPi * 1000.0 / fs;
    if (in_phase > pmot::kPi) in_phase -= 2.0 * pmot::kPi;
    const float x = pmo::math::sin(float(in_phase));
    const T cutoff = pmot::build<T>([&](int l) {
      double u = std::fmod(double(i) * lfo / fs + 0.23 * l, 1.0);
      u = u < 0.5 ? 2.0 * u : 2.0 * (1.0 - u);
      return float(lo * std::pow(hi / lo, u));
    });
    svf.set(mode, cutoff, T(20.0f), T(6.0f));
    const T y = svf.process(T(x));
    for (int l = 0; l < pmot::kLanesOf<T>; ++l) {
      const float v = pmot::lane(y, l);
      if (!std::isfinite(v)) { *finite = false; return; }
      *peak = std::max(*peak, double(std::fabs(v)));
    }
  }
}

TEST_CASE_TEMPLATE("svf: audio-rate cutoff sweep 20 Hz .. 0.49 fs at Q 20 for 60 s stays below +40 dBFS", T, float, f4) {
  for (const ModeInfo& mi : kModes) {
    double peak = 0;
    bool finite = true;
    modulation_run<T>(mi.mode, &peak, &finite);
    CHECK_MESSAGE(finite, mi.name << ": output became non-finite");
    CHECK_MESSAGE(peak < 100.0, mi.name << ": peak " << peak << " (+40 dBFS is 100)");
  }
}
