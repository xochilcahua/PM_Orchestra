// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/analyze/measure.h>
#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <utility>
#include <vector>

#include "module_checks.h"
#include "phaser/phaser.h"

using namespace pmot::module_checks;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;
using pmo::phaser::Phaser;
using pmo::phaser::PhaserScalar;

namespace {

constexpr float kSr = 48000.0f;
constexpr double kPi = 3.141592653589793;

double hz_to_note(double hz) { return 69.0 + 12.0 * std::log2(hz / 440.0); }

struct Cfg {
  int lanes = 1;
  int frames = 48000;
  float sr = kSr;
  int block = 16;
  float center_hz = 1000.0f;
  float feedback = 0.0f;
  float blend = 1.0f;
  float rate = 0.0f;
  float sweep_st = 0.0f;
  float stereo_phase = 0.0f;
  float mix = 0.5f;
  uint64_t seed = 17;
  const LaneSignals* left = nullptr;
  const LaneSignals* right = nullptr;
  const LaneSignals* center_sig = nullptr;
  const LaneSignals* rate_sig = nullptr;
  const LaneSignals* feedback_sig = nullptr;
  const LaneSignals* blend_sig = nullptr;
  const LaneSignals* sweep_sig = nullptr;
  const LaneSignals* stereo_sig = nullptr;
  const LaneSignals* mix_sig = nullptr;
};

template <class M = Phaser>
RigResult run_phaser(const Cfg& c) {
  ModuleRig rig = ModuleRig::of<M>(
      RigConfig{.lanes = c.lanes, .block = c.block, .sample_rate = c.sr, .seed = c.seed});
  if (c.left) rig.set_inlet(Phaser::kInLeft, *c.left);
  if (c.right) rig.set_inlet(Phaser::kInRight, *c.right);
  if (c.center_sig) rig.set_param(Phaser::kCenter, *c.center_sig);
  else rig.set_param(Phaser::kCenter, const_lanes(c.lanes, c.frames, float(hz_to_note(c.center_hz))));
  if (c.feedback_sig) rig.set_param(Phaser::kFeedback, *c.feedback_sig);
  else rig.set_param(Phaser::kFeedback, const_lanes(c.lanes, c.frames, c.feedback));
  if (c.blend_sig) rig.set_param(Phaser::kBlend, *c.blend_sig);
  else rig.set_param(Phaser::kBlend, const_lanes(c.lanes, c.frames, c.blend));
  if (c.rate_sig) rig.set_param(Phaser::kRate, *c.rate_sig);
  else rig.set_param(Phaser::kRate, const_lanes(c.lanes, c.frames, c.rate));
  if (c.sweep_sig) rig.set_param(Phaser::kSweep, *c.sweep_sig);
  else rig.set_param(Phaser::kSweep, const_lanes(c.lanes, c.frames, c.sweep_st));
  if (c.stereo_sig) rig.set_param(Phaser::kStereoPhase, *c.stereo_sig);
  else rig.set_param(Phaser::kStereoPhase, const_lanes(c.lanes, c.frames, c.stereo_phase));
  if (c.mix_sig) rig.set_param(Phaser::kMix, *c.mix_sig);
  else rig.set_param(Phaser::kMix, const_lanes(c.lanes, c.frames, c.mix));
  return rig.run(c.frames);
}

double coeff_double(double fc, double sr) {
  const double ratio = std::min(fc / sr, 0.4999);
  const double g = std::tan(kPi * ratio);
  return g / (1.0 + g);
}

std::vector<double> analytic_crossings(double fc, double sr, bool notch, int stages = 12, double max_hz = 20000.0) {
  const double c = coeff_double(fc, sr);
  const double p = 1.0 - 2.0 * c;
  constexpr int kGrid = 60000;
  std::vector<double> out;
  double unwrap = 0.0, prev_ang = 0.0, prev_total = 0.0, prev_logf = 0.0;
  bool first = true;
  const double hi_hz = std::min(max_hz, 0.4999 * sr);
  for (int i = 0; i <= kGrid; ++i) {
    const double logf = std::log(20.0) + (std::log(hi_hz) - std::log(20.0)) * double(i) / double(kGrid);
    const double f = std::exp(logf);
    const double w = 2.0 * kPi * f / sr;
    const std::complex<double> z(std::cos(w), std::sin(w));
    const std::complex<double> a = ((p * z - 1.0) / (z - p));
    const double ang = std::atan2(a.imag(), a.real());
    if (first) {
      unwrap = ang;
      first = false;
    } else {
      double d = ang - prev_ang;
      while (d > kPi) d -= 2.0 * kPi;
      while (d < -kPi) d += 2.0 * kPi;
      unwrap += d;
    }
    prev_ang = ang;
    const double total = double(stages) * unwrap;
    if (i > 0) {
      for (int k = -16; k <= 16; ++k) {
        const double level = notch ? (2.0 * double(k) + 1.0) * kPi : 2.0 * double(k) * kPi;
        if ((prev_total < level && total >= level) || (prev_total > level && total <= level)) {
          const double frac = (level - prev_total) / (total - prev_total);
          out.push_back(std::exp(prev_logf + frac * (logf - prev_logf)));
        }
      }
    }
    prev_total = total;
    prev_logf = logf;
  }
  std::sort(out.begin(), out.end());
  out.erase(std::unique(out.begin(), out.end(), [](double a, double b) { return std::fabs(a - b) < 1e-9; }), out.end());
  return out;
}

LaneSignals sine_input(int lanes, int frames, double freq, double sr, double amp) {
  LaneSignals s(lanes, std::vector<float>(static_cast<size_t>(frames)));
  for (int l = 0; l < lanes; ++l)
    for (int i = 0; i < frames; ++i)
      s[size_t(l)][size_t(i)] = float(amp * std::sin(2.0 * kPi * freq * double(i) / sr + 0.4 * l));
  return s;
}

double tone_amp(const std::vector<float>& x, int begin, int count, double freq, double sr) {
  double re = 0.0, im = 0.0;
  for (int i = 0; i < count; ++i) {
    const double ph = 2.0 * kPi * freq * double(begin + i) / sr;
    const double v = double(x[size_t(begin + i)]);
    re += v * std::cos(ph);
    im -= v * std::sin(ph);
  }
  return 2.0 * std::sqrt(re * re + im * im) / double(count);
}

double sine_gain(double freq, float sr, float feedback, double amp = 0.5, double* peak_out = nullptr, double center_hz = 1000.0) {
  int frames = int(std::max(24000.0, std::ceil(44.0 * double(sr) / freq)));
  frames = std::min(frames, 220000);
  frames = ((frames + 15) / 16) * 16;
  LaneSignals in = sine_input(1, frames, freq, double(sr), amp);
  Cfg c;
  c.frames = frames;
  c.sr = sr;
  c.center_hz = float(center_hz);
  c.feedback = feedback;
  c.left = &in;
  const RigResult r = run_phaser(c);
  const std::vector<float>& x = r.outlets[size_t(Phaser::kLeft)][0];
  if (peak_out) *peak_out = pmo::analyze::measure_levels(x).peak;
  double num = 0.0, den = 0.0;
  for (int i = frames / 2; i < frames; ++i) {
    num += double(x[size_t(i)]) * double(x[size_t(i)]);
    const double s = amp * std::sin(2.0 * kPi * freq * double(i) / double(sr));
    den += s * s;
  }
  return std::sqrt(num / den);
}

double find_notch(double f0, float sr, double& gain_db, double fc = 1000.0) {
  double a = std::log(f0 * 0.9), b = std::log(f0 * 1.1);
  const double gr = (std::sqrt(5.0) - 1.0) / 2.0;
  double c1 = b - gr * (b - a), d1 = a + gr * (b - a);
  double fc1 = sine_gain(std::exp(c1), sr, 0.0f, 0.5, nullptr, fc);
  double fd1 = sine_gain(std::exp(d1), sr, 0.0f, 0.5, nullptr, fc);
  for (int it = 0; it < 22; ++it) {
    if (fc1 < fd1) {
      b = d1;
      d1 = c1;
      fd1 = fc1;
      c1 = b - gr * (b - a);
      fc1 = sine_gain(std::exp(c1), sr, 0.0f, 0.5, nullptr, fc);
    } else {
      a = c1;
      c1 = d1;
      fc1 = fd1;
      d1 = a + gr * (b - a);
      fd1 = sine_gain(std::exp(d1), sr, 0.0f, 0.5, nullptr, fc);
    }
  }
  const double f = std::exp(0.5 * (a + b));
  const double g = sine_gain(f, sr, 0.0f, 0.5, nullptr, fc);
  gain_db = 20.0 * std::log10(g);
  return f;
}

double probe_gain(double freq, float sr, double center_hz, float blend = 1.0f, float feedback = 0.0f, float sweep = 0.0f, double amp = 0.5) {
  int frames = int(std::ceil(44.0 * double(sr) / freq));
  frames = std::max(4096, frames);
  frames = std::min(frames, 220000);
  frames = ((frames + 15) / 16) * 16;
  LaneSignals in = sine_input(1, frames, freq, double(sr), amp);
  Cfg c;
  c.frames = frames;
  c.sr = sr;
  c.center_hz = float(center_hz);
  c.feedback = feedback;
  c.blend = blend;
  c.sweep_st = sweep;
  c.left = &in;
  const RigResult r = run_phaser(c);
  const std::vector<float>& x = r.outlets[size_t(Phaser::kLeft)][0];
  double num = 0.0, den = 0.0;
  for (int i = frames / 2; i < frames; ++i) {
    num += double(x[size_t(i)]) * double(x[size_t(i)]);
    const double s = amp * std::sin(2.0 * kPi * freq * double(i) / double(sr));
    den += s * s;
  }
  return std::sqrt(num / den);
}

double find_notch_fast(double f0, float sr, double& gain_db, double fc, float blend = 1.0f, double lo_hz = -1.0, double hi_hz = -1.0) {
  double a = std::log(lo_hz > 0.0 ? lo_hz : f0 * 0.9);
  double b = std::log(hi_hz > 0.0 ? hi_hz : std::min(f0 * 1.1, 0.499 * double(sr)));
  const double gr = (std::sqrt(5.0) - 1.0) / 2.0;
  double c1 = b - gr * (b - a), d1 = a + gr * (b - a);
  double fc1 = probe_gain(std::exp(c1), sr, fc, blend);
  double fd1 = probe_gain(std::exp(d1), sr, fc, blend);
  for (int it = 0; it < 16; ++it) {
    if (fc1 < fd1) {
      b = d1;
      d1 = c1;
      fd1 = fc1;
      c1 = b - gr * (b - a);
      fc1 = probe_gain(std::exp(c1), sr, fc, blend);
    } else {
      a = c1;
      c1 = d1;
      fc1 = fd1;
      d1 = a + gr * (b - a);
      fd1 = probe_gain(std::exp(d1), sr, fc, blend);
    }
  }
  const double f = std::exp(0.5 * (a + b));
  const double g = probe_gain(f, sr, fc, blend);
  gain_db = 20.0 * std::log10(g);
  return f;
}

double blend_gain_theory(double freq, double sr, double fc, double blend) {
  const double c = coeff_double(fc, sr);
  const double p = 1.0 - 2.0 * c;
  const double w = 2.0 * kPi * freq / sr;
  const std::complex<double> z(std::cos(w), std::sin(w));
  const std::complex<double> h1 = (p * z - 1.0) / (z - p);
  const std::complex<double> h4 = std::pow(h1, 4.0);
  const std::complex<double> h8 = std::pow(h1, 8.0);
  const std::complex<double> h12 = std::pow(h1, 12.0);
  const double b = blend + 1.0;
  const double w1 = std::max(0.0, std::min(1.0, 1.0 - b));
  const double w5 = std::max(0.0, std::min(1.0, b - 1.0));
  const double w3 = 1.0 - w1 - w5;
  const std::complex<double> ap = w1 * h4 + w3 * h8 + w5 * h12;
  return std::abs(0.5 + 0.5 * ap);
}

LaneSignals modulated_sig(int lanes, int frames, float lo, float hi, double freq, double sr, double phase0 = 0.0) {
  LaneSignals s(lanes, std::vector<float>(static_cast<size_t>(frames)));
  const double mid = 0.5 * (double(lo) + double(hi)), half = 0.5 * (double(hi) - double(lo));
  for (int l = 0; l < lanes; ++l)
    for (int i = 0; i < frames; ++i)
      s[size_t(l)][size_t(i)] = float(mid + half * std::sin(2.0 * kPi * freq * double(i) / double(sr) + phase0 + 0.7 * l));
  return s;
}

LaneSignals full_scale_noise(int lanes, int frames, uint64_t seed) {
  LaneSignals s(lanes, std::vector<float>(static_cast<size_t>(frames)));
  for (int l = 0; l < lanes; ++l) {
    pmot::XorShift r(seed + 7919ull * uint64_t(l + 1));
    for (int i = 0; i < frames; ++i) s[size_t(l)][size_t(i)] = (r.next() & 1) ? 1.0f : -1.0f;
  }
  return s;
}

void fft_inplace(std::vector<double>& re, std::vector<double>& im) {
  const int n = int(re.size());
  for (int i = 1, j = 0; i < n; ++i) {
    int bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) {
      std::swap(re[size_t(i)], re[size_t(j)]);
      std::swap(im[size_t(i)], im[size_t(j)]);
    }
  }
  for (int len = 2; len <= n; len <<= 1) {
    const double ang = -2.0 * kPi / double(len);
    const double wre = std::cos(ang), wim = std::sin(ang);
    for (int i = 0; i < n; i += len) {
      double cre = 1.0, cim = 0.0;
      for (int j = 0; j < len / 2; ++j) {
        const double ure = re[size_t(i + j)], uim = im[size_t(i + j)];
        const double vre = re[size_t(i + j + len / 2)], vim = im[size_t(i + j + len / 2)];
        const double tre = vre * cre - vim * cim, tim = vre * cim + vim * cre;
        re[size_t(i + j)] = ure + tre;
        im[size_t(i + j)] = uim + tim;
        re[size_t(i + j + len / 2)] = ure - tre;
        im[size_t(i + j + len / 2)] = uim - tim;
        const double nre = cre * wre - cim * wim;
        cim = cre * wim + cim * wre;
        cre = nre;
      }
    }
  }
}

double tri_wave(double x) {
  const double f = x - std::floor(x);
  return f < 0.5 ? -1.0 + 4.0 * f : 3.0 - 4.0 * f;
}

LaneSignals endpoint_param(int frames, int active, float lo, float hi, uint64_t seed) {
  LaneSignals s(1, std::vector<float>(static_cast<size_t>(frames)));
  pmot::XorShift r(seed);
  for (int i = 0; i < active; ++i)
    s[0][size_t(i)] = (r.next() & 1u) ? hi : lo;
  for (int i = active; i < frames; ++i)
    s[0][size_t(i)] = s[0][size_t(active - 1)];
  return s;
}

LaneSignals extreme_signal(int frames, int active, int mode, float sr, uint64_t seed) {
  LaneSignals s(1, std::vector<float>(static_cast<size_t>(frames), 0.0f));
  pmot::XorShift r(seed);
  const double f = 41.0 + double(r.next() % 5000u);
  const int period = 3 + int(r.next() % 29u);
  const double phase = double(r.next() % 1000u) * 0.001 * 2.0 * kPi;
  for (int i = 0; i < active; ++i) {
    double v = 0.0;
    if (mode == 0) {
      v = (r.next() & 1u) ? 1.0 : -1.0;
    } else if (mode == 1) {
      v = ((i / period) & 1) ? 1.0 : -1.0;
    } else if (mode == 2) {
      v = std::sin(2.0 * kPi * f * double(i) / double(sr) + phase);
    } else {
      const double x = f * double(i) / double(sr) + phase / (2.0 * kPi);
      v = 2.0 * (x - std::floor(x)) - 1.0;
    }
    s[0][size_t(i)] = float(2.0 * v);
  }
  return s;
}

}

TEST_CASE("phaser: ports and Parameters match the ticket") {
  REQUIRE(Phaser::info.inlets.size() == 2);
  CHECK(std::string(Phaser::info.inlets[0].id) == "left");
  CHECK(std::string(Phaser::info.inlets[1].id) == "right");
  REQUIRE(Phaser::info.outlets.size() == 2);
  CHECK(std::string(Phaser::info.outlets[0].id) == "left");
  CHECK(std::string(Phaser::info.outlets[1].id) == "right");
  const auto& p = Phaser::info.params;
  const auto& center = p[size_t(Phaser::kCenter)];
  CHECK(center.unit == pmo::Unit::Semitones);
  CHECK(center.min == 0.0f);
  CHECK(center.max == 127.0f);
  const auto& fb = p[size_t(Phaser::kFeedback)];
  CHECK(fb.min == -1.0f);
  CHECK(fb.max == 1.0f);
  const auto& blend = p[size_t(Phaser::kBlend)];
  CHECK(blend.min == -1.0f);
  CHECK(blend.max == 1.0f);
  const auto& rate = p[size_t(Phaser::kRate)];
  CHECK(rate.min == 0.0f);
  CHECK(rate.max >= 20.0f);
  CHECK(rate.curve == pmo::Curve::middle(0.8f));
  const auto& sweep = p[size_t(Phaser::kSweep)];
  CHECK(sweep.unit == pmo::Unit::Semitones);
  CHECK(sweep.min == 0.0f);
  CHECK(sweep.max == 48.0f);
  const auto& sp = p[size_t(Phaser::kStereoPhase)];
  CHECK(sp.min == 0.0f);
  CHECK(sp.max == 1.0f);
  const auto& mix = p[size_t(Phaser::kMix)];
  CHECK(mix.min == 0.0f);
  CHECK(mix.max == 1.0f);
  CHECK(mix.def == 0.5f);
}

TEST_CASE("phaser: notch count, positions and depth per theory at three Centers and two sample rates") {
  for (float sr : {48000.0f, 96000.0f}) {
    for (double fc : {200.0, 1000.0, 5000.0}) {
      CAPTURE(sr);
      CAPTURE(fc);
      const std::vector<double> analytic = analytic_crossings(fc, double(sr), true);
      const size_t expected = sr == 96000.0f && fc == 5000.0 ? 5 : 6;
      REQUIRE(analytic.size() == expected);
      for (double f0 : analytic) {
        double gdb = 0.0;
        const double found = find_notch(f0, sr, gdb, fc);
        CAPTURE(f0);
        CAPTURE(found);
        CAPTURE(gdb);
        CHECK(std::fabs(found - f0) / f0 <= 0.01);
        CHECK(gdb <= -30.0);
      }
    }
  }
}

TEST_CASE("phaser: notch frequencies match exact all-pass theory up to Center 127") {
  const double top = 440.0 * std::pow(2.0, (127.0 - 69.0) / 12.0);
  for (float sr : {44100.0f, 48000.0f, 96000.0f}) {
    const double centers[] = {100.0, 1000.0, 5000.0, top};
    for (double fc : centers) {
      CAPTURE(sr);
      CAPTURE(fc);
      const std::vector<double> analytic = analytic_crossings(fc, double(sr), true, 12, 0.499 * double(sr));
      REQUIRE(!analytic.empty());
      for (size_t i = 0; i < analytic.size(); ++i) {
        const double f0 = analytic[i];
        const double lo = i == 0 ? f0 * 0.9 : std::sqrt(analytic[i - 1] * f0);
        const double hi = i + 1 == analytic.size() ? std::min(f0 * 1.1, 0.499 * double(sr))
                                                   : std::sqrt(f0 * analytic[i + 1]);
        double gdb = 0.0;
        const double found = find_notch_fast(f0, sr, gdb, fc, 1.0f, lo, hi);
        CAPTURE(f0);
        CAPTURE(found);
        CAPTURE(gdb);
        CHECK(std::fabs(found - f0) / f0 <= 0.02);
        CHECK(gdb <= -30.0);
      }
    }
  }
}

TEST_CASE("phaser: the same Center has the same notch frequencies at 44.1, 48 and 96 kHz") {
  const double fc = 200.0;
  std::vector<double> reference;
  for (float sr : {44100.0f, 48000.0f, 96000.0f}) {
    CAPTURE(sr);
    const std::vector<double> analytic = analytic_crossings(fc, double(sr), true, 12, 0.499 * double(sr));
    REQUIRE(analytic.size() == 6);
    std::vector<double> measured;
    for (double f0 : analytic) {
      double gdb = 0.0;
      measured.push_back(find_notch_fast(f0, sr, gdb, fc));
      CHECK(gdb <= -30.0);
    }
    if (reference.empty()) {
      reference = measured;
    } else {
      REQUIRE(measured.size() == reference.size());
      for (size_t i = 0; i < measured.size(); ++i) {
        CAPTURE(i);
        CAPTURE(reference[i]);
        CAPTURE(measured[i]);
        CHECK(std::fabs(measured[i] - reference[i]) / reference[i] <= 0.02);
      }
    }
  }
}

TEST_CASE("phaser: Blend selects the 4, 8 and 12-stage taps and interpolates between them") {
  const double sr = 48000.0;
  const double fc = 1000.0;
  const float blends[] = {-1.0f, 0.0f, 1.0f};
  const int stages[] = {4, 8, 12};
  for (int i = 0; i < 3; ++i) {
    CAPTURE(blends[i]);
    const std::vector<double> analytic = analytic_crossings(fc, sr, true, stages[i]);
    REQUIRE(analytic.size() == size_t(stages[i] / 2));
    for (double f0 : analytic) {
      double gdb = 0.0;
      const double found = find_notch_fast(f0, float(sr), gdb, fc, blends[i]);
      CAPTURE(f0);
      CAPTURE(found);
      CAPTURE(gdb);
      CHECK(std::fabs(found - f0) / f0 <= 0.01);
      CHECK(gdb <= -30.0);
    }
  }
  for (float blend : {-0.5f, 0.5f}) {
    for (double freq : {250.0, 400.0, 750.0, 1500.0, 3000.0}) {
      CAPTURE(blend);
      CAPTURE(freq);
      const double measured = probe_gain(freq, float(sr), fc, blend, 0.0f, 0.0f, 0.05);
      const double expected = blend_gain_theory(freq, sr, fc, double(blend));
      CAPTURE(expected);
      CAPTURE(measured);
      CHECK(std::fabs(measured - expected) <= 0.02 * std::max(expected, 0.05));
    }
  }
}

TEST_CASE("phaser: Feedback 0.9 raises peaks by at least 10 dB and stays bounded") {
  const std::vector<double> peaks = analytic_crossings(1000.0, double(kSr), false);
  double best_rise_db = -1e9;
  for (double f : peaks) {
    if (f < 100.0 || f > 10000.0) continue;
    CAPTURE(f);
    const double g0 = sine_gain(f, kSr, 0.0f, 0.1);
    const double g9 = sine_gain(f, kSr, 0.9f, 0.1);
    const double rise = 20.0 * std::log10(g9 / g0);
    CAPTURE(rise);
    best_rise_db = std::max(best_rise_db, rise);
  }
  CAPTURE(best_rise_db);
  CHECK(best_rise_db >= 10.0);
  double peak_dummy = -1.0;
  const double g = sine_gain(1000.0, kSr, 0.9f, 1.0, &peak_dummy);
  CAPTURE(g);
  CAPTURE(peak_dummy);
  CHECK(g <= 4.0);
  CHECK(peak_dummy <= 4.0);
}

TEST_CASE("phaser: sweep notch tracking gives a 1 Hz period within 1 percent at Rate 1 Hz") {
  constexpr int kFrames = 4 * 48000;
  LaneSignals in(1, std::vector<float>(size_t(kFrames)));
  uint64_t st = 123456789ull;
  for (int i = 0; i < kFrames; ++i) {
    st ^= st << 13;
    st ^= st >> 7;
    st ^= st << 17;
    in[0][size_t(i)] = float((double(st >> 11) / double(1ull << 53) * 2.0 - 1.0) * 0.5);
  }
  Cfg c;
  c.frames = kFrames;
  c.center_hz = 1000.0f;
  c.rate = 1.0f;
  c.sweep_st = 12.0f;
  c.left = &in;
  const RigResult r = run_phaser(c);
  const std::vector<float>& x = r.outlets[size_t(Phaser::kLeft)][0];
  const std::vector<double> analytic = analytic_crossings(1000.0, double(kSr), true);
  double ratio = 1.3;
  double best_dist = 1e18;
  for (double f : analytic) {
    const double d = std::fabs(f - 1300.0);
    if (d < best_dist) { best_dist = d; ratio = f / 1000.0; }
  }
  constexpr int kWin = 4096;
  constexpr int kHop = 512;
  std::vector<double> times, logs;
  double tracked = -1.0;
  std::vector<double> win(static_cast<size_t>(kWin));
  for (int i = 0; i < kWin; ++i) win[size_t(i)] = 0.5 - 0.5 * std::cos(2.0 * kPi * double(i) / double(kWin - 1));
  for (int start = int(0.2 * double(kSr)); start + kWin < kFrames; start += kHop) {
    std::vector<double> re(static_cast<size_t>(kWin)), im(static_cast<size_t>(kWin), 0.0);
    for (int i = 0; i < kWin; ++i) re[size_t(i)] = double(x[size_t(start + i)]) * win[size_t(i)];
    fft_inplace(re, im);
    std::vector<double> mag(static_cast<size_t>(kWin / 2 + 1));
    for (int i = 0; i <= kWin / 2; ++i) mag[size_t(i)] = std::sqrt(re[size_t(i)] * re[size_t(i)] + im[size_t(i)] * im[size_t(i)]);
    std::vector<double> sm(mag.size(), 0.0);
    for (size_t i = 0; i < mag.size(); ++i) {
      double sum = 0.0;
      int cnt = 0;
      for (int j = int(i) - 2; j <= int(i) + 2; ++j) {
        if (j >= 0 && j < int(mag.size())) { sum += mag[size_t(j)]; ++cnt; }
      }
      sm[i] = sum / double(cnt);
    }
    const double t_mid = (double(start) + 0.5 * double(kWin)) / double(kSr);
    double centre_f;
    if (tracked < 0.0) {
      const double tri = tri_wave(t_mid);
      centre_f = ratio * 1000.0 * std::pow(2.0, tri);
    } else {
      centre_f = tracked;
    }
    const int blo = std::max(2, int(std::floor(centre_f * 0.75 * double(kWin) / double(kSr))));
    const int bhi = std::min(kWin / 2 - 1, int(std::ceil(centre_f * 1.3 * double(kWin) / double(kSr))));
    REQUIRE(bhi > blo);
    int bmin = blo;
    for (int b = blo + 1; b <= bhi; ++b) if (sm[size_t(b)] < sm[size_t(bmin)]) bmin = b;
    double frac = 0.0;
    if (bmin > 0 && bmin + 1 < int(sm.size())) {
      const double a = std::log(sm[size_t(bmin - 1)]), bb = std::log(sm[size_t(bmin)]), cc = std::log(sm[size_t(bmin + 1)]);
      const double den = a - 2.0 * bb + cc;
      if (den != 0.0) frac = 0.5 * (a - cc) / den;
    }
    frac = std::max(-1.0, std::min(1.0, frac));
    tracked = (double(bmin) + frac) * double(kSr) / double(kWin);
    times.push_back(t_mid);
    logs.push_back(std::log2(tracked));
  }
  REQUIRE(times.size() > 100);
  auto fit_score = [&](double freq, double phase, double& amp_out) {
    double n = double(times.size()), sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0, syy = 0.0;
    for (size_t i = 0; i < times.size(); ++i) {
      const double u = tri_wave(freq * times[i] + phase);
      sx += u;
      sy += logs[i];
      sxx += u * u;
      sxy += u * logs[i];
      syy += logs[i] * logs[i];
    }
    const double den = n * sxx - sx * sx;
    if (std::fabs(den) < 1e-12) return 1e18;
    const double b = (n * sxy - sx * sy) / den;
    const double a = (sy - b * sx) / n;
    double sse = 0.0;
    for (size_t i = 0; i < times.size(); ++i) {
      const double u = tri_wave(freq * times[i] + phase);
      const double e = logs[i] - (a + b * u);
      sse += e * e;
    }
    amp_out = b;
    (void)syy;
    return sse;
  };
  double best_freq = 1.0, best_phase = 0.0, best_amp = 0.0, best_sse = 1e18;
  for (double f = 0.9; f <= 1.1001; f += 0.005) {
    for (double ph = 0.0; ph < 1.0; ph += 0.02) {
      double amp = 0.0;
      const double sse = fit_score(f, ph, amp);
      if (sse < best_sse) { best_sse = sse; best_freq = f; best_phase = ph; best_amp = amp; }
    }
  }
  for (double f = best_freq - 0.005; f <= best_freq + 0.0051; f += 0.0005) {
    for (double ph = best_phase - 0.02; ph <= best_phase + 0.0201; ph += 0.002) {
      double amp = 0.0;
      const double sse = fit_score(f, ph, amp);
      if (sse < best_sse) { best_sse = sse; best_freq = f; best_phase = ph; best_amp = amp; }
    }
  }
  CAPTURE(best_freq);
  CAPTURE(best_amp);
  CHECK(std::fabs(best_freq - 1.0) <= 0.01);
  CHECK(std::fabs(std::fabs(best_amp) - 1.0) <= 0.05);
}

TEST_CASE("phaser: Stereo Phase 0 makes channels bit-identical and a nonzero offset separates them") {
  constexpr int kFrames = 48000;
  LaneSignals in = sine_lanes(1, kFrames, 440.0, double(kSr), 0.8);
  Cfg c;
  c.frames = kFrames;
  c.rate = 1.0f;
  c.sweep_st = 12.0f;
  c.stereo_phase = 0.0f;
  c.left = &in;
  c.right = &in;
  const RigResult eq = run_phaser(c);
  require_bit_exact(eq.outlets[size_t(Phaser::kRight)], eq.outlets[size_t(Phaser::kLeft)]);
  Cfg d = c;
  d.stereo_phase = 0.5f;
  const RigResult off = run_phaser(d);
  int differ = 0;
  for (int i = 0; i < kFrames; ++i)
    if (!pmot::same(off.outlets[size_t(Phaser::kLeft)][0][size_t(i)], off.outlets[size_t(Phaser::kRight)][0][size_t(i)])) ++differ;
  CAPTURE(differ);
  CHECK(differ > 1000);
  Cfg e = c;
  e.right = nullptr;
  const RigResult copied = run_phaser(e);
  require_bit_exact(copied.outlets[size_t(Phaser::kRight)], copied.outlets[size_t(Phaser::kLeft)]);
}

TEST_CASE("phaser: Stereo Phase offsets the right sweep by the requested fraction of a cycle") {
  constexpr int kFrames = 8192;
  constexpr float kNote = 69.0f;
  constexpr float kSweep = 12.0f;
  for (float stereo : {0.25f, 0.5f, 1.0f}) {
    CAPTURE(stereo);
    const LaneSignals in = sine_lanes(1, kFrames, 440.0, double(kSr), 0.8);
    const LaneSignals center_sig = const_lanes(1, kFrames, kNote);
    Cfg c;
    c.frames = kFrames;
    c.center_sig = &center_sig;
    c.sweep_st = kSweep;
    c.stereo_phase = stereo;
    c.left = &in;
    c.right = &in;
    const RigResult stereo_out = run_phaser(c);
    Cfg m;
    m.frames = kFrames;
    const LaneSignals shifted_center = const_lanes(1, kFrames, kNote + 2.0f * stereo * kSweep);
    m.center_sig = &shifted_center;
    m.sweep_st = kSweep;
    m.left = &in;
    const RigResult mono = run_phaser(m);
    require_bit_exact(stereo_out.outlets[size_t(Phaser::kRight)], mono.outlets[size_t(Phaser::kLeft)]);
  }
}

TEST_CASE("phaser: Sweep 12 semitones moves the stopped cutoff by one octave") {
  for (float sr : {44100.0f, 48000.0f, 96000.0f}) {
    for (float sweep : {0.0f, 12.0f, 24.0f}) {
      CAPTURE(sr);
      CAPTURE(sweep);
      const double cutoff = 1000.0 * std::pow(2.0, -double(sweep) / 12.0);
      const std::vector<double> analytic = analytic_crossings(cutoff, double(sr), true, 12, 0.499 * double(sr));
      REQUIRE(!analytic.empty());
      for (double f0 : analytic) {
        double a = std::log(f0 * 0.9), b = std::log(std::min(f0 * 1.1, 0.499 * double(sr)));
        const double gr = (std::sqrt(5.0) - 1.0) / 2.0;
        double c1 = b - gr * (b - a), d1 = a + gr * (b - a);
        double fc1 = probe_gain(std::exp(c1), sr, 1000.0, 1.0f, 0.0f, sweep);
        double fd1 = probe_gain(std::exp(d1), sr, 1000.0, 1.0f, 0.0f, sweep);
        for (int it = 0; it < 16; ++it) {
          if (fc1 < fd1) {
            b = d1;
            d1 = c1;
            fd1 = fc1;
            c1 = b - gr * (b - a);
            fc1 = probe_gain(std::exp(c1), sr, 1000.0, 1.0f, 0.0f, sweep);
          } else {
            a = c1;
            c1 = d1;
            fc1 = fd1;
            d1 = a + gr * (b - a);
            fd1 = probe_gain(std::exp(d1), sr, 1000.0, 1.0f, 0.0f, sweep);
          }
        }
        const double found = std::exp(0.5 * (a + b));
        CAPTURE(f0);
        CAPTURE(found);
        CHECK(std::fabs(found - f0) / f0 <= 0.01);
      }
    }
  }
}

TEST_CASE("phaser: Rate 0 still follows moving Parameters and phase-offset sweep matches non-cached processing") {
  constexpr int kFrames = 8192;
  constexpr int kLanes = 4;
  const LaneSignals in = sine_lanes(kLanes, kFrames, 440.0, double(kSr), 0.5);
  const LaneSignals center_note = const_lanes(kLanes, kFrames, 69.0f);
  struct PhaseCase { int advance; float stereo; };
  for (PhaseCase pc : {PhaseCase{480, 0.0f}, PhaseCase{1080, 1.0f}, PhaseCase{1440, 1.0f}}) {
    CAPTURE(pc.advance);
    CAPTURE(pc.stereo);
    LaneSignals rate_a(kLanes, std::vector<float>(size_t(kFrames), 0.0f));
    for (int l = 0; l < kLanes; ++l)
      for (int i = 0; i < pc.advance; ++i) rate_a[size_t(l)][size_t(i)] = 20.0f;
    LaneSignals rate_b = rate_a;
    for (int l = 0; l < kLanes; ++l)
      for (int i = pc.advance; i < kFrames; ++i) rate_b[size_t(l)][size_t(i)] = 1.0e-12f;
    Cfg a;
    a.lanes = kLanes;
    a.frames = kFrames;
    a.center_sig = &center_note;
    a.sweep_st = 12.0f;
    a.stereo_phase = pc.stereo;
    a.rate_sig = &rate_a;
    a.left = &in;
    a.right = &in;
    Cfg b = a;
    b.rate_sig = &rate_b;
    const RigResult ra = run_phaser(a);
    const RigResult rb = run_phaser(b);
    for (int o = 0; o < 2; ++o) {
      double worst = 0.0;
      for (int l = 0; l < kLanes; ++l)
        for (int i = 1600; i < kFrames; ++i)
          worst = std::max(worst, std::fabs(double(ra.outlets[size_t(o)][size_t(l)][size_t(i)]) -
                                            double(rb.outlets[size_t(o)][size_t(l)][size_t(i)])));
      CAPTURE(o);
      CAPTURE(worst);
      CHECK(worst <= 1.0e-4);
    }
  }
  const LaneSignals center_moving = modulated_sig(kLanes, kFrames, 60.0f, 72.0f, 733.0, double(kSr));
  const LaneSignals rate_zero = const_lanes(kLanes, kFrames, 0.0f);
  const LaneSignals rate_tiny = const_lanes(kLanes, kFrames, 1.0e-12f);
  Cfg c;
  c.lanes = kLanes;
  c.frames = kFrames;
  c.center_sig = &center_moving;
  c.sweep_st = 12.0f;
  c.stereo_phase = 1.0f;
  c.rate_sig = &rate_zero;
  c.left = &in;
  c.right = &in;
  Cfg d = c;
  d.rate_sig = &rate_tiny;
  const RigResult rc = run_phaser(c);
  const RigResult rd = run_phaser(d);
  for (int o = 0; o < 2; ++o) {
    double worst = 0.0;
    for (int l = 0; l < kLanes; ++l)
      for (int i = kFrames / 2; i < kFrames; ++i)
        worst = std::max(worst, std::fabs(double(rc.outlets[size_t(o)][size_t(l)][size_t(i)]) -
                                          double(rd.outlets[size_t(o)][size_t(l)][size_t(i)])));
    CAPTURE(o);
    CAPTURE(worst);
    CHECK(worst <= 1.0e-4);
  }
}

TEST_CASE("phaser: block sizes 1, 4, 16 and 64 are bit-identical") {
  constexpr int kFrames = 8192;
  LaneSignals in = sine_lanes(2, kFrames, 440.0, double(kSr), 0.8);
  LaneSignals center_sig = modulated_sig(2, kFrames, 60.0f, 84.0f, 2.0, double(kSr));
  LaneSignals rate_sig = modulated_sig(2, kFrames, 0.0f, 3.0f, 3.0, double(kSr));
  auto run_at = [&](auto tag, int block) {
    using M = decltype(tag);
    Cfg c;
    c.lanes = 2;
    c.frames = kFrames;
    c.block = block;
    c.center_sig = &center_sig;
    c.rate_sig = &rate_sig;
    c.feedback = 0.4f;
    c.sweep_st = 18.0f;
    c.stereo_phase = 0.3f;
    c.left = &in;
    return run_phaser<M>(c);
  };
  const RigResult ref = run_at(Phaser{}, 1);
  for (int block : {4, 16, 64}) {
    CAPTURE(block);
    const RigResult r = run_at(Phaser{}, block);
    require_bit_exact(r.outlets[size_t(Phaser::kLeft)], ref.outlets[size_t(Phaser::kLeft)]);
    require_bit_exact(r.outlets[size_t(Phaser::kRight)], ref.outlets[size_t(Phaser::kRight)]);
  }
}

TEST_CASE("phaser: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  constexpr int kFrames = 8192;
  for (int lanes : {1, 4, 5, 16}) {
    CAPTURE(lanes);
    std::vector<float> centers(static_cast<size_t>(lanes)), fbs(static_cast<size_t>(lanes)), blends(static_cast<size_t>(lanes));
    std::vector<float> sweeps(static_cast<size_t>(lanes)), stereos(static_cast<size_t>(lanes)), mixes(static_cast<size_t>(lanes));
    LaneSignals left(lanes, std::vector<float>(static_cast<size_t>(kFrames)));
    LaneSignals right(lanes, std::vector<float>(static_cast<size_t>(kFrames)));
    for (int l = 0; l < lanes; ++l) {
      centers[size_t(l)] = 55.0f + 6.0f * float(l % 8);
      fbs[size_t(l)] = -0.8f + 0.4f * float(l % 5);
      blends[size_t(l)] = -1.0f + 0.5f * float(l % 5);
      sweeps[size_t(l)] = 6.0f * float(l % 7);
      stereos[size_t(l)] = 0.2f * float(l % 5);
      mixes[size_t(l)] = 0.2f + 0.2f * float(l % 4);
      for (int i = 0; i < kFrames; ++i) {
        left[size_t(l)][size_t(i)] = float(0.8 * std::sin(2.0 * kPi * (220.0 + 110.0 * l) * i / double(kSr) + 0.3 * l));
        right[size_t(l)][size_t(i)] = float(0.8 * std::cos(2.0 * kPi * (330.0 + 90.0 * l) * i / double(kSr)));
      }
    }
    auto rig_of = [&](auto tag) {
      using M = decltype(tag);
      ModuleRig rig = ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = 16, .sample_rate = kSr, .seed = 31});
      rig.set_inlet(Phaser::kInLeft, left);
      rig.set_inlet(Phaser::kInRight, right);
      rig.set_param(Phaser::kCenter, const_per_lane(centers, kFrames));
      rig.set_param(Phaser::kFeedback, const_per_lane(fbs, kFrames));
      rig.set_param(Phaser::kBlend, const_per_lane(blends, kFrames));
      rig.set_param(Phaser::kRate, const_per_lane(std::vector<float>(static_cast<size_t>(lanes), 1.3f), kFrames));
      rig.set_param(Phaser::kSweep, const_per_lane(sweeps, kFrames));
      rig.set_param(Phaser::kStereoPhase, const_per_lane(stereos, kFrames));
      rig.set_param(Phaser::kMix, const_per_lane(mixes, kFrames));
      return rig.run(kFrames);
    };
    const RigResult a = rig_of(PhaserScalar{});
    const RigResult b = rig_of(Phaser{});
    require_bit_exact(a.outlets[size_t(Phaser::kLeft)], b.outlets[size_t(Phaser::kLeft)]);
    require_bit_exact(a.outlets[size_t(Phaser::kRight)], b.outlets[size_t(Phaser::kRight)]);
  }
}

TEST_CASE("phaser: 60 s stability at Feedback extremes with slow modulation and full-scale noise") {
  constexpr int kFrames = 60 * 48000;
  const LaneSignals in_l = full_scale_noise(1, kFrames, 777);
  const LaneSignals in_r = full_scale_noise(1, kFrames, 888);
  const LaneSignals center_sig = modulated_sig(1, kFrames, 24.0f, 108.0f, 7.0, double(kSr));
  const LaneSignals rate_sig = modulated_sig(1, kFrames, 0.0f, 20.0f, 11.0, double(kSr));
  const LaneSignals blend_sig = modulated_sig(1, kFrames, -1.0f, 1.0f, 5.0, double(kSr));
  const LaneSignals mix_sig = modulated_sig(1, kFrames, 0.0f, 1.0f, 13.0, double(kSr), 1.0);
  const LaneSignals stereo_sig = modulated_sig(1, kFrames, 0.0f, 1.0f, 3.0, double(kSr));
  for (float fb : {1.0f, -1.0f}) {
    CAPTURE(fb);
    Cfg c;
    c.frames = kFrames;
    c.feedback = fb;
    c.sweep_st = 24.0f;
    c.left = &in_l;
    c.right = &in_r;
    c.center_sig = &center_sig;
    c.rate_sig = &rate_sig;
    c.blend_sig = &blend_sig;
    c.mix_sig = &mix_sig;
    c.stereo_sig = &stereo_sig;
    const RigResult r = run_phaser(c);
    CHECK(require_stable(r, 4.0) <= 4.0);
  }
}

TEST_CASE("phaser: 60 s stability at Feedback extremes with audio-rate modulated Parameters and full-scale noise") {
  constexpr int kFrames = 60 * 48000;
  const LaneSignals in_l = full_scale_noise(1, kFrames, 777);
  const LaneSignals in_r = full_scale_noise(1, kFrames, 888);
  const LaneSignals center_sig = modulated_sig(1, kFrames, 0.0f, 127.0f, 733.0, double(kSr));
  const LaneSignals rate_sig = modulated_sig(1, kFrames, 0.0f, 20.0f, 1103.0, double(kSr));
  const LaneSignals blend_sig = modulated_sig(1, kFrames, -1.0f, 1.0f, 1301.0, double(kSr));
  const LaneSignals mix_sig = modulated_sig(1, kFrames, 0.0f, 1.0f, 1499.0, double(kSr), 1.0);
  const LaneSignals sweep_sig = modulated_sig(1, kFrames, 0.0f, 48.0f, 1709.0, double(kSr));
  const LaneSignals stereo_sig = modulated_sig(1, kFrames, 0.0f, 1.0f, 1901.0, double(kSr));
  for (float fb : {1.0f, -1.0f}) {
    CAPTURE(fb);
    Cfg c;
    c.frames = kFrames;
    c.feedback = fb;
    c.left = &in_l;
    c.right = &in_r;
    c.center_sig = &center_sig;
    c.rate_sig = &rate_sig;
    c.blend_sig = &blend_sig;
    c.mix_sig = &mix_sig;
    c.sweep_sig = &sweep_sig;
    c.stereo_sig = &stereo_sig;
    const RigResult r = run_phaser(c);
    CHECK(require_stable(r, 8.0) <= 8.0);
  }
}

TEST_CASE("phaser: Feedback 0 wet path has distortion below -100 dB at normal levels") {
  constexpr int kFrames = 48000;
  for (double amp : {0.8, 0.25}) {
    const LaneSignals in = sine_input(1, kFrames, 1000.0, double(kSr), amp);
    Cfg c;
    c.frames = kFrames;
    c.center_hz = 1000.0f;
    c.feedback = 0.0f;
    c.blend = 1.0f;
    c.rate = 0.0f;
    c.sweep_st = 0.0f;
    c.mix = 1.0f;
    c.left = &in;
    c.right = &in;
    const RigResult r = run_phaser(c);
    const std::vector<float>& x = r.outlets[size_t(Phaser::kLeft)][0];
    const int begin = kFrames / 2;
    const int count = kFrames / 2;
    const double f1 = tone_amp(x, begin, count, 1000.0, double(kSr));
    double harmonics = 0.0;
    for (int h = 2; h <= 9; ++h) {
      const double a = tone_amp(x, begin, count, 1000.0 * double(h), double(kSr));
      harmonics += a * a;
    }
    const double thd_db = 20.0 * std::log10(std::sqrt(harmonics) / std::max(f1, 1e-30));
    CAPTURE(amp);
    CAPTURE(f1);
    CAPTURE(thd_db);
    CHECK(f1 == doctest::Approx(amp).epsilon(0.01));
    CHECK(thd_db <= -100.0);
  }
}

TEST_CASE("phaser: Feedback 0 alias above full scale is no worse than the tanh reference") {
  constexpr int kFrames = 96000;
  struct Case { double amp; double limit_db; };
  for (Case cse : {Case{1.5, -91.7}, Case{3.0, -56.0}, Case{10.0, -24.0}}) {
    const LaneSignals in = sine_input(1, kFrames, 3100.0, double(kSr), cse.amp);
    Cfg c;
    c.frames = kFrames;
    c.center_hz = 1000.0f;
    c.feedback = 0.0f;
    c.blend = 1.0f;
    c.rate = 0.0f;
    c.sweep_st = 0.0f;
    c.mix = 1.0f;
    c.left = &in;
    c.right = &in;
    const RigResult r = run_phaser(c);
    const std::vector<float>& x = r.outlets[size_t(Phaser::kLeft)][0];
    const std::vector<float> tail(x.begin() + kFrames / 2, x.end());
    const double alias = pmo::analyze::alias_level_db(tail, double(kSr), 3100.0);
    CAPTURE(cse.amp);
    CAPTURE(alias);
    CHECK(std::isfinite(alias));
    CHECK(alias <= cse.limit_db);
  }
}

TEST_CASE("phaser: Feedback 1 saturates the feedback path at a resonant peak") {
  constexpr int kFrames = 48000;
  const LaneSignals in = sine_input(1, kFrames, 1000.0, double(kSr), 0.5);
  Cfg c;
  c.frames = kFrames;
  c.center_hz = 1000.0f;
  c.feedback = 1.0f;
  c.blend = 0.0f;
  c.rate = 0.0f;
  c.sweep_st = 0.0f;
  c.mix = 1.0f;
  c.left = &in;
  c.right = &in;
  const RigResult r = run_phaser(c);
  const std::vector<float>& x = r.outlets[size_t(Phaser::kLeft)][0];
  double acc = 0.0;
  double peak = 0.0;
  for (int i = kFrames / 2; i < kFrames; ++i) {
    acc += double(x[size_t(i)]) * double(x[size_t(i)]);
    peak = std::max(peak, double(std::fabs(x[size_t(i)])));
  }
  const double rms = std::sqrt(acc / double(kFrames / 2));
  CAPTURE(rms);
  CAPTURE(peak);
  CHECK(rms <= 1.5);
  CHECK(peak <= 2.2);
}

TEST_CASE("phaser: Feedback 0 output is linear at full scale with harmonics below -100 dB") {
  constexpr int kFrames = 48 * 60;
  constexpr int kSkip = 48 * 20;
  constexpr int kAnalyze = kFrames - kSkip;
  constexpr double kFundamental = 1000.0;
  const LaneSignals in = sine_input(1, kFrames, kFundamental, double(kSr), 1.0);
  Cfg c;
  c.frames = kFrames;
  c.center_hz = 1000.0f;
  c.feedback = 0.0f;
  c.blend = 1.0f;
  c.rate = 0.0f;
  c.mix = 1.0f;
  c.left = &in;
  c.right = &in;
  const RigResult r = run_phaser(c);
  const std::vector<float>& x = r.outlets[size_t(Phaser::kLeft)][0];
  const double fundamental = tone_amp(x, kSkip, kAnalyze, kFundamental, double(kSr));
  CAPTURE(fundamental);
  CHECK(std::fabs(fundamental - 1.0) <= 0.005);
  for (int h : {2, 3, 4, 5, 7, 9}) {
    CAPTURE(h);
    const double measured_amp = tone_amp(x, kSkip, kAnalyze, double(h) * kFundamental, double(kSr));
    const double level_db = 20.0 * std::log10(std::max(measured_amp / fundamental, 1e-30));
    CAPTURE(measured_amp);
    CAPTURE(level_db);
    CHECK(level_db <= -100.0);
  }
}

TEST_CASE("phaser: DC transfer matches the fixed input saturator curve") {
  constexpr int kFrames = 2048;
  const LaneSignals center_note = const_lanes(1, kFrames, 69.0f);
  const float inputs[] = {0.5f, 1.0f, 1.5f, 2.0f, 3.0f, -3.0f};
  const double expected[] = {0.4999653, 0.9999307, 1.4959999, 1.9702605, 2.7908511, -2.7908511};
  for (size_t i = 0; i < 6; ++i) {
    CAPTURE(inputs[i]);
    const LaneSignals in = const_lanes(1, kFrames, inputs[i]);
    Cfg c;
    c.frames = kFrames;
    c.center_sig = &center_note;
    c.feedback = 0.0f;
    c.blend = 1.0f;
    c.rate = 0.0f;
    c.mix = 1.0f;
    c.left = &in;
    c.right = &in;
    const RigResult r = run_phaser(c);
    const double out = double(r.outlets[size_t(Phaser::kLeft)][0][size_t(kFrames - 1)]);
    CAPTURE(out);
    CHECK(std::fabs(out - expected[i]) <= 1e-3 * std::max(1.0, std::fabs(expected[i])));
  }
}

TEST_CASE("phaser: above-scale 3.1 kHz tone has fixed level, peak and THD") {
  constexpr int kFrames = 96000;
  const LaneSignals center_note = const_lanes(1, kFrames, 69.0f);
  const LaneSignals in = sine_input(1, kFrames, 3100.0, double(kSr), 3.0);
  Cfg c;
  c.frames = kFrames;
  c.center_sig = &center_note;
  c.feedback = 0.0f;
  c.blend = 1.0f;
  c.rate = 0.0f;
  c.sweep_st = 0.0f;
  c.stereo_phase = 0.0f;
  c.mix = 1.0f;
  c.left = &in;
  c.right = &in;
  const RigResult r = run_phaser(c);
  const std::vector<float>& y = r.outlets[size_t(Phaser::kLeft)][0];
  double acc = 0.0, peak = 0.0;
  for (int i = kFrames / 2; i < kFrames; ++i) {
    const double v = double(y[size_t(i)]);
    acc += v * v;
    peak = std::max(peak, std::fabs(v));
  }
  const double rms = std::sqrt(acc / double(kFrames / 2));
  const double f1 = tone_amp(y, kFrames / 2, kFrames / 2, 3100.0, double(kSr));
  double harmonics = 0.0;
  for (int h = 2; h <= 9; ++h) {
    const double a = tone_amp(y, kFrames / 2, kFrames / 2, 3100.0 * double(h), double(kSr));
    harmonics += a * a;
  }
  const double thd = 20.0 * std::log10(std::sqrt(harmonics) / std::max(f1, 1e-30));
  CAPTURE(rms);
  CAPTURE(peak);
  CAPTURE(thd);
  CHECK(std::fabs(rms - 2.025751) <= 5e-3);
  CHECK(std::fabs(peak - 2.9324) <= 1e-2);
  CHECK(std::fabs(thd + 32.60) <= 0.5);
}

TEST_CASE("phaser: CPU bench at 48 kHz, block 16, 16 Lanes is within 0.5 percent of one core per Voice") {
  constexpr int kFrames = 48000;
  LaneSignals in = sine_lanes(16, kFrames, 440.0, double(kSr), 0.8);
  ModuleRig rig = ModuleRig::of<Phaser>(RigConfig{.lanes = 16, .block = 16, .sample_rate = kSr, .seed = 41});
  rig.set_inlet(Phaser::kInLeft, in);
  rig.set_inlet(Phaser::kInRight, in);
  rig.set_param(Phaser::kCenter, const_lanes(16, kFrames, 69.0f));
  rig.set_param(Phaser::kFeedback, const_lanes(16, kFrames, 0.5f));
  rig.set_param(Phaser::kBlend, const_lanes(16, kFrames, 0.0f));
  rig.set_param(Phaser::kRate, const_lanes(16, kFrames, 1.0f));
  rig.set_param(Phaser::kSweep, const_lanes(16, kFrames, 24.0f));
  rig.set_param(Phaser::kStereoPhase, const_lanes(16, kFrames, 0.3f));
  rig.set_param(Phaser::kMix, const_lanes(16, kFrames, 0.5f));
  const double ns = rig.bench(1.0);
  std::printf("BENCH phaser ns_per_lane_second=%.1f percent_one_core_per_voice=%.5f\n", ns, percent_of_one_core(ns));
  CHECK(std::isfinite(ns));
  CHECK(ns > 0.0);
#ifndef PMO_MODULE_CHECKS_SANITIZED
  CHECK(percent_of_one_core(ns) <= 0.5);
#endif
}

TEST_CASE("phaser: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical (shared)") {
  check_reset_one_lane_leaves_others_bit_identical<Phaser>();
}

TEST_CASE("phaser: 500 seeded extreme settings at 44.1, 48, 96 and 192 kHz stay clean, bounded and decay after input stops") {
  constexpr int kActive = 1024;
  constexpr int kTail = 512;
  constexpr int kFrames = kActive + kTail;
  constexpr int kSettings = 500;
  const float rates[4] = {44100.0f, 48000.0f, 96000.0f, 192000.0f};
  const auto& params = Phaser::info.params;
  for (int rate_index = 0; rate_index < 4; ++rate_index) {
    const float sr = rates[rate_index];
    for (int setting = 0; setting < kSettings; ++setting) {
      const uint64_t base = 0x27A5E100ull ^ (uint64_t(rate_index + 1) << 32) ^
                            uint64_t(setting + 1) * 0x9E3779B97F4A7C15ull;
      const int mode_l = setting % 4;
      const int mode_r = (setting / 4) % 4;
      const LaneSignals left = extreme_signal(kFrames, kActive, mode_l, sr, base ^ 0xA11CEull);
      const LaneSignals right = extreme_signal(kFrames, kActive, mode_r, sr, base ^ 0xB0BULL);
      double input_peak = 0.0;
      for (int i = 0; i < kActive; ++i) {
        input_peak = std::max(input_peak, double(std::fabs(left[0][size_t(i)])));
        input_peak = std::max(input_peak, double(std::fabs(right[0][size_t(i)])));
      }
      REQUIRE(input_peak > 0.0);
      const LaneSignals center_sig = endpoint_param(kFrames, kActive, params[size_t(Phaser::kCenter)].min, params[size_t(Phaser::kCenter)].max, base ^ 0x101ull);
      const LaneSignals feedback_sig = endpoint_param(kFrames, kActive, params[size_t(Phaser::kFeedback)].min, params[size_t(Phaser::kFeedback)].max, base ^ 0x202ull);
      const LaneSignals blend_sig = endpoint_param(kFrames, kActive, params[size_t(Phaser::kBlend)].min, params[size_t(Phaser::kBlend)].max, base ^ 0x303ull);
      const LaneSignals rate_sig = endpoint_param(kFrames, kActive, params[size_t(Phaser::kRate)].min, params[size_t(Phaser::kRate)].max, base ^ 0x404ull);
      const LaneSignals sweep_sig = endpoint_param(kFrames, kActive, params[size_t(Phaser::kSweep)].min, params[size_t(Phaser::kSweep)].max, base ^ 0x505ull);
      const LaneSignals stereo_sig = endpoint_param(kFrames, kActive, params[size_t(Phaser::kStereoPhase)].min, params[size_t(Phaser::kStereoPhase)].max, base ^ 0x606ull);
      const LaneSignals mix_sig = endpoint_param(kFrames, kActive, params[size_t(Phaser::kMix)].min, params[size_t(Phaser::kMix)].max, base ^ 0x707ull);
      Cfg c;
      c.frames = kFrames;
      c.sr = sr;
      c.block = 16;
      c.left = &left;
      c.right = &right;
      c.center_sig = &center_sig;
      c.feedback_sig = &feedback_sig;
      c.blend_sig = &blend_sig;
      c.rate_sig = &rate_sig;
      c.sweep_sig = &sweep_sig;
      c.stereo_sig = &stereo_sig;
      c.mix_sig = &mix_sig;
      const RigResult r = run_phaser(c);
      double peak = 0.0, active_peak = 0.0, tail_peak = 0.0;
      for (int o = 0; o < 2; ++o) {
        const std::vector<float>& x = r.outlets[size_t(o)][0];
        CAPTURE(sr);
        CAPTURE(setting);
        CAPTURE(o);
        const pmo::analyze::ScanResult sc = pmo::analyze::scan_non_finite(x);
        const bool clean = sc.nan_count == 0 && sc.pos_inf_count == 0 && sc.neg_inf_count == 0 &&
                           sc.denormal_count == 0;
        if (!clean) {
          CAPTURE(sc.nan_count);
          CAPTURE(sc.pos_inf_count);
          CAPTURE(sc.neg_inf_count);
          CAPTURE(sc.denormal_count);
          REQUIRE(clean);
        }
        for (int i = 0; i < kFrames; ++i) {
          const float v = x[size_t(i)];
          if (!std::isfinite(v)) continue;
          const double a = double(std::fabs(v));
          peak = std::max(peak, a);
          if (i < kActive) active_peak = std::max(active_peak, a);
          else tail_peak = std::max(tail_peak, a);
        }
      }
      CAPTURE(sr);
      CAPTURE(setting);
      CAPTURE(peak);
      CAPTURE(input_peak);
      CAPTURE(active_peak);
      CAPTURE(tail_peak);
      CHECK(peak <= 8.0 * input_peak);
      CHECK(peak >= 1.0);
      CHECK(tail_peak <= active_peak);
    }
  }
}

TEST_CASE("phaser: Feedback 1 stays stable at every Blend with extreme Center and Sweep and decays after input stops") {
  constexpr int kActive = 2048;
  constexpr int kTail = 8192;
  constexpr int kFrames = kActive + kTail;
  constexpr int kHalf = kTail / 2;
  const float rates[4] = {44100.0f, 48000.0f, 96000.0f, 192000.0f};
  for (float sr : rates) {
    for (float blend : {-1.0f, -0.5f, 0.0f, 0.5f, 1.0f}) {
      const LaneSignals left = extreme_signal(kFrames, kActive, 0, sr, 0x5150ull);
      const LaneSignals right = extreme_signal(kFrames, kActive, 0, sr, 0x6160ull);
      const LaneSignals center_sig = const_lanes(1, kFrames, Phaser::info.params[size_t(Phaser::kCenter)].max);
      const LaneSignals sweep_sig = const_lanes(1, kFrames, Phaser::info.params[size_t(Phaser::kSweep)].max);
      Cfg c;
      c.frames = kFrames;
      c.sr = sr;
      c.block = 16;
      c.feedback = 1.0f;
      c.blend = blend;
      c.rate = 7.0f;
      c.stereo_phase = 0.5f;
      c.mix = 1.0f;
      c.left = &left;
      c.right = &right;
      c.center_sig = &center_sig;
      c.sweep_sig = &sweep_sig;
      const RigResult r = run_phaser(c);
      for (int o = 0; o < 2; ++o) {
        const std::vector<float>& x = r.outlets[size_t(o)][0];
        CAPTURE(sr);
        CAPTURE(blend);
        CAPTURE(o);
        const pmo::analyze::ScanResult sc = pmo::analyze::scan_non_finite(x);
        CAPTURE(sc.nan_count);
        CAPTURE(sc.pos_inf_count);
        CAPTURE(sc.neg_inf_count);
        CAPTURE(sc.denormal_count);
        CHECK(sc.nan_count == 0);
        CHECK(sc.pos_inf_count == 0);
        CHECK(sc.neg_inf_count == 0);
        CHECK(sc.denormal_count == 0);
        double peak = 0.0, early = 0.0, late = 0.0;
        for (int i = 0; i < kFrames; ++i) {
          const float v = x[size_t(i)];
          if (std::isfinite(v)) peak = std::max(peak, double(std::fabs(v)));
          if (i >= kActive && i < kActive + kHalf)
            if (std::isfinite(v)) early = std::max(early, double(std::fabs(v)));
          if (i >= kActive + kHalf)
            if (std::isfinite(v)) late = std::max(late, double(std::fabs(v)));
        }
        CAPTURE(peak);
        CAPTURE(early);
        CAPTURE(late);
        CHECK(peak <= 16.0);
        CHECK(peak >= 1.0);
        CHECK(late <= early);
      }
    }
  }
}

