// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/analyze/measure.h>
#include <pmo/rng.h>
#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "analog_osc/analog_osc.h"
#include "module_checks.h"
#include "support/bits.h"
#include "support/synth.h"

using namespace pmot::module_checks;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;
using pmo::analog_osc::AnalogOsc;
using pmo::analog_osc::AnalogOscScalar;

namespace {

constexpr double kPi = 3.141592653589793;

double note_for_freq(double hz) { return 69.0 + 12.0 * std::log2(hz / 440.0); }
double freq_for_note(double note) { return 440.0 * std::pow(2.0, (note - 69.0) / 12.0); }

template <class F>
LaneSignals make_signals(int lanes, int frames, F fn) {
  LaneSignals s(static_cast<size_t>(lanes), std::vector<float>(static_cast<size_t>(frames)));
  for (int l = 0; l < lanes; ++l)
    for (int i = 0; i < frames; ++i) s[size_t(l)][size_t(i)] = float(fn(l, i));
  return s;
}

struct Cfg {
  int lanes = 1;
  int frames = 48000;
  float sr = 48000.0f;
  int block = 16;
  uint64_t seed = 42;
  float coarse = 0.0f;
  float fine = 0.0f;
  float shape = 0.0f;
  float pw = 0.5f;
  float fm_amount = 1.0f;
  float unison = 0.0f;
  float detune = 10.0f;
  std::optional<LaneSignals> pitch;
  std::optional<LaneSignals> fm;
  std::optional<LaneSignals> pm;
  std::optional<LaneSignals> sync;
  std::optional<LaneSignals> reset;
  std::optional<LaneSignals> shape_sig;
  std::optional<LaneSignals> pw_sig;
  std::optional<LaneSignals> fm_amount_sig;
};

int rounded_frames(int frames, int block) { return (frames + block - 1) / block * block; }

template <class M = AnalogOsc>
RigResult run_osc(const Cfg& c) {
  const int frames = rounded_frames(c.frames, c.block);
  ModuleRig rig = ModuleRig::of<M>(
      RigConfig{.lanes = c.lanes, .block = c.block, .sample_rate = c.sr, .seed = c.seed});
  auto param_or = [&](int p, float v, const std::optional<LaneSignals>& sig) {
    if (sig)
      rig.set_param(p, *sig);
    else
      rig.set_param(p, const_lanes(c.lanes, frames, v));
  };
  param_or(AnalogOsc::kCoarse, c.coarse, std::nullopt);
  param_or(AnalogOsc::kFine, c.fine, std::nullopt);
  param_or(AnalogOsc::kShape, c.shape, c.shape_sig);
  param_or(AnalogOsc::kPulseWidth, c.pw, c.pw_sig);
  param_or(AnalogOsc::kFmAmount, c.fm_amount, c.fm_amount_sig);
  param_or(AnalogOsc::kUnison, c.unison, std::nullopt);
  param_or(AnalogOsc::kDetune, c.detune, std::nullopt);
  if (c.pitch) rig.set_inlet(AnalogOsc::kPitch, *c.pitch);
  if (c.fm) rig.set_inlet(AnalogOsc::kFm, *c.fm);
  if (c.pm) rig.set_inlet(AnalogOsc::kPm, *c.pm);
  if (c.sync) rig.set_inlet(AnalogOsc::kSync, *c.sync);
  if (c.reset) rig.set_inlet(AnalogOsc::kReset, *c.reset);
  return rig.run(frames);
}

LaneSignals const_note(int lanes, int frames, double note) {
  return const_lanes(lanes, frames, float(note));
}

LaneSignals sine_sig(int lanes, int frames, double hz, double sr, double amp, double phase0 = 0.0) {
  return make_signals(lanes, frames, [&](int l, int i) {
    return amp * std::sin(2.0 * kPi * hz * double(i) / sr + phase0 + 0.37 * double(l));
  });
}

LaneSignals phase_ramp(int lanes, int frames, double hz, double sr) {
  return make_signals(lanes, frames, [&](int, int i) {
    const double p = double(i) * hz / sr;
    return p - std::floor(p);
  });
}

double naive_shape(double p, double pw, double shape) {
  const double tri = p < pw ? p / pw : 1.0 - (p - pw) / (1.0 - pw);
  const double sq = p < pw ? 1.0 : 0.0;
  if (shape <= 0.5) {
    const double a = 2.0 * shape;
    return (1.0 - a) * p + a * tri;
  }
  const double b = 2.0 * shape - 1.0;
  return (1.0 - b) * tri + b * sq;
}

double cubic_step_residual(double x) {
  const double ax = std::fabs(x);
  if (ax >= 2.0) return 0.0;
  const double inner =
      -0.5 + (2.0 / 3.0) * ax - (1.0 / 3.0) * ax * ax * ax + 0.125 * ax * ax * ax * ax;
  const double t = 2.0 - ax;
  const double outer = -(t * t * t * t) / 24.0;
  const double pos = ax < 1.0 ? inner : outer;
  return x < 0.0 ? -pos : pos;
}

double cubic_step_integral(double x) {
  const double ax = std::fabs(x);
  if (ax >= 2.0) return 0.0;
  if (ax >= 1.0) {
    const double t = 2.0 - ax;
    return t * t * t * t * t / 120.0;
  }
  return 7.0 / 30.0 - 0.5 * ax + (1.0 / 3.0) * ax * ax - (1.0 / 12.0) * ax * ax * ax * ax +
         (1.0 / 40.0) * std::pow(ax, 5);
}

double bessel_j(int order, double x) {
  double term = 1.0;
  for (int k = 1; k <= order; ++k) term *= x / (2.0 * double(k));
  double sum = term;
  for (int k = 1; k < 60; ++k) {
    term *= -(x * x) / (4.0 * double(k) * double(k + order));
    sum += term;
  }
  return sum;
}

double peak_level_near(const std::vector<pmo::analyze::Peak>& peaks, double hz, double tol_cents) {
  double best = -1.0e9;
  for (const auto& p : peaks)
    if (std::fabs(pmot::cents(p.freq_hz, hz)) <= tol_cents) best = std::max(best, p.level_db);
  return best;
}

void check_shape_at(double shape, double pw, double hz) {
  Cfg c;
  c.frames = 48000;
  c.shape = float(shape);
  c.pw = float(pw);
  c.pitch = const_note(1, c.frames, note_for_freq(hz));
  const RigResult r = run_osc(c);
  const std::vector<float>& out = r.outlets[size_t(AnalogOsc::kOut)][0];
  const std::vector<float>& ph = r.outlets[size_t(AnalogOsc::kPhase)][0];
  const double fcyc = hz / c.sr;
  int checked = 0;
  for (int i = 0; i < c.frames; ++i) {
    const double p = double(ph[size_t(i)]);
    const double d0 = std::min(p, 1.0 - p);
    if (d0 < 3.0 * fcyc || std::fabs(p - pw) < 3.0 * fcyc) continue;
    const double want = 2.0 * naive_shape(p, pw, shape) - 1.0;
    CAPTURE(shape);
    CAPTURE(i);
    CHECK(std::fabs(double(out[size_t(i)]) - want) <= 1e-4);
    ++checked;
  }
  CHECK(checked > 1000);
}

}

TEST_CASE("analog_osc: ports and Parameters match the ticket") {
  REQUIRE(AnalogOsc::info.inlets.size() == 5);
  CHECK(std::string(AnalogOsc::info.inlets[size_t(AnalogOsc::kPitch)].id) == "pitch");
  CHECK(std::string(AnalogOsc::info.inlets[size_t(AnalogOsc::kFm)].id) == "fm");
  CHECK(std::string(AnalogOsc::info.inlets[size_t(AnalogOsc::kPm)].id) == "pm");
  CHECK(std::string(AnalogOsc::info.inlets[size_t(AnalogOsc::kSync)].id) == "sync");
  CHECK(std::string(AnalogOsc::info.inlets[size_t(AnalogOsc::kReset)].id) == "reset");
  REQUIRE(AnalogOsc::info.outlets.size() == 2);
  CHECK(std::string(AnalogOsc::info.outlets[size_t(AnalogOsc::kOut)].id) == "out");
  CHECK(std::string(AnalogOsc::info.outlets[size_t(AnalogOsc::kPhase)].id) == "phase");
  const auto& params = AnalogOsc::info.params;
  CHECK(params[size_t(AnalogOsc::kCoarse)].unit == pmo::Unit::Semitones);
  CHECK(params[size_t(AnalogOsc::kCoarse)].min <= 16.0f);
  CHECK(params[size_t(AnalogOsc::kCoarse)].max >= 108.0f);
  CHECK(params[size_t(AnalogOsc::kFine)].min == -100.0f);
  CHECK(params[size_t(AnalogOsc::kFine)].max == 100.0f);
  CHECK(params[size_t(AnalogOsc::kShape)].min == 0.0f);
  CHECK(params[size_t(AnalogOsc::kShape)].max == 1.0f);
  CHECK(params[size_t(AnalogOsc::kPulseWidth)].min == 0.0f);
  CHECK(params[size_t(AnalogOsc::kPulseWidth)].max == 1.0f);
  CHECK(params[size_t(AnalogOsc::kPulseWidth)].def == 0.5f);
  CHECK(params[size_t(AnalogOsc::kFmAmount)].min == 0.0f);
  CHECK(params[size_t(AnalogOsc::kFmAmount)].max >= 2.0f);
  CHECK(params[size_t(AnalogOsc::kFmAmount)].def == 1.0f);
  const auto& uni = params[size_t(AnalogOsc::kUnison)];
  CHECK(uni.unit == pmo::Unit::Choice);
  CHECK(uni.min == 0.0f);
  CHECK(int(uni.max) == 6);
  REQUIRE(uni.options.size() == 7);
  CHECK(std::string(uni.options[0]) == "1");
  CHECK(std::string(uni.options[6]) == "7");
  CHECK(params[size_t(AnalogOsc::kDetune)].min >= 0.0f);
  CHECK(params[size_t(AnalogOsc::kDetune)].max >= 100.0f);
}

TEST_CASE("analog_osc: pitch within 0.5 cent for notes 16 to 108 at 44.1, 48 and 96 kHz") {
  for (float sr : {44100.0f, 48000.0f, 96000.0f}) {
    for (int note = 16; note <= 108; note += 4) {
      const double hz = freq_for_note(double(note));
      const double seconds = hz < 100.0 ? 4.0 : (hz < 1000.0 ? 2.0 : 1.0);
      Cfg c;
      c.sr = sr;
      c.frames = rounded_frames(int(seconds * double(sr)), c.block);
      c.pitch = const_note(1, c.frames, double(note));
      const RigResult r = run_osc(c);
      const auto f0 = pmo::analyze::estimate_f0(r.outlets[size_t(AnalogOsc::kOut)][0], double(sr));
      CAPTURE(sr);
      CAPTURE(note);
      CAPTURE(hz);
      REQUIRE(f0.valid);
      CAPTURE(f0.hz);
      CHECK(std::fabs(pmot::cents(f0.hz, hz)) <= 0.5);
    }
  }
}

TEST_CASE("analog_osc: the same note gives the same Hz at every sample rate via Coarse alone") {
  for (float sr : {44100.0f, 48000.0f, 96000.0f}) {
    Cfg c;
    c.sr = sr;
    c.frames = 48000;
    c.coarse = 69.0f;
    const RigResult r = run_osc(c);
    const auto f0 = pmo::analyze::estimate_f0(r.outlets[size_t(AnalogOsc::kOut)][0], double(sr));
    REQUIRE(f0.valid);
    CHECK(std::fabs(pmot::cents(f0.hz, 440.0)) <= 0.5);
  }
}

TEST_CASE("analog_osc: alias levels for saw at Shape 0 and square at Pulse Width 0.5") {
  const std::pair<double, double> cases[3] = {{2003.0, -30.0}, {4997.0, -26.0}, {10007.0, -20.0}};
  for (const auto& [hz, limit] : cases) {
    for (double shape : {0.0, 1.0}) {
      Cfg c;
      c.frames = 96000;
      c.shape = float(shape);
      c.pw = 0.5f;
      c.pitch = const_note(1, c.frames, note_for_freq(hz));
      const RigResult r = run_osc(c);
      const std::vector<float>& x = r.outlets[size_t(AnalogOsc::kOut)][0];
      const double a = pmo::analyze::alias_level_db(x, 48000.0, hz);
      std::vector<float> naive(x.size());
      for (size_t i = 0; i < x.size(); ++i) {
        const double p = 0.37 + double(i) * hz / 48000.0;
        const double frac = p - std::floor(p);
        naive[i] = float(shape == 0.0 ? 2.0 * frac - 1.0 : (frac < 0.5 ? 1.0 : -1.0));
      }
      const double an = pmo::analyze::alias_level_db(naive, 48000.0, hz);
      CAPTURE(hz);
      CAPTURE(shape);
      CAPTURE(a);
      CAPTURE(an);
      MESSAGE("alias hz=", hz, " shape=", shape, " osc=", a, " naive=", an);
      CHECK(std::isfinite(a));
      CHECK(a <= limit);
      CHECK(a <= an - 15.0);
    }
  }
}

TEST_CASE("analog_osc: Fine shifts pitch by hundredths of a semitone") {
  for (float fine : {-100.0f, 100.0f}) {
    Cfg c;
    c.frames = 48000;
    c.coarse = 69.0f;
    c.fine = fine;
    const RigResult r = run_osc(c);
    const auto f0 = pmo::analyze::estimate_f0(r.outlets[size_t(AnalogOsc::kOut)][0], 48000.0);
    REQUIRE(f0.valid);
    const double want = 440.0 * std::pow(2.0, double(fine) * 0.01 / 12.0);
    CAPTURE(fine);
    CAPTURE(f0.hz);
    CAPTURE(want);
    CHECK(std::fabs(pmot::cents(f0.hz, want)) <= 0.5);
  }
  {
    Cfg c;
    c.frames = 48000;
    c.fine = 100.0f;
    c.pitch = const_note(1, c.frames, note_for_freq(440.0));
    const RigResult r = run_osc(c);
    const auto f0 = pmo::analyze::estimate_f0(r.outlets[size_t(AnalogOsc::kOut)][0], 48000.0);
    REQUIRE(f0.valid);
    const double want = 440.0 * std::pow(2.0, 1.0 / 12.0);
    CAPTURE(f0.hz);
    CAPTURE(want);
    CHECK(std::fabs(pmot::cents(f0.hz, want)) <= 0.5);
  }
}

TEST_CASE("analog_osc: Shape morphs saw to triangle to square as defined from the Phase Outlet") {
  check_shape_at(0.0, 0.5, 100.0);
  check_shape_at(0.25, 0.3, 100.0);
  check_shape_at(0.48, 0.3, 100.0);
  check_shape_at(0.5, 0.3, 100.0);
  check_shape_at(0.75, 0.4, 100.0);
  check_shape_at(1.0, 0.4, 100.0);
}

TEST_CASE("analog_osc: band-limited edges match the integrated cubic B-spline") {
  {
    Cfg c;
    c.frames = 48000;
    c.shape = 0.0f;
    c.pw = 0.5f;
    c.pitch = const_note(1, c.frames, note_for_freq(100.0));
    const RigResult r = run_osc(c);
    const std::vector<float>& x = r.outlets[size_t(AnalogOsc::kOut)][0];
    const std::vector<float>& ph = r.outlets[size_t(AnalogOsc::kPhase)][0];
    const double f = 100.0 / 48000.0;
    int checked = 0;
    for (int i = 0; i < c.frames; ++i) {
      const double p = double(ph[size_t(i)]);
      const double off = p < 0.5 ? p / f : -(1.0 - p) / f;
      if (std::fabs(off) >= 1.5) continue;
      const double want = (2.0 * p - 1.0) - 2.0 * cubic_step_residual(off);
      CAPTURE(i);
      CAPTURE(off);
      CAPTURE(want);
      CHECK(std::fabs(double(x[size_t(i)]) - want) <= 1e-4);
      ++checked;
    }
    CHECK(checked > 100);
  }
  {
    Cfg c;
    c.frames = 96000;
    c.shape = 0.0f;
    c.pw = 0.5f;
    c.fm_amount = 2.0f;
    c.fm = const_lanes(1, c.frames, -1.0f);
    c.pitch = const_note(1, c.frames, note_for_freq(100.0));
    const RigResult r = run_osc(c);
    const std::vector<float>& x = r.outlets[size_t(AnalogOsc::kOut)][0];
    const std::vector<float>& ph = r.outlets[size_t(AnalogOsc::kPhase)][0];
    const double f = 100.0 / 48000.0;
    int checked = 0;
    for (int i = 0; i < c.frames; ++i) {
      const double p = double(ph[size_t(i)]);
      const double off = p > 0.5 ? (1.0 - p) / f : -p / f;
      if (std::fabs(off) >= 1.5) continue;
      const double want = (2.0 * p - 1.0) + 2.0 * cubic_step_residual(off);
      CAPTURE(i);
      CAPTURE(off);
      CAPTURE(want);
      CHECK(std::fabs(double(x[size_t(i)]) - want) <= 1e-4);
      ++checked;
    }
    CHECK(checked > 100);
  }
  {
    Cfg c;
    c.frames = 48000;
    c.shape = 0.5f;
    c.pw = 0.5f;
    c.pitch = const_note(1, c.frames, note_for_freq(100.0));
    const RigResult r = run_osc(c);
    const std::vector<float>& x = r.outlets[size_t(AnalogOsc::kOut)][0];
    const std::vector<float>& ph = r.outlets[size_t(AnalogOsc::kPhase)][0];
    const double f = 100.0 / 48000.0;
    int checked = 0;
    for (int i = 0; i < c.frames; ++i) {
      const double p = double(ph[size_t(i)]);
      double want = NAN;
      if (p < 0.5) {
        const double off_wrap = p / f;
        const double off_pw = -(0.5 - p) / f;
        if (std::fabs(off_wrap) < 1.2)
          want = 2.0 * naive_shape(p, 0.5, 0.5) - 1.0 + 8.0 * f * cubic_step_integral(off_wrap);
        else if (std::fabs(off_pw) < 1.2)
          want = 2.0 * naive_shape(p, 0.5, 0.5) - 1.0 - 8.0 * f * cubic_step_integral(off_pw);
      } else {
        const double off_pw = (p - 0.5) / f;
        const double off_wrap = -(1.0 - p) / f;
        if (std::fabs(off_pw) < 1.2)
          want = 2.0 * naive_shape(p, 0.5, 0.5) - 1.0 - 8.0 * f * cubic_step_integral(off_pw);
        else if (std::fabs(off_wrap) < 1.2)
          want = 2.0 * naive_shape(p, 0.5, 0.5) - 1.0 + 8.0 * f * cubic_step_integral(off_wrap);
      }
      if (!std::isfinite(want)) continue;
      CAPTURE(i);
      CAPTURE(p);
      CAPTURE(want);
      CHECK(std::fabs(double(x[size_t(i)]) - want) <= 1e-4);
      ++checked;
    }
    CHECK(checked > 100);
  }
}

TEST_CASE("analog_osc: triangle and backward-running saw alias are below naive") {
  {
    Cfg c;
    c.frames = 96000;
    c.shape = 0.5f;
    c.pw = 0.5f;
    c.pitch = const_note(1, c.frames, note_for_freq(4997.0));
    const RigResult r = run_osc(c);
    const std::vector<float>& x = r.outlets[size_t(AnalogOsc::kOut)][0];
    const double a = pmo::analyze::alias_level_db(x, 48000.0, 4997.0);
    std::vector<float> naive(x.size());
    for (size_t i = 0; i < x.size(); ++i) {
      const double p = 0.37 + double(i) * 4997.0 / 48000.0;
      const double frac = p - std::floor(p);
      naive[i] = float(2.0 * naive_shape(frac, 0.5, 0.5) - 1.0);
    }
    const double an = pmo::analyze::alias_level_db(naive, 48000.0, 4997.0);
    CAPTURE(a);
    CAPTURE(an);
    CHECK(a <= an - 15.0);
  }
  {
    Cfg c;
    c.frames = 96000;
    c.shape = 0.0f;
    c.pw = 0.5f;
    c.fm_amount = 2.0f;
    c.fm = const_lanes(1, c.frames, -1.0f);
    c.pitch = const_note(1, c.frames, note_for_freq(2003.0));
    const RigResult r = run_osc(c);
    const std::vector<float>& x = r.outlets[size_t(AnalogOsc::kOut)][0];
    const double a = pmo::analyze::alias_level_db(x, 48000.0, 2003.0);
    CAPTURE(a);
    CHECK(std::isfinite(a));
    CHECK(a <= -30.0);
  }
}

TEST_CASE("analog_osc: Pulse Width 0.25 gives a 25 percent duty cycle at 100 Hz") {
  Cfg c;
  c.frames = 96000;
  c.shape = 1.0f;
  c.pw = 0.25f;
  c.pitch = const_note(1, c.frames, note_for_freq(100.0));
  const RigResult r = run_osc(c);
  const std::vector<float>& x = r.outlets[size_t(AnalogOsc::kOut)][0];
  long pos = 0;
  for (size_t i = 4800; i < x.size(); ++i)
    if (x[i] > 0.0f) ++pos;
  const double duty = double(pos) / double(x.size() - 4800);
  CAPTURE(duty);
  CHECK(std::fabs(duty - 0.25) <= 0.005);
}

TEST_CASE("analog_osc: Phase Outlet is a 0 to 1 ramp at f0") {
  Cfg c;
  c.frames = 48000;
  c.pitch = const_note(1, c.frames, note_for_freq(440.0));
  const RigResult r = run_osc(c);
  const std::vector<float>& ph = r.outlets[size_t(AnalogOsc::kPhase)][0];
  for (float p : ph) {
    CHECK(p >= 0.0f);
    CHECK(p < 1.0f);
  }
  const double inc = 440.0 / 48000.0;
  double worst = 0.0;
  for (size_t i = 1; i < ph.size(); ++i) {
    double d = double(ph[i]) - double(ph[i - 1]);
    if (d < 0.0) d += 1.0;
    worst = std::max(worst, std::fabs(d - inc));
  }
  CHECK(worst <= 1e-6);
}

TEST_CASE("analog_osc: hard sync through Phase makes the slave run at the master frequency") {
  for (double master : {110.0, 440.0, 1000.0, 2003.0}) {
    for (double ratio : {1.5, 3.7, 5.0}) {
      const double slave = master * ratio;
      Cfg c;
      c.frames = 48000;
      c.pitch = const_note(1, c.frames, note_for_freq(slave));
      c.sync = phase_ramp(1, c.frames, master, 48000.0);
      const RigResult r = run_osc(c);
      CAPTURE(master);
      CAPTURE(ratio);
      if (ratio == 5.0) {
        const LaneSignals& master_sig = c.sync.value();
        const std::vector<float>& slave_phase = r.outlets[size_t(AnalogOsc::kPhase)][0];
        const double fcyc = slave / 48000.0;
        int checked = 0;
        double worst = 0.0;
        for (int i = 1; i < c.frames; ++i) {
          const double now = double(master_sig[0][size_t(i)]);
          const double prev = double(master_sig[0][size_t(i - 1)]);
          if (!(now < prev)) continue;
          const double inc = now - prev + 1.0;
          if (!(inc > 0.0 && inc <= 0.25001)) continue;
          const double want = fcyc * (now / inc);
          double err = std::fabs(double(slave_phase[size_t(i)]) - want);
          err = std::min(err, std::fabs(err - 1.0));
          worst = std::max(worst, err);
          ++checked;
        }
        REQUIRE(checked > 50);
        CAPTURE(worst);
        CHECK(worst <= 5e-4);
      }
      const auto f0 = pmo::analyze::estimate_f0(r.outlets[size_t(AnalogOsc::kOut)][0], 48000.0);
      REQUIRE(f0.valid);
      CAPTURE(f0.hz);
      const double target = ratio == 5.0 ? slave : master;
      CHECK(std::fabs(pmot::cents(f0.hz, target)) <= 0.5);
    }
  }
}

TEST_CASE("analog_osc: sync reset time is recovered from the Phase ramp wrap") {
  constexpr int kFrames = 24000;
  Cfg c;
  c.frames = kFrames;
  c.pitch = const_note(1, kFrames, note_for_freq(3691.0));
  c.sync = phase_ramp(1, kFrames, 997.0, 48000.0);
  const RigResult r = run_osc(c);
  const LaneSignals master = c.sync.value();
  const std::vector<float>& slave_phase = r.outlets[size_t(AnalogOsc::kPhase)][0];
  const double fcyc = 3691.0 / 48000.0;
  int checked = 0;
  double worst = 0.0;
  for (int i = 1; i < kFrames - 1; ++i) {
    const double now = double(master[0][size_t(i)]);
    const double prev = double(master[0][size_t(i - 1)]);
    if (!(now < prev)) continue;
    const double inc = now - prev + 1.0;
    if (!(inc > 0.0 && inc <= 0.25001)) continue;
    const double u = now / inc;
    const double want = fcyc * u;
    double err = std::fabs(double(slave_phase[size_t(i)]) - want);
    err = std::min(err, std::fabs(err - 1.0));
    worst = std::max(worst, err);
    ++checked;
  }
  REQUIRE(checked > 100);
  CAPTURE(worst);
  CHECK(worst <= 5e-4);
}

TEST_CASE("analog_osc: sync alias at master about 1 kHz and slave 3.7 kHz is at most -33.4 dB") {
  for (double master : {110.0, 997.0}) {
    Cfg c;
    c.frames = 96000;
    c.pitch = const_note(1, c.frames, note_for_freq(master * 3.7));
    c.sync = phase_ramp(1, c.frames, master, 48000.0);
    const RigResult r = run_osc(c);
    const double a =
        pmo::analyze::alias_level_db(r.outlets[size_t(AnalogOsc::kOut)][0], 48000.0, master);
    CAPTURE(master);
    CAPTURE(a);
    MESSAGE("sync master=", master, " alias=", a);
    CHECK(std::isfinite(a));
    CHECK(a <= -33.4);
  }
}

TEST_CASE("analog_osc: sync alias at master 997 Hz with slave ratio 10.1 is at most -31 dB") {
  Cfg c;
  c.frames = 96000;
  c.pitch = const_note(1, c.frames, note_for_freq(997.0 * 10.1));
  c.sync = phase_ramp(1, c.frames, 997.0, 48000.0);
  const RigResult r = run_osc(c);
  const double a =
      pmo::analyze::alias_level_db(r.outlets[size_t(AnalogOsc::kOut)][0], 48000.0, 997.0);
  CAPTURE(a);
  MESSAGE("sync alias master=997 ratio=10.1 alias=", a);
  CHECK(std::isfinite(a));
  CHECK(a <= -31.0);
}

TEST_CASE("analog_osc: any other Sync signal acts as a rising edge at sample resolution") {
  constexpr int kFrames = 96000;
  LaneSignals gate = make_signals(1, kFrames, [](int, int i) {
    const double p = double(i) * 440.0 / 48000.0;
    return (p - std::floor(p)) < 0.5 ? 1.0 : 0.0;
  });
  Cfg c;
  c.frames = kFrames;
  c.pitch = const_note(1, kFrames, note_for_freq(2000.0));
  c.sync = gate;
  const RigResult r = run_osc(c);
  const auto f0 = pmo::analyze::estimate_f0(r.outlets[size_t(AnalogOsc::kOut)][0], 48000.0);
  REQUIRE(f0.valid);
  CHECK(std::fabs(pmot::cents(f0.hz, 440.0)) <= 0.5);
  const std::vector<float>& ph = r.outlets[size_t(AnalogOsc::kPhase)][0];
  int edges = 0;
  for (int i = 1; i < kFrames && edges < 5; ++i) {
    if (gate[0][size_t(i)] > 0.5f && gate[0][size_t(i - 1)] <= 0.5f) {
      CAPTURE(i);
      CHECK(ph[size_t(i)] == 0.0f);
      ++edges;
    }
  }
  REQUIRE(edges == 5);
}

TEST_CASE("analog_osc: through-zero FM is linear, runs backwards and keeps the carrier pitch") {
  Cfg c;
  c.frames = 96000;
  c.fm_amount = 2.0f;
  c.pitch = const_note(1, c.frames, note_for_freq(440.0));
  c.fm = sine_sig(1, c.frames, 440.0, 48000.0, 1.0);
  const RigResult r = run_osc(c);
  require_stable(r, 1.5);
  const std::vector<float>& ph = r.outlets[size_t(AnalogOsc::kPhase)][0];
  int run = 0;
  int best = 0;
  for (size_t i = 1; i < ph.size(); ++i) {
    if (ph[i] < ph[i - 1]) {
      ++run;
      best = std::max(best, run);
    } else {
      run = 0;
    }
  }
  CAPTURE(best);
  CHECK(best >= 10);
  const auto f0 = pmo::analyze::estimate_f0(r.outlets[size_t(AnalogOsc::kOut)][0], 48000.0);
  REQUIRE(f0.valid);
  CAPTURE(f0.hz);
  CHECK(std::fabs(pmot::cents(f0.hz, 440.0)) <= 0.5);
  Cfg base_c = c;
  base_c.fm_amount = 0.0f;
  const RigResult base = run_osc(base_c);
  const std::vector<float>& ph0 = base.outlets[size_t(AnalogOsc::kPhase)][0];
  const LaneSignals& fm_sig = *c.fm;
  auto phase_step = [](const std::vector<float>& ph, int i) {
    double d = double(ph[size_t(i + 1)]) - double(ph[size_t(i)]);
    if (d > 0.5) d -= 1.0;
    if (d < -0.5) d += 1.0;
    return d;
  };
  for (int i = 100; i < 400; i += 7) {
    const double d = phase_step(ph, i);
    const double d_base = phase_step(ph0, i);
    const double want = d_base * (1.0 + double(fm_sig[0][size_t(i)]) * 2.0);
    CAPTURE(i);
    CAPTURE(d);
    CAPTURE(want);
    CHECK(std::fabs(d - want) <= 2e-5);
  }
}

TEST_CASE("analog_osc: PM adds phase in radians and gives 900 and 1100 Hz sidebands") {
  Cfg c;
  c.frames = 96000;
  c.shape = 0.5f;
  c.pitch = const_note(1, c.frames, note_for_freq(1000.0));
  c.pm = sine_sig(1, c.frames, 100.0, 48000.0, 1.0);
  const RigResult r = run_osc(c);
  pmo::analyze::PeakOptions opt;
  opt.min_level_db = -80.0;
  opt.max_peaks = 64;
  const auto peaks = pmo::analyze::find_peaks(r.outlets[size_t(AnalogOsc::kOut)][0], 48000.0, opt);
  CHECK(pmot::has_freq(peaks, 900.0, 25.0));
  CHECK(pmot::has_freq(peaks, 1100.0, 25.0));
  const double l900 = peak_level_near(peaks, 900.0, 25.0);
  const double l1000 = peak_level_near(peaks, 1000.0, 25.0);
  const double l1100 = peak_level_near(peaks, 1100.0, 25.0);
  const double expected = 20.0 * std::log10(std::fabs(bessel_j(1, 1.0) / bessel_j(0, 1.0)));
  CAPTURE(l900);
  CAPTURE(l1000);
  CAPTURE(l1100);
  CAPTURE(expected);
  CHECK(std::fabs((l900 - l1000) - expected) <= 0.5);
  CHECK(std::fabs((l1100 - l1000) - expected) <= 0.5);
}

TEST_CASE("analog_osc: Unison 7 at Detune 20 cents gives seven peaks at the detuned frequencies") {
  constexpr int kFrames = 480000;
  Cfg c;
  c.frames = kFrames;
  c.unison = 6.0f;
  c.detune = 20.0f;
  c.pitch = const_note(1, kFrames, note_for_freq(2000.0));
  const RigResult r = run_osc(c);
  pmo::analyze::PeakOptions opt;
  opt.min_level_db = -40.0;
  opt.max_peaks = 64;
  const auto peaks = pmo::analyze::find_peaks(r.outlets[size_t(AnalogOsc::kOut)][0], 48000.0, opt);
  for (double cents_off : {-20.0, -13.333333, -6.666667, 0.0, 6.666667, 13.333333, 20.0}) {
    const double want = 2000.0 * std::pow(2.0, cents_off / 1200.0);
    CAPTURE(cents_off);
    CAPTURE(want);
    CHECK(pmot::has_freq(peaks, want, 0.5));
  }
}

TEST_CASE("analog_osc: RMS level at Unison 1, 3 and 7 is equal within 1 dB") {
  double db[3] = {0.0, 0.0, 0.0};
  const float unisons[3] = {0.0f, 2.0f, 6.0f};
  for (int k = 0; k < 3; ++k) {
    Cfg c;
    c.frames = 192000;
    c.unison = unisons[k];
    c.detune = 50.0f;
    c.pitch = const_note(1, c.frames, note_for_freq(1000.0));
    const RigResult r = run_osc(c);
    const double rms = pmo::analyze::measure_levels(r.outlets[size_t(AnalogOsc::kOut)][0]).rms;
    db[k] = 20.0 * std::log10(rms);
    CAPTURE(db[k]);
  }
  CHECK(std::fabs(db[1] - db[0]) <= 1.0);
  CHECK(std::fabs(db[2] - db[0]) <= 1.0);
}

TEST_CASE("analog_osc: each Unison copy start phase comes from io.rng") {
  Cfg c;
  c.frames = 48000;
  c.unison = 6.0f;
  c.lanes = 2;
  c.pitch = const_note(2, c.frames, note_for_freq(1000.0));
  c.seed = 1234;
  const RigResult a = run_osc(c);
  const RigResult b = run_osc(c);
  require_bit_exact(a.outlets[size_t(AnalogOsc::kOut)], b.outlets[size_t(AnalogOsc::kOut)]);
  Cfg other = c;
  other.seed = 98765;
  const RigResult d = run_osc(other);
  long differ = 0;
  for (size_t i = 0; i < a.outlets[size_t(AnalogOsc::kOut)][0].size(); ++i)
    if (!pmot::same(a.outlets[size_t(AnalogOsc::kOut)][0][i], d.outlets[size_t(AnalogOsc::kOut)][0][i]))
      ++differ;
  CHECK(differ > 10000);
  long lane_differ = 0;
  for (size_t i = 0; i < a.outlets[size_t(AnalogOsc::kOut)][0].size(); ++i)
    if (!pmot::same(a.outlets[size_t(AnalogOsc::kOut)][0][i], a.outlets[size_t(AnalogOsc::kOut)][1][i]))
      ++lane_differ;
  CHECK(lane_differ > 10000);
}

TEST_CASE("analog_osc: each Unison copy starts at its own io.rng draw") {
  constexpr int kFrames = 64;
  Cfg base;
  base.frames = kFrames;
  base.coarse = -48.0f;
  base.fm_amount = 0.0f;
  base.shape = 0.0f;
  base.pw = 0.5f;
  base.detune = 0.0f;
  base.seed = 1234;
  std::vector<double> first(7, 0.0);
  for (int n = 0; n < 7; ++n) {
    Cfg c = base;
    c.unison = float(n);
    const RigResult r = run_osc(c);
    first[size_t(n)] = double(r.outlets[size_t(AnalogOsc::kOut)][0][0]);
  }
  pmo::Rng rng;
  rng.seed(base.seed, 0, 0);
  for (int c = 0; c < 7; ++c) {
    const double audio = c == 0
                             ? first[0]
                             : std::sqrt(double(c + 1)) * first[size_t(c)] -
                                   std::sqrt(double(c)) * first[size_t(c - 1)];
    const double phase = double(rng.uniform());
    const double want = 2.0 * phase - 1.0;
    CAPTURE(c);
    CAPTURE(audio);
    CAPTURE(want);
    CHECK(std::fabs(audio - want) <= 1e-4);
  }
}

TEST_CASE("analog_osc: a rising edge at Reset restarts the phase at zero in that sample") {
  constexpr int kFrames = 48000;
  LaneSignals reset = make_signals(1, kFrames, [](int, int i) { return (i >= 10000 && i < 10010) ? 1.0 : 0.0; });
  Cfg c;
  c.frames = kFrames;
  c.pitch = const_note(1, kFrames, note_for_freq(440.0));
  c.reset = reset;
  const RigResult r = run_osc(c);
  const std::vector<float>& ph = r.outlets[size_t(AnalogOsc::kPhase)][0];
  CHECK(ph[10000] == 0.0f);
  CHECK(ph[9999] != 0.0f);
  CHECK(r.outlets[size_t(AnalogOsc::kOut)][0][10000] == -1.0f);
  CHECK(ph[10001] > ph[10000]);
}

TEST_CASE("analog_osc: output is bit-identical at block sizes 1, 4, 16 and 64") {
  constexpr int kFrames = 48000;
  LaneSignals pitch = make_signals(2, kFrames, [](int l, int) { return l == 0 ? 69.0 : 72.0; });
  LaneSignals fm = sine_sig(2, kFrames, 100.0, 48000.0, 0.5);
  LaneSignals pm = sine_sig(2, kFrames, 30.0, 48000.0, 0.3);
  LaneSignals sync = phase_ramp(2, kFrames, 440.0, 48000.0);
  LaneSignals reset = make_signals(2, kFrames, [](int l, int i) {
    const int at = 10000 + l * 5000;
    return (i >= at && i < at + 5) ? 1.0 : 0.0;
  });
  LaneSignals shape_sig = make_signals(2, kFrames, [](int, int i) {
    return 0.5 + 0.5 * std::sin(2.0 * kPi * double(i) / double(kFrames));
  });
  LaneSignals pw_sig = make_signals(2, kFrames, [](int, int i) {
    return 0.5 + 0.3 * std::sin(2.0 * kPi * 3.0 * double(i) / double(kFrames));
  });
  auto run_at = [&](int block) {
    Cfg c;
    c.lanes = 2;
    c.frames = kFrames;
    c.block = block;
    c.unison = 2.0f;
    c.detune = 15.0f;
    c.fm_amount = 1.5f;
    c.pitch = pitch;
    c.fm = fm;
    c.pm = pm;
    c.sync = sync;
    c.reset = reset;
    c.shape_sig = shape_sig;
    c.pw_sig = pw_sig;
    return run_osc(c);
  };
  const RigResult ref = run_at(16);
  for (int block : {1, 4, 64}) {
    CAPTURE(block);
    const RigResult r = run_at(block);
    require_bit_exact(ref.outlets[size_t(AnalogOsc::kOut)], r.outlets[size_t(AnalogOsc::kOut)]);
    require_bit_exact(ref.outlets[size_t(AnalogOsc::kPhase)], r.outlets[size_t(AnalogOsc::kPhase)]);
  }
}

TEST_CASE("analog_osc: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  constexpr int kFrames = 8192;
  const float shapes[5] = {0.0f, 0.5f, 1.0f, 0.25f, 0.75f};
  const float pws[5] = {0.5f, 0.3f, 0.25f, 0.7f, 0.45f};
  const float unisons[5] = {1.0f, 3.0f, 7.0f, 2.0f, 5.0f};
  const float detunes[5] = {0.0f, 20.0f, 50.0f, 10.0f, 35.0f};
  for (int lanes : {1, 4, 5, 16}) {
    CAPTURE(lanes);
    std::vector<float> shape_v(static_cast<size_t>(lanes));
    std::vector<float> pw_v(static_cast<size_t>(lanes));
    std::vector<float> uni_v(static_cast<size_t>(lanes));
    std::vector<float> det_v(static_cast<size_t>(lanes));
    LaneSignals pitch(lanes, std::vector<float>(size_t(kFrames)));
    LaneSignals fm(lanes, std::vector<float>(size_t(kFrames)));
    LaneSignals pm(lanes, std::vector<float>(size_t(kFrames)));
    LaneSignals sync(lanes, std::vector<float>(size_t(kFrames)));
    LaneSignals reset(lanes, std::vector<float>(size_t(kFrames), 0.0f));
    for (int l = 0; l < lanes; ++l) {
      shape_v[size_t(l)] = shapes[l % 5];
      pw_v[size_t(l)] = pws[l % 5];
      uni_v[size_t(l)] = unisons[l % 5] - 1.0f;
      det_v[size_t(l)] = detunes[l % 5];
      const double note = 57.0 + double(l % 7) * 3.0;
      const double master = 200.0 + 137.0 * double(l % 4);
      for (int i = 0; i < kFrames; ++i) {
        pitch[size_t(l)][size_t(i)] = float(note);
        fm[size_t(l)][size_t(i)] =
            float(0.7 * std::sin(2.0 * kPi * (110.0 + 31.0 * l) * double(i) / 48000.0 + 0.3 * l));
        pm[size_t(l)][size_t(i)] =
            float(0.4 * std::sin(2.0 * kPi * 47.0 * double(i) / 48000.0 + l));
        if (l % 3 == 0) {
          const double p = double(i) * master / 48000.0;
          sync[size_t(l)][size_t(i)] = float(p - std::floor(p));
        } else if (l % 3 == 1) {
          const double p = double(i) * master / 48000.0;
          sync[size_t(l)][size_t(i)] = (p - std::floor(p)) < 0.5f ? 1.0f : 0.0f;
        } else {
          sync[size_t(l)][size_t(i)] =
              float(std::sin(2.0 * kPi * master * double(i) / 48000.0));
        }
        if (i >= 2000 + l * 300 && i < 2010 + l * 300) reset[size_t(l)][size_t(i)] = 1.0f;
      }
    }
    auto rig_of = [&](auto tag) {
      using M = decltype(tag);
      ModuleRig rig = ModuleRig::of<M>(
          RigConfig{.lanes = lanes, .block = 16, .sample_rate = 48000.0f, .seed = 31});
      rig.set_inlet(AnalogOsc::kPitch, pitch);
      rig.set_inlet(AnalogOsc::kFm, fm);
      rig.set_inlet(AnalogOsc::kPm, pm);
      rig.set_inlet(AnalogOsc::kSync, sync);
      rig.set_inlet(AnalogOsc::kReset, reset);
      rig.set_param(AnalogOsc::kCoarse, const_lanes(lanes, kFrames, 0.0f));
      rig.set_param(AnalogOsc::kFine, const_lanes(lanes, kFrames, 0.0f));
      rig.set_param(AnalogOsc::kShape, const_per_lane(shape_v, kFrames));
      rig.set_param(AnalogOsc::kPulseWidth, const_per_lane(pw_v, kFrames));
      rig.set_param(AnalogOsc::kFmAmount, const_lanes(lanes, kFrames, 2.0f));
      rig.set_param(AnalogOsc::kUnison, const_per_lane(uni_v, kFrames));
      rig.set_param(AnalogOsc::kDetune, const_per_lane(det_v, kFrames));
      return rig;
    };
    ModuleRig rs = rig_of(AnalogOscScalar{});
    ModuleRig rv = rig_of(AnalogOsc{});
    const RigResult a = rs.run(kFrames);
    const RigResult b = rv.run(kFrames);
    require_bit_exact(a.outlets[size_t(AnalogOsc::kOut)], b.outlets[size_t(AnalogOsc::kOut)]);
    require_bit_exact(a.outlets[size_t(AnalogOsc::kPhase)], b.outlets[size_t(AnalogOsc::kPhase)]);
  }
}

TEST_CASE("analog_osc: 60 s stability at both pitch ends with audio-rate modulation") {
  constexpr int kFrames = 60 * 48000;
  const float fm_max = AnalogOsc::info.params[size_t(AnalogOsc::kFmAmount)].max;
  LaneSignals fm = sine_sig(1, kFrames, 1000.0, 48000.0, 1.0);
  LaneSignals pm = sine_sig(1, kFrames, 300.0, 48000.0, 1.0);
  LaneSignals sync = sine_sig(1, kFrames, 500.0, 48000.0, 1.0);
  LaneSignals shape_sig = make_signals(1, kFrames, [](int, int i) {
    return 0.5 + 0.5 * std::sin(2.0 * kPi * 220.0 * double(i) / 48000.0);
  });
  LaneSignals pw_sig = make_signals(1, kFrames, [](int, int i) {
    return 0.5 + 0.49 * std::sin(2.0 * kPi * 330.0 * double(i) / 48000.0 + 1.0);
  });
  LaneSignals reset = make_signals(1, kFrames, [](int, int i) {
    return ((i / 997) % 2 == 0) ? 1.0 : 0.0;
  });
  const float coarse_min = AnalogOsc::info.params[size_t(AnalogOsc::kCoarse)].min;
  const float coarse_max = AnalogOsc::info.params[size_t(AnalogOsc::kCoarse)].max;
  for (float pe : {coarse_min, coarse_max}) {
    CAPTURE(pe);
    Cfg c;
    c.frames = kFrames;
    c.coarse = pe;
    c.fm_amount = fm_max;
    c.pitch = sine_sig(1, kFrames, 180.0, 48000.0, 6.0);
    c.fm = fm;
    c.pm = pm;
    c.sync = sync;
    c.reset = reset;
    c.shape_sig = shape_sig;
    c.pw_sig = pw_sig;
    const RigResult r = run_osc(c);
    CHECK(require_stable(r, 1.5) <= 1.5);
  }
}

TEST_CASE("analog_osc: close edges add up for narrow pulses, high pitches, audio-rate Sync and through-zero FM") {
  {
    Cfg c;
    c.frames = 96000;
    c.shape = 1.0f;
    c.pw = 0.001f;
    c.pitch = const_note(1, c.frames, note_for_freq(2003.0));
    const RigResult r = run_osc(c);
    CHECK(require_stable(r, 1.5) <= 1.5);
    const std::vector<float>& x = r.outlets[size_t(AnalogOsc::kOut)][0];
    const double a = pmo::analyze::alias_level_db(x, 48000.0, 2003.0);
    std::vector<float> naive(x.size());
    const double duty = 2.0 * 2003.0 / 48000.0;
    for (size_t i = 0; i < x.size(); ++i) {
      const double p = 0.37 + double(i) * 2003.0 / 48000.0;
      const double frac = p - std::floor(p);
      naive[i] = float(frac < duty ? 1.0 : -1.0);
    }
    const double an = pmo::analyze::alias_level_db(naive, 48000.0, 2003.0);
    CAPTURE(a);
    CAPTURE(an);
    CHECK(std::isfinite(a));
    CHECK(a <= an - 10.0);
    const auto f0 = pmo::analyze::estimate_f0(x, 48000.0);
    REQUIRE(f0.valid);
    CAPTURE(f0.hz);
    CHECK(std::fabs(pmot::cents(f0.hz, 2003.0)) <= 0.5);
  }
  {
    Cfg c;
    c.frames = 48000;
    c.shape = 0.0f;
    c.pitch = const_note(1, c.frames, note_for_freq(11997.0));
    const RigResult r = run_osc(c);
    CHECK(require_stable(r, 1.5) <= 1.5);
    const double a = pmo::analyze::alias_level_db(r.outlets[size_t(AnalogOsc::kOut)][0], 48000.0, 11997.0);
    CAPTURE(a);
    CHECK(std::isfinite(a));
    CHECK(a <= -20.0);
  }
  {
    Cfg c;
    c.frames = 96000;
    c.shape = 0.0f;
    c.pitch = const_note(1, c.frames, note_for_freq(9001.0));
    c.sync = phase_ramp(1, c.frames, 4001.0, 48000.0);
    const RigResult r = run_osc(c);
    CHECK(require_stable(r, 1.5) <= 1.5);
    const auto f0 = pmo::analyze::estimate_f0(r.outlets[size_t(AnalogOsc::kOut)][0], 48000.0);
    REQUIRE(f0.valid);
    CAPTURE(f0.hz);
    CHECK(std::fabs(pmot::cents(f0.hz, 4001.0)) <= 0.5);
  }
  {
    Cfg c;
    c.frames = 96000;
    c.fm_amount = 2.0f;
    c.pitch = const_note(1, c.frames, note_for_freq(3001.0));
    c.fm = sine_sig(1, c.frames, 3001.0, 48000.0, 1.0);
    const RigResult r = run_osc(c);
    CHECK(require_stable(r, 1.5) <= 1.5);
    const std::vector<float>& ph = r.outlets[size_t(AnalogOsc::kPhase)][0];
    int run = 0;
    int best = 0;
    for (size_t i = 1; i < ph.size(); ++i) {
      if (ph[i] < ph[i - 1]) {
        ++run;
        best = std::max(best, run);
      } else {
        run = 0;
      }
    }
    CAPTURE(best);
    CHECK(best >= 4);
    const auto f0 = pmo::analyze::estimate_f0(r.outlets[size_t(AnalogOsc::kOut)][0], 48000.0);
    REQUIRE(f0.valid);
    CAPTURE(f0.hz);
    CHECK(std::fabs(pmot::cents(f0.hz, 3001.0)) <= 0.5);
  }
}

TEST_CASE("analog_osc: narrow pulse alias is at least 15 dB below naive at 2 and 5 kHz") {
  for (double hz : {2003.0, 4997.0}) {
    for (double pw : {0.05, 0.1}) {
      Cfg c;
      c.frames = 96000;
      c.shape = 1.0f;
      c.pw = float(pw);
      c.pitch = const_note(1, c.frames, note_for_freq(hz));
      const RigResult r = run_osc(c);
      const std::vector<float>& x = r.outlets[size_t(AnalogOsc::kOut)][0];
      const double a = pmo::analyze::alias_level_db(x, 48000.0, hz);
      std::vector<float> naive(x.size());
      for (size_t i = 0; i < x.size(); ++i) {
        const double p = 0.37 + double(i) * hz / 48000.0;
        const double frac = p - std::floor(p);
        naive[i] = float(frac < pw ? 1.0 : -1.0);
      }
      const double an = pmo::analyze::alias_level_db(naive, 48000.0, hz);
      CAPTURE(hz);
      CAPTURE(pw);
      CAPTURE(a);
      CAPTURE(an);
      CHECK(std::isfinite(a));
      CHECK(a <= an - 15.0);
    }
  }
}

TEST_CASE("analog_osc: 500 seeded extreme settings stay bounded") {
  const float rates[4] = {44100.0f, 48000.0f, 96000.0f, 192000.0f};
  constexpr int kFrames = 512;
  constexpr int kBlock = 16;
  double max_ratio = 0.0;
  std::string max_setting;
  for (int setting = 0; setting < 500; ++setting) {
    pmot::XorShift rng(0x9E3779B97F4A7C15ull ^ (uint64_t(setting + 1) * 0xBF58476D1CE4E5B9ull));
    auto unit = [&]() { return float(rng.next() >> 8) * (1.0f / 16777216.0f); };
    auto pick_f = [&](float lo, float hi, float def) {
      const int m = int(rng.next() % 4u);
      if (m == 0) return lo;
      if (m == 1) return hi;
      if (m == 2) return def;
      return lo + (hi - lo) * unit();
    };
    const float sr = rates[setting % 4];
    const float coarse = pick_f(-48.0f, 127.0f, 0.0f);
    const float fine = pick_f(-100.0f, 100.0f, 0.0f);
    const float shape = pick_f(0.0f, 1.0f, 0.0f);
    const float pw = pick_f(0.0f, 1.0f, 0.5f);
    const float fm_amount = pick_f(0.0f, 4.0f, 1.0f);
    const float unison = float(rng.next() % 7u);
    const float detune = pick_f(0.0f, 100.0f, 10.0f);
    const double note = 12.0 + 108.0 * double(unit());
    const double fm_hz = 37.0 + 11900.0 * double(unit());
    const double pm_hz = 41.0 + 11900.0 * double(unit());
    const double sync_hz = 43.0 + double(0.24) * double(sr) * double(unit());
    const int fm_shape = int(rng.next() % 4u);
    const int pm_shape = int(rng.next() % 4u);
    const int sync_shape = int(rng.next() % 5u);
    const int reset_shape = int(rng.next() % 4u);
    auto audio_of = [&](int sh, double hz, int frames) {
      return make_signals(1, frames, [&](int, int i) {
        const double t = double(i) / double(sr);
        double v = 0.0;
        if (sh == 0)
          v = std::sin(2.0 * kPi * hz * t + 0.37);
        else if (sh == 1)
          v = ((i / (1 + int(hz / 97.0))) % 2 == 0) ? 1.0 : -1.0;
        else if (sh == 2) {
          const double p = t * hz;
          v = 2.0 * (p - std::floor(p)) - 1.0;
        } else
          v = (rng.next() & 1u) ? 1.0 : -1.0;
        return 2.0 * v;
      });
    };
    Cfg c;
    c.frames = kFrames;
    c.sr = sr;
    c.block = kBlock;
    c.seed = uint64_t(setting + 1) * 0x9E3779B97F4A7C15ull;
    c.coarse = coarse;
    c.fine = fine;
    c.shape = shape;
    c.pw = pw;
    c.fm_amount = fm_amount;
    c.unison = unison;
    c.detune = detune;
    const LaneSignals pitch_audio = make_signals(1, kFrames, [&](int, int i) {
      return 2.0f * std::sin(2.0f * float(kPi) * 331.0f * float(i) / sr);
    });
    c.pitch = const_note(1, kFrames, note);
    c.fm = audio_of(fm_shape, fm_hz, kFrames);
    c.pm = audio_of(pm_shape, pm_hz, kFrames);
    if (sync_shape == 0) {
      const double phase0 = double(unit());
      c.sync = make_signals(1, kFrames, [&](int, int i) {
        const double p = phase0 + double(i) * sync_hz / double(sr);
        return p - std::floor(p);
      });
    } else {
      c.sync = audio_of(sync_shape - 1, sync_hz, kFrames);
    }
    if (setting % 2 == 0) c.reset = audio_of(reset_shape, fm_hz, kFrames);
    if (setting % 3 == 0) c.pitch = pitch_audio;
    const RigResult r = run_osc(c);
    const std::vector<float>& x = r.outlets[size_t(AnalogOsc::kOut)][0];
    double peak = 0.0;
    for (float v : x) {
      REQUIRE_MESSAGE(std::isfinite(v), "setting ", setting);
      peak = std::max(peak, std::fabs(double(v)));
    }
    const double ratio = peak / std::sqrt(double(unison) + 1.0);
    if (ratio > max_ratio) {
      max_ratio = ratio;
      max_setting = "setting=" + std::to_string(setting) + " rate=" + std::to_string(int(sr)) +
                    " coarse=" + std::to_string(double(coarse)) +
                    " fine=" + std::to_string(double(fine)) +
                    " shape=" + std::to_string(double(shape)) +
                    " pw=" + std::to_string(double(pw)) +
                    " fm_amount=" + std::to_string(double(fm_amount)) +
                    " unison=" + std::to_string(double(unison)) +
                    " detune=" + std::to_string(double(detune)) +
                    " peak=" + std::to_string(peak);
    }
  }
  MESSAGE("max peak over sqrt(N) ", max_ratio, " at ", max_setting);
  CHECK(max_ratio <= 1.3);
}

TEST_CASE("analog_osc: Unison 2 at Detune 20 cents gives two peaks at the detuned frequencies") {
  constexpr int kFrames = 480000;
  Cfg c;
  c.frames = kFrames;
  c.unison = 1.0f;
  c.detune = 20.0f;
  c.pitch = const_note(1, kFrames, note_for_freq(2000.0));
  const RigResult r = run_osc(c);
  pmo::analyze::PeakOptions opt;
  opt.min_level_db = -40.0;
  opt.max_peaks = 64;
  const auto peaks = pmo::analyze::find_peaks(r.outlets[size_t(AnalogOsc::kOut)][0], 48000.0, opt);
  for (double cents_off : {-20.0, 20.0}) {
    const double want = 2000.0 * std::pow(2.0, cents_off / 1200.0);
    CAPTURE(cents_off);
    CAPTURE(want);
    CHECK(pmot::has_freq(peaks, want, 0.5));
  }
}

uint64_t output_hash(const RigResult& r) {
  uint64_t h = 1469598103934665603ull;
  for (const LaneSignals& outlet : r.outlets)
    for (const std::vector<float>& lane : outlet)
      for (float x : lane) {
        const uint32_t w = pmot::bits(x);
        for (int b = 0; b < 4; ++b) {
          h ^= uint64_t((w >> (8 * b)) & 0xFFu);
          h *= 1099511628211ull;
        }
      }
  return h;
}

TEST_CASE("analog_osc: pre-reset Sync BLEP segment keeps its frozen output hash") {
  constexpr int kFrames = 128;
  LaneSignals reset(1, std::vector<float>(size_t(kFrames), 0.0f));
  for (int i = 0; i < 4; ++i) reset[0][size_t(i)] = 1.0f;
  LaneSignals sync(1, std::vector<float>(size_t(kFrames), 0.105f));
  for (int i = 0; i <= 90; ++i) sync[0][size_t(i)] = 0.905f;
  sync[0][91] = 0.005f;
  Cfg c;
  c.frames = kFrames;
  c.shape = 0.0f;
  c.detune = 0.0f;
  c.pitch = const_note(1, kFrames, note_for_freq(528.0));
  c.sync = sync;
  c.reset = reset;
  const RigResult r = run_osc(c);
  const uint64_t h = output_hash(r);
  MESSAGE("pre-reset sync hash " << std::hex << h << std::dec);
  CHECK(h == 0xe2c9efec71a02f5full);
}

TEST_CASE("analog_osc: BLEP pre-tap at x zero is 0.5 and the non-pre tap is cubic") {
  CHECK(pmo::analog_osc::blep_sample(0.0f, true) == 0.5f);
  CHECK(pmo::analog_osc::blep_sample(0.0f, false) == -0.5f);
  const pmo::f4 pre = pmo::analog_osc::blep_sample(pmo::f4(0.0f), true);
  const pmo::f4 post = pmo::analog_osc::blep_sample(pmo::f4(0.0f), false);
  for (int l = 0; l < 4; ++l) {
    CHECK(pre[l] == 0.5f);
    CHECK(post[l] == -0.5f);
  }
}

TEST_CASE("analog_osc: CPU bench at 48 kHz, block 16, 16 Lanes") {
  constexpr int kFrames = 48000;
  auto bench_of = [&](float unison, const char* name) {
    Cfg c;
    c.lanes = 16;
    c.frames = kFrames;
    c.shape = 0.5f;
    c.unison = unison;
    ModuleRig rig = ModuleRig::of<AnalogOsc>(
        RigConfig{.lanes = 16, .block = 16, .sample_rate = 48000.0f, .seed = 41});
    rig.set_param(AnalogOsc::kCoarse, const_lanes(16, kFrames, 0.0f));
    rig.set_param(AnalogOsc::kFine, const_lanes(16, kFrames, 0.0f));
    rig.set_param(AnalogOsc::kShape, const_lanes(16, kFrames, 0.5f));
    rig.set_param(AnalogOsc::kPulseWidth, const_lanes(16, kFrames, 0.5f));
    rig.set_param(AnalogOsc::kFmAmount, const_lanes(16, kFrames, 1.0f));
    rig.set_param(AnalogOsc::kUnison, const_lanes(16, kFrames, unison));
    rig.set_param(AnalogOsc::kDetune, const_lanes(16, kFrames, 20.0f));
    rig.set_inlet(AnalogOsc::kPitch, const_note(16, kFrames, 69.0));
    rig.set_inlet(AnalogOsc::kFm, sine_sig(16, kFrames, 440.0, 48000.0, 0.5));
    rig.set_inlet(AnalogOsc::kPm, sine_sig(16, kFrames, 110.0, 48000.0, 0.5));
    const double ns = rig.bench(1.0);
    const double pct = percent_of_one_core(ns);
    std::printf("BENCH %s ns_per_lane_second=%.1f percent_one_core_per_voice=%.5f\n", name, ns, pct);
    CHECK(std::isfinite(ns));
    CHECK(ns > 0.0);
    return pct;
  };
  const double pct1 = bench_of(0.0f, "analog_osc");
#ifndef PMO_MODULE_CHECKS_SANITIZED
  CHECK(pct1 <= 0.5);
#endif
  bench_of(6.0f, "analog_osc_unison7");
}

TEST_CASE("analog_osc: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical (shared)") {
  check_reset_one_lane_leaves_others_bit_identical<AnalogOsc>();
}
