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
#define PMO_CHORUS_TEST_TAPS 1
#include "chorus/chorus.h"

using namespace pmot::module_checks;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;
using pmo::chorus::Chorus;
using pmo::chorus::ChorusScalar;

namespace {

constexpr float kSr = 48000.0f;
constexpr double kPi = 3.141592653589793;

struct Cfg {
  int lanes = 1;
  int frames = 48000;
  float sr = kSr;
  int block = 16;
  float model = 0.0f;
  float rate = 1.0f;
  float amount = 1.0f;
  float delay_ms = 4.05f;
  float feedback = 0.0f;
  float mix = 1.0f;
  uint64_t seed = 17;
  const LaneSignals* left = nullptr;
  const LaneSignals* right = nullptr;
  const LaneSignals* rate_sig = nullptr;
  const LaneSignals* amount_sig = nullptr;
  const LaneSignals* delay_sig = nullptr;
  const LaneSignals* feedback_sig = nullptr;
  const LaneSignals* mix_sig = nullptr;
};

template <class M = Chorus>
RigResult run_chorus(const Cfg& c) {
  ModuleRig rig = ModuleRig::of<M>(
      RigConfig{.lanes = c.lanes, .block = c.block, .sample_rate = c.sr, .seed = c.seed});
  if (c.left) rig.set_inlet(Chorus::kInLeft, *c.left);
  if (c.right) rig.set_inlet(Chorus::kInRight, *c.right);
  rig.set_param(Chorus::kModel, const_lanes(c.lanes, c.frames, c.model));
  if (c.rate_sig) rig.set_param(Chorus::kRate, *c.rate_sig);
  else rig.set_param(Chorus::kRate, const_lanes(c.lanes, c.frames, c.rate));
  if (c.amount_sig) rig.set_param(Chorus::kAmount, *c.amount_sig);
  else rig.set_param(Chorus::kAmount, const_lanes(c.lanes, c.frames, c.amount));
  if (c.delay_sig) rig.set_param(Chorus::kDelay, *c.delay_sig);
  else rig.set_param(Chorus::kDelay, const_lanes(c.lanes, c.frames, c.delay_ms * 0.001f));
  if (c.feedback_sig) rig.set_param(Chorus::kFeedback, *c.feedback_sig);
  else rig.set_param(Chorus::kFeedback, const_lanes(c.lanes, c.frames, c.feedback));
  if (c.mix_sig) rig.set_param(Chorus::kMix, *c.mix_sig);
  else rig.set_param(Chorus::kMix, const_lanes(c.lanes, c.frames, c.mix));
  return rig.run(c.frames);
}

LaneSignals impulse_train(int lanes, int frames, float sr, double period_ms = 20.0) {
  const int period = int(std::llround(period_ms * double(sr) / 1000.0));
  LaneSignals s(lanes, std::vector<float>(size_t(frames), 0.0f));
  for (int l = 0; l < lanes; ++l)
    for (int i = 0; i < frames; i += period) s[size_t(l)][size_t(i)] = 1.0f;
  return s;
}

struct Echo { int impulse; double delay_ms; double amp; };

std::vector<Echo> measure_echoes(const std::vector<float>& x, float sr, double period_ms) {
  const int period = int(std::llround(period_ms * double(sr) / 1000.0));
  std::vector<Echo> out;
  const int n_imp = int(x.size()) / period;
  for (int k = 0; k < n_imp; ++k) {
    const int base = k * period;
    struct Cand { int idx; double v; };
    std::vector<Cand> cands;
    for (int i = base + 2; i < base + period - 2 && i + 1 < int(x.size()); ++i) {
      const double v = double(x[size_t(i)]);
      if (v < 0.15) continue;
      bool top = true;
      for (int j = i - 3; j <= i + 3; ++j)
        if (j != i && double(x[size_t(j)]) > v) top = false;
      if (top) cands.push_back(Cand{i, v});
    }
    std::sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) { return a.v > b.v; });
    std::vector<Cand> picked;
    for (const Cand& c : cands) {
      bool far = true;
      for (const Cand& p : picked) if (std::abs(c.idx - p.idx) < 30) far = false;
      if (far) picked.push_back(c);
    }
    std::sort(picked.begin(), picked.end(), [](const Cand& a, const Cand& b) { return a.idx < b.idx; });
    for (const Cand& c : picked) {
      const double a = double(x[size_t(c.idx - 1)]), b = double(x[size_t(c.idx)]), cc = double(x[size_t(c.idx + 1)]);
      const double den = a - 2.0 * b + cc;
      const double delta = den != 0.0 ? 0.5 * (a - cc) / den : 0.0;
      const double delay_samp = double(c.idx - base) + delta;
      out.push_back(Echo{k, delay_samp * 1000.0 / double(sr), b});
    }
  }
  return out;
}

LaneSignals modulated_sig(int lanes, int frames, float lo, float hi, double freq, double sr, double phase0 = 0.0) {
  LaneSignals s(lanes, std::vector<float>(size_t(frames)));
  const double mid = 0.5 * (double(lo) + double(hi)), half = 0.5 * (double(hi) - double(lo));
  for (int l = 0; l < lanes; ++l)
    for (int i = 0; i < frames; ++i)
      s[size_t(l)][size_t(i)] = float(mid + half * std::sin(2.0 * kPi * freq * double(i) / double(sr) + phase0 + 0.7 * l));
  return s;
}

LaneSignals full_scale_noise(int lanes, int frames, uint64_t seed) {
  LaneSignals s(lanes, std::vector<float>(size_t(frames)));
  for (int l = 0; l < lanes; ++l) {
    pmot::XorShift r(seed + 7919ull * uint64_t(l + 1));
    for (int i = 0; i < frames; ++i) s[size_t(l)][size_t(i)] = (r.next() & 1) ? 1.0f : -1.0f;
  }
  return s;
}

std::vector<double> rising_crossing_periods_ms(const std::vector<Echo>& echoes, double centre_ms, double period_ms) {
  std::vector<double> times;
  for (size_t i = 0; i + 1 < echoes.size(); ++i) {
    const Echo& a = echoes[i];
    const Echo& b = echoes[i + 1];
    if (b.impulse != a.impulse + 1) continue;
    if (a.delay_ms < centre_ms && b.delay_ms >= centre_ms && b.delay_ms > a.delay_ms) {
      const double frac = (centre_ms - a.delay_ms) / (b.delay_ms - a.delay_ms);
      times.push_back((double(a.impulse) + frac) * period_ms);
    }
  }
  std::vector<double> periods;
  for (size_t i = 1; i < times.size(); ++i) periods.push_back(times[i] - times[i - 1]);
  return periods;
}

double goertzel_amp(const std::vector<float>& x, size_t start, size_t count, double freq, double sr) {
  double re = 0.0, im = 0.0;
  for (size_t i = 0; i < count; ++i) {
    const double ph = -2.0 * kPi * freq * double(start + i) / sr;
    re += double(x[start + i]) * std::cos(ph);
    im += double(x[start + i]) * std::sin(ph);
  }
  return 2.0 * std::sqrt(re * re + im * im) / double(count);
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

bool solve_linear(std::array<std::array<double, 6>, 5> m, std::array<double, 5>& x) {
  for (int col = 0; col < 5; ++col) {
    int piv = col;
    for (int r = col + 1; r < 5; ++r) if (std::fabs(m[size_t(r)][size_t(col)]) > std::fabs(m[size_t(piv)][size_t(col)])) piv = r;
    if (piv != col) std::swap(m[size_t(piv)], m[size_t(col)]);
    const double d = m[size_t(col)][size_t(col)];
    if (std::fabs(d) < 1e-18) return false;
    for (int r = 0; r < 5; ++r) {
      if (r == col) continue;
      const double f = m[size_t(r)][size_t(col)] / d;
      for (int cc = col; cc < 6; ++cc) m[size_t(r)][size_t(cc)] -= f * m[size_t(col)][size_t(cc)];
    }
  }
  for (int i = 0; i < 5; ++i) x[size_t(i)] = m[size_t(i)][5] / m[size_t(i)][size_t(i)];
  return true;
}

struct FitResult { double r_slow = 0.0; double phase_slow = 0.0; double r_fast = 0.0; double phase_fast = 0.0; double centre = 0.0; };

FitResult fit_tap(const std::vector<double>& t, const std::vector<double>& y, double f_slow, double f_fast) {
  std::array<std::array<double, 6>, 5> ata{};
  std::array<double, 5> aty{};
  for (size_t i = 0; i < t.size(); ++i) {
    const double row[5] = {1.0, std::sin(2.0 * kPi * f_slow * t[i]), std::cos(2.0 * kPi * f_slow * t[i]),
                           std::sin(2.0 * kPi * f_fast * t[i]), std::cos(2.0 * kPi * f_fast * t[i])};
    for (int r = 0; r < 5; ++r) {
      aty[size_t(r)] += row[r] * y[i];
      for (int c = 0; c < 5; ++c) ata[size_t(r)][size_t(c)] += row[r] * row[c];
    }
  }
  for (int r = 0; r < 5; ++r) ata[size_t(r)][5] = aty[size_t(r)];
  std::array<double, 5> x{};
  REQUIRE(solve_linear(ata, x));
  FitResult f;
  f.centre = x[0];
  f.r_slow = std::sqrt(x[1] * x[1] + x[2] * x[2]);
  f.phase_slow = std::atan2(x[2], x[1]);
  f.r_fast = std::sqrt(x[3] * x[3] + x[4] * x[4]);
  f.phase_fast = std::atan2(x[4], x[3]);
  return f;
}

std::pair<int, double> peak_near(const std::vector<float>& x, double centre, int radius) {
  const int c = int(std::llround(centre));
  const int lo = std::max(0, c - radius);
  const int hi = std::min(int(x.size()) - 1, c + radius);
  int best = lo;
  double mag = -1.0;
  for (int i = lo; i <= hi; ++i) {
    const double a = std::fabs(double(x[size_t(i)]));
    if (a > mag) {
      mag = a;
      best = i;
    }
  }
  return {best, mag};
}

double norm_deg(double rad) {
  double d = rad * 180.0 / kPi;
  while (d < 0.0) d += 360.0;
  while (d >= 360.0) d -= 360.0;
  return d;
}

double sine_gain_db(double freq, float feedback, float delay_ms, double amp) {
  constexpr int kFrames = 9600;
  LaneSignals in(1, std::vector<float>(size_t(kFrames)));
  for (int i = 0; i < kFrames; ++i) in[0][size_t(i)] = float(amp * std::sin(2.0 * kPi * freq * double(i) / double(kSr)));
  Cfg c;
  c.frames = kFrames;
  c.model = 2.0f;
  c.rate = 1.0f;
  c.amount = 0.0f;
  c.delay_ms = delay_ms;
  c.feedback = feedback;
  c.mix = 0.5f;
  c.left = &in;
  const RigResult r = run_chorus(c);
  const std::vector<float>& x = r.outlets[size_t(Chorus::kLeft)][0];
  const std::span<const float> out_span = std::span<const float>(x).subspan(kFrames / 2);
  const std::span<const float> in_span = std::span<const float>(in[0]).subspan(kFrames / 2);
  const pmo::analyze::Levels out_levels = pmo::analyze::measure_levels(out_span);
  const pmo::analyze::Levels in_levels = pmo::analyze::measure_levels(in_span);
  const double g = out_levels.rms / in_levels.rms;
  CAPTURE(freq);
  CAPTURE(g);
  return 20.0 * std::log10(g);
}

}

TEST_CASE("chorus: ports and Parameters match the ticket") {
  REQUIRE(Chorus::info.inlets.size() == 2);
  CHECK(std::string(Chorus::info.inlets[0].id) == "left");
  CHECK(std::string(Chorus::info.inlets[1].id) == "right");
  REQUIRE(Chorus::info.outlets.size() == 2);
  CHECK(std::string(Chorus::info.outlets[0].id) == "left");
  CHECK(std::string(Chorus::info.outlets[1].id) == "right");
  const auto& p = Chorus::info.params;
  for (const auto& param : p) {
    CHECK(param.def >= param.min);
    CHECK(param.def <= param.max);
  }
  const auto& model = p[size_t(Chorus::kModel)];
  CHECK(model.unit == pmo::Unit::Choice);
  CHECK(int(model.max) == 3);
  REQUIRE(model.options.size() == 4);
  CHECK(std::string(model.options[0]) == "Chorus");
  CHECK(std::string(model.options[1]) == "Ensemble");
  CHECK(std::string(model.options[2]) == "Flanger");
  CHECK(std::string(model.options[3]) == "Vibrato");
  const auto& rate = p[size_t(Chorus::kRate)];
  CHECK(rate.min == 0.0f);
  CHECK(rate.max >= 20.0f);
  CHECK(rate.curve == pmo::Curve::middle(0.8f));
  const auto& amount = p[size_t(Chorus::kAmount)];
  CHECK(amount.min == 0.0f);
  CHECK(amount.max == 1.0f);
  const auto& delay = p[size_t(Chorus::kDelay)];
  CHECK(delay.unit == pmo::Unit::Seconds);
  CHECK(delay.min <= 0.0001f * 1.001f);
  CHECK(delay.max >= 0.008f * 0.999f);
  CHECK(delay.curve == pmo::Curve::logarithmic());
  const auto& fb = p[size_t(Chorus::kFeedback)];
  CHECK(fb.min == -1.0f);
  CHECK(fb.max == 1.0f);
  const auto& mix = p[size_t(Chorus::kMix)];
  CHECK(mix.min == 0.0f);
  CHECK(mix.max == 1.0f);
}

TEST_CASE("chorus: default Parameters keep the LFO moving") {
  constexpr int kFrames = 4 * 48000;
  LaneSignals in = impulse_train(1, kFrames, kSr);
  ModuleRig rig = ModuleRig::of<Chorus>(
      RigConfig{.lanes = 1, .block = 16, .sample_rate = kSr, .seed = 51});
  rig.set_inlet(Chorus::kInLeft, in);
  const RigResult r = rig.run(kFrames);
  const std::vector<Echo> echoes = measure_echoes(r.outlets[size_t(Chorus::kLeft)][0], kSr, 20.0);
  REQUIRE(echoes.size() >= 100);
  double lo = echoes[0].delay_ms, hi = echoes[0].delay_ms;
  for (const Echo& e : echoes) {
    lo = std::min(lo, e.delay_ms);
    hi = std::max(hi, e.delay_ms);
  }
  CAPTURE(lo);
  CAPTURE(hi);
  CHECK(hi - lo > 3.3);
  CHECK(hi - lo < 3.52);
  const std::vector<float>& x = r.outlets[size_t(Chorus::kLeft)][0];
  CHECK(std::fabs(double(x[0]) - 0.5) <= 0.003);
}

TEST_CASE("chorus: Ensemble reaches its maximum range at the largest Delay") {
  constexpr int kFrames = 3 * 48000;
  LaneSignals in = impulse_train(1, kFrames, kSr);
  Cfg c;
  c.frames = kFrames;
  c.model = 1.0f;
  c.rate = 0.75f;
  c.amount = 1.0f;
  c.delay_ms = 8.0f;
  c.feedback = 0.0f;
  c.mix = 1.0f;
  c.left = &in;
  const RigResult r = run_chorus(c);
  const std::vector<Echo> echoes = measure_echoes(r.outlets[size_t(Chorus::kLeft)][0], kSr, 20.0);
  REQUIRE(echoes.size() >= 100);
  double hi = echoes[0].delay_ms;
  for (const Echo& e : echoes) hi = std::max(hi, e.delay_ms);
  CAPTURE(hi);
  CHECK(hi > 11.2);
}

TEST_CASE("chorus: maximum modulation clamps the minimum delay to 0.1 ms") {
  constexpr int kFrames = 16;
  const double d = 0.0001 * 48000.0;
  const double fl = std::floor(d);
  const double f = d - fl;
  const double w0 = -(f * (f - 1.0) * (f - 2.0)) / 6.0;
  const double w1 = ((f + 1.0) * (f - 1.0) * (f - 2.0)) / 2.0;
  const double w2 = -((f + 1.0) * f * (f - 2.0)) / 2.0;
  const double w3 = ((f + 1.0) * f * (f - 1.0)) / 6.0;
  LaneSignals in(1, std::vector<float>(size_t(kFrames), 0.0f));
  in[0][0] = 1.0f;
  Cfg c;
  c.frames = kFrames;
  c.block = kFrames;
  c.model = 0.0f;
  c.rate = 0.0f;
  c.amount = 1.0f;
  c.delay_ms = 0.1f;
  c.feedback = 0.0f;
  c.mix = 1.0f;
  c.left = &in;
  const RigResult r = run_chorus(c);
  const std::vector<float>& x = r.outlets[size_t(Chorus::kLeft)][0];
  const int base = int(fl) + 1;
  CAPTURE(d);
  CAPTURE(w0);
  CAPTURE(w1);
  CAPTURE(w2);
  CAPTURE(w3);
  CHECK(x[size_t(base - 1)] == doctest::Approx(w0).epsilon(1e-5));
  CHECK(x[size_t(base)] == doctest::Approx(w1).epsilon(1e-5));
  CHECK(x[size_t(base + 1)] == doctest::Approx(w2).epsilon(1e-5));
  CHECK(x[size_t(base + 2)] == doctest::Approx(w3).epsilon(1e-5));
}

TEST_CASE("chorus: modulated delay ranges per Model from an impulse train") {
  struct Case { float model; float delay_ms; double lo; double hi; const char* name; int seconds; };
  const Case cases[4] = {
      {0.0f, 4.05f, 0.1, 8.0, "Chorus", 10},
      {1.0f, 4.0f, 192.0 / 48.0 - 176.0 / 48.0, 192.0 / 48.0 + 176.0 / 48.0, "Ensemble", 20},
      {2.0f, 3.55f, 0.1, 7.0, "Flanger", 10},
      {3.0f, 4.05f, 0.1, 8.0, "Vibrato", 10},
  };
  for (const Case& cs : cases) {
    CAPTURE(std::string(cs.name));
    const int frames = cs.seconds * 48000;
    LaneSignals in = impulse_train(1, frames, kSr);
    Cfg c;
    c.frames = frames;
    c.model = cs.model;
    c.rate = cs.model == 1.0f ? 0.75f : 1.0f;
    c.amount = 1.0f;
    c.delay_ms = cs.delay_ms;
    c.feedback = 0.0f;
    c.mix = 1.0f;
    c.left = &in;
    const RigResult r = run_chorus(c);
    const std::vector<Echo> echoes = measure_echoes(r.outlets[size_t(Chorus::kLeft)][0], kSr, 20.0);
    REQUIRE(echoes.size() >= 100);
    double lo = echoes[0].delay_ms, hi = echoes[0].delay_ms;
    for (const Echo& e : echoes) {
      lo = std::min(lo, e.delay_ms);
      hi = std::max(hi, e.delay_ms);
      CHECK(e.delay_ms >= cs.lo - 0.05);
      CHECK(e.delay_ms <= cs.hi + 0.05);
    }
    CAPTURE(lo);
    CAPTURE(hi);
    CAPTURE(cs.lo);
    CAPTURE(cs.hi);
    CHECK(lo <= cs.lo + 0.05 * (cs.hi - cs.lo));
    CHECK(hi >= cs.hi - 0.05 * (cs.hi - cs.lo));
  }
}

TEST_CASE("chorus: single delay follows the triangle LFO formula across a cycle") {
  constexpr int kFrames = 12 * 48000;
  constexpr double kRate = 0.1;
  constexpr double kCentreMs = 4.05;
  LaneSignals in = impulse_train(1, kFrames, kSr);
  Cfg c;
  c.frames = kFrames;
  c.model = 0.0f;
  c.rate = float(kRate);
  c.amount = 1.0f;
  c.delay_ms = float(kCentreMs);
  c.feedback = 0.0f;
  c.mix = 1.0f;
  c.left = &in;
  const RigResult r = run_chorus(c);
  const std::vector<Echo> echoes = measure_echoes(r.outlets[size_t(Chorus::kLeft)][0], kSr, 20.0);
  REQUIRE(echoes.size() >= 500);
  for (const Echo& e : echoes) {
    const double t_in = double(e.impulse) * 0.020;
    double expected = kCentreMs;
    for (int it = 0; it < 4; ++it) {
      const double ph = std::fmod(kRate * (t_in + expected * 0.001), 1.0);
      const double tri = ph < 0.5 ? -1.0 + 4.0 * ph : 3.0 - 4.0 * ph;
      expected = std::min(8.0, std::max(0.1, kCentreMs + tri * 0.975 * kCentreMs));
    }
    CAPTURE(e.impulse);
    CAPTURE(e.delay_ms);
    CAPTURE(expected);
    CHECK(std::fabs(e.delay_ms - expected) <= 0.05);
  }
}

TEST_CASE("chorus: Rate period from echo delays at 0.1, 1 and 5 Hz within 0.5 percent") {
  struct Case { float rate; int seconds; };
  for (const Case& cs : {Case{0.1f, 35}, Case{1.0f, 12}, Case{5.0f, 12}}) {
    CAPTURE(cs.rate);
    const int frames = cs.seconds * 48000;
    LaneSignals in = impulse_train(1, frames, kSr);
    Cfg c;
    c.frames = frames;
    c.model = 0.0f;
    c.rate = cs.rate;
    c.amount = 1.0f;
    c.delay_ms = 4.05f;
    c.left = &in;
    const RigResult r = run_chorus(c);
    const std::vector<Echo> echoes = measure_echoes(r.outlets[size_t(Chorus::kLeft)][0], kSr, 20.0);
    const std::vector<double> periods = rising_crossing_periods_ms(echoes, 4.05, 20.0);
    REQUIRE(periods.size() >= 2);
    double mean = 0.0;
    for (double v : periods) mean += v;
    mean /= double(periods.size());
    const double expected_ms = 1000.0 / double(cs.rate);
    CAPTURE(mean);
    CAPTURE(expected_ms);
    CHECK(std::fabs(mean - expected_ms) / expected_ms <= 0.005);
  }
}

TEST_CASE("chorus: Ensemble taps are 120 degrees apart and the delay range is sample-rate independent") {
  const double kSlowIncrement = 67289.0 / 4294967296.0;
  const double kFastIncrement = 589980.0 / 4294967296.0;
  std::vector<double> ranges_ms;
  for (float sr : {44100.0f, 48000.0f, 96000.0f}) {
    CAPTURE(sr);
    const double rate = 0.75;
    const int frames = int(8.0 * double(sr));
    const int period = int(std::llround(0.010 * double(sr)));
    Chorus mod;
    mod.prepare(pmo::Setup{sr, 1});
    mod.reset(pmo::m4::all());
    alignas(16) pmo::f4 in_left[1] = {pmo::f4(0.0f)};
    alignas(16) pmo::f4 in_right[1] = {pmo::f4(0.0f)};
    alignas(16) pmo::f4 pars[6][1];
    alignas(16) pmo::f4 out_left[1];
    alignas(16) pmo::f4 out_right[1];
    for (int p = 0; p < 6; ++p) pars[p][0] = pmo::f4(0.0f);
    pars[Chorus::kModel][0] = pmo::f4(1.0f);
    pars[Chorus::kRate][0] = pmo::f4(float(rate));
    pars[Chorus::kAmount][0] = pmo::f4(1.0f);
    pars[Chorus::kDelay][0] = pmo::f4(0.004f);
    pars[Chorus::kMix][0] = pmo::f4(1.0f);
    const pmo::f4* ins[2] = {in_left, in_right};
    const pmo::f4* par_ptrs[6] = {pars[0], pars[1], pars[2], pars[3], pars[4], pars[5]};
    pmo::f4* outs[2] = {out_left, out_right};
    bool connected[2] = {true, true};
    pmo::LaneBits steady[6] = {};
    pmo::Rng rngs[4];
    for (int l = 0; l < 4; ++l) rngs[l].seed(17, 0, uint32_t(l));
    pmo::Transport transport;
    pmo::GroupSignals sig;
    sig.frames = 1;
    sig.inlets = ins;
    sig.connected = connected;
    sig.params = par_ptrs;
    sig.steady = steady;
    sig.outlets = outs;
    sig.rngs = rngs;
    sig.transport = &transport;
    sig.data = nullptr;
    std::array<std::vector<float>, 3> tap_out;
    for (int t = 0; t < 3; ++t) tap_out[size_t(t)].reserve(size_t(frames));
    for (int i = 0; i < frames; ++i) {
      const float impulse = (i % period == 0) ? 1.0f : 0.0f;
      in_left[0] = pmo::f4(impulse);
      in_right[0] = pmo::f4(impulse);
      mod.process(pmo::GroupIo(sig, 0));
      for (int t = 0; t < 3; ++t) tap_out[size_t(t)].push_back(mod.tap_sample_for_test(t));
    }
    std::array<std::vector<double>, 3> tap_times;
    std::array<std::vector<double>, 3> tap_delays;
    for (int t = 0; t < 3; ++t) {
      for (int base = 0; base + period <= frames; base += period) {
        int best = -1;
        double mag = 0.0;
        for (int i = base + 2; i < base + period - 2; ++i) {
          const double v = std::fabs(double(tap_out[size_t(t)][size_t(i)]));
          if (v > mag) { mag = v; best = i; }
        }
        if (best < 0 || mag < 0.15) continue;
        const double a = double(tap_out[size_t(t)][size_t(best - 1)]);
        const double b = double(tap_out[size_t(t)][size_t(best)]);
        const double cc = double(tap_out[size_t(t)][size_t(best + 1)]);
        const double den = a - 2.0 * b + cc;
        const double delta = den != 0.0 ? 0.5 * (a - cc) / den : 0.0;
        const double delay_ms = (double(best - base) + delta) * 1000.0 / double(sr);
        tap_times[size_t(t)].push_back(double(base) / double(sr) + delay_ms * 0.001);
        tap_delays[size_t(t)].push_back(delay_ms);
      }
      REQUIRE(tap_delays[size_t(t)].size() >= 300);
    }
    const double f_fast = rate * kFastIncrement / kSlowIncrement;
    FitResult fits[3];
    for (int t = 0; t < 3; ++t)
      fits[t] = fit_tap(tap_times[size_t(t)], tap_delays[size_t(t)], rate, f_fast);
    const double d1 = norm_deg(fits[1].phase_slow - fits[0].phase_slow);
    const double d2 = norm_deg(fits[2].phase_slow - fits[0].phase_slow);
    CAPTURE(d1);
    CAPTURE(d2);
    CHECK(std::fabs(d1 - 120.0) <= 2.0);
    CHECK(std::fabs(d2 - 240.0) <= 2.0);
    const double df1 = norm_deg(fits[1].phase_fast - fits[0].phase_fast);
    const double df2 = norm_deg(fits[2].phase_fast - fits[0].phase_fast);
    CAPTURE(df1);
    CAPTURE(df2);
    CHECK(std::fabs(df1 - 120.0) <= 2.0);
    CHECK(std::fabs(df2 - 240.0) <= 2.0);
    const auto angle_error = [](double deg) {
      const double d = norm_deg(deg);
      return std::min(d, 360.0 - d);
    };
    CAPTURE(fits[0].phase_slow);
    CAPTURE(fits[0].phase_fast);
    CHECK(angle_error(fits[0].phase_slow) <= 2.0);
    CHECK(angle_error(fits[0].phase_fast) <= 2.0);
    CAPTURE(fits[0].r_slow);
    CAPTURE(fits[0].r_fast);
    const double slow_dev_ms = 160.0 / 48.0;
    const double fast_dev_ms = 16.0 / 48.0;
    CHECK(std::fabs(fits[0].r_slow - slow_dev_ms) <= 0.02 * slow_dev_ms);
    CHECK(std::fabs(fits[0].r_fast - fast_dev_ms) <= 0.02 * fast_dev_ms);
    const double range = 2.0 * (fits[0].r_slow + fits[0].r_fast);
    CAPTURE(range);
    ranges_ms.push_back(range);
    CHECK(std::fabs(fits[0].centre - 4.0) <= 0.05);
  }
  const double spread = (*std::max_element(ranges_ms.begin(), ranges_ms.end()) -
                         *std::min_element(ranges_ms.begin(), ranges_ms.end())) / ranges_ms[0];
  CAPTURE(spread);
  CHECK(spread <= 0.02);
}

TEST_CASE("chorus: Ensemble keeps the Plaits cross-channel third tap and sums three taps at 0.33") {
  constexpr int kFrames = 960;
  LaneSignals left(1, std::vector<float>(size_t(kFrames), 0.0f));
  LaneSignals right(1, std::vector<float>(size_t(kFrames), 0.0f));
  right[0][0] = 1.0f;
  Cfg c;
  c.frames = kFrames;
  c.model = 1.0f;
  c.rate = 0.5f;
  c.amount = 0.0f;
  c.delay_ms = 4.0f;
  c.mix = 1.0f;
  c.left = &left;
  c.right = &right;
  const RigResult r = run_chorus(c);
  const auto left_peak = peak_near(r.outlets[size_t(Chorus::kLeft)][0], 4.0 * 48.0 + 1.0, 12);
  const auto right_peak = peak_near(r.outlets[size_t(Chorus::kRight)][0], 4.0 * 48.0 + 1.0, 12);
  CAPTURE(left_peak.first);
  CAPTURE(left_peak.second);
  CAPTURE(right_peak.first);
  CAPTURE(right_peak.second);
  CHECK(std::fabs(left_peak.second - 0.33) <= 0.01);
  CHECK(std::fabs(right_peak.second - 0.66) <= 0.01);
}

TEST_CASE("chorus: Ensemble 1 kHz sine has exact-sine delay and far sidebands below -80 dB") {
  constexpr int kFrames = 3 * 48000;
  std::vector<float> input(static_cast<size_t>(kFrames));
  for (int i = 0; i < kFrames; ++i)
    input[size_t(i)] = float(std::sin(2.0 * kPi * 1000.0 * double(i) / double(kSr)));
  Chorus mod;
  mod.prepare(pmo::Setup{kSr, 1});
  mod.reset(pmo::m4::all());
  alignas(16) pmo::f4 in_left[1];
  alignas(16) pmo::f4 in_right[1];
  alignas(16) pmo::f4 pars[6][1];
  alignas(16) pmo::f4 out_left[1];
  alignas(16) pmo::f4 out_right[1];
  for (int p = 0; p < 6; ++p) pars[p][0] = pmo::f4(0.0f);
  pars[Chorus::kModel][0] = pmo::f4(1.0f);
  pars[Chorus::kRate][0] = pmo::f4(0.75f);
  pars[Chorus::kAmount][0] = pmo::f4(1.0f);
  pars[Chorus::kDelay][0] = pmo::f4(0.004f);
  pars[Chorus::kMix][0] = pmo::f4(1.0f);
  const pmo::f4* ins[2] = {in_left, in_right};
  const pmo::f4* par_ptrs[6] = {pars[0], pars[1], pars[2], pars[3], pars[4], pars[5]};
  pmo::f4* outs[2] = {out_left, out_right};
  bool connected[2] = {true, true};
  pmo::LaneBits steady[6] = {};
  pmo::Rng rngs[4];
  for (int l = 0; l < 4; ++l) rngs[l].seed(17, 0, uint32_t(l));
  pmo::Transport transport;
  pmo::GroupSignals sig;
  sig.frames = 1;
  sig.inlets = ins;
  sig.connected = connected;
  sig.params = par_ptrs;
  sig.steady = steady;
  sig.outlets = outs;
  sig.rngs = rngs;
  sig.transport = &transport;
  sig.data = nullptr;
  std::vector<float> actual(static_cast<size_t>(kFrames));
  std::vector<float> reference(static_cast<size_t>(kFrames));
  std::vector<float> actual_out(static_cast<size_t>(kFrames));
  std::vector<float> reference_out(static_cast<size_t>(kFrames));
  const float sr = kSr;
  const float sr_t = sr;
  const float inv_sr = 1.0f / sr;
  const float centre = 0.004f * sr_t;
  const float max_ens = 0.0115f * sr_t;
  const float slow_dev = 0.0033333333f * sr_t;
  const float fast_dev = 0.0003333333f * sr_t;
  const float inc = 0.75f * inv_sr;
  const float kTwoPi = float(kPi * 2.0);
  const float k120 = pmo::chorus::kSin120;
  float phase = 0.0f;
  float fast = 0.0f;
  auto read_tap = [&](int n, float tap) {
    const float fl = std::floor(tap);
    const float f = tap - fl;
    const float w0 = -(f * (f - 1.0f) * (f - 2.0f)) * (1.0f / 6.0f);
    const float w1 = ((f + 1.0f) * (f - 1.0f) * (f - 2.0f)) * 0.5f;
    const float w2 = -((f + 1.0f) * f * (f - 2.0f)) * 0.5f;
    const float w3 = ((f + 1.0f) * f * (f - 1.0f)) * (1.0f / 6.0f);
    auto sample_at = [&](int off) {
      const int idx = n - 1 - (int(fl) + off);
      return idx >= 0 && idx < kFrames ? input[size_t(idx)] : 0.0f;
    };
    return ((sample_at(-1) * w0 + sample_at(0) * w1) + sample_at(1) * w2) +
           sample_at(2) * w3;
  };
  for (int n = 0; n < kFrames; ++n) {
    in_left[0] = pmo::f4(input[size_t(n)]);
    in_right[0] = pmo::f4(input[size_t(n)]);
    mod.process(pmo::GroupIo(sig, 0));
    actual[size_t(n)] = mod.tap_sample_for_test(0);
    actual_out[size_t(n)] = out_left[0][0];
    const float s_slow = pmo::math::sin(kTwoPi * phase);
    const float c_slow = pmo::math::cos(kTwoPi * phase);
    const float s_fast = pmo::math::sin(kTwoPi * fast);
    const float c_fast = pmo::math::cos(kTwoPi * fast);
    const float sin_slow[3] = {s_slow, -0.5f * s_slow + k120 * c_slow,
                               -0.5f * s_slow - k120 * c_slow};
    const float sin_fast[3] = {s_fast, -0.5f * s_fast + k120 * c_fast,
                               -0.5f * s_fast - k120 * c_fast};
    float taps[3];
    for (int t = 0; t < 3; ++t) {
      float tap = centre + sin_slow[t] * slow_dev + sin_fast[t] * fast_dev;
      tap = std::min(max_ens, std::max(2.0f, tap));
      taps[t] = read_tap(n, tap);
    }
    reference[size_t(n)] = taps[0];
    reference_out[size_t(n)] = (taps[0] + taps[1] + taps[2]) * 0.33f;
    phase = phase + inc;
    phase = phase >= 1.0f ? phase - 1.0f : phase;
    fast = fast + inc * pmo::chorus::kFastRatio;
    fast = fast >= 1.0f ? fast - 1.0f : fast;
  }
  const int start = 48000;
  const int seg_start = start + 32;
  const int seg_len = 65536;
  const double omega = 2.0 * kPi * 1000.0 / double(kSr);
  double prev_error = 0.0;
  bool have_prev = false;
  double max_jump = 0.0;
  for (int n = seg_start; n < seg_start + seg_len; ++n) {
    std::complex<double> ba(0.0, 0.0), br(0.0, 0.0);
    for (int k = -24; k < 24; ++k) {
      const int idx = n + k;
      const double ph = -omega * double(idx);
      const std::complex<double> rot(std::cos(ph), std::sin(ph));
      ba += double(actual[size_t(idx)]) * rot;
      br += double(reference[size_t(idx)]) * rot;
    }
    double dphase = std::arg(ba) - std::arg(br);
    while (dphase > kPi) dphase -= 2.0 * kPi;
    while (dphase < -kPi) dphase += 2.0 * kPi;
    const double delay_error = -dphase / omega;
    if (have_prev) max_jump = std::max(max_jump, std::fabs(delay_error - prev_error));
    prev_error = delay_error;
    have_prev = true;
  }
  std::vector<double> re_a(static_cast<size_t>(seg_len), 0.0), im_a(static_cast<size_t>(seg_len), 0.0);
  std::vector<double> re_r(static_cast<size_t>(seg_len), 0.0), im_r(static_cast<size_t>(seg_len), 0.0);
  for (int i = 0; i < seg_len; ++i) {
    const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * double(i) / double(seg_len - 1));
    re_a[size_t(i)] = double(actual_out[size_t(seg_start + i)]) * w;
    re_r[size_t(i)] =
        double(actual_out[size_t(seg_start + i)] - reference_out[size_t(seg_start + i)]) * w;
  }
  fft_inplace(re_a, im_a);
  fft_inplace(re_r, im_r);
  const double bin_hz = double(kSr) / double(seg_len);
  auto mag = [&](const std::vector<double>& re, const std::vector<double>& im, int b) {
    return std::sqrt(re[size_t(b)] * re[size_t(b)] + im[size_t(b)] * im[size_t(b)]);
  };
  const int main_bin = int(std::llround(1000.0 / bin_hz));
  double main_mag = 0.0;
  for (int b = main_bin - 4; b <= main_bin + 4; ++b) main_mag = std::max(main_mag, mag(re_a, im_a, b));
  double far_mag = 0.0;
  for (int b = 1; b < seg_len / 2; ++b) {
    const double f = double(b) * bin_hz;
    if (std::fabs(f - 1000.0) > 20.0) far_mag = std::max(far_mag, mag(re_r, im_r, b));
  }
  const double far_db = far_mag > 0.0 ? 20.0 * std::log10(far_mag / main_mag) : -300.0;
  std::printf("ENSEMBLE delay_error_jump_samples=%.6f far_sideband_db=%.2f\n", max_jump, far_db);
  CHECK(max_jump < 0.01);
  CHECK(far_db <= -80.0);
}

TEST_CASE("chorus: Vibrato pitch deviation follows the delay slope and has no carrier above -60 dB") {
  constexpr int kFrames = 4 * 48000;
  constexpr double kFreq = 1000.0;
  constexpr double kRate = 1.0;
  constexpr double kCentreMs = 4.05;
  constexpr double kDevMs = 1.5;
  const float amount = float(kDevMs / (0.975 * kCentreMs));
  LaneSignals in(1, std::vector<float>(size_t(kFrames)));
  for (int i = 0; i < kFrames; ++i) in[0][size_t(i)] = float(std::sin(2.0 * kPi * kFreq * double(i) / double(kSr)));
  Cfg c;
  c.frames = kFrames;
  c.model = 3.0f;
  c.rate = float(kRate);
  c.amount = amount;
  c.delay_ms = float(kCentreMs);
  c.mix = 1.0f;
  c.left = &in;
  const RigResult r = run_chorus(c);
  const std::vector<float>& x = r.outlets[size_t(Chorus::kLeft)][0];
  const pmo::analyze::Levels levels =
      pmo::analyze::measure_levels(std::span<const float>(x).subspan(48000));
  CAPTURE(levels.rms);
  CHECK(levels.rms > 0.1);
  const double carrier = goertzel_amp(x, 48000, size_t(kFrames - 48000), kFreq, double(kSr));
  CAPTURE(carrier);
  CHECK(20.0 * std::log10(carrier) < -60.0);
  double band_max = 0.0;
  for (double f = 900.0; f <= 1100.0; f += 0.25) band_max = std::max(band_max, goertzel_amp(x, 48000, size_t(kFrames - 48000), f, double(kSr)));
  CAPTURE(band_max);
  CHECK(band_max > 0.01);
  const double slope_hz = kFreq * 4.0 * (kDevMs * 0.001) * kRate;
  double sum_rise = 0.0, sum_fall = 0.0;
  int n_rise = 0, n_fall = 0;
  int prev_cross = -1;
  double prev_t = 0.0;
  for (int i = 48000; i + 1 < kFrames; ++i) {
    if (x[size_t(i)] == 0.0f) continue;
    const bool up = x[size_t(i)] < 0.0f && x[size_t(i + 1)] >= 0.0f;
    if (!up) continue;
    const double frac = double(-x[size_t(i)]) / (double(x[size_t(i + 1)]) - double(x[size_t(i)]));
    const double t = (double(i) + frac) / double(kSr);
    const double boundary = std::round(2.0 * t * kRate) / (2.0 * kRate);
    if (prev_cross >= 0 && std::fabs(t - boundary) >= 0.006 && std::fabs(prev_t - boundary) >= 0.006) {
      const double inst = 1.0 / (t - prev_t);
      const double ph = std::fmod(t * kRate, 1.0);
      const double expected_dev = ph < 0.5 ? -slope_hz : slope_hz;
      CAPTURE(t);
      CAPTURE(inst);
      CHECK(std::fabs(inst - (kFreq + expected_dev)) <= 0.25 * slope_hz + 0.5);
      if (expected_dev < 0.0) { sum_rise += inst; ++n_rise; }
      else { sum_fall += inst; ++n_fall; }
    }
    prev_cross = i;
    prev_t = t;
  }
  REQUIRE(n_rise > 100);
  REQUIRE(n_fall > 100);
  CHECK(std::fabs(sum_rise / double(n_rise) - (kFreq - slope_hz)) <= 0.2 * slope_hz);
  CHECK(std::fabs(sum_fall / double(n_fall) - (kFreq + slope_hz)) <= 0.2 * slope_hz);
}

TEST_CASE("chorus: Flanger feedback comb peaks at multiples and odd multiples of 1 over delay") {
  const float delay_ms = 2.0f;
  const double base = 1000.0 / double(delay_ms);
  struct Sign { float fb; bool odd; };
  for (const Sign& s : {Sign{1.0f, false}, Sign{-1.0f, true}}) {
    CAPTURE(s.fb);
    for (int k = 0; k < 6; ++k) {
      const double expected = s.odd ? (2.0 * double(k) + 1.0) * 0.5 * base : double(k + 1) * base;
      if (expected > 4000.0) continue;
      double best_freq = expected, best_gain = -1e9;
      for (double f = expected * 0.95; f <= expected * 1.05; f += expected * 0.0025) {
        const double g = sine_gain_db(f, s.fb, delay_ms, 0.1);
        if (g > best_gain) { best_gain = g; best_freq = f; }
      }
      CAPTURE(expected);
      CAPTURE(best_freq);
      CHECK(std::fabs(best_freq - expected) / expected <= 0.02);
      const double trough = s.odd ? expected + 0.5 * base : expected + 0.5 * base;
      const double trough_gain = sine_gain_db(trough, s.fb, delay_ms, 0.1);
      CAPTURE(best_gain);
      CAPTURE(trough_gain);
      CHECK(best_gain >= trough_gain + 10.0);
    }
  }
}

TEST_CASE("chorus: uncabled Right copies Left and Amount 0 Mix 0 passes the input bit for bit") {
  constexpr int kFrames = 48000;
  LaneSignals in(1, std::vector<float>(size_t(kFrames)));
  for (int i = 0; i < kFrames; ++i) in[0][size_t(i)] = float(0.7 * std::sin(2.0 * kPi * 440.0 * double(i) / double(kSr)) + 0.2 * std::sin(2.0 * kPi * 1234.0 * double(i) / double(kSr)));
  Cfg c;
  c.frames = kFrames;
  c.left = &in;
  c.amount = 0.5f;
  c.mix = 0.5f;
  const RigResult r = run_chorus(c);
  require_bit_exact(r.outlets[size_t(Chorus::kRight)], r.outlets[size_t(Chorus::kLeft)]);
  Cfg d = c;
  d.amount = 0.0f;
  d.mix = 0.0f;
  LaneSignals right(1, std::vector<float>(size_t(kFrames)));
  for (int i = 0; i < kFrames; ++i) right[0][size_t(i)] = float(0.6 * std::cos(2.0 * kPi * 330.0 * double(i) / double(kSr)));
  d.right = &right;
  const RigResult passthrough = run_chorus(d);
  require_bit_exact(passthrough.outlets[size_t(Chorus::kLeft)], in);
  require_bit_exact(passthrough.outlets[size_t(Chorus::kRight)], right);
}

TEST_CASE("chorus: block sizes 1, 4, 16 and 64 are bit-identical") {
  constexpr int kFrames = 8192;
  LaneSignals in = sine_lanes(2, kFrames, 440.0, double(kSr), 0.8);
  LaneSignals rate_sig(2, std::vector<float>(size_t(kFrames)));
  LaneSignals amount_sig(2, std::vector<float>(size_t(kFrames)));
  for (int l = 0; l < 2; ++l)
    for (int i = 0; i < kFrames; ++i) {
      rate_sig[size_t(l)][size_t(i)] = float(0.8 + 0.7 * std::sin(2.0 * kPi * 2.0 * i / kFrames + l));
      amount_sig[size_t(l)][size_t(i)] = float(0.6 + 0.3 * std::sin(2.0 * kPi * 3.0 * i / kFrames));
    }
  auto run_at = [&](auto tag, int block, float model) {
    using M = decltype(tag);
    Cfg c;
    c.lanes = 2;
    c.frames = kFrames;
    c.block = block;
    c.model = model;
    c.rate_sig = &rate_sig;
    c.amount_sig = &amount_sig;
    c.delay_ms = 3.0f;
    c.feedback = model == 2.0f ? 0.4f : 0.0f;
    c.mix = 0.6f;
    c.left = &in;
    return run_chorus<M>(c);
  };
  for (float model : {0.0f, 1.0f, 2.0f, 3.0f}) {
    CAPTURE(model);
    const RigResult ref = run_at(Chorus{}, 1, model);
    for (int block : {4, 16, 64}) {
      CAPTURE(block);
      const RigResult r = run_at(Chorus{}, block, model);
      require_bit_exact(r.outlets[size_t(Chorus::kLeft)], ref.outlets[size_t(Chorus::kLeft)]);
      require_bit_exact(r.outlets[size_t(Chorus::kRight)], ref.outlets[size_t(Chorus::kRight)]);
    }
    const RigResult scalar = run_at(ChorusScalar{}, 16, model);
    const RigResult simd = run_at(Chorus{}, 16, model);
    require_bit_exact(scalar.outlets[size_t(Chorus::kLeft)], simd.outlets[size_t(Chorus::kLeft)]);
    require_bit_exact(scalar.outlets[size_t(Chorus::kRight)], simd.outlets[size_t(Chorus::kRight)]);
  }
}

TEST_CASE("chorus: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  constexpr int kFrames = 8192;
  const float model_cycle[4] = {0.0f, 1.0f, 2.0f, 3.0f};
  for (int lanes : {1, 4, 5, 16}) {
    for (int mc = 0; mc < 4; ++mc) {
      CAPTURE(lanes);
      CAPTURE(mc);
      std::vector<float> models(static_cast<size_t>(lanes)), amounts(static_cast<size_t>(lanes)), delays(static_cast<size_t>(lanes)), fbs(static_cast<size_t>(lanes));
      LaneSignals left(lanes, std::vector<float>(size_t(kFrames)));
      LaneSignals right(lanes, std::vector<float>(size_t(kFrames)));
      for (int l = 0; l < lanes; ++l) {
        models[size_t(l)] = model_cycle[(l + mc) % 4];
        amounts[size_t(l)] = 0.2f + 0.2f * float((l + mc) % 4);
        delays[size_t(l)] = 0.002f + 0.001f * float((l * 2 + mc) % 4);
        fbs[size_t(l)] = -0.5f + 0.25f * float((l + mc) % 5);
        for (int i = 0; i < kFrames; ++i) {
          left[size_t(l)][size_t(i)] = float(0.8 * std::sin(2.0 * kPi * (220.0 + 110.0 * l) * i / double(kSr) + 0.3 * l));
          right[size_t(l)][size_t(i)] = float(0.8 * std::cos(2.0 * kPi * (330.0 + 90.0 * l) * i / double(kSr)));
        }
      }
      auto rig_of = [&](auto tag) {
        using M = decltype(tag);
        ModuleRig rig = ModuleRig::of<M>(RigConfig{.lanes = lanes, .block = 16, .sample_rate = kSr, .seed = 29});
        rig.set_inlet(Chorus::kInLeft, left);
        rig.set_inlet(Chorus::kInRight, right);
        rig.set_param(Chorus::kModel, const_per_lane(models, kFrames));
        rig.set_param(Chorus::kRate, const_per_lane(std::vector<float>(size_t(lanes), 1.7f), kFrames));
        rig.set_param(Chorus::kAmount, const_per_lane(amounts, kFrames));
        rig.set_param(Chorus::kDelay, const_per_lane(delays, kFrames));
        rig.set_param(Chorus::kFeedback, const_per_lane(fbs, kFrames));
        rig.set_param(Chorus::kMix, const_per_lane(std::vector<float>(size_t(lanes), 0.65f), kFrames));
        return rig.run(kFrames);
      };
      const RigResult a = rig_of(ChorusScalar{});
      const RigResult b = rig_of(Chorus{});
      require_bit_exact(a.outlets[size_t(Chorus::kLeft)], b.outlets[size_t(Chorus::kLeft)]);
      require_bit_exact(a.outlets[size_t(Chorus::kRight)], b.outlets[size_t(Chorus::kRight)]);
    }
  }
}

TEST_CASE("chorus: 60 s stability per Model at extremes with full-scale noise and audio-rate modulation") {
  constexpr int kFrames = 60 * 48000;
  const LaneSignals in = full_scale_noise(1, kFrames, 4242);
  const LaneSignals rate_sig = modulated_sig(1, kFrames, 0.0f, 20.0f, 997.0, double(kSr));
  const LaneSignals amount_sig = modulated_sig(1, kFrames, 0.0f, 1.0f, 1103.0, double(kSr));
  const LaneSignals delay_sig = modulated_sig(1, kFrames, 0.0001f, 0.008f, 1201.0, double(kSr));
  const LaneSignals fb_sig = modulated_sig(1, kFrames, -1.0f, 1.0f, 1303.0, double(kSr));
  const LaneSignals mix_sig = modulated_sig(1, kFrames, 0.0f, 1.0f, 1409.0, double(kSr), 1.0);
  const auto& params = Chorus::info.params;
  for (float model : {0.0f, 1.0f, 2.0f, 3.0f}) {
    CAPTURE(model);
    {
      Cfg c;
      c.frames = kFrames;
      c.model = model;
      c.left = &in;
      c.rate_sig = &rate_sig;
      c.amount_sig = &amount_sig;
      c.delay_sig = &delay_sig;
      c.feedback_sig = &fb_sig;
      c.mix_sig = &mix_sig;
      const RigResult r = run_chorus(c);
      CHECK(require_stable(r, 4.0) <= 4.0);
    }
    {
      Cfg c;
      c.frames = kFrames;
      c.model = model;
      c.rate = params[size_t(Chorus::kRate)].min;
      c.amount = params[size_t(Chorus::kAmount)].min;
      c.delay_ms = params[size_t(Chorus::kDelay)].min * 1000.0f;
      c.feedback = params[size_t(Chorus::kFeedback)].min;
      c.mix = params[size_t(Chorus::kMix)].min;
      c.left = &in;
      const RigResult r = run_chorus(c);
      CHECK(require_stable(r, 4.0) <= 4.0);
    }
    {
      Cfg c;
      c.frames = kFrames;
      c.model = model;
      c.rate = params[size_t(Chorus::kRate)].max;
      c.amount = params[size_t(Chorus::kAmount)].max;
      c.delay_ms = params[size_t(Chorus::kDelay)].max * 1000.0f;
      c.feedback = params[size_t(Chorus::kFeedback)].max;
      c.mix = params[size_t(Chorus::kMix)].max;
      c.left = &in;
      const RigResult r = run_chorus(c);
      CHECK(require_stable(r, 4.0) <= 4.0);
    }
  }
}

TEST_CASE("chorus: CPU bench at 48 kHz, block 16, 1 Lane is within 2 percent of one core") {
  constexpr int kFrames = 48000;
  for (float model : {0.0f, 1.0f, 2.0f, 3.0f}) {
    CAPTURE(model);
    LaneSignals in = sine_lanes(1, kFrames, 440.0, double(kSr), 0.8);
    ModuleRig rig = ModuleRig::of<Chorus>(RigConfig{.lanes = 1, .block = 16, .sample_rate = kSr, .seed = 41});
    rig.set_inlet(Chorus::kInLeft, in);
    rig.set_inlet(Chorus::kInRight, in);
    rig.set_param(Chorus::kModel, const_lanes(1, kFrames, model));
    rig.set_param(Chorus::kRate, const_lanes(1, kFrames, 0.7f));
    rig.set_param(Chorus::kAmount, const_lanes(1, kFrames, 0.8f));
    rig.set_param(Chorus::kDelay, const_lanes(1, kFrames, 0.004f));
    rig.set_param(Chorus::kFeedback, const_lanes(1, kFrames, model == 2.0f ? 0.5f : 0.0f));
    rig.set_param(Chorus::kMix, const_lanes(1, kFrames, 0.5f));
    const double ns = rig.bench(1.0);
    std::printf("BENCH chorus ns_per_lane_second=%.1f percent_one_core=%.5f\n", ns, percent_of_one_core(ns));
    CHECK(std::isfinite(ns));
    CHECK(ns > 0.0);
#ifndef PMO_MODULE_CHECKS_SANITIZED
    CHECK(percent_of_one_core(ns) <= 2.0);
#endif
  }
}

TEST_CASE("chorus: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical (shared)") {
  check_reset_one_lane_leaves_others_bit_identical<Chorus>();
}
