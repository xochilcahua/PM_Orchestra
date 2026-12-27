// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/analyze/measure.h>
#include <pmo/module_instance.h>
#include <pmo/registry.h>
#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "additive/additive.h"
#include "knob_steps.h"
#include "module_checks.h"

using namespace pmot::module_checks;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;
using pmo::additive::Additive;
using pmo::additive::AdditiveScalar;

namespace {

constexpr double kPiD = 3.14159265358979323846;

struct Run {
  int lanes = 1;
  int frames = 48000;
  float sr = 48000.0f;
  int block = 16;
  float pitch = 69.0f;
  float model = 0.0f;
  float centroid = 0.5f;
  float slope = 0.5f;
  float bumps = 0.0f;
  float harmonics = 24.0f;
  float coarse = 0.0f;
  float fine = 0.0f;
  uint64_t seed = 17;
  std::optional<LaneSignals> pitch_sig;
  std::optional<LaneSignals> fm_sig;
  std::optional<LaneSignals> centroid_sig;
  std::optional<LaneSignals> slope_sig;
  std::optional<LaneSignals> bumps_sig;
  std::optional<LaneSignals> harmonics_sig;
  std::optional<LaneSignals> coarse_sig;
  std::optional<LaneSignals> fine_sig;
};

template <class M = Additive>
RigResult run_add(const Run& c) {
  ModuleRig rig = ModuleRig::of<M>(
      RigConfig{.lanes = c.lanes, .block = c.block, .sample_rate = c.sr, .seed = c.seed});
  if (c.pitch_sig)
    rig.set_inlet(Additive::kPitch, *c.pitch_sig);
  else
    rig.set_inlet(Additive::kPitch, const_lanes(c.lanes, c.frames, c.pitch));
  if (c.fm_sig) rig.set_inlet(Additive::kFm, *c.fm_sig);
  if (c.centroid_sig)
    rig.set_param(Additive::kCentroid, *c.centroid_sig);
  else
    rig.set_param(Additive::kCentroid, const_lanes(c.lanes, c.frames, c.centroid));
  if (c.slope_sig)
    rig.set_param(Additive::kSlope, *c.slope_sig);
  else
    rig.set_param(Additive::kSlope, const_lanes(c.lanes, c.frames, c.slope));
  if (c.bumps_sig)
    rig.set_param(Additive::kBumps, *c.bumps_sig);
  else
    rig.set_param(Additive::kBumps, const_lanes(c.lanes, c.frames, c.bumps));
  rig.set_param(Additive::kModel, const_lanes(c.lanes, c.frames, c.model));
  if (c.harmonics_sig)
    rig.set_param(Additive::kHarmonics, *c.harmonics_sig);
  else
    rig.set_param(Additive::kHarmonics, const_lanes(c.lanes, c.frames, c.harmonics));
  if (c.coarse_sig)
    rig.set_param(Additive::kCoarse, *c.coarse_sig);
  else
    rig.set_param(Additive::kCoarse, const_lanes(c.lanes, c.frames, c.coarse));
  if (c.fine_sig)
    rig.set_param(Additive::kFine, *c.fine_sig);
  else
    rig.set_param(Additive::kFine, const_lanes(c.lanes, c.frames, c.fine));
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

double signed_sine_amplitude(const std::vector<float>& x, size_t start, size_t len, double freq, double sr) {
  const double theta = -2.0 * kPiD * freq / sr;
  const double wr = std::cos(theta), wi = std::sin(theta);
  double zr = 1.0, zi = 0.0, sumi = 0.0;
  for (size_t n = 0; n < len; ++n) {
    const double v = double(x[start + n]);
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
  return -2.0 * sumi / double(len);
}

std::array<double, 24> spectrum_expected(double centroid, double slope, double bumps, int count) {
  const double raw_slope = slope * (1.0 - 0.6 * bumps);
  const double steep = 1.0 - (1.0 - 0.01 - 0.995 / 4.0) * std::exp2(0.8 * (0.5 - raw_slope));
  const double slope_p = raw_slope > 0.5 ? steep : 0.01 + 0.995 * raw_slope * raw_slope;
  const double bumps_p = 16.0 * bumps * bumps;
  const double n = double(count - 1);
  const double margin = (1.0 / slope_p - 1.0) / (1.0 + bumps_p);
  const double center = centroid * (n + margin) - 0.5 * margin;
  std::array<double, 24> out{};
  double sum = 0.001;
  for (int i = 0; i < count; ++i) {
    const double order = std::fabs(double(i) - center) * slope_p;
    double gain = 1.0 - order;
    gain += std::fabs(gain);
    gain *= gain;
    const double b = 0.25 + order * bumps_p;
    gain *= 1.0 + std::sin(2.0 * kPiD * b);
    gain *= gain;
    gain *= gain;
    out[size_t(i)] = gain;
    sum += gain;
  }
  for (int i = 0; i < count; ++i) out[size_t(i)] /= sum;
  return out;
}

double cents_between(double measured, double expected) { return 1200.0 * std::log2(measured / expected); }
float note_for_freq(double freq) { return float(69.0 + 12.0 * std::log2(freq / 440.0)); }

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

std::complex<double> goertzel_hann(const std::vector<float>& x, size_t start, size_t len, double freq, double sr) {
  std::complex<double> z{1.0, 0.0};
  const std::complex<double> w = std::polar(1.0, -2.0 * kPiD * freq / sr);
  std::complex<double> sum{0.0, 0.0};
  for (size_t n = 0; n < len; ++n) {
    const double win = 0.5 - 0.5 * std::cos(2.0 * kPiD * double(n) / double(len - 1));
    sum += double(x[start + n]) * win * z;
    z *= w;
    if ((n & 4095) == 4095) z /= std::abs(z);
  }
  return sum;
}

double component_freq(const std::vector<float>& x, size_t start, size_t len, double approx, double sr) {
  const size_t half = len / 2;
  const std::complex<double> z1 = goertzel_hann(x, start, half, approx, sr);
  const std::complex<double> z2 = goertzel_hann(x, start + half, half, approx, sr);
  const double dt = double(half) / sr;
  const double dphi = std::arg(z2 * std::conj(z1));
  const double expected_advance = 2.0 * kPiD * approx * dt;
  const double cycles = std::round((expected_advance - dphi) / (2.0 * kPiD));
  return (dphi + 2.0 * kPiD * cycles) / (2.0 * kPiD * dt);
}

std::vector<LaneSignals> render_additive_reset(bool reset_mid, int first_block, float model) {
  constexpr int kBlock = 16;
  constexpr int kBlocks = 20;
  constexpr int kReset = 8;
  const auto entry = pmo::entry_of<Additive>();
  const pmo::ModuleInfo& info = *entry.info;
  std::unique_ptr<pmo::ModuleInstance> inst = entry.make(4);
  inst->prepare(pmo::Setup{48000.0f, kBlock});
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
    fill_in(Additive::kPitch, after ? 69.0f : 57.0f);
    fill_in(Additive::kFm, after ? -0.7f : 0.3f);
    fill_par(Additive::kModel, model);
    fill_par(Additive::kCentroid, after ? 0.85f : 0.2f);
    fill_par(Additive::kSlope, after ? 0.6f : 0.3f);
    fill_par(Additive::kBumps, after ? 0.7f : 0.1f);
    fill_par(Additive::kHarmonics, after ? 12.0f : 24.0f);
    fill_par(Additive::kCoarse, after ? 7.0f : -12.0f);
    fill_par(Additive::kFine, after ? 40.0f : -50.0f);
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

TEST_CASE("additive: ports and Parameters match the ticket") {
  REQUIRE(Additive::info.inlets.size() == 2);
  CHECK(std::string(Additive::info.inlets[size_t(Additive::kPitch)].id) == "pitch");
  CHECK(std::string(Additive::info.inlets[size_t(Additive::kFm)].id) == "fm");
  REQUIRE(Additive::info.outlets.size() == 2);
  CHECK(std::string(Additive::info.outlets[size_t(Additive::kOut)].id) == "out");
  CHECK(std::string(Additive::info.outlets[size_t(Additive::kAux)].id) == "aux");
  const auto& model = Additive::info.params[size_t(Additive::kModel)];
  CHECK(model.unit == pmo::Unit::Choice);
  CHECK(int(model.max) == 1);
  REQUIRE(model.options.size() == 2);
  CHECK(std::string(model.options[0]) == "Integer");
  CHECK(std::string(model.options[1]) == "Organ");
  CHECK(Additive::info.params[size_t(Additive::kHarmonics)].min == 1.0f);
  CHECK(Additive::info.params[size_t(Additive::kHarmonics)].max == 24.0f);
  CHECK(Additive::info.params[size_t(Additive::kHarmonics)].def == 24.0f);
  const auto& coarse = Additive::info.params[size_t(Additive::kCoarse)];
  CHECK(coarse.unit == pmo::Unit::Semitones);
  CHECK(coarse.min == -48.0f);
  CHECK(coarse.max == 48.0f);
  CHECK(coarse.def == 0.0f);
  const auto& fine = Additive::info.params[size_t(Additive::kFine)];
  CHECK(fine.min == -100.0f);
  CHECK(fine.max == 100.0f);
  CHECK(fine.def == 0.0f);
  for (int p : {Additive::kCentroid, Additive::kSlope, Additive::kBumps}) {
    CHECK(Additive::info.params[size_t(p)].min == 0.0f);
    CHECK(Additive::info.params[size_t(p)].max == 1.0f);
  }
  CHECK(Additive::info.params[size_t(Additive::kCentroid)].def == 0.5f);
  CHECK(Additive::info.params[size_t(Additive::kSlope)].def == 0.5f);
  CHECK(Additive::info.params[size_t(Additive::kBumps)].def == 0.0f);
}

TEST_CASE("additive: measured harmonic amplitudes match the spectrum function at 110 Hz") {
  const double settings[6][3] = {{0.2, 0.3, 0.0}, {0.5, 0.5, 0.5}, {0.8, 0.2, 0.8},
                                 {0.1, 0.9, 0.2}, {0.6, 0.05, 1.0}, {0.35, 0.7, 0.35}};
  constexpr int kFrames = 4 * 48000;
  for (const auto& s : settings) {
    CAPTURE(s[0]);
    CAPTURE(s[1]);
    CAPTURE(s[2]);
    Run c;
    c.frames = kFrames;
    c.pitch = note_for_freq(110.0);
    c.centroid = float(s[0]);
    c.slope = float(s[1]);
    c.bumps = float(s[2]);
    const RigResult r = run_add(c);
    const std::vector<float>& x = r.outlets[size_t(Additive::kOut)][0];
    const auto expected = spectrum_expected(s[0], s[1], s[2], 24);
    for (int k = 1; k <= 24; ++k) {
      const double fade = 1.0 - 2.0 * double(k) * 110.0 / 48000.0;
      const double want = expected[size_t(k - 1)] * fade;
      if (db_of(want) < -60.0) continue;
      const double measured = amplitude_at(x, 3 * 48000, 48000, double(k) * 110.0, 48000.0);
      CAPTURE(k);
      CAPTURE(measured);
      CAPTURE(want);
      CHECK(std::fabs(db_of(measured) - db_of(want)) <= 0.1);
    }
  }
}

TEST_CASE("additive: every tenth of Slope thins the spectrum up to a single harmonic") {
  const auto neighbour_db = [](float slope, float bumps) {
    float gains[24];
    pmo::additive::spectrum_targets<float>(0.0f, slope, bumps, 24, gains);
    float sum = 0.0f;
    for (int i = 1; i < 24; ++i) sum += gains[i] * gains[i];
    return 10.0 * std::log10(double(sum) / double(gains[0] * gains[0]) + 1e-12);
  };
  double before = neighbour_db(0.0f, 0.0f);
  for (int step = 1; step <= 10; ++step) {
    const double now = neighbour_db(float(step) / 10.0f, 0.0f);
    CAPTURE(step);
    CHECK(now < before - 0.2);
    CHECK(now > -66.0);
    before = now;
  }
  CHECK(before < -40.0);
}

TEST_CASE("additive: the first tenth of Slope is heard with 24 harmonics and with 8 drawbars") {
  for (int count : {8, 24}) {
    const auto edge_db = [count](float slope) {
      float gains[24];
      pmo::additive::spectrum_targets<float>(0.5f, slope, 0.0f, count, gains);
      return 20.0 * std::log10(double(gains[0]) / double(gains[count / 2]));
    };
    CAPTURE(count);
    CHECK(edge_db(0.1f) < edge_db(0.0f) - (count == 24 ? 3.0 : 1.5));
  }
}

TEST_CASE("additive: no Centroid falls silent at any Slope") {
  for (int count : {8, 12, 24})
    for (float bumps : {0.0f, 0.5f})
      for (float slope = 0.0f; slope <= 1.0f; slope += 0.125f)
        for (int step = 0; step <= 200; ++step) {
          float gains[24];
          pmo::additive::spectrum_targets<float>(float(step) / 200.0f, slope, bumps, count, gains);
          float sum = 0.0f;
          for (int i = 0; i < count; ++i) sum += gains[i];
          CAPTURE(count);
          CAPTURE(bumps);
          CAPTURE(slope);
          CAPTURE(step);
          CHECK(sum > 0.5f);
        }
}

TEST_CASE("additive: nothing above Nyquist and exact fade from 1 kHz to 10 kHz") {
  const double slope = 0.5, bumps = 0.25, centroid = 0.5;
  const auto expected = spectrum_expected(centroid, slope, bumps, 24);
  for (float sr : {44100.0f, 48000.0f, 96000.0f}) {
    const int sec = int(sr);
    for (int f_int = 1000; f_int <= 10000; f_int += 1000) {
      CAPTURE(sr);
      CAPTURE(f_int);
      Run c;
      c.frames = (2 * sec + 15) / 16 * 16;
      c.sr = sr;
      c.pitch = note_for_freq(double(f_int));
      c.centroid = float(centroid);
      c.slope = float(slope);
      c.bumps = float(bumps);
      const RigResult r = run_add(c);
      const std::vector<float>& x = r.outlets[size_t(Additive::kOut)][0];
      for (int k = 1; k <= 24; ++k) {
        const double fk = double(k) * double(f_int);
        const double fade = 1.0 - 2.0 * fk / double(sr);
        if (fk < 0.5 * double(sr) && fade > 0.01) {
          const double want = expected[size_t(k - 1)] * fade;
          if (db_of(want) < -80.0) continue;
          const double measured = amplitude_at(x, size_t(c.frames - sec), size_t(sec), fk, double(sr));
          CAPTURE(k);
          CAPTURE(measured);
          CAPTURE(want);
          CHECK(std::fabs(db_of(measured) - db_of(want)) <= 0.1);
        } else if (fk >= 0.5 * double(sr)) {
          const double folded = double(sr) - fk;
          bool coincides = false;
          for (int k2 = 1; k2 <= 24; ++k2) {
            if (k2 == k) continue;
            const double f2 = double(k2) * double(f_int);
            if (f2 < 0.5 * double(sr) && std::fabs(f2 - folded) < 1.0) coincides = true;
          }
          if (coincides || folded <= 0.0) continue;
          const double measured = amplitude_at(x, size_t(c.frames - sec), size_t(sec), folded, double(sr));
          CAPTURE(k);
          CAPTURE(folded);
          CAPTURE(measured);
          CHECK(db_of(measured) <= -90.0);
        }
      }
    }
  }
}

TEST_CASE("additive: stepped Centroid has the 10 ms one-pole decay time constant") {
  constexpr int kFrames = 2 * 48000;
  constexpr int kStep = 24000;
  LaneSignals centroid(1, std::vector<float>(size_t(kFrames)));
  for (int i = 0; i < kFrames; ++i) centroid[0][size_t(i)] = i < kStep ? 0.0f : 1.0f;
  Run c;
  c.frames = kFrames;
  c.pitch = note_for_freq(440.0);
  c.slope = 0.5f;
  c.bumps = 0.2f;
  c.harmonics = 1.0f;
  c.centroid_sig = centroid;
  const RigResult r = run_add(c);
  const std::vector<float>& x = r.outlets[size_t(Additive::kOut)][0];
  const double f0 = double(pmo::math::note_to_freq(note_for_freq(440.0)));
  auto phase_at = [&](int n) {
    const double p = double(n) * f0 / 48000.0;
    return p - std::floor(p);
  };
  int n1 = kStep + 400;
  while (n1 < kStep + 700 &&
         (std::fabs(std::sin(2.0 * kPiD * phase_at(n1))) < 0.5 ||
          std::fabs(std::sin(2.0 * kPiD * phase_at(n1 + 480))) < 0.5))
    ++n1;
  const int n2 = n1 + 480;
  const double s1 = std::sin(2.0 * kPiD * phase_at(n1));
  const double s2 = std::sin(2.0 * kPiD * phase_at(n2));
  REQUIRE(std::fabs(s1) >= 0.5);
  REQUIRE(std::fabs(s2) >= 0.5);
  const double e1 = double(x[size_t(n1)]) / s1;
  const double e2 = double(x[size_t(n2)]) / s2;
  const double measured = e2 / e1;
  const double coeff = 1.0 - std::exp(-1.0 / (0.01 * 48000.0));
  const double expected = std::pow(1.0 - coeff, 480.0);
  CAPTURE(n1);
  CAPTURE(e1);
  CAPTURE(e2);
  CAPTURE(measured);
  CAPTURE(expected);
  CHECK(std::fabs(measured - expected) <= 0.02 * expected);
}

TEST_CASE("additive: flat spectrum matches the fade at every harmonic and total alias is at most -90 dB") {
  const double centroid = 0.5, slope = 0.0, bumps = 0.0;
  const auto expected = spectrum_expected(centroid, slope, bumps, 24);
  for (float sr : {44100.0f, 48000.0f, 96000.0f}) {
    const int sec = int(sr);
    for (int f_int = 1000; f_int <= 10000; f_int += 1000) {
      CAPTURE(sr);
      CAPTURE(f_int);
      Run c;
      c.frames = (2 * sec + 15) / 16 * 16;
      c.sr = sr;
      c.pitch = note_for_freq(double(f_int));
      c.centroid = float(centroid);
      c.slope = float(slope);
      c.bumps = float(bumps);
      const RigResult r = run_add(c);
      const std::vector<float>& x = r.outlets[size_t(Additive::kOut)][0];
      const double f0 = double(pmo::math::note_to_freq(note_for_freq(double(f_int))));
      for (int k = 1; k <= 24; ++k) {
        const double fk = double(k) * f0;
        const double fade = 1.0 - 2.0 * fk / double(sr);
        if (fk < 0.5 * double(sr) && fade > 0.01) {
          const double want = expected[size_t(k - 1)] * fade;
          REQUIRE(db_of(want) > -80.0);
          const double measured = amplitude_at(x, size_t(c.frames - sec), size_t(sec), fk, double(sr));
          CAPTURE(k);
          CAPTURE(fk);
          CAPTURE(measured);
          CAPTURE(want);
          CHECK(std::fabs(db_of(measured) - db_of(want)) <= 0.1);
        } else if (fk >= 0.5 * double(sr)) {
          const double folded = double(sr) - fk;
          if (folded <= 0.0) continue;
          bool coincides = false;
          for (int k2 = 1; k2 <= 24; ++k2) {
            if (k2 == k) continue;
            const double f2 = double(k2) * f0;
            if (f2 < 0.5 * double(sr) && std::fabs(f2 - folded) < 1.0) coincides = true;
          }
          if (coincides) continue;
          const double measured = amplitude_at(x, size_t(c.frames - sec), size_t(sec), folded, double(sr));
          CAPTURE(k);
          CAPTURE(folded);
          CAPTURE(measured);
          CHECK(db_of(measured) <= -90.0);
        }
      }
      std::vector<float> seg(x.begin() + ptrdiff_t(c.frames - sec), x.end());
      const double alias = pmo::analyze::alias_level_db(seg, double(sr), f0);
      CAPTURE(alias);
      CHECK(std::isfinite(alias));
      CHECK(alias <= -90.0);
    }
  }
}

TEST_CASE("additive: fade follows the instantaneous frequency including constant FM") {
  const double centroid = 0.0, slope = 0.05, bumps = 0.0;
  const auto expected = spectrum_expected(centroid, slope, bumps, 24);
  constexpr int kFrames = 2 * 48000;
  Run c;
  c.frames = kFrames;
  c.pitch = note_for_freq(1000.0);
  c.centroid = float(centroid);
  c.slope = float(slope);
  c.bumps = float(bumps);
  c.fm_sig = const_lanes(1, kFrames, 0.5f);
  const RigResult r = run_add(c);
  const std::vector<float>& x = r.outlets[size_t(Additive::kOut)][0];
  const double f0 = double(pmo::math::note_to_freq(note_for_freq(1000.0))) * 1.5;
  for (int k = 1; k <= 4; ++k) {
    const double fk = double(k) * f0;
    const double fade = 1.0 - 2.0 * fk / 48000.0;
    if (fk >= 24000.0 || fade <= 0.01) continue;
    const double want = expected[size_t(k - 1)] * fade;
    if (db_of(want) < -60.0) continue;
    const double measured = amplitude_at(x, 48000, 48000, fk, 48000.0);
    CAPTURE(k);
    CAPTURE(measured);
    CAPTURE(want);
    CHECK(std::fabs(db_of(measured) - db_of(want)) <= 0.1);
  }
}

TEST_CASE("additive: Model Integer and Organ match the Plaits harmonic sets") {
  const double centroid = 0.5, slope = 0.0, bumps = 0.0;
  const auto spec24 = spectrum_expected(centroid, slope, bumps, 24);
  const auto spec8 = spectrum_expected(centroid, slope, bumps, 8);
  const int organ_harmonics[8] = {1, 2, 3, 4, 6, 8, 10, 12};
  auto organ_pos = [&](int k) {
    for (int i = 0; i < 8; ++i)
      if (organ_harmonics[i] == k) return i;
    return -1;
  };
  constexpr int sec = 48000;
  const int frames = (4 * sec + 15) / 16 * 16;
  for (float model : {0.0f, 1.0f}) {
    CAPTURE(model);
    Run c;
    c.frames = frames;
    c.pitch = note_for_freq(110.0);
    c.centroid = float(centroid);
    c.slope = float(slope);
    c.bumps = float(bumps);
    c.model = model;
    const RigResult r = run_add(c);
    const std::vector<float>& xo = r.outlets[size_t(Additive::kOut)][0];
    const std::vector<float>& xa = r.outlets[size_t(Additive::kAux)][0];
    const double f0 = double(pmo::math::note_to_freq(note_for_freq(110.0)));
    for (int k = 1; k <= 24; ++k) {
      const double fk = double(k) * f0;
      const double fade = 1.0 - 2.0 * fk / 48000.0;
      const int pos = organ_pos(k);
      const bool in_organ = pos >= 0;
      const bool out_active = model == 0.0f || in_organ;
      const double out_want = out_active ? (model == 0.0f ? spec24[size_t(k - 1)] : spec8[size_t(pos)]) * fade : 0.0;
      const double out_measured = amplitude_at(xo, size_t(frames - sec), size_t(sec), fk, 48000.0);
      CAPTURE(k);
      CAPTURE(out_active);
      CAPTURE(out_measured);
      CAPTURE(out_want);
      if (out_active) {
        REQUIRE(db_of(out_want) > -80.0);
        CHECK(std::fabs(db_of(out_measured) - db_of(out_want)) <= 0.1);
      } else {
        CHECK(db_of(out_measured) <= -80.0);
      }
      if (k <= 12) {
        const bool aux_active = in_organ;
        const double aux_want = aux_active ? spec8[size_t(pos)] * fade : 0.0;
        const double aux_measured = amplitude_at(xa, size_t(frames - sec), size_t(sec), fk, 48000.0);
        CAPTURE(aux_active);
        CAPTURE(aux_measured);
        CAPTURE(aux_want);
        if (aux_active) CHECK(std::fabs(db_of(aux_measured) - db_of(aux_want)) <= 0.1);
        else CHECK(db_of(aux_measured) <= -80.0);
      }
    }
  }
}

TEST_CASE("additive: Harmonics gates both Out and Aux by harmonic number") {
  const int organ_harmonics[8] = {1, 2, 3, 4, 6, 8, 10, 12};
  auto in_organ = [&](int k) {
    for (int h : organ_harmonics)
      if (h == k) return true;
    return false;
  };
  constexpr int sec = 48000;
  const int frames = (2 * sec + 15) / 16 * 16;
  const double f0 = double(pmo::math::note_to_freq(note_for_freq(110.0)));
  for (float model : {0.0f, 1.0f}) {
    Run full;
    full.frames = frames;
    full.pitch = note_for_freq(110.0);
    full.slope = 0.0f;
    full.centroid = 0.5f;
    full.model = model;
    const RigResult rf = run_add(full);
    for (int H : {1, 4, 8, 12}) {
      CAPTURE(model);
      CAPTURE(H);
      Run c = full;
      c.harmonics = float(H);
      const RigResult r = run_add(c);
      for (int outlet = 0; outlet < 2; ++outlet) {
        const std::vector<float>& x = r.outlets[size_t(outlet)][0];
        const std::vector<float>& xr = rf.outlets[size_t(outlet)][0];
        for (int k = 1; k <= 24; ++k) {
          const bool active = k <= H && (outlet == 0 ? (model == 0.0f || in_organ(k)) : in_organ(k));
          const double fk = double(k) * f0;
          const double measured = amplitude_at(x, size_t(frames - sec), size_t(sec), fk, 48000.0);
          const double ref = amplitude_at(xr, size_t(frames - sec), size_t(sec), fk, 48000.0);
          CAPTURE(outlet);
          CAPTURE(k);
          CAPTURE(active);
          CAPTURE(measured);
          CAPTURE(ref);
          if (active) CHECK(std::fabs(db_of(measured) - db_of(ref)) <= 0.05);
          else CHECK(db_of(measured) <= -80.0);
        }
      }
    }
  }
}

TEST_CASE("additive: Coarse and Fine shift Pitch exactly") {
  auto measure = [&](float coarse, float fine) {
    const int frames = 48000;
    Run c;
    c.frames = frames;
    c.pitch = note_for_freq(440.0);
    c.harmonics = 1.0f;
    c.centroid = 0.0f;
    c.slope = 0.05f;
    c.bumps = 0.0f;
    c.coarse = coarse;
    c.fine = fine;
    const RigResult r = run_add(c);
    return freq_from_crossings(upward_crossings(r.outlets[size_t(Additive::kOut)][0]), 48000.0);
  };
  for (auto [coarse, fine] : {std::pair{12.0f, 0.0f}, std::pair{-12.0f, 0.0f}, std::pair{0.0f, 100.0f},
                              std::pair{0.0f, -100.0f}, std::pair{7.0f, -50.0f}}) {
    const double measured = measure(coarse, fine);
    const double expected = 440.0 * std::pow(2.0, double(coarse) / 12.0 + double(fine) / 1200.0);
    CAPTURE(coarse);
    CAPTURE(fine);
    CAPTURE(measured);
    CAPTURE(expected);
    CHECK(std::fabs(cents_between(measured, expected)) <= 0.5);
  }
}

TEST_CASE("additive: fundamental and fifth harmonic have positive sine phase matching the spectrum") {
  constexpr int sec = 48000;
  const int frames = (2 * sec + 15) / 16 * 16;
  const double centroid = 0.0, slope = 0.05, bumps = 0.0;
  const auto expected = spectrum_expected(centroid, slope, bumps, 24);
  Run c;
  c.frames = frames;
  c.pitch = note_for_freq(110.0);
  c.centroid = float(centroid);
  c.slope = float(slope);
  c.bumps = float(bumps);
  const RigResult r = run_add(c);
  const std::vector<float>& x = r.outlets[size_t(Additive::kOut)][0];
  const double f0 = double(pmo::math::note_to_freq(note_for_freq(110.0)));
  for (int k : {1, 5}) {
    const double fk = double(k) * f0;
    const double fade = 1.0 - 2.0 * fk / 48000.0;
    const double want = expected[size_t(k - 1)] * fade;
    const double measured = signed_sine_amplitude(x, size_t(frames - sec), size_t(sec), fk, 48000.0);
    CAPTURE(k);
    CAPTURE(measured);
    CAPTURE(want);
    CHECK(measured > 0.0);
    CHECK(std::fabs(db_of(measured) - db_of(want)) <= 0.1);
  }
}

TEST_CASE("additive: negative instantaneous frequency wraps the phase backwards") {
  constexpr int kFrames = 9600;
  const int frames = (kFrames + 15) / 16 * 16;
  Run pos;
  pos.frames = frames;
  pos.pitch = note_for_freq(440.0);
  pos.harmonics = 1.0f;
  pos.centroid = 0.0f;
  pos.slope = 0.05f;
  pos.bumps = 0.0f;
  Run neg = pos;
  neg.fm_sig = const_lanes(1, frames, -2.0f);
  pos.fm_sig = const_lanes(1, frames, 0.0f);
  const RigResult rp = run_add(pos);
  const RigResult rn = run_add(neg);
  const std::vector<float>& xp = rp.outlets[size_t(Additive::kOut)][0];
  const std::vector<float>& xn = rn.outlets[size_t(Additive::kOut)][0];
  CHECK(peak_abs(rn.outlets[size_t(Additive::kOut)]) > 0.05);
  for (int i = 1000; i < frames; ++i) {
    if (std::fabs(double(xn[size_t(i)]) + double(xp[size_t(i)])) > 1e-3) {
      CAPTURE(i);
      CAPTURE(xn[size_t(i)]);
      CAPTURE(xp[size_t(i)]);
      CHECK(std::fabs(double(xn[size_t(i)]) + double(xp[size_t(i)])) <= 1e-3);
      break;
    }
  }
  const double measured = freq_from_crossings(upward_crossings(xn), 48000.0);
  CAPTURE(measured);
  CHECK(std::fabs(cents_between(measured, 440.0)) <= 0.5);
}

TEST_CASE("additive: Pitch within 0.5 cent from 20 Hz to 5 kHz") {
  for (double freq : {20.0, 50.0, 100.0, 440.0, 1000.0, 5000.0}) {
    CAPTURE(freq);
    const int frames = int(std::ceil(std::max(3.0, 40.0 / freq) * 48000.0 / 16.0)) * 16;
    Run c;
    c.frames = frames;
    c.pitch = note_for_freq(freq);
    c.harmonics = 1.0f;
    c.centroid = 0.0f;
    c.slope = 0.05f;
    c.bumps = 0.0f;
    const RigResult r = run_add(c);
    const double measured = freq_from_crossings(upward_crossings(r.outlets[size_t(Additive::kOut)][0]), 48000.0);
    CAPTURE(measured);
    CHECK(std::fabs(cents_between(measured, freq)) <= 0.5);
  }
}

TEST_CASE("additive: Aux carries the 8 organ drawbar ratios within 0.5 cent") {
  const int organ_harmonics[8] = {0, 1, 2, 3, 5, 7, 9, 11};
  constexpr int kFrames = 4 * 48000;
  Run c;
  c.frames = kFrames;
  c.pitch = note_for_freq(110.0);
  c.slope = 0.05f;
  const RigResult r = run_add(c);
  const std::vector<float>& x = r.outlets[size_t(Additive::kAux)][0];
  for (int i = 0; i < 8; ++i) {
    const double ratio = double(organ_harmonics[i] + 1);
    const double approx = 110.0 * ratio;
    const double amp = amplitude_at(x, 3 * 48000, 48000, approx, 48000.0);
    CAPTURE(i);
    CAPTURE(ratio);
    CAPTURE(amp);
    CHECK(db_of(amp) > -60.0);
    const double measured = component_freq(x, 2 * 48000, 96000, approx, 48000.0);
    CAPTURE(measured);
    CHECK(std::fabs(cents_between(measured, approx)) <= 0.5);
  }
}

TEST_CASE("additive: stepping Centroid produces no step larger than smoothing allows") {
  constexpr int kFrames = 2 * 48000;
  LaneSignals centroid(1, std::vector<float>(size_t(kFrames)));
  for (int i = 0; i < kFrames; ++i) centroid[0][size_t(i)] = i < 24000 ? 0.0f : 1.0f;
  Run c;
  c.frames = kFrames;
  c.pitch = note_for_freq(110.0);
  c.slope = 0.5f;
  c.bumps = 0.2f;
  c.centroid_sig = centroid;
  const RigResult r = run_add(c);
  Run steady = c;
  steady.centroid_sig = std::nullopt;
  steady.centroid = 1.0f;
  const RigResult rs = run_add(steady);
  auto max_diff = [](const std::vector<float>& x, size_t a, size_t b) {
    double m = 0.0;
    for (size_t i = a + 1; i < b; ++i) m = std::max(m, double(std::fabs(x[i] - x[i - 1])));
    return m;
  };
  const double step_max = max_diff(r.outlets[size_t(Additive::kOut)][0], 24000, 72000);
  const double steady_max = max_diff(rs.outlets[size_t(Additive::kOut)][0], 48000, 96000);
  CAPTURE(step_max);
  CAPTURE(steady_max);
  CHECK(step_max <= 1.1 * steady_max);
}

TEST_CASE("additive: through-zero FM leaves f0 unchanged within 0.5 cent and stays finite") {
  constexpr int kFrames = 2 * 48000;
  Run c;
  c.frames = kFrames;
  c.pitch = note_for_freq(440.0);
  c.harmonics = 1.0f;
  c.centroid = 0.0f;
  c.slope = 0.05f;
  c.bumps = 0.0f;
  c.fm_sig = sine_sig(1, kFrames, 440.0, 48000.0, 2.0);
  const RigResult r = run_add(c);
  require_clean(r.outlets[size_t(Additive::kOut)][0]);
  const auto f0 = pmo::analyze::estimate_f0(r.outlets[size_t(Additive::kOut)][0], 48000.0);
  REQUIRE(f0.valid);
  CAPTURE(f0.hz);
  CHECK(std::fabs(cents_between(f0.hz, 440.0)) <= 0.5);
}

TEST_CASE("additive: 60 s stability at Parameter extremes modulated at audio rate including maximum FM") {
  constexpr int kFrames = 60 * 48000;
  auto mod_sig = [&](double freq, double lo, double hi) {
    LaneSignals s(1, std::vector<float>(size_t(kFrames)));
    const double mid = 0.5 * (lo + hi), half = 0.5 * (hi - lo);
    for (int i = 0; i < kFrames; ++i)
      s[0][size_t(i)] = float(mid + half * std::sin(2.0 * kPiD * freq * double(i) / 48000.0));
    return s;
  };
  for (float model : {0.0f, 1.0f}) {
    CAPTURE(model);
    Run c;
    c.frames = kFrames;
    c.model = model;
    c.pitch_sig = mod_sig(997.0, 45.0, 93.0);
    c.fm_sig = sine_sig(1, kFrames, 1901.0, 48000.0, 32.0);
    c.centroid_sig = mod_sig(1103.0, 0.0, 1.0);
    c.slope_sig = mod_sig(1217.0, 0.0, 1.0);
    c.bumps_sig = mod_sig(1301.0, 0.0, 1.0);
    c.harmonics_sig = mod_sig(1409.0, 1.0, 24.0);
    c.coarse_sig = mod_sig(1511.0, -48.0, 48.0);
    c.fine_sig = mod_sig(1601.0, -100.0, 100.0);
    const RigResult r = run_add(c);
    CHECK(require_stable(r, 1.0) <= 1.0);
  }
}

TEST_CASE("additive: output is bit-identical at block sizes 1, 4, 16 and 64") {
  constexpr int kFrames = 16384;
  auto run_at = [&](int block) {
    Run c;
    c.frames = kFrames;
    c.block = block;
    c.pitch = note_for_freq(330.0);
    c.fm_sig = sine_sig(1, kFrames, 77.0, 48000.0, 0.7);
    LaneSignals cent(1, std::vector<float>(size_t(kFrames)));
    LaneSignals pitch_sig(1, std::vector<float>(size_t(kFrames)));
    for (int i = 0; i < kFrames; ++i) {
      cent[0][size_t(i)] = float(0.5 + 0.5 * std::sin(2.0 * kPiD * 9.0 * double(i) / 48000.0));
      pitch_sig[0][size_t(i)] = float(69.0 + 3.0 * std::sin(2.0 * kPiD * 5.0 * double(i) / 48000.0));
    }
    c.centroid_sig = cent;
    c.pitch_sig = pitch_sig;
    return run_add(c);
  };
  const RigResult ref = run_at(1);
  for (int block : {4, 16, 64}) {
    const RigResult r = run_at(block);
    require_bit_exact(ref.outlets[size_t(Additive::kOut)], r.outlets[size_t(Additive::kOut)]);
    require_bit_exact(ref.outlets[size_t(Additive::kAux)], r.outlets[size_t(Additive::kAux)]);
  }
}

TEST_CASE("additive: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes") {
  constexpr int kFrames = 8192;
  for (int lanes : {1, 4, 5, 16}) {
    for (float model : {0.0f, 1.0f}) {
      CAPTURE(lanes);
      CAPTURE(model);
      Run c;
      c.lanes = lanes;
      c.frames = kFrames;
      c.pitch = note_for_freq(262.0);
      c.model = model;
      c.fm_sig = sine_sig(lanes, kFrames, 61.0, 48000.0, 0.5);
      LaneSignals cent(lanes, std::vector<float>(size_t(kFrames)));
      for (int l = 0; l < lanes; ++l)
        for (int i = 0; i < kFrames; ++i)
          cent[size_t(l)][size_t(i)] =
              float(0.5 + 0.5 * std::sin(2.0 * kPiD * 3.0 * double(i) / 48000.0 + 0.4 * l));
      c.centroid_sig = cent;
      const RigResult a = run_add<AdditiveScalar>(c);
      const RigResult b = run_add<Additive>(c);
      require_bit_exact(a.outlets[size_t(Additive::kOut)], b.outlets[size_t(Additive::kOut)]);
      require_bit_exact(a.outlets[size_t(Additive::kAux)], b.outlets[size_t(Additive::kAux)]);
    }
  }
}

TEST_CASE("additive: CPU bench at 48 kHz block 16 16 Lanes with all harmonics active") {
  constexpr int kFrames = 48000;
  Run c;
  c.lanes = 16;
  c.frames = kFrames;
  c.pitch = note_for_freq(440.0);
  ModuleRig rig = ModuleRig::of<Additive>(
      RigConfig{.lanes = 16, .block = 16, .sample_rate = 48000.0f, .seed = 41});
  rig.set_inlet(Additive::kPitch, const_lanes(16, kFrames, c.pitch));
  rig.set_param(Additive::kModel, const_lanes(16, kFrames, 0.0f));
  rig.set_param(Additive::kCentroid, const_lanes(16, kFrames, 0.5f));
  rig.set_param(Additive::kSlope, const_lanes(16, kFrames, 0.5f));
  rig.set_param(Additive::kBumps, const_lanes(16, kFrames, 0.25f));
  rig.set_param(Additive::kHarmonics, const_lanes(16, kFrames, 24.0f));
  rig.set_param(Additive::kCoarse, const_lanes(16, kFrames, 0.0f));
  rig.set_param(Additive::kFine, const_lanes(16, kFrames, 0.0f));
  const double ns = rig.bench(1.0);
  std::printf("BENCH additive ns_per_lane_second=%.1f percent_one_core_per_voice=%.5f\n", ns,
              percent_of_one_core(ns));
  CHECK(std::isfinite(ns));
  CHECK(ns > 0.0);
#ifndef PMO_MODULE_CHECKS_SANITIZED
  CHECK(ns <= 5.0e6);
#endif
}

TEST_CASE("additive: reset clears every amplitude and phase history state") {
  for (float model : {0.0f, 1.0f}) {
    CAPTURE(model);
    const std::vector<LaneSignals> reset = render_additive_reset(true, 0, model);
    const std::vector<LaneSignals> fresh = render_additive_reset(false, 8, model);
    require_bit_exact(reset[size_t(Additive::kOut)], fresh[size_t(Additive::kOut)]);
    require_bit_exact(reset[size_t(Additive::kAux)], fresh[size_t(Additive::kAux)]);
  }
}

TEST_CASE("additive: long-tone pitch and phase stay accurate at 20 Hz and 5 kHz") {
  for (double freq : {20.0, 5000.0}) {
    CAPTURE(freq);
    const int frames = 20 * 48000;
    Run c;
    c.frames = frames;
    c.pitch = note_for_freq(freq);
    c.harmonics = 1.0f;
    c.centroid = 0.0f;
    c.slope = 0.05f;
    c.bumps = 0.0f;
    const RigResult r = run_add(c);
    const std::vector<float>& x = r.outlets[size_t(Additive::kOut)][0];
    const auto f0 = pmo::analyze::estimate_f0(x, 48000.0);
    REQUIRE(f0.valid);
    CAPTURE(f0.hz);
    CHECK(std::fabs(cents_between(f0.hz, freq)) <= 0.5);
    const float f0f = pmo::math::note_to_freq(note_for_freq(freq));
    const float inc = f0f * (1.0f / 48000.0f);
    double phase = 0.0;
    double num = 0.0, den = 0.0;
    const int start = 48000;
    for (int i = 0; i < frames; ++i) {
      const double phi = phase - std::floor(phase);
      if (i >= start) {
        const double s = std::sin(2.0 * kPiD * phi);
        num += double(x[size_t(i)]) * s;
        den += s * s;
      }
      phase += double(inc);
    }
    const double amp = num / den;
    phase = 0.0;
    double worst = 0.0;
    for (int i = 0; i < frames; ++i) {
      const double phi = phase - std::floor(phase);
      if (i >= start) {
        const double want = amp * std::sin(2.0 * kPiD * phi);
        worst = std::max(worst, std::fabs(double(x[size_t(i)]) - want));
      }
      phase += double(inc);
    }
    CAPTURE(worst);
    CHECK(worst <= 1e-4);
  }
}

TEST_CASE("additive: resetting one Lane leaves the others bit-identical (shared)") {
  check_reset_one_lane_leaves_others_bit_identical<Additive>();
}
