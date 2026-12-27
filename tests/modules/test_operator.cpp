// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/analyze/measure.h>
#include <pmo/module_instance.h>
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "module_checks.h"
#include "operator/operator.h"

using namespace pmot::module_checks;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;
using pmo::operator_mod::Operator;
using pmo::operator_mod::OperatorScalar;

namespace {

constexpr float kSr = 48000.0f;
constexpr double kPiD = 3.14159265358979323846;

struct Run {
  int lanes = 1;
  int frames = 48000;
  float sr = kSr;
  int block = 16;
  float pitch = 69.0f;
  float ratio = 1.0f;
  float fine = 0.0f;
  float level = 1.0f;
  float feedback = 0.0f;
  float warp_model = 0.0f;
  float warp_amount = 0.0f;
  float quality = 0.0f;
  uint64_t seed = 17;
  std::optional<LaneSignals> pitch_sig;
  std::optional<LaneSignals> fm_sig;
  std::optional<LaneSignals> pm_sig;
  std::optional<LaneSignals> sync_sig;
  std::optional<LaneSignals> reset_sig;
  std::optional<LaneSignals> feedback_sig;
  std::optional<LaneSignals> warp_amount_sig;
  std::optional<LaneSignals> level_sig;
};

template <class M = Operator>
RigResult run_op(const Run& c) {
  ModuleRig rig = ModuleRig::of<M>(
      RigConfig{.lanes = c.lanes, .block = c.block, .sample_rate = c.sr, .seed = c.seed});
  if (c.pitch_sig)
    rig.set_inlet(Operator::kPitch, *c.pitch_sig);
  else
    rig.set_inlet(Operator::kPitch, const_lanes(c.lanes, c.frames, c.pitch));
  if (c.fm_sig) rig.set_inlet(Operator::kFm, *c.fm_sig);
  if (c.pm_sig) rig.set_inlet(Operator::kPm, *c.pm_sig);
  if (c.sync_sig) rig.set_inlet(Operator::kSync, *c.sync_sig);
  if (c.reset_sig) rig.set_inlet(Operator::kReset, *c.reset_sig);
  rig.set_param(Operator::kRatio, const_lanes(c.lanes, c.frames, c.ratio));
  rig.set_param(Operator::kFine, const_lanes(c.lanes, c.frames, c.fine));
  if (c.level_sig)
    rig.set_param(Operator::kLevel, *c.level_sig);
  else
    rig.set_param(Operator::kLevel, const_lanes(c.lanes, c.frames, c.level));
  if (c.feedback_sig)
    rig.set_param(Operator::kFeedback, *c.feedback_sig);
  else
    rig.set_param(Operator::kFeedback, const_lanes(c.lanes, c.frames, c.feedback));
  rig.set_param(Operator::kWarpModel, const_lanes(c.lanes, c.frames, c.warp_model));
  if (c.warp_amount_sig)
    rig.set_param(Operator::kWarpAmount, *c.warp_amount_sig);
  else
    rig.set_param(Operator::kWarpAmount, const_lanes(c.lanes, c.frames, c.warp_amount));
  rig.set_param(Operator::kQuality, const_lanes(c.lanes, c.frames, c.quality));
  return rig.run(c.frames);
}

LaneSignals sine_sig(int lanes, int frames, double freq, double sr, double amp, double phase0 = 0.0) {
  LaneSignals s(lanes, std::vector<float>(size_t(frames)));
  for (int l = 0; l < lanes; ++l)
    for (int i = 0; i < frames; ++i)
      s[size_t(l)][size_t(i)] =
          float(amp * std::sin(phase0 + 2.0 * kPiD * freq * double(i) / sr + 0.31 * l));
  return s;
}

double db_of(double amp) { return 20.0 * std::log10(std::max(amp, 1e-300)); }

double amplitude_at(const std::vector<float>& x, size_t start, size_t len, double freq, double sr) {
  const double theta = -2.0 * kPiD * freq / sr;
  const double wr = std::cos(theta), wi = std::sin(theta);
  double zr = 1.0, zi = 0.0, sumr = 0.0, sumi = 0.0;
  for (size_t n = 0; n < len; ++n) {
    const double v = double(x[start + n]);
    sumr += v * zr;
    sumi += v * zi;
    const double nzr = zr * wr - zi * wi;
    zi = zr * wi + zi * wr;
    zr = nzr;
    if ((n & 4095) == 4095) {
      const double m = std::sqrt(zr * zr + zi * zi);
      zr /= m;
      zi /= m;
    }
  }
  return 2.0 * std::sqrt(sumr * sumr + sumi * sumi) / double(len);
}

double bessel_j(int n, double beta) {
  const double half = 0.5 * beta;
  double term = std::pow(half, double(n));
  for (int i = 1; i <= n; ++i) term /= double(i);
  double sum = term;
  for (int m = 1; m < 200; ++m) {
    term *= -(half * half) / (double(m) * double(m + n));
    sum += term;
    if (std::fabs(term) < 1e-18 * std::max(1.0, std::fabs(sum))) break;
  }
  return sum;
}

double bessel_j_signed(int n, double beta) {
  if (n < 0) {
    const double v = bessel_j(-n, beta);
    return ((-n) % 2) ? -v : v;
  }
  return bessel_j(n, beta);
}

double cents_between(double measured, double expected) {
  return 1200.0 * std::log2(measured / expected);
}

std::vector<double> upward_crossings(const std::vector<float>& x) {
  std::vector<double> t;
  for (size_t i = 1; i < x.size(); ++i) {
    if (x[i - 1] < 0.0f && x[i] >= 0.0f) {
      const double a = double(x[i - 1]), b = double(x[i]);
      t.push_back(double(i - 1) + (0.0 - a) / (b - a));
    }
  }
  return t;
}

double freq_from_crossings(const std::vector<double>& t, double sr) {
  REQUIRE(t.size() >= 3);
  return double(t.size() - 1) / (t.back() - t.front()) * sr;
}

std::vector<double> phase_wrap_times(const std::vector<float>& ph) {
  std::vector<double> t;
  for (size_t i = 1; i < ph.size(); ++i) {
    if (ph[i] < ph[i - 1] - 0.5f) {
      const double prev = double(ph[i - 1]);
      const double step = (double(ph[i]) + 1.0) - prev;
      t.push_back(double(i - 1) + (1.0 - prev) / step);
    }
  }
  return t;
}

double note_for_freq(double freq) { return 69.0 + 12.0 * std::log2(freq / 440.0); }

void ref_init_fir(float* coeff, int taps, double cutoff) {
  double raw[8] = {};
  double sum = 0.0;
  for (int k = 0; k < taps; ++k) {
    const double n = double(k) - double(taps - 1) * 0.5;
    const double x = 2.0 * cutoff * n;
    const double sinc = x == 0.0 ? 1.0 : std::sin(kPiD * x) / (kPiD * x);
    const double window = 0.5 + 0.5 * std::cos(kPiD * n / (double(taps) * 0.5));
    raw[k] = 2.0 * cutoff * sinc * window;
    sum += raw[k];
  }
  for (int k = 0; k < taps; ++k) coeff[taps - 1 - k] = float(raw[k] / sum);
}

int ref_convolve_pow(float* out, const float* base, int base_taps, int passes) {
  double cur[24] = {};
  double nxt[24] = {};
  int len = base_taps;
  for (int i = 0; i < len; ++i) cur[i] = double(base[i]);
  for (int p = 1; p < passes; ++p) {
    for (int i = 0; i < len + base_taps - 1; ++i) nxt[i] = 0.0;
    for (int i = 0; i < len; ++i)
      for (int j = 0; j < base_taps; ++j) nxt[i + j] += cur[i] * double(base[j]);
    len += base_taps - 1;
    for (int i = 0; i < len; ++i) cur[i] = nxt[i];
  }
  double sum = 0.0;
  for (int i = 0; i < len; ++i) sum += cur[i];
  for (int i = 0; i < len; ++i) out[i] = float(cur[i] / sum);
  return len;
}

std::vector<LaneSignals> render_operator_reset(bool reset_mid, int first_block) {
  constexpr int kBlock = 16;
  constexpr int kBlocks = 20;
  constexpr int kReset = 8;
  const auto entry = pmo::entry_of<Operator>();
  const pmo::ModuleInfo& info = *entry.info;
  std::unique_ptr<pmo::ModuleInstance> inst = entry.make(4);
  inst->prepare(pmo::Setup{kSr, kBlock});
  const int n_in = int(info.inlets.size());
  const int n_par = int(info.params.size());
  const int n_out = int(info.outlets.size());
  std::vector<std::vector<pmo::f4>> in_bufs{size_t(n_in), std::vector<pmo::f4>(size_t(kBlock))};
  std::vector<std::vector<pmo::f4>> par_bufs{size_t(n_par), std::vector<pmo::f4>(size_t(kBlock))};
  std::vector<std::vector<pmo::f4>> out_bufs{size_t(n_out), std::vector<pmo::f4>(size_t(kBlock))};
  std::vector<const pmo::f4*> in_ptrs{size_t(n_in)};
  std::vector<const pmo::f4*> par_ptrs{size_t(n_par)};
  std::vector<pmo::f4*> out_ptrs{size_t(n_out)};
  for (int k = 0; k < n_in; ++k) in_ptrs[size_t(k)] = in_bufs[size_t(k)].data();
  for (int k = 0; k < n_par; ++k) par_ptrs[size_t(k)] = par_bufs[size_t(k)].data();
  for (int k = 0; k < n_out; ++k) out_ptrs[size_t(k)] = out_bufs[size_t(k)].data();
  std::unique_ptr<bool[]> connected(new bool[size_t(n_in)]);
  for (int k = 0; k < n_in; ++k) connected[size_t(k)] = true;
  std::vector<pmo::LaneBits> steady(size_t(n_par), 0);
  pmo::Rng rngs[4];
  for (int l = 0; l < 4; ++l) rngs[l].seed(17, 0, uint32_t(l));
  pmo::Transport transport{120.0, 0.0, true};
  pmo::GroupSignals s;
  s.frames = kBlock;
  s.inlets = in_ptrs.data();
  s.connected = connected.get();
  s.params = par_ptrs.data();
  s.steady = steady.data();
  s.outlets = out_ptrs.data();
  s.rngs = rngs;
  s.transport = &transport;
  s.data = nullptr;
  std::vector<LaneSignals> result(size_t(n_out), LaneSignals(4));
  for (int blk = first_block; blk < kBlocks; ++blk) {
    if (reset_mid && blk == kReset) inst->reset(0, pmo::kAllLanes);
    const bool after = blk >= kReset;
    auto fill_in = [&](int k, float v) {
      for (int i = 0; i < kBlock; ++i) in_bufs[size_t(k)][size_t(i)] = pmo::f4(v, v, v, v);
    };
    auto fill_par = [&](int k, float v) {
      for (int i = 0; i < kBlock; ++i) par_bufs[size_t(k)][size_t(i)] = pmo::f4(v, v, v, v);
    };
    fill_in(Operator::kPitch, after ? 81.0f : 69.0f);
    fill_in(Operator::kFm, after ? -0.5f : 0.25f);
    fill_in(Operator::kPm, after ? -0.75f : 1.0f);
    fill_in(Operator::kSync, 0.0f);
    fill_in(Operator::kReset, 0.0f);
    fill_par(Operator::kRatio, 1.0f);
    fill_par(Operator::kFine, 0.0f);
    fill_par(Operator::kLevel, 1.0f);
    fill_par(Operator::kFeedback, after ? 0.2f : 0.5f);
    fill_par(Operator::kWarpModel, after ? 3.0f : 1.0f);
    fill_par(Operator::kWarpAmount, after ? 0.8f : 0.5f);
    fill_par(Operator::kQuality, 2.0f);
    inst->process(0, pmo::kAllLanes, s);
    if (blk < kReset) continue;
    for (int o = 0; o < n_out; ++o)
      for (int i = 0; i < kBlock; ++i) {
        float v[4];
        out_bufs[size_t(o)][size_t(i)].store(v);
        for (int l = 0; l < 4; ++l) result[size_t(o)][size_t(l)].push_back(v[l]);
      }
  }
  return result;
}

}

TEST_CASE("operator: ports and Parameters match the ticket") {
  REQUIRE(Operator::info.inlets.size() == 5);
  CHECK(std::string(Operator::info.inlets[size_t(Operator::kPitch)].id) == "pitch");
  CHECK(std::string(Operator::info.inlets[size_t(Operator::kFm)].id) == "fm");
  CHECK(std::string(Operator::info.inlets[size_t(Operator::kPm)].id) == "pm");
  CHECK(std::string(Operator::info.inlets[size_t(Operator::kSync)].id) == "sync");
  CHECK(std::string(Operator::info.inlets[size_t(Operator::kReset)].id) == "reset");
  REQUIRE(Operator::info.outlets.size() == 2);
  CHECK(std::string(Operator::info.outlets[size_t(Operator::kOut)].id) == "out");
  CHECK(std::string(Operator::info.outlets[size_t(Operator::kPhase)].id) == "phase");
  const auto& ratio = Operator::info.params[size_t(Operator::kRatio)];
  CHECK(ratio.min == 0.0625f);
  CHECK(ratio.max == 32.0f);
  CHECK(ratio.def == 1.0f);
  CHECK(ratio.curve == pmo::Curve::logarithmic());
  const auto& fine = Operator::info.params[size_t(Operator::kFine)];
  CHECK(fine.min == -100.0f);
  CHECK(fine.max == 100.0f);
  CHECK(fine.def == 0.0f);
  CHECK(Operator::info.params[size_t(Operator::kLevel)].min == 0.0f);
  CHECK(Operator::info.params[size_t(Operator::kLevel)].max == 1.0f);
  CHECK(Operator::info.params[size_t(Operator::kLevel)].def == 1.0f);
  CHECK(Operator::info.params[size_t(Operator::kFeedback)].min == 0.0f);
  CHECK(Operator::info.params[size_t(Operator::kFeedback)].max == 1.0f);
  CHECK(Operator::info.params[size_t(Operator::kFeedback)].def == 0.0f);
  const auto& warp = Operator::info.params[size_t(Operator::kWarpModel)];
  CHECK(warp.unit == pmo::Unit::Choice);
  CHECK(int(warp.max) == 5);
  REQUIRE(warp.options.size() == 6);
  CHECK(std::string(warp.options[0]) == "Off");
  CHECK(std::string(warp.options[1]) == "Bend");
  CHECK(std::string(warp.options[2]) == "Squeeze");
  CHECK(std::string(warp.options[3]) == "Quantize");
  CHECK(std::string(warp.options[4]) == "Sync");
  CHECK(std::string(warp.options[5]) == "Pulse Width");
  const auto& quality = Operator::info.params[size_t(Operator::kQuality)];
  CHECK(quality.unit == pmo::Unit::Choice);
  CHECK(int(quality.max) == 2);
  REQUIRE(quality.options.size() == 3);
  CHECK(std::string(quality.options[0]) == "1x");
  CHECK(std::string(quality.options[1]) == "2x");
  CHECK(std::string(quality.options[2]) == "4x");
  CHECK(Operator::info.params[size_t(Operator::kWarpAmount)].min == 0.0f);
  CHECK(Operator::info.params[size_t(Operator::kWarpAmount)].max == 1.0f);
}

TEST_CASE("operator: sidebands match Bessel relative to the unmodulated carrier at Quality 4x") {
  constexpr int kFrames = 2 * 48000;
  constexpr int kSkip = 24000;
  constexpr int kLen = 48000;
  Run ref;
  ref.frames = kFrames;
  ref.pitch = float(note_for_freq(1000.0));
  ref.quality = 2.0f;
  const RigResult rref = run_op(ref);
  const double carrier_ref = amplitude_at(rref.outlets[size_t(Operator::kOut)][0], kSkip, kLen, 1000.0, kSr);
  CAPTURE(carrier_ref);
  CHECK(std::fabs(db_of(carrier_ref)) <= 0.1);
  for (double beta : {0.5, 1.0, 2.0, 5.0}) {
    CAPTURE(beta);
    Run c = ref;
    c.pm_sig = sine_sig(1, kFrames, 100.0, kSr, beta);
    const RigResult r = run_op(c);
    const std::vector<float>& x = r.outlets[size_t(Operator::kOut)][0];
    for (int m = 1; m <= 40; ++m) {
      const int n_pos = m - 10;
      const int n_neg = -m - 10;
      const double expected = std::fabs(bessel_j_signed(n_pos, beta) - bessel_j_signed(n_neg, beta));
      if (db_of(expected) < -60.0) continue;
      const double f = 100.0 * double(m);
      const double measured = amplitude_at(x, kSkip, kLen, f, kSr) / carrier_ref;
      const double measured_db = db_of(measured);
      const double expected_db = db_of(expected);
      CAPTURE(f);
      CAPTURE(measured_db);
      CAPTURE(expected_db);
      CHECK(std::fabs(measured_db - expected_db) <= 0.2);
    }
  }
  Run cz = ref;
  cz.pm_sig = sine_sig(1, kFrames, 100.0, kSr, 2.405);
  const RigResult rz = run_op(cz);
  const std::vector<float>& xz = rz.outlets[size_t(Operator::kOut)][0];
  const double suppressed = amplitude_at(xz, kSkip, kLen, 1000.0, kSr) / carrier_ref;
  CAPTURE(suppressed);
  CHECK(db_of(suppressed) <= -50.0);
}

TEST_CASE("operator: a modulator Operator into a carrier Operator gives the same sidebands at 1 kHz multiples") {
  constexpr int kFrames = 2 * 48000;
  constexpr size_t kSkip = 24000;
  constexpr size_t kLen = 48000;
  Run mod;
  mod.frames = kFrames;
  mod.pitch = float(note_for_freq(500.0));
  mod.ratio = 2.0f;
  mod.quality = 0.0f;
  const RigResult rm = run_op(mod);
  const std::vector<float>& mod_out = rm.outlets[size_t(Operator::kOut)][0];
  Run ref;
  ref.frames = kFrames;
  ref.pitch = float(note_for_freq(1000.0));
  ref.quality = 0.0f;
  const RigResult rref = run_op(ref);
  const double carrier_ref = amplitude_at(rref.outlets[size_t(Operator::kOut)][0], kSkip, kLen, 1000.0, kSr);
  CAPTURE(carrier_ref);
  CHECK(std::fabs(db_of(carrier_ref)) <= 0.1);
  for (double beta : {0.5, 1.0, 2.0, 5.0}) {
    CAPTURE(beta);
    LaneSignals pm(1, std::vector<float>(size_t(kFrames)));
    for (int i = 0; i < kFrames; ++i) pm[0][size_t(i)] = float(beta) * mod_out[size_t(i)];
    Run car = ref;
    car.pm_sig = pm;
    car.seed = 19;
    const RigResult r = run_op(car);
    const std::vector<float>& x = r.outlets[size_t(Operator::kOut)][0];
    std::vector<float> seg(x.begin() + ptrdiff_t(kSkip), x.begin() + ptrdiff_t(kSkip + kLen));
    const auto peaks = pmo::analyze::find_peaks(seg, kSr, pmo::analyze::PeakOptions{-100.0, 64, false, 0.0, -50.0});
    for (int m = 1; m <= 10; ++m) {
      const double expected_amp =
          std::fabs(bessel_j_signed(m - 1, beta) - bessel_j_signed(-m - 1, beta));
      if (db_of(expected_amp) < -60.0) continue;
      const double f = 1000.0 * double(m);
      const double measured = amplitude_at(x, kSkip, kLen, f, kSr) / carrier_ref;
      CAPTURE(f);
      CAPTURE(measured);
      CAPTURE(expected_amp);
      CHECK(std::fabs(db_of(measured) - db_of(expected_amp)) <= 0.2);
      double pf = 0.0, bd = 1e9;
      for (const auto& p : peaks) {
        const double d = std::fabs(p.freq_hz - f);
        if (d < bd) {
          bd = d;
          pf = p.freq_hz;
        }
      }
      CAPTURE(pf);
      CHECK(std::fabs(cents_between(pf, f)) <= 0.5);
    }
  }
}

TEST_CASE("operator: oversampling lowers alias for a modulated 3.1 kHz carrier at beta 4") {
  constexpr int kFrames = 2 * 48000;
  Run mod;
  mod.frames = kFrames;
  mod.pitch = float(note_for_freq(3100.0));
  mod.ratio = 1.0f;
  mod.quality = 0.0f;
  const RigResult rm = run_op(mod);
  const std::vector<float>& mod_out = rm.outlets[size_t(Operator::kOut)][0];
  LaneSignals pm(1, std::vector<float>(size_t(kFrames)));
  for (int i = 0; i < kFrames; ++i) pm[0][size_t(i)] = 4.0f * mod_out[size_t(i)];
  double levels[3] = {0.0, 0.0, 0.0};
  for (int q = 0; q < 3; ++q) {
    Run c;
    c.frames = kFrames;
    c.pitch = float(note_for_freq(3100.0));
    c.quality = float(q);
    c.pm_sig = pm;
    const RigResult r = run_op(c);
    const std::vector<float>& x = r.outlets[size_t(Operator::kOut)][0];
    std::vector<float> seg(x.begin() + 24000, x.end());
    levels[q] = pmo::analyze::alias_level_db(seg, kSr, 3100.0);
    CAPTURE(q);
    CAPTURE(levels[q]);
    CHECK(std::isfinite(levels[q]));
  }
  MESSAGE("alias 1x=", levels[0], " 2x=", levels[1], " 4x=", levels[2]);
  CHECK(levels[1] <= levels[0] - 6.0);
  CHECK(levels[2] <= levels[0] - 12.0);
}

TEST_CASE("operator: unmodulated 1 kHz sine is pure and passes at the same level at every Quality") {
  constexpr int kFrames = 2 * 48000;
  for (int q = 0; q < 3; ++q) {
    CAPTURE(q);
    Run c;
    c.frames = kFrames;
    c.pitch = float(note_for_freq(1000.0));
    c.quality = float(q);
    const RigResult r = run_op(c);
    const std::vector<float>& x = r.outlets[size_t(Operator::kOut)][0];
    const double amp = amplitude_at(x, 24000, 48000, 1000.0, kSr);
    CAPTURE(amp);
    CHECK(std::fabs(db_of(amp)) <= 0.05);
    const auto peaks = pmo::analyze::find_peaks(x, kSr, pmo::analyze::PeakOptions{-120.0, 64, false, 0.0, -50.0});
    REQUIRE(!peaks.empty());
    double carrier_db = -1e9;
    for (const auto& p : peaks)
      if (std::fabs(cents_between(p.freq_hz, 1000.0)) <= 5.0) carrier_db = std::max(carrier_db, p.level_db);
    REQUIRE(carrier_db > -200.0);
    for (const auto& p : peaks) {
      if (std::fabs(cents_between(p.freq_hz, 1000.0)) <= 5.0) continue;
      CAPTURE(p.freq_hz);
      CAPTURE(p.level_db);
      CHECK(p.level_db <= carrier_db - 80.0);
    }
  }
  for (double freq : {100.0, 1000.0, 5000.0}) {
    CAPTURE(freq);
    double base_db = 0.0;
    for (int q = 0; q < 3; ++q) {
      Run c;
      c.frames = kFrames;
      c.pitch = float(note_for_freq(freq));
      c.quality = float(q);
      const RigResult r = run_op(c);
      const double amp = amplitude_at(r.outlets[size_t(Operator::kOut)][0], 24000, 48000, freq, kSr);
      const double d = db_of(amp);
      CAPTURE(q);
      CAPTURE(d);
      if (q == 0) base_db = d;
      if (freq < 4000.0) {
        CHECK(std::fabs(d - base_db) <= 0.05);
        CHECK(std::fabs(d) <= 0.05);
      } else {
        CHECK(d >= -0.55);
        CHECK(d <= 0.05);
      }
    }
  }
}

TEST_CASE("operator: Quality 2x and 4x keep the same passband gain at 1 kHz and 5 kHz") {
  for (double freq : {1000.0, 5000.0}) {
    double level[2] = {0.0, 0.0};
    for (int i = 0; i < 2; ++i) {
      Run c;
      c.frames = 2 * 48000;
      c.pitch = float(note_for_freq(freq));
      c.quality = float(i + 1);
      const RigResult r = run_op(c);
      level[i] = db_of(amplitude_at(r.outlets[size_t(Operator::kOut)][0], 24000, 48000, freq, kSr));
    }
    CAPTURE(freq);
    CAPTURE(level[0]);
    CAPTURE(level[1]);
    const double limit = freq < 2000.0 ? 0.02 : 0.04;
    CHECK(std::fabs(level[0] - level[1]) <= limit);
  }
}

TEST_CASE("operator: Feedback 0 is a pure sine and harmonic 2 follows the Plaits feedback curve") {
  const float rates[3] = {44100.0f, 48000.0f, 96000.0f};
  for (float sr : rates) {
    const int sec = int(sr);
    const int frames = (2 * sec + 15) / 16 * 16;
    for (double freq : {110.0, 220.0, 440.0}) {
      const double f0 = double(pmo::math::note_to_freq(float(note_for_freq(freq))));
      for (int qi = 0; qi < 2; ++qi) {
        const float quality = qi == 0 ? 0.0f : 2.0f;
        double prev_amp = -1.0;
        double peak_db = -1e9;
        double low_db = 1e9;
        for (int step = 0; step <= 20; ++step) {
          const float fb = float(step) * 0.05f;
          CAPTURE(sr);
          CAPTURE(freq);
          CAPTURE(quality);
          CAPTURE(fb);
          Run c;
          c.frames = frames;
          c.sr = sr;
          c.pitch = float(note_for_freq(freq));
          c.feedback = fb;
          c.quality = quality;
          const RigResult r = run_op(c);
          const std::vector<float>& x = r.outlets[size_t(Operator::kOut)][0];
          require_clean(x);
          CHECK(peak_abs(r.outlets[size_t(Operator::kOut)]) <= 1.0);
          const double h2 = amplitude_at(x, size_t(sec), size_t(sec), 2.0 * f0, double(sr));
          const double h2_db = db_of(h2);
          if (step == 0) {
            CHECK(h2_db <= -60.0);
            const double h1 = amplitude_at(x, size_t(sec), size_t(sec), f0, double(sr));
            CHECK(std::fabs(db_of(h1)) <= 0.1);
          }
          if (step > 0 && step <= 16) CHECK(h2 > prev_amp);
          if (step >= 16) {
            peak_db = std::max(peak_db, h2_db);
            low_db = std::min(low_db, h2_db);
          }
          prev_amp = h2;
        }
        CAPTURE(peak_db);
        CAPTURE(low_db);
        CHECK(low_db >= peak_db - 0.6);
      }
    }
  }
}

TEST_CASE("operator: Feedback timbre at 1x and 4x matches harmonics 1 to 5 at 44.1, 48 and 96 kHz") {
  constexpr double kFreq = 110.0;
  const float rate_values[3] = {44100.0f, 48000.0f, 96000.0f};
  double max_quality_diff = 0.0;
  double max_rate_diff = 0.0;
  for (float sr : rate_values) {
    const int sec = int(sr);
    const int frames = (2 * sec + 15) / 16 * 16;
    const double f0 = double(pmo::math::note_to_freq(note_for_freq(kFreq)));
    for (float fb : {0.5f, 1.0f}) {
      double levels[2][5] = {};
      for (int qi = 0; qi < 2; ++qi) {
        const float quality = qi == 0 ? 0.0f : 2.0f;
        Run c;
        c.frames = frames;
        c.sr = sr;
        c.pitch = note_for_freq(kFreq);
        c.feedback = fb;
        c.quality = quality;
        const RigResult r = run_op(c);
        const std::vector<float>& x = r.outlets[size_t(Operator::kOut)][0];
        for (int k = 1; k <= 5; ++k)
          levels[qi][k - 1] = db_of(amplitude_at(x, size_t(frames - sec), size_t(sec), f0 * double(k), double(sr)));
      }
      for (int k = 0; k < 5; ++k) {
        const double d = std::fabs(levels[0][k] - levels[1][k]);
        max_quality_diff = std::max(max_quality_diff, d);
        CAPTURE(sr);
        CAPTURE(fb);
        CAPTURE(k + 1);
        CAPTURE(levels[0][k]);
        CAPTURE(levels[1][k]);
        CHECK(d <= 1.0);
      }
    }
  }
  for (int fb_index = 0; fb_index < 2; ++fb_index) {
    const float fb = fb_index == 0 ? 0.5f : 1.0f;
    for (float quality : {0.0f, 2.0f}) {
      double levels[3][5] = {};
      for (int ri = 0; ri < 3; ++ri) {
        const float sr = rate_values[ri];
        const int sec = int(sr);
        const int frames = (2 * sec + 15) / 16 * 16;
        const double f0 = double(pmo::math::note_to_freq(note_for_freq(kFreq)));
        Run c;
        c.frames = frames;
        c.sr = sr;
        c.pitch = note_for_freq(kFreq);
        c.feedback = fb;
        c.quality = quality;
        const RigResult r = run_op(c);
        const std::vector<float>& x = r.outlets[size_t(Operator::kOut)][0];
        for (int k = 1; k <= 5; ++k)
          levels[ri][k - 1] = db_of(amplitude_at(x, size_t(frames - sec), size_t(sec), f0 * double(k), double(sr)));
      }
      for (int ri = 1; ri < 3; ++ri)
        for (int k = 0; k < 5; ++k) {
          const double d = std::fabs(levels[ri][k] - levels[0][k]);
          max_rate_diff = std::max(max_rate_diff, d);
          CAPTURE(fb);
          CAPTURE(quality);
          CAPTURE(ri);
          CAPTURE(k + 1);
          CHECK(d <= 1.0);
        }
    }
  }
  MESSAGE("max quality diff=", max_quality_diff, " max rate diff=", max_rate_diff);
}

TEST_CASE("operator: 4x alias at Feedback 1.0 and 3.1 kHz is no worse than before") {
  constexpr int kFrames = 2 * 48000;
  Run c;
  c.frames = kFrames;
  c.pitch = float(note_for_freq(3100.0));
  c.feedback = 1.0f;
  c.quality = 2.0f;
  const RigResult r = run_op(c);
  const std::vector<float>& x = r.outlets[size_t(Operator::kOut)][0];
  std::vector<float> seg(x.begin() + 24000, x.end());
  const double alias = pmo::analyze::alias_level_db(seg, kSr, 3100.0);
  CAPTURE(alias);
  CHECK(std::isfinite(alias));
  CHECK(alias <= -140.6244);
}

TEST_CASE("operator: high-note Feedback taming is tied to the note relative to the sample rate") {
  constexpr double kFreq = 523.2511306011972;
  auto spectrum_db = [&](float sr, float pitch, float ratio, float fb, double h) {
    const int frames = int(2.0 * double(sr));
    Run c;
    c.frames = frames;
    c.sr = sr;
    c.pitch = pitch;
    c.ratio = ratio;
    c.feedback = fb;
    const RigResult r = run_op(c);
    const std::vector<float>& x = r.outlets[size_t(Operator::kOut)][0];
    const size_t skip = size_t(frames / 2);
    const size_t len = size_t(frames / 2);
    const double h1 = amplitude_at(x, skip, len, kFreq, double(sr));
    const double hk = amplitude_at(x, skip, len, kFreq * h, double(sr));
    return db_of(hk / h1);
  };
  Run low;
  low.frames = 2 * 48000;
  low.pitch = 72.0f;
  low.feedback = 0.5f;
  Run high;
  high.frames = 2 * 48000;
  high.pitch = 84.0f;
  high.ratio = 0.5f;
  high.feedback = 0.5f;
  const RigResult rl = run_op(low);
  const RigResult rh = run_op(high);
  const std::vector<float>& xl = rl.outlets[size_t(Operator::kOut)][0];
  const std::vector<float>& xh = rh.outlets[size_t(Operator::kOut)][0];
  for (int h = 2; h <= 4; ++h) {
    const double dl = db_of(amplitude_at(xl, 24000, 48000, kFreq * double(h), kSr) /
                            amplitude_at(xl, 24000, 48000, kFreq, kSr));
    const double dh = db_of(amplitude_at(xh, 24000, 48000, kFreq * double(h), kSr) /
                            amplitude_at(xh, 24000, 48000, kFreq, kSr));
    CAPTURE(h);
    CAPTURE(dl);
    CAPTURE(dh);
    CHECK(std::fabs(dl - dh) <= 0.05);
  }
  const double d48 = spectrum_db(48000.0f, 84.0f, 0.5f, 0.5f, 2.0);
  const double d96 = spectrum_db(96000.0f, 96.0f, 0.25f, 0.5f, 2.0);
  CAPTURE(d48);
  CAPTURE(d96);
  CHECK(std::fabs(d48 - d96) <= 0.1);
  Run top;
  top.frames = 2 * 48000;
  top.pitch = 112.0f;
  top.feedback = 1.0f;
  const RigResult rt = run_op(top);
  const std::vector<float>& xt = rt.outlets[size_t(Operator::kOut)][0];
  const double top_f = pmo::math::note_to_freq(112.0f);
  const double h1t = amplitude_at(xt, 24000, 48000, top_f, kSr);
  const double h2t = amplitude_at(xt, 24000, 48000, 2.0 * top_f, kSr);
  CAPTURE(h2t / h1t);
  CHECK(db_of(h2t / h1t) <= -60.0);
}

TEST_CASE("operator: high-frequency Feedback taming follows note plus Ratio") {
  constexpr int kFrames = 2 * 48000;
  constexpr double kFreq = 2093.0;
  auto levels = [&](float pitch, float ratio, float quality, double alias_out[1]) {
    Run c;
    c.frames = kFrames;
    c.pitch = pitch;
    c.ratio = ratio;
    c.feedback = 1.0f;
    c.quality = quality;
    const RigResult r = run_op(c);
    const std::vector<float>& x = r.outlets[size_t(Operator::kOut)][0];
    const double h1 = amplitude_at(x, 24000, 48000, kFreq, kSr);
    double out[5] = {};
    for (int k = 1; k <= 5; ++k)
      out[k - 1] = db_of(amplitude_at(x, 24000, 48000, kFreq * double(k), kSr) / h1);
    const std::vector<float> seg(x.begin() + 24000, x.end());
    alias_out[0] = pmo::analyze::alias_level_db(seg, kSr, kFreq);
    return std::vector<double>(out, out + 5);
  };
  for (float quality : {0.0f, 2.0f}) {
    double ref_alias = 0.0;
    const std::vector<double> ref = levels(96.0f, 1.0f, quality, &ref_alias);
    CAPTURE(quality);
    CAPTURE(ref_alias);
    CHECK(ref_alias <= -120.0);
    for (auto [pitch, ratio] : {std::pair{60.0f, 8.0f}, std::pair{48.0f, 16.0f}, std::pair{36.0f, 32.0f}}) {
      CAPTURE(pitch);
      CAPTURE(ratio);
      double alias = 0.0;
      const std::vector<double> got = levels(pitch, ratio, quality, &alias);
      CAPTURE(alias);
      CHECK(alias <= -120.0);
      for (int k = 0; k < 5; ++k) {
        CAPTURE(k + 1);
        CAPTURE(ref[size_t(k)]);
        CAPTURE(got[size_t(k)]);
        CHECK(std::fabs(got[size_t(k)] - ref[size_t(k)]) <= 0.5);
      }
    }
  }
}

TEST_CASE("operator: Pitch is within 0.5 cent from 20 Hz to 5 kHz at 44.1, 48 and 96 kHz and at ratios 0.5, 2 and 7") {
  for (float sr : {44100.0f, 48000.0f, 96000.0f}) {
    auto check_freq = [&](double freq, double ratio, float fine) {
      const int frames = int(std::ceil(std::max(3.0, 40.0 / freq) * double(sr) / 16.0)) * 16;
      Run c;
      c.frames = frames;
      c.sr = sr;
      c.pitch = float(note_for_freq(freq));
      c.ratio = float(ratio);
      c.fine = fine;
      const RigResult r = run_op(c);
      const std::vector<double> wraps = phase_wrap_times(r.outlets[size_t(Operator::kPhase)][0]);
      const double measured = freq_from_crossings(wraps, double(sr));
      const double expected = freq * ratio * std::pow(2.0, double(fine) / 1200.0);
      CAPTURE(sr);
      CAPTURE(freq);
      CAPTURE(ratio);
      CAPTURE(fine);
      CAPTURE(measured);
      CAPTURE(expected);
      CHECK(std::fabs(cents_between(measured, expected)) <= 0.5);
    };
    for (double f : {20.0, 50.0, 100.0, 440.0, 1000.0, 5000.0}) check_freq(f, 1.0, 0.0f);
    if (sr == 48000.0f) {
      for (double ratio : {0.5, 2.0, 7.0}) check_freq(440.0, ratio, 0.0f);
      check_freq(440.0, 1.0, 100.0f);
      check_freq(440.0, 1.0, -100.0f);
    }
  }
  ModuleRig rig = ModuleRig::of<Operator>(RigConfig{.lanes = 1, .block = 16, .sample_rate = kSr, .seed = 17});
  constexpr int kFrames = 96000;
  rig.set_param(Operator::kRatio, const_lanes(1, kFrames, 1.0f));
  rig.set_param(Operator::kFine, const_lanes(1, kFrames, 0.0f));
  rig.set_param(Operator::kLevel, const_lanes(1, kFrames, 1.0f));
  const RigResult r = rig.run(kFrames);
  const double measured = freq_from_crossings(phase_wrap_times(r.outlets[size_t(Operator::kPhase)][0]), kSr);
  const double expected = pmo::math::note_to_freq(60.0f);
  CAPTURE(measured);
  CAPTURE(expected);
  CHECK(std::fabs(cents_between(measured, expected)) <= 0.5);
}

TEST_CASE("operator: Level scales the output linearly and zero Level is silent") {
  constexpr int kFrames = 4800;
  double full_peak = 0.0;
  for (float level : {1.0f, 0.5f, 0.25f, 0.0f}) {
    Run c;
    c.frames = kFrames;
    c.pitch = float(note_for_freq(440.0));
    c.level = level;
    const RigResult r = run_op(c);
    const double peak = peak_abs(r.outlets[size_t(Operator::kOut)]);
    CAPTURE(level);
    CAPTURE(peak);
    if (level == 1.0f) full_peak = peak;
    else CHECK(std::fabs(peak - double(level) * full_peak) <= 1e-5);
    if (level == 0.0f) CHECK(peak == 0.0);
  }
}

TEST_CASE("operator: each Warp Model at Amount 0 is bit-identical to Warp off, and f0 unchanged at Amount 1") {
  constexpr int kFrames = 4 * 48000;
  Run base;
  base.frames = kFrames;
  base.pitch = float(note_for_freq(440.0));
  const RigResult r0 = run_op(base);
  const double f0_base = freq_from_crossings(upward_crossings(r0.outlets[size_t(Operator::kOut)][0]), kSr);
  CHECK(std::fabs(cents_between(f0_base, 440.0)) <= 0.5);
  for (int model = 1; model <= 5; ++model) {
    CAPTURE(model);
    Run c = base;
    c.warp_model = float(model);
    c.warp_amount = 0.0f;
    const RigResult r = run_op(c);
    require_bit_exact(r.outlets[size_t(Operator::kOut)], r0.outlets[size_t(Operator::kOut)]);
    require_bit_exact(r.outlets[size_t(Operator::kPhase)], r0.outlets[size_t(Operator::kPhase)]);
    Run c1 = base;
    c1.warp_model = float(model);
    c1.warp_amount = 1.0f;
    const RigResult r1 = run_op(c1);
    require_clean(r1.outlets[size_t(Operator::kOut)][0]);
    const double f1 = freq_from_crossings(upward_crossings(r1.outlets[size_t(Operator::kOut)][0]), kSr);
    CAPTURE(f1);
    CHECK(std::fabs(cents_between(f1, 440.0)) <= 0.5);
  }
}

TEST_CASE("operator: each Warp Model follows its phase mapping at Amount 0.5 and 1") {
  auto clamp01 = [](double x) { return std::min(1.0, std::max(0.0, x)); };
  auto frac = [](double x) { return x - std::floor(x); };
  auto expected_phase = [&](int model, double p, double amount) {
    if (model == 1) {
      const double d = clamp01(amount);
      const double f = p;
      const double f2 = f * f;
      const double f3 = f2 * f;
      const double off = (d - d * d) * 2.0;
      const double scale = d * 3.0;
      const double mapped = f3 + (scale + off) * (f2 - f3) + (scale - off) * (f - 2.0 * f2 + f3);
      return p + amount * (frac(mapped) - p);
    }
    if (model == 2) {
      const double d = std::min(std::max(1.0 - 0.9 * clamp01(amount), 0.1), 1.0);
      const double c = p - 0.5;
      const double ac = std::fabs(c);
      const double pivot = d * 0.25;
      const double left = ac / d;
      const double right = 0.5 - (0.5 - ac) / (2.0 - d);
      double nc = ac <= pivot ? left : right;
      if (c < 0.0) nc = -nc;
      return p + amount * (frac(nc + 0.5) - p);
    }
    if (model == 3) {
      const double q = (std::floor(p * 8.0) + 0.5) * 0.125;
      return p + amount * (q - p);
    }
    if (model == 4) {
      const double q = std::floor(p * 16.0) * 0.0625;
      return p + amount * (q - p);
    }
    const double w = 0.5 - 0.4 * clamp01(amount);
    const double lo = (p / w) * 0.5;
    const double hi = 0.5 + ((p - w) / (1.0 - w)) * 0.5;
    const double mapped = p < w ? lo : hi;
    return p + amount * (frac(mapped) - p);
  };
  constexpr int kFrames = 4800;
  for (int model = 1; model <= 5; ++model) {
    for (double amount : {0.5, 1.0}) {
      CAPTURE(model);
      CAPTURE(amount);
      Run c;
      c.frames = kFrames;
      c.pitch = float(note_for_freq(440.0));
      c.warp_model = float(model);
      c.warp_amount = float(amount);
      const RigResult r = run_op(c);
      const std::vector<float>& ph = r.outlets[size_t(Operator::kPhase)][0];
      const std::vector<float>& out = r.outlets[size_t(Operator::kOut)][0];
      for (int i = 0; i < kFrames; ++i) {
        const double p = double(ph[size_t(i)]);
        const double want = std::sin(2.0 * kPiD * expected_phase(model, p, amount));
        if (std::fabs(double(out[size_t(i)]) - want) > 2e-4) {
          CAPTURE(i);
          CAPTURE(p);
          CAPTURE(out[size_t(i)]);
          CAPTURE(want);
          CHECK(std::fabs(double(out[size_t(i)]) - want) <= 2e-4);
          break;
        }
      }
    }
  }
}

TEST_CASE("operator: a rising edge at Sync sets phase 0 in that exact sample") {
  constexpr int kFrames = 48000;
  constexpr int kEdge = 7000;
  LaneSignals sync(1, std::vector<float>(size_t(kFrames), 0.0f));
  for (int i = kEdge; i < kFrames; ++i) sync[0][size_t(i)] = 1.0f;
  Run c;
  c.frames = kFrames;
  c.pitch = float(note_for_freq(440.0));
  c.sync_sig = sync;
  const RigResult r = run_op(c);
  const std::vector<float>& ph = r.outlets[size_t(Operator::kPhase)][0];
  CHECK(pmot::bits(ph[size_t(kEdge)]) == pmot::bits(0.0f));
  CHECK(ph[size_t(kEdge + 1)] > ph[size_t(kEdge)]);
}

TEST_CASE("operator: a Phase Cable into Sync makes f0 equal the master within 0.5 cent") {
  constexpr int kFrames = 4 * 48000;
  Run master;
  master.frames = kFrames;
  master.pitch = float(note_for_freq(220.0));
  const RigResult rm = run_op(master);
  Run c;
  c.frames = kFrames;
  c.pitch = float(note_for_freq(110.0));
  c.sync_sig = rm.outlets[size_t(Operator::kPhase)];
  const RigResult r = run_op(c);
  const std::vector<float>& ph = r.outlets[size_t(Operator::kPhase)][0];
  std::vector<double> drops;
  for (size_t i = 1; i < ph.size(); ++i)
    if (ph[i] < ph[i - 1] - 0.25f) drops.push_back(double(i));
  const double measured = freq_from_crossings(drops, kSr);
  CAPTURE(measured);
  CHECK(std::fabs(cents_between(measured, 220.0)) <= 0.5);
}

TEST_CASE("operator: a Sync wrap sets phase to the target and restarts phase compensation") {
  constexpr int kFrames = 2048;
  constexpr int kWrap = 1000;
  LaneSignals sync(1, std::vector<float>(size_t(kFrames), 0.9f));
  for (int i = kWrap; i < kFrames; ++i) sync[0][size_t(i)] = 0.1f;
  Run c;
  c.frames = kFrames;
  c.pitch = float(note_for_freq(440.0));
  c.sync_sig = sync;
  const RigResult r = run_op(c);
  const std::vector<float>& ph = r.outlets[size_t(Operator::kPhase)][0];
  const float f0 = pmo::math::note_to_freq(float(note_for_freq(440.0)));
  const float inc = f0 * 1.0f * (1.0f / kSr);
  float phase = 0.0f;
  float comp = 0.0f;
  for (int i = 0; i < kFrames; ++i) {
    if (i == kWrap) {
      phase = 0.1f;
      comp = 0.0f;
    }
    if (!pmot::same(ph[size_t(i)], phase)) {
      CAPTURE(i);
      CAPTURE(ph[size_t(i)]);
      CAPTURE(phase);
      CHECK(pmot::same(ph[size_t(i)], phase));
      break;
    }
    const float y_inc = inc - comp;
    const float t = phase + y_inc;
    comp = (t - phase) - y_inc;
    phase = t - std::floor(t);
  }
}

TEST_CASE("operator: a rising edge at Reset sets phase 0 in that exact sample at each Quality") {
  constexpr int kFrames = 48000;
  constexpr int kEdge = 10000;
  LaneSignals reset_sig(1, std::vector<float>(size_t(kFrames), 0.0f));
  for (int i = kEdge; i < kEdge + 64; ++i) reset_sig[0][size_t(i)] = 1.0f;
  for (int q = 0; q < 3; ++q) {
    CAPTURE(q);
    Run c;
    c.frames = kFrames;
    c.pitch = float(note_for_freq(440.0));
    c.quality = float(q);
    c.reset_sig = reset_sig;
    const RigResult r = run_op(c);
    const std::vector<float>& ph = r.outlets[size_t(Operator::kPhase)][0];
    const std::vector<float>& out = r.outlets[size_t(Operator::kOut)][0];
    CHECK(pmot::bits(ph[size_t(kEdge)]) == pmot::bits(0.0f));
    if (q == 0) CHECK(pmot::bits(out[size_t(kEdge)]) == pmot::bits(0.0f));
    CHECK(ph[size_t(kEdge + 1)] > ph[size_t(kEdge)]);
  }
}

TEST_CASE("operator: reset clears every interpolated history state at Quality 4x") {
  const std::vector<LaneSignals> reset = render_operator_reset(true, 0);
  const std::vector<LaneSignals> fresh = render_operator_reset(false, 8);
  require_bit_exact(reset[size_t(Operator::kOut)], fresh[size_t(Operator::kOut)]);
  require_bit_exact(reset[size_t(Operator::kPhase)], fresh[size_t(Operator::kPhase)]);
}

TEST_CASE("operator: PM is clamped at 32 cycles") {
  constexpr int kFrames = 4800;
  Run base;
  base.frames = kFrames;
  base.pitch = float(note_for_freq(440.0));
  const RigResult r0 = run_op(base);
  Run c = base;
  c.pm_sig = const_lanes(1, kFrames, float(32.2 * 2.0 * kPiD));
  const RigResult r = run_op(c);
  const std::vector<float>& x0 = r0.outlets[size_t(Operator::kOut)][0];
  const std::vector<float>& x = r.outlets[size_t(Operator::kOut)][0];
  double worst = 0.0;
  for (int i = 0; i < kFrames; ++i) worst = std::max(worst, double(std::fabs(x[size_t(i)] - x0[size_t(i)])));
  CAPTURE(worst);
  CHECK(worst <= 1e-3);
}

TEST_CASE("operator: a small drop on Sync without a rising edge does not reset the phase") {
  constexpr int kFrames = 4800;
  LaneSignals sync(1, std::vector<float>(size_t(kFrames), 0.4f));
  for (int i = 4000; i < kFrames; ++i) sync[0][size_t(i)] = 0.3f;
  Run base;
  base.frames = kFrames;
  base.pitch = float(note_for_freq(440.0));
  const RigResult r0 = run_op(base);
  Run c = base;
  c.sync_sig = sync;
  const RigResult r = run_op(c);
  require_bit_exact(r.outlets[size_t(Operator::kOut)], r0.outlets[size_t(Operator::kOut)]);
  require_bit_exact(r.outlets[size_t(Operator::kPhase)], r0.outlets[size_t(Operator::kPhase)]);
}

TEST_CASE("operator: Feedback smoothing follows the one-pole per internal step at each Quality") {
  constexpr int kFrames = 4800;
  const float pitch = float(note_for_freq(220.0));
  const double f0 = double(pmo::math::note_to_freq(pitch));
  const double fb = 0.5;
  const double fb_cycles = fb * fb * 0.25;
  float base2[4] = {};
  float base4[8] = {};
  float coeff2[24] = {};
  float coeff4[24] = {};
  ref_init_fir(base2, 4, 0.25);
  ref_init_fir(base4, 8, 0.125);
  const int taps2 = ref_convolve_pow(coeff2, base2, 4, 3);
  const int taps4 = ref_convolve_pow(coeff4, base4, 8, 3);
  for (int q = 0; q < 3; ++q) {
    const int os = 1 << q;
    Run c;
    c.frames = kFrames;
    c.pitch = pitch;
    c.feedback = float(fb);
    c.quality = float(q);
    const RigResult r = run_op(c);
    const std::vector<float>& x = r.outlets[size_t(Operator::kOut)][0];
    const double coeff = 1.0 - std::exp(std::log(0.95) * (192000.0 / (double(kSr) * double(os))));
    double phase = 0.0;
    double smooth = 0.0;
    double sample = 0.0;
    double hist[24] = {};
    int hist_pos = 0;
    int sub_count = 0;
    const int taps = q == 1 ? taps2 : q == 2 ? taps4 : 0;
    const float* filt = q == 1 ? coeff2 : coeff4;
    double worst = 0.0;
    for (int i = 0; i < kFrames; ++i) {
      for (int j = 0; j < os; ++j) {
        const double y = std::sin(2.0 * kPiD * (phase + fb_cycles * smooth));
        smooth += (y - smooth) * coeff;
        if (os > 1) {
          hist[hist_pos] = y;
          hist_pos = (hist_pos + 1) % taps;
          if (++sub_count == os) {
            sub_count = 0;
            double acc = 0.0;
            for (int d = 0; d < taps; ++d) {
              int idx = hist_pos - 1 - d;
              idx %= taps;
              if (idx < 0) idx += taps;
              acc += hist[idx] * double(filt[d]);
            }
            sample = acc;
          }
        } else {
          sample = y;
        }
        phase += f0 / (double(kSr) * double(os));
        phase -= std::floor(phase);
      }
      worst = std::max(worst, std::fabs(double(x[size_t(i)]) - sample));
    }
    CAPTURE(q);
    CAPTURE(worst);
    CHECK(worst <= 5e-4);
  }
}

TEST_CASE("operator: through-zero FM at the carrier frequency leaves f0 unchanged and stays finite") {
  constexpr int kFrames = 2 * 48000;
  Run c;
  c.frames = kFrames;
  c.pitch = float(note_for_freq(440.0));
  c.fm_sig = sine_sig(1, kFrames, 440.0, kSr, 2.0);
  const RigResult r = run_op(c);
  require_clean(r.outlets[size_t(Operator::kOut)][0]);
  const auto f0 = pmo::analyze::estimate_f0(r.outlets[size_t(Operator::kOut)][0], kSr);
  REQUIRE(f0.valid);
  CAPTURE(f0.hz);
  CHECK(std::fabs(cents_between(f0.hz, 440.0)) <= 0.5);
}

TEST_CASE("operator: linear through-zero FM advances phase by base frequency times one plus FM every sample") {
  constexpr int kFrames = 4096;
  const double base = double(pmo::math::note_to_freq(float(note_for_freq(440.0))));
  for (double fm : {-1.5, -0.5, 0.0, 0.5, 1.5}) {
    CAPTURE(fm);
    Run c;
    c.frames = kFrames;
    c.pitch = float(note_for_freq(440.0));
    c.fm_sig = const_lanes(1, kFrames, float(fm));
    const RigResult r = run_op(c);
    const std::vector<float>& ph = r.outlets[size_t(Operator::kPhase)][0];
    const double expected = base * (1.0 + fm) / double(kSr);
    for (int i = 1; i < kFrames; ++i) {
      double d = double(ph[size_t(i)]) - double(ph[size_t(i - 1)]);
      if (d > 0.5) d -= 1.0;
      if (d < -0.5) d += 1.0;
      if (std::fabs(d - expected) > 4e-6) {
        CAPTURE(i);
        CAPTURE(d);
        CAPTURE(expected);
        CHECK(std::fabs(d - expected) <= 4e-6);
        break;
      }
    }
    if (fm < -1.0) CHECK(expected < 0.0);
  }
}

TEST_CASE("operator: moving FM at Quality 4x matches the Bessel spectrum") {
  constexpr int kFrames = 2 * 48000;
  constexpr size_t kSkip = 24000;
  constexpr size_t kLen = 48000;
  const double f0 = double(pmo::math::note_to_freq(float(note_for_freq(440.0))));
  const double fm = 200.0;
  const double depth = 0.5;
  const double beta = f0 * depth / fm;
  Run ref;
  ref.frames = kFrames;
  ref.pitch = float(note_for_freq(440.0));
  ref.quality = 2.0f;
  const RigResult rref = run_op(ref);
  const double carrier_ref = amplitude_at(rref.outlets[size_t(Operator::kOut)][0], kSkip, kLen, f0, kSr);
  CAPTURE(carrier_ref);
  CHECK(std::fabs(db_of(carrier_ref)) <= 0.1);
  Run c = ref;
  c.fm_sig = sine_sig(1, kFrames, fm, kSr, depth);
  const RigResult r = run_op(c);
  const std::vector<float>& x = r.outlets[size_t(Operator::kOut)][0];
  for (int n = -8; n <= 8; ++n) {
    const double expected = std::fabs(bessel_j_signed(n, beta));
    if (db_of(expected) < -60.0) continue;
    double f = std::fabs(f0 + double(n) * fm);
    bool collides = false;
    for (int n2 = -8; n2 <= 8; ++n2) {
      if (n2 == n) continue;
      if (std::fabs(std::fabs(f0 + double(n2) * fm) - f) < 1.0) collides = true;
    }
    if (collides) continue;
    const double measured = amplitude_at(x, kSkip, kLen, f, kSr) / carrier_ref;
    CAPTURE(n);
    CAPTURE(f);
    CAPTURE(measured);
    CAPTURE(expected);
    CHECK(std::fabs(db_of(measured) - db_of(expected)) <= 0.2);
  }
}

TEST_CASE("operator: 60 s stability with audio-rate extreme modulation at each Quality") {
  constexpr int kFrames = 60 * 48000;
  LaneSignals pm = sine_sig(1, kFrames, 211.0, kSr, 32.0 * 2.0 * kPiD);
  LaneSignals fm = sine_sig(1, kFrames, 173.0, kSr, 32.0);
  LaneSignals pitch_sig(1, std::vector<float>(size_t(kFrames)));
  LaneSignals warp_sig(1, std::vector<float>(size_t(kFrames)));
  for (int i = 0; i < kFrames; ++i) {
    pitch_sig[0][size_t(i)] = float(69.0 + 12.0 * std::sin(2.0 * kPiD * 997.0 * double(i) / double(kSr)));
    warp_sig[0][size_t(i)] = float(0.5 + 0.5 * std::sin(2.0 * kPiD * 1499.0 * double(i) / double(kSr)));
  }
  for (int q = 0; q < 3; ++q) {
    for (int model : {1, 2, 3, 4, 5}) {
      CAPTURE(q);
      CAPTURE(model);
      Run c;
      c.frames = kFrames;
      c.quality = float(q);
      c.ratio = 2.0f;
      c.feedback = 1.0f;
      c.warp_model = float(model);
      c.pm_sig = pm;
      c.fm_sig = fm;
      c.pitch_sig = pitch_sig;
      c.warp_amount_sig = warp_sig;
      const RigResult r = run_op(c);
      CHECK(require_stable(r, 1.0) <= 1.0);
    }
  }
}

TEST_CASE("operator: output is bit-identical at block sizes 1, 4, 16 and 64") {
  constexpr int kFrames = 16384;
  for (float quality : {0.0f, 1.0f, 2.0f}) {
    for (int model : {0, 1, 3}) {
      CAPTURE(quality);
      CAPTURE(model);
      auto run_at = [&](int block) {
        Run c;
        c.frames = kFrames;
        c.block = block;
        c.pitch = float(note_for_freq(330.0));
        c.ratio = 1.5f;
        c.feedback = 0.6f;
        c.warp_model = float(model);
        c.quality = quality;
        c.pm_sig = sine_sig(1, kFrames, 111.0, kSr, 3.0);
        c.fm_sig = sine_sig(1, kFrames, 77.0, kSr, 0.7);
        LaneSignals warp(1, std::vector<float>(size_t(kFrames)));
        for (int i = 0; i < kFrames; ++i)
          warp[0][size_t(i)] = float(0.5 + 0.5 * std::sin(2.0 * kPiD * 9.0 * double(i) / double(kSr)));
        c.warp_amount_sig = warp;
        LaneSignals fb(1, std::vector<float>(size_t(kFrames)));
        for (int i = 0; i < kFrames; ++i)
          fb[0][size_t(i)] = float(0.5 + 0.5 * std::sin(2.0 * kPiD * 5.0 * double(i) / double(kSr)));
        c.feedback_sig = fb;
        return run_op(c);
      };
      const RigResult ref = run_at(1);
      for (int block : {4, 16, 64}) {
        const RigResult r = run_at(block);
        require_bit_exact(ref.outlets[size_t(Operator::kOut)], r.outlets[size_t(Operator::kOut)]);
        require_bit_exact(ref.outlets[size_t(Operator::kPhase)], r.outlets[size_t(Operator::kPhase)]);
      }
    }
  }
}

TEST_CASE("operator: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes and each sample rate") {
  constexpr int kFrames = 8192;
  for (float sr : {44100.0f, 48000.0f, 96000.0f}) {
    for (int lanes : {1, 4, 5, 16}) {
      for (float quality : {0.0f, 1.0f, 2.0f}) {
        for (int model : {0, 2, 5}) {
          CAPTURE(sr);
          CAPTURE(lanes);
          CAPTURE(quality);
          CAPTURE(model);
          Run c;
          c.lanes = lanes;
          c.frames = kFrames;
          c.sr = sr;
          c.pitch = float(note_for_freq(262.0));
          c.ratio = 1.25f;
          c.feedback = 0.4f;
          c.warp_model = float(model);
          c.warp_amount = 0.7f;
          c.quality = quality;
          c.pm_sig = sine_sig(lanes, kFrames, 97.0, double(sr), 2.0);
          c.fm_sig = sine_sig(lanes, kFrames, 61.0, double(sr), 0.5);
          LaneSignals reset_sig(lanes, std::vector<float>(size_t(kFrames), 0.0f));
          LaneSignals sync_sig(lanes, std::vector<float>(size_t(kFrames)));
          for (int l = 0; l < lanes; ++l) {
            for (int i = 2000; i < 2010; ++i) reset_sig[size_t(l)][size_t(i)] = 1.0f;
            for (int i = 0; i < kFrames; ++i)
              sync_sig[size_t(l)][size_t(i)] = float(std::fmod(double(i) * 0.0021 + 0.13 * l, 1.0));
          }
          c.reset_sig = reset_sig;
          c.sync_sig = sync_sig;
          const RigResult a = run_op<OperatorScalar>(c);
          const RigResult b = run_op<Operator>(c);
          require_bit_exact(a.outlets[size_t(Operator::kOut)], b.outlets[size_t(Operator::kOut)]);
          require_bit_exact(a.outlets[size_t(Operator::kPhase)], b.outlets[size_t(Operator::kPhase)]);
        }
      }
    }
  }
}

TEST_CASE("operator: CPU bench at 48 kHz block 16 16 Lanes") {
  constexpr int kFrames = 48000;
  for (int q = 0; q < 3; ++q) {
    Run c;
    c.lanes = 16;
    c.frames = kFrames;
    c.pitch = float(note_for_freq(440.0));
    c.feedback = 0.5f;
    c.warp_model = 1.0f;
    c.warp_amount = 0.5f;
    c.quality = float(q);
    c.pm_sig = sine_sig(16, kFrames, 220.0, kSr, 1.0);
    c.fm_sig = sine_sig(16, kFrames, 110.0, kSr, 0.3);
    ModuleRig rig = ModuleRig::of<Operator>(
        RigConfig{.lanes = 16, .block = 16, .sample_rate = kSr, .seed = 41});
    rig.set_inlet(Operator::kPitch, const_lanes(16, kFrames, c.pitch));
    rig.set_inlet(Operator::kPm, *c.pm_sig);
    rig.set_inlet(Operator::kFm, *c.fm_sig);
    rig.set_param(Operator::kRatio, const_lanes(16, kFrames, 1.0f));
    rig.set_param(Operator::kFine, const_lanes(16, kFrames, 0.0f));
    rig.set_param(Operator::kLevel, const_lanes(16, kFrames, 1.0f));
    rig.set_param(Operator::kFeedback, const_lanes(16, kFrames, 0.5f));
    rig.set_param(Operator::kWarpModel, const_lanes(16, kFrames, 1.0f));
    rig.set_param(Operator::kWarpAmount, const_lanes(16, kFrames, 0.5f));
    rig.set_param(Operator::kQuality, const_lanes(16, kFrames, float(q)));
    const double ns = rig.bench(1.0);
    const char* names[3] = {"operator_1x", "operator_2x", "operator_4x"};
    std::printf("BENCH %s ns_per_lane_second=%.1f percent_one_core_per_voice=%.5f\n", names[q], ns,
                percent_of_one_core(ns));
    CHECK(std::isfinite(ns));
    CHECK(ns > 0.0);
#ifndef PMO_MODULE_CHECKS_SANITIZED
    if (q == 0) CHECK(ns <= 5.0e6);
#endif
  }
}

TEST_CASE("operator: resetting one Lane leaves the others bit-identical (shared)") {
  check_reset_one_lane_leaves_others_bit_identical<Operator>();
}
