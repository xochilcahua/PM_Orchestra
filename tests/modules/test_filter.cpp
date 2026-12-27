// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <string>
#include <vector>

#include "engine/t13.h"
#include "module_checks.h"
#include "filter/filter.h"
#include "../support/svf_worst_peak.h"

using namespace pmot::module_checks;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;
using pmo::filter::Filter;
using pmo::filter::FilterScalar;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kQMin = 0.70710678118654752440;
constexpr double kQMax = 12.0;

double q_from_resonance(double r) { return kQMin * std::pow(kQMax / kQMin, r); }
double note_from_hz(double hz) { return 69.0 + 12.0 * std::log2(hz / 440.0); }

enum ModeId { kLP = 0, kHP = 1, kBP = 2, kNotch = 3, kPeak = 4, kAllpass = 5, kBell = 6, kLowShelf = 7, kHighShelf = 8 };

using cd = std::complex<double>;

cd svf_reference(int mode, double fs, double fc, double q, double gain_db, double f) {
  const double g = std::tan(kPi * fc / fs);
  const double A = std::pow(10.0, gain_db / 40.0);
  double k = 1.0 / q;
  if (mode == kBell) k = 1.0 / (q * A);
  const double omega = 2.0 * kPi * f / fs;
  const cd s(0.0, std::tan(omega / 2.0) / g);
  const cd D = s * s + k * s + 1.0;
  switch (mode) {
    case kLP: return 1.0 / D;
    case kHP: return s * s / D;
    case kBP: return s / D;
    case kNotch: return (s * s + 1.0) / D;
    case kPeak: return (s * s - 1.0) / D;
    case kAllpass: return (s * s - k * s + 1.0) / D;
    case kBell: return (s * s + k * A * A * s + 1.0) / D;
    case kLowShelf: return (s * s + k * A * s + A * A) / D;
    case kHighShelf: return (A * A * s * s + k * A * s + 1.0) / D;
  }
  return cd(0.0, 0.0);
}

struct StageSpec {
  double q = 1.0;
  double gain_db = 0.0;
  int stages = 1;
};

StageSpec stage_spec(int mode, bool slope24, double resonance, double gain_db) {
  StageSpec sp;
  sp.q = q_from_resonance(resonance);
  sp.gain_db = gain_db;
  sp.stages = slope24 ? 2 : 1;
  if (slope24) {
    if (mode == kBell || mode == kLowShelf || mode == kHighShelf) {
      sp.gain_db = gain_db * 0.5;
    } else {
      sp.q = std::sqrt(sp.q);
    }
  }
  return sp;
}

cd analytic_response(int mode, bool slope24, double fs, double fc, double resonance, double gain_db,
                     double f) {
  const StageSpec sp = stage_spec(mode, slope24, resonance, gain_db);
  const cd h = svf_reference(mode, fs, fc, sp.q, sp.gain_db, f);
  return slope24 ? h * h : h;
}

double pole_radius(double fs, double fc, double q, double gain_db, int mode) {
  const double g = std::tan(kPi * fc / fs);
  const double A = std::pow(10.0, gain_db / 40.0);
  const double k = (mode == kBell) ? 1.0 / (q * A) : 1.0 / q;
  if (k < 2.0) return std::sqrt(std::abs((1.0 - g * k + g * g) / (1.0 + g * k + g * g)));
  double r = 0.0;
  const double root = std::sqrt(k * k - 4.0);
  for (double sgn : {-1.0, 1.0}) {
    const double x = g * (k + sgn * root) / 2.0;
    r = std::max(r, std::abs((1.0 - x) / (1.0 + x)));
  }
  return r;
}

int impulse_length(double fs, double fc, double resonance, double gain_db, bool slope24, int mode) {
  const StageSpec sp = stage_spec(mode, slope24, resonance, gain_db);
  const double r = pole_radius(fs, fc, sp.q, sp.gain_db, mode);
  if (!(r > 0.0) || r >= 1.0) return 8192;
  const double peak =
      std::pow(std::max(1.0, sp.q) * std::pow(10.0, std::abs(sp.gain_db) / 20.0), sp.stages);
  const double tol = 1.0e-5;
  const double n = std::log(tol * (1.0 - r) / peak) / std::log(r);
  long len = long(std::ceil(n)) + 512;
  len = std::max(len, 8192L);
  len = std::min(len, 900000L);
  return int((len + 15) / 16 * 16);
}

double dtft_mag(const std::vector<float>& h, double f, double fs) {
  const double w = 2.0 * kPi * f / fs;
  const double sre = std::cos(w), sim = -std::sin(w);
  double pre = 1.0, pim = 0.0, are = 0.0, aim = 0.0;
  for (size_t i = 0; i < h.size(); ++i) {
    are += double(h[i]) * pre;
    aim += double(h[i]) * pim;
    const double nre = pre * sre - pim * sim;
    pim = pre * sim + pim * sre;
    pre = nre;
    if ((i & 1023) == 1023) {
      const double m = std::sqrt(pre * pre + pim * pim);
      if (m > 0.0) {
        pre /= m;
        pim /= m;
      }
    }
  }
  return std::sqrt(are * are + aim * aim);
}

double to_db(double mag) { return 20.0 * std::log10(std::max(mag, 1.0e-300)); }

double sine_amplitude(const std::vector<float>& x, int start, int count, double freq, double fs) {
  double re = 0.0, im = 0.0, wsum = 0.0;
  const double w0 = 2.0 * kPi * freq / fs;
  for (int j = 0; j < count; ++j) {
    const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * (double(j) + 0.5) / double(count));
    const double a = w0 * double(start + j);
    re += w * double(x[size_t(start + j)]) * std::cos(a);
    im += w * double(x[size_t(start + j)]) * std::sin(a);
    wsum += w;
  }
  return 2.0 * std::sqrt(re * re + im * im) / wsum;
}

struct FilterSpec {
  int response = 0;
  bool slope24 = false;
  double fc_hz = 1000.0;
  double resonance = 0.0;
  double gain_db = 0.0;
};

std::array<std::vector<double>, 4> measure_filter_gains(const FilterSpec& spec, float fs,
                                                        const std::vector<double>& probes) {
  std::array<std::vector<double>, 4> gains;
  const int settle = impulse_length(fs, spec.fc_hz, spec.resonance, spec.gain_db, spec.slope24,
                                    spec.response);
  for (size_t base = 0; base < probes.size(); base += 4) {
    const size_t count = std::min<size_t>(4, probes.size() - base);
    double min_probe = probes[base];
    for (size_t l = 1; l < count; ++l) min_probe = std::min(min_probe, probes[base + l]);
    const int window = std::max(1024, int(std::ceil(4.0 * double(fs) / min_probe)));
    const int frames = ((settle + window + 15) / 16) * 16;
    LaneSignals in(4, std::vector<float>(size_t(frames), 0.0f));
    for (size_t l = 0; l < count; ++l)
      for (int i = 0; i < frames; ++i)
        in[l][size_t(i)] = float(0.5 * std::sin(2.0 * kPi * probes[base + l] * double(i) / double(fs)));
    ModuleRig rig = ModuleRig::of<Filter>(
        RigConfig{.lanes = 4, .block = 16, .sample_rate = fs, .seed = 19});
    rig.set_inlet(Filter::kIn, in);
    rig.set_param(Filter::kResponse, const_lanes(4, frames, float(spec.response)));
    rig.set_param(Filter::kSlope, const_lanes(4, frames, spec.slope24 ? 1.0f : 0.0f));
    rig.set_param(Filter::kCutoff, const_lanes(4, frames, float(note_from_hz(spec.fc_hz))));
    rig.set_param(Filter::kResonance, const_lanes(4, frames, float(spec.resonance)));
    rig.set_param(Filter::kGain, const_lanes(4, frames, float(spec.gain_db)));
    const RigResult r = rig.run(frames);
    const int start = frames - window;
    for (size_t o = 0; o < 4; ++o)
      for (size_t l = 0; l < count; ++l) {
        const double amp = sine_amplitude(r.outlets[o][l], start, window, probes[base + l], fs);
        gains[o].push_back(amp / 0.5);
      }
  }
  return gains;
}

std::vector<double> filter_probes(double fs, double fc) {
  std::vector<double> probes;
  const double candidates[] = {fc / 4.0, fc / 2.0, fc, fc * 2.0, fc * 4.0, 0.4 * fs};
  for (double f : candidates) {
    if (f <= 0.0 || f > 0.4 * fs + 1.0e-9) continue;
    bool exists = false;
    for (double g : probes)
      if (std::abs(f - g) <= 1.0e-6 * std::max(f, g)) exists = true;
    if (!exists) probes.push_back(f);
  }
  return probes;
}

struct Lane2SourceInfo {
  static constexpr pmo::PortInfo inlets[] = {{"in", "In"}};
  static constexpr pmo::PortInfo outlets[] = {{"out", "Out"}};
  static constexpr pmo::ModuleInfo info = {"test_lane2_source", "Lane 2 Source", inlets, outlets, {}};
};

struct Lane2Source : Lane2SourceInfo {
  void prepare(const pmo::Setup&) {}
  void reset(pmo::m4) {}
  void process(const pmo::GroupIo& io) {
    const pmo::f4* in = io.in(0);
    pmo::f4* out = io.out(0);
    for (int i = 0; i < io.frames; ++i) out[i] = pmo::f4(0.0f, 0.0f, in[i][2], 0.0f);
  }
};

struct Lane2ProbeInfo {
  static constexpr pmo::PortInfo inlets[] = {{"in", "In"}};
  static constexpr pmo::PortInfo outlets[] = {{"out", "Out"}};
  static constexpr pmo::ModuleInfo info = {"test_lane2_probe", "Lane 2 Probe", inlets, outlets, {}};
};

struct Lane2Probe : Lane2ProbeInfo {
  void prepare(const pmo::Setup&) {}
  void reset(pmo::m4) {}
  void process(const pmo::GroupIo& io) {
    const pmo::f4* in = io.in(0);
    pmo::f4* out = io.out(0);
    for (int i = 0; i < io.frames; ++i) out[i] = pmo::f4(in[i][2], 0.0f, 0.0f, 0.0f);
  }
};

PMO_MODULE(Lane2Source);
PMO_MODULE(Lane2Probe);

void check_measured_outlet(const std::array<std::vector<double>, 4>& gains, size_t outlet,
                           const FilterSpec& spec, int mode, double gain_db, float fs,
                           const std::vector<double>& probes, double& worst) {
  for (size_t k = 0; k < probes.size(); ++k) {
    const double f = probes[k];
    const double meas = gains[outlet][k];
    const double ref = std::abs(analytic_response(mode, spec.slope24, double(fs), spec.fc_hz,
                                                  spec.resonance, gain_db, f));
    CAPTURE(outlet);
    CAPTURE(mode);
    CAPTURE(spec.slope24);
    CAPTURE(fs);
    CAPTURE(spec.fc_hz);
    CAPTURE(spec.resonance);
    CAPTURE(gain_db);
    CAPTURE(f);
    if (ref < 1.0e-3) {
      CHECK_MESSAGE(meas <= 2.0e-3, "meas=" << meas << " ref=" << ref);
    } else {
      const double err = std::abs(to_db(meas) - to_db(ref));
      worst = std::max(worst, err);
      CHECK_MESSAGE(err <= 0.1, "meas_db=" << to_db(meas) << " ref_db=" << to_db(ref));
    }
  }
}

RigResult run_impulse(int response, bool slope24, double fc_hz, double resonance, double gain_db,
                      float fs, int frames) {
  LaneSignals in(1, std::vector<float>(size_t(frames), 0.0f));
  in[0][0] = 1.0f;
  ModuleRig rig = ModuleRig::of<Filter>(
      RigConfig{.lanes = 1, .block = 16, .sample_rate = fs, .seed = 17});
  rig.set_inlet(Filter::kIn, in);
  rig.set_param(Filter::kResponse, const_lanes(1, frames, float(response)));
  rig.set_param(Filter::kSlope, const_lanes(1, frames, float(slope24 ? 1 : 0)));
  rig.set_param(Filter::kCutoff, const_lanes(1, frames, float(note_from_hz(fc_hz))));
  rig.set_param(Filter::kResonance, const_lanes(1, frames, float(resonance)));
  rig.set_param(Filter::kGain, const_lanes(1, frames, float(gain_db)));
  return rig.run(frames);
}

void check_outlet(const RigResult& r, int outlet, int mode, bool slope24, double fs, double fc,
                  double resonance, double gain_db, double& worst) {
  const std::vector<float>& h = r.outlets[size_t(outlet)][0];
  std::vector<double> probes;
  for (int e = -3; e <= 3; ++e) probes.push_back(fc * std::pow(2.0, e));
  probes.push_back(0.47 * fs);
  for (double f : probes) {
    if (f < 5.0 || f > 0.48 * fs) continue;
    const double ref = std::abs(analytic_response(mode, slope24, fs, fc, resonance, gain_db, f));
    if (ref < 0.01) continue;
    if (mode == kAllpass && slope24) {
      const double meas = dtft_mag(h, f, fs);
      CAPTURE(f);
      CHECK(std::abs(to_db(meas)) <= 0.1);
      continue;
    }
    const double meas = dtft_mag(h, f, fs);
    const double err = std::abs(to_db(meas) - to_db(ref));
    worst = std::max(worst, err);
    CAPTURE(mode);
    CAPTURE(slope24);
    CAPTURE(fs);
    CAPTURE(fc);
    CAPTURE(resonance);
    CAPTURE(gain_db);
    CAPTURE(f);
    CHECK_MESSAGE(err <= 0.1, "mode=" << mode << " slope24=" << slope24 << " fc=" << fc
                                      << " res=" << resonance << " gain=" << gain_db << " f=" << f
                                      << " meas_db=" << to_db(meas) << " ref_db=" << to_db(ref));
  }
}

void check_config(int response, bool slope24, double fc, double resonance, double gain_db, float fs,
                  double& worst) {
  const int frames = impulse_length(fs, fc, resonance, gain_db, slope24, response);
  const RigResult r = run_impulse(response, slope24, fc, resonance, gain_db, fs, frames);
  const double use_gain = (response == kBell || response == kLowShelf || response == kHighShelf)
                              ? gain_db
                              : 0.0;
  check_outlet(r, Filter::kOut, response, slope24, fs, fc, resonance, use_gain, worst);
  check_outlet(r, Filter::kLP, kLP, slope24, fs, fc, resonance, 0.0, worst);
  check_outlet(r, Filter::kBP, kBP, slope24, fs, fc, resonance, 0.0, worst);
  check_outlet(r, Filter::kHP, kHP, slope24, fs, fc, resonance, 0.0, worst);
}

LaneSignals noise_lanes(int lanes, int frames, uint64_t seed) {
  LaneSignals s(lanes, std::vector<float>(size_t(frames)));
  for (int l = 0; l < lanes; ++l) {
    pmot::XorShift rng(seed + 7919ull * uint64_t(l + 1));
    for (int i = 0; i < frames; ++i) s[l][size_t(i)] = float(int(rng.next() % 2000001u) - 1000000) * 1.0e-6f;
  }
  return s;
}

LaneSignals cutoff_sweep(int lanes, int frames, double fs, double lo_note, double hi_note,
                         double rate_hz) {
  LaneSignals s(lanes, std::vector<float>(size_t(frames)));
  const double mid = 0.5 * (lo_note + hi_note), half = 0.5 * (hi_note - lo_note);
  for (int l = 0; l < lanes; ++l)
    for (int i = 0; i < frames; ++i)
      s[l][size_t(i)] =
          float(mid + half * std::sin(2.0 * kPi * rate_hz * double(i) / fs + 0.9 * l));
  return s;
}

LaneSignals sine_at_cutoff(int lanes, int frames, double fs, const LaneSignals& cutoff_note) {
  LaneSignals s(lanes, std::vector<float>(size_t(frames)));
  for (int l = 0; l < lanes; ++l) {
    double phase = 0.0;
    for (int i = 0; i < frames; ++i) {
      const double fc = 440.0 * std::pow(2.0, (double(cutoff_note[size_t(l)][size_t(i)]) - 69.0) / 12.0);
      phase += 2.0 * kPi * fc / fs;
      s[l][size_t(i)] = float(std::sin(phase));
    }
  }
  return s;
}

RigResult run_filter(int lanes, int frames, float fs, int block, int response, bool slope24,
                     const LaneSignals& cutoff, float resonance, float gain,
                     const LaneSignals& input) {
  ModuleRig rig = ModuleRig::of<Filter>(
      RigConfig{.lanes = lanes, .block = block, .sample_rate = fs, .seed = 23});
  rig.set_inlet(Filter::kIn, input);
  rig.set_param(Filter::kResponse, const_lanes(lanes, frames, float(response)));
  rig.set_param(Filter::kSlope, const_lanes(lanes, frames, float(slope24 ? 1 : 0)));
  rig.set_param(Filter::kCutoff, cutoff);
  rig.set_param(Filter::kResonance, const_lanes(lanes, frames, resonance));
  rig.set_param(Filter::kGain, const_lanes(lanes, frames, gain));
  return rig.run(frames);
}

LaneSignals moving_lanes(int lanes, int frames, float lo, float hi, double cycles, double phase) {
  LaneSignals s(lanes, std::vector<float>(size_t(frames)));
  const double mid = 0.5 * (double(lo) + double(hi));
  const double half = 0.5 * (double(hi) - double(lo));
  for (int l = 0; l < lanes; ++l)
    for (int i = 0; i < frames; ++i)
      s[l][size_t(i)] = float(mid + half * std::sin(2.0 * kPi * cycles * double(i) / double(frames) +
                                                   phase + 0.7 * l));
  return s;
}

template <class M>
std::vector<LaneSignals> run_group_frames(const std::vector<LaneSignals>& inlets,
                                          const std::vector<LaneSignals>& params,
                                          const std::vector<bool>& connected, int frames, int block,
                                          float fs, int start_frame, int reset_frame,
                                          int reset_mask) {
  const auto entry = pmo::entry_of<M>();
  const pmo::ModuleInfo& info = *entry.info;
  constexpr int kLanes = 4;
  const int n_in = int(info.inlets.size());
  const int n_p = int(info.params.size());
  const int n_out = int(info.outlets.size());
  const int total = frames - start_frame;
  std::unique_ptr<pmo::ModuleInstance> inst = entry.make(kLanes);
  inst->prepare(pmo::Setup{fs, block});
  inst->reset(0, pmo::kAllLanes);
  std::vector<LaneSignals> out(size_t(n_out),
                               LaneSignals(kLanes, std::vector<float>(size_t(total), 0.0f)));
  std::vector<std::vector<pmo::f4>> in_buf(size_t(n_in),
                                          std::vector<pmo::f4>(size_t(block), pmo::f4(0.0f)));
  std::vector<std::vector<pmo::f4>> param_buf(size_t(n_p),
                                             std::vector<pmo::f4>(size_t(block), pmo::f4(0.0f)));
  std::vector<std::vector<pmo::f4>> out_buf(size_t(n_out),
                                           std::vector<pmo::f4>(size_t(block), pmo::f4(0.0f)));
  std::vector<const pmo::f4*> in_ptrs(static_cast<size_t>(n_in), nullptr);
  std::vector<const pmo::f4*> param_ptrs(static_cast<size_t>(n_p), nullptr);
  std::vector<pmo::f4*> out_ptrs(static_cast<size_t>(n_out), nullptr);
  std::unique_ptr<bool[]> conn(new bool[size_t(n_in)]);
  for (int i = 0; i < n_in; ++i)
    conn[size_t(i)] = size_t(i) < connected.size() ? connected[size_t(i)] : true;
  std::vector<pmo::LaneBits> steady(size_t(n_p), 0);
  pmo::Rng rngs[kLanes];
  for (int l = 0; l < kLanes; ++l) rngs[l].seed(17, 0, uint32_t(l));
  pmo::Transport transport{120.0, 0.0, true};
  pmo::GroupSignals signals;
  signals.frames = block;
  signals.inlets = in_ptrs.data();
  signals.connected = conn.get();
  signals.params = param_ptrs.data();
  signals.steady = steady.data();
  signals.outlets = out_ptrs.data();
  signals.rngs = rngs;
  signals.transport = &transport;
  signals.data = nullptr;
  pmo::LaneBits fresh = pmo::kAllLanes;
  for (int frame = start_frame; frame < frames; frame += block) {
    if (frame == reset_frame) {
      inst->reset(0, pmo::LaneBits(reset_mask));
      fresh = pmo::LaneBits(fresh | reset_mask);
    }
    for (int p = 0; p < n_p; ++p) {
      pmo::LaneBits st = 0;
      for (int l = 0; l < kLanes; ++l) {
        bool ok = ((fresh >> l) & 1) == 0 && frame > start_frame;
        if (ok) {
          const float ref = params[size_t(p)][size_t(l)][size_t(frame - 1)];
          for (int f = 0; f < block; ++f)
            if (params[size_t(p)][size_t(l)][size_t(frame + f)] != ref) {
              ok = false;
              break;
            }
        }
        if (ok) st = pmo::LaneBits(st | (1u << l));
      }
      steady[size_t(p)] = st;
      for (int f = 0; f < block; ++f) {
        float v[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        for (int l = 0; l < kLanes; ++l) v[l] = params[size_t(p)][size_t(l)][size_t(frame + f)];
        param_buf[size_t(p)][size_t(f)] = pmo::f4(v[0], v[1], v[2], v[3]);
      }
      param_ptrs[size_t(p)] = param_buf[size_t(p)].data();
    }
    for (int k = 0; k < n_in; ++k) {
      for (int f = 0; f < block; ++f) {
        float v[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        for (int l = 0; l < kLanes; ++l) v[l] = inlets[size_t(k)][size_t(l)][size_t(frame + f)];
        in_buf[size_t(k)][size_t(f)] = pmo::f4(v[0], v[1], v[2], v[3]);
      }
      in_ptrs[size_t(k)] = in_buf[size_t(k)].data();
    }
    for (int o = 0; o < n_out; ++o) {
      for (int f = 0; f < block; ++f) out_buf[size_t(o)][size_t(f)] = pmo::f4(0.0f);
      out_ptrs[size_t(o)] = out_buf[size_t(o)].data();
    }
    transport.beat = double(frame) * transport.tempo / (60.0 * double(fs));
    signals.frames = block;
    inst->process(0, pmo::kAllLanes, signals);
    for (int o = 0; o < n_out; ++o)
      for (int f = 0; f < block; ++f)
        for (int l = 0; l < kLanes; ++l)
          out[size_t(o)][size_t(l)][size_t(frame - start_frame + f)] =
              out_buf[size_t(o)][size_t(f)][l];
    fresh = 0;
  }
  return out;
}

void require_same_range(const std::vector<float>& a, int a0, const std::vector<float>& b, int b0,
                        int count) {
  REQUIRE(a.size() >= size_t(a0 + count));
  REQUIRE(b.size() >= size_t(b0 + count));
  for (int i = 0; i < count; ++i) {
    CAPTURE(a0);
    CAPTURE(b0);
    CAPTURE(i);
    REQUIRE(pmot::same(a[size_t(a0 + i)], b[size_t(b0 + i)]));
  }
}

template <class M>
void check_group_reset_all_masks(const std::vector<LaneSignals>& inlets,
                                const std::vector<LaneSignals>& params,
                                const std::vector<bool>& connected, int frames, int block,
                                int reset_frame, float fs) {
  const int masks[] = {1, 2, 4, 8, 3, 5, 9, 6, 10, 12};
  const auto plain =
      run_group_frames<M>(inlets, params, connected, frames, block, fs, 0, -1, 0);
  const auto fresh =
      run_group_frames<M>(inlets, params, connected, frames, block, fs, reset_frame, -1, 0);
  for (int mask : masks) {
    CAPTURE(mask);
    const auto reset =
        run_group_frames<M>(inlets, params, connected, frames, block, fs, 0, reset_frame, mask);
    for (size_t o = 0; o < reset.size(); ++o) {
      CAPTURE(o);
      for (int l = 0; l < 4; ++l) {
        CAPTURE(l);
        if ((mask >> l) & 1)
          require_same_range(reset[o][size_t(l)], reset_frame, fresh[o][size_t(l)], 0,
                             frames - reset_frame);
        else
          require_same_range(reset[o][size_t(l)], 0, plain[o][size_t(l)], 0, frames);
      }
    }
  }
}

}

namespace pmo::filter {
PMO_MODULE(Filter);
}

TEST_CASE("filter: ports and Parameters match the ticket") {
  REQUIRE(Filter::info.inlets.size() == 1);
  CHECK(std::string(Filter::info.inlets[0].id) == "in");
  REQUIRE(Filter::info.outlets.size() == 4);
  CHECK(std::string(Filter::info.outlets[size_t(Filter::kOut)].id) == "out");
  CHECK(std::string(Filter::info.outlets[size_t(Filter::kLP)].id) == "lp");
  CHECK(std::string(Filter::info.outlets[size_t(Filter::kBP)].id) == "bp");
  CHECK(std::string(Filter::info.outlets[size_t(Filter::kHP)].id) == "hp");
  const auto& params = Filter::info.params;
  const char* responses[9] = {"Low-pass", "High-pass", "Band-pass", "Notch", "Peak",
                              "All-pass", "Bell", "Low Shelf", "High Shelf"};
  const auto& resp = params[size_t(Filter::kResponse)];
  CHECK(resp.unit == pmo::Unit::Choice);
  CHECK(resp.min == 0.0f);
  CHECK(resp.max == 8.0f);
  REQUIRE(resp.options.size() == 9);
  for (int i = 0; i < 9; ++i) CHECK(std::string(resp.options[size_t(i)]) == responses[i]);
  const auto& slope = params[size_t(Filter::kSlope)];
  CHECK(slope.unit == pmo::Unit::Choice);
  CHECK(slope.max == 1.0f);
  REQUIRE(slope.options.size() == 2);
  CHECK(std::string(slope.options[0]) == "12 dB");
  CHECK(std::string(slope.options[1]) == "24 dB");
  const auto& cutoff = params[size_t(Filter::kCutoff)];
  CHECK(cutoff.unit == pmo::Unit::Semitones);
  CHECK(cutoff.curve == pmo::Curve::linear());
  CHECK(cutoff.min == 0.0f);
  CHECK(cutoff.max == 135.0f);
  const auto& res = params[size_t(Filter::kResonance)];
  CHECK(res.min == 0.0f);
  CHECK(res.max == 1.0f);
  CHECK(res.def == 0.0f);
  const auto& gain = params[size_t(Filter::kGain)];
  CHECK(gain.unit == pmo::Unit::Decibels);
  CHECK(gain.min == -12.0f);
  CHECK(gain.max == 12.0f);
  CHECK(gain.def == 0.0f);
}

TEST_CASE("filter: magnitude within 0.1 dB of analytic at 48 kHz for every Response, slope, Cutoff and Resonance") {
  double worst = 0.0;
  const double resonances[3] = {0.0, 0.5, 1.0};
  for (int mode = 0; mode < 9; ++mode) {
    for (bool slope24 : {false, true}) {
      for (double fc : {50.0, 1000.0, 10000.0}) {
        for (double res : resonances) {
          CAPTURE(mode);
          CAPTURE(slope24);
          CAPTURE(fc);
          CAPTURE(res);
          check_config(mode, slope24, fc, res, 0.0, 48000.0f, worst);
        }
      }
    }
  }
  MESSAGE("worst magnitude error " << worst << " dB");
}

TEST_CASE("filter: Bell and shelf Gain at -12, 0 and +12 dB matches analytic within 0.1 dB") {
  double worst = 0.0;
  for (int mode : {kBell, kLowShelf, kHighShelf}) {
    for (bool slope24 : {false, true}) {
      for (double gain : {-12.0, 0.0, 12.0}) {
        for (double res : {0.0, 0.5, 1.0}) {
          CAPTURE(mode);
          CAPTURE(slope24);
          CAPTURE(gain);
          CAPTURE(res);
          check_config(mode, slope24, 1000.0, res, gain, 48000.0f, worst);
        }
      }
    }
  }
  MESSAGE("worst bell/shelf magnitude error " << worst << " dB");
}

TEST_CASE("filter: magnitude within 0.1 dB of analytic at 44.1 and 96 kHz") {
  double worst = 0.0;
  for (float fs : {44100.0f, 96000.0f}) {
    for (int mode = 0; mode < 9; ++mode) {
      for (bool slope24 : {false, true}) {
        CAPTURE(fs);
        CAPTURE(mode);
        CAPTURE(slope24);
        check_config(mode, slope24, 1000.0, 0.5, mode >= kBell ? 9.0 : 0.0, fs, worst);
      }
    }
  }
  MESSAGE("worst magnitude error at other rates " << worst << " dB");
}

TEST_CASE("filter: measured magnitude within 0.1 dB of analytic for the full ticket matrix at 44.1, 48 and 96 kHz") {
  double worst = 0.0;
  for (float fs : {44100.0f, 48000.0f, 96000.0f}) {
    for (int mode = 0; mode < 9; ++mode) {
      for (bool slope24 : {false, true}) {
        for (double fc : {50.0, 1000.0, 10000.0}) {
          for (double res : {0.0, 0.5, 1.0}) {
            const bool gain_mode = mode == kBell || mode == kLowShelf || mode == kHighShelf;
            const double gains[] = {-12.0, 0.0, 12.0};
            const int gain_count = gain_mode ? 3 : 1;
            for (int gi = 0; gi < gain_count; ++gi) {
              const double gain = gain_mode ? gains[gi] : 0.0;
              FilterSpec spec{mode, slope24, fc, res, gain};
              const std::vector<double> probes = filter_probes(double(fs), fc);
              REQUIRE(!probes.empty());
              const auto measured = measure_filter_gains(spec, fs, probes);
              CAPTURE(fs);
              CAPTURE(mode);
              CAPTURE(slope24);
              CAPTURE(fc);
              CAPTURE(res);
              CAPTURE(gain);
              check_measured_outlet(measured, size_t(Filter::kOut), spec, mode,
                                    gain_mode ? gain : 0.0, fs, probes, worst);
              check_measured_outlet(measured, size_t(Filter::kLP), spec, kLP, 0.0, fs, probes,
                                    worst);
              check_measured_outlet(measured, size_t(Filter::kBP), spec, kBP, 0.0, fs, probes,
                                    worst);
              check_measured_outlet(measured, size_t(Filter::kHP), spec, kHP, 0.0, fs, probes,
                                    worst);
            }
          }
        }
      }
    }
  }
  MESSAGE("worst measured magnitude error " << worst << " dB");
}

TEST_CASE("filter: measured cutoff and resonance match theory up to 0.4 times the sample rate") {
  const double q_min = 0.70710678118654752440;
  const double q_max = 12.0;
  for (float fs : {44100.0f, 48000.0f, 96000.0f}) {
    for (double fc : {50.0, 440.0, 1000.0, 5000.0, 12543.854}) {
      CAPTURE(fs);
      CAPTURE(fc);
      FilterSpec cutoff{kLP, false, fc, 0.0, 0.0};
      const auto low = measure_filter_gains(cutoff, fs, {fc});
      CHECK(std::abs(to_db(low[size_t(Filter::kOut)][0]) - to_db(q_min)) <= 0.02);
      for (bool slope24 : {false, true}) {
        CAPTURE(slope24);
        const double stage_q = slope24 ? std::sqrt(q_max) : q_max;
        const double g = std::tan(kPi * fc / double(fs));
        const double omega = std::sqrt(1.0 - 1.0 / (2.0 * stage_q * stage_q));
        const double peak_hz = std::atan(g * omega) / kPi * double(fs);
        const double stage_peak = stage_q / std::sqrt(1.0 - 1.0 / (4.0 * stage_q * stage_q));
        const double peak_gain = slope24 ? stage_peak * stage_peak : stage_peak;
        FilterSpec resonant{kLP, slope24, fc, 1.0, 0.0};
        const auto peak = measure_filter_gains(resonant, fs, {peak_hz});
        CHECK(std::abs(to_db(peak[size_t(Filter::kOut)][0]) - to_db(peak_gain)) <= 0.02);
      }
    }
  }
}

TEST_CASE("filter: default Cutoff is 440 Hz and Resonance minimum is Q 0.7071") {
  constexpr int kFrames = 8192;
  const LaneSignals in = [&] {
    LaneSignals s(1, std::vector<float>(size_t(kFrames)));
    for (int i = 0; i < kFrames; ++i)
      s[0][size_t(i)] = float(0.5 * std::sin(2.0 * kPi * 440.0 * double(i) / 48000.0));
    return s;
  }();
  ModuleRig rig = ModuleRig::of<Filter>(
      RigConfig{.lanes = 1, .block = 16, .sample_rate = 48000.0f, .seed = 21});
  rig.set_inlet(Filter::kIn, in);
  const RigResult r = rig.run(kFrames);
  const double amp = sine_amplitude(r.outlets[size_t(Filter::kOut)][0], 4096, 4096, 440.0, 48000.0);
  const double measured_db = to_db(amp / 0.5);
  CHECK(std::abs(measured_db - to_db(0.70710678118654752440)) <= 0.02);
}

TEST_CASE("filter: moving one Parameter alone is bit-identical across block sizes 1 and 16") {
  constexpr int kFrames = 512;
  constexpr float fs = 48000.0f;
  const LaneSignals in = noise_lanes(2, kFrames, 6161);
  for (int moving : {int(Filter::kCutoff), int(Filter::kResonance), int(Filter::kGain)}) {
    CAPTURE(moving);
    std::vector<LaneSignals> params(Filter::info.params.size());
    params[size_t(Filter::kResponse)] = const_lanes(2, kFrames, float(kBell));
    params[size_t(Filter::kSlope)] = const_lanes(2, kFrames, 1.0f);
    params[size_t(Filter::kCutoff)] = const_per_lane({57.0f, 69.0f}, kFrames);
    params[size_t(Filter::kResonance)] = const_per_lane({0.3f, 0.7f}, kFrames);
    params[size_t(Filter::kGain)] = const_per_lane({-6.0f, 6.0f}, kFrames);
    const auto& pi = Filter::info.params[size_t(moving)];
    params[size_t(moving)] = moving_lanes(2, kFrames, pi.min, pi.max, 3.0, 0.2);
    auto run_at = [&](int block) {
      ModuleRig rig = ModuleRig::of<Filter>(
          RigConfig{.lanes = 2, .block = block, .sample_rate = fs, .seed = 29});
      rig.set_inlet(Filter::kIn, in);
      for (size_t p = 0; p < params.size(); ++p) rig.set_param(int(p), params[p]);
      return rig.run(kFrames);
    };
    const RigResult a = run_at(16);
    const RigResult b = run_at(1);
    for (size_t o = 0; o < a.outlets.size(); ++o) {
      CAPTURE(o);
      require_bit_exact(a.outlets[o], b.outlets[o]);
    }
  }
}

TEST_CASE("filter: Pitch Cable Amount 1 moves the 12 dB low-pass -3 dB point one semitone per semitone") {
  const double fs = 48000.0;
  auto minus3db_freq = [&](double note) {
    const int frames = impulse_length(fs, 440.0, 0.0, 0.0, false, kLP);
    const RigResult r = run_impulse(kLP, false, 440.0 * std::pow(2.0, (note - 69.0) / 12.0), 0.0, 0.0,
                                    float(fs), frames);
    const std::vector<float>& h = r.outlets[size_t(Filter::kOut)][0];
    double prev_f = 100.0, prev_db = to_db(dtft_mag(h, prev_f, fs));
    for (double f = 110.0; f <= 4000.0; f *= 1.0594630943592953) {
      const double db = to_db(dtft_mag(h, f, fs));
      if (prev_db > -3.010299956639812 && db <= -3.010299956639812) {
        const double t = (prev_db + 3.010299956639812) / (prev_db - db);
        return prev_f * std::pow(f / prev_f, t);
      }
      prev_f = f;
      prev_db = db;
    }
    return 0.0;
  };
  const double f69 = minus3db_freq(69.0);
  const double f81 = minus3db_freq(81.0);
  const double f57 = minus3db_freq(57.0);
  CAPTURE(f69);
  CAPTURE(f81);
  CAPTURE(f57);
  CHECK(f69 > 0.0);
  CHECK(std::abs(12.0 * std::log2(f81 / f69) - 12.0) < 0.05);
  CHECK(std::abs(12.0 * std::log2(f57 / f69) + 12.0) < 0.05);
  double worst = 0.0;
  check_config(kLP, false, 880.0, 0.0, 0.0, 48000.0f, worst);
}

TEST_CASE("filter: Pitch Cable at Cable Amount 1 through the Engine moves the -3 dB point one semitone per semitone") {
  const double fs = 48000.0;
  auto engine_impulse = [&](double note) {
    const int len = impulse_length(fs, 440.0, 0.0, 0.0, false, kLP);
    const int frames = len + 16;
    t13::Build b(16, false);
    b.mod(1, "audio_in")
        .mod(2, "filter", {{"response", 0.0}, {"slope", 0.0}, {"cutoff", 0.0},
                           {"resonance", 0.0}, {"gain", 0.0}})
        .mod(3, "audio_out")
        .mod_cable(1, "left", 2, "cutoff", 1.0)
        .cable(1, "right", 2, "in")
        .cable(2, "out", 3, "left");
    t13::Stereo in;
    in.l.assign(size_t(frames), float(note));
    in.r.assign(size_t(frames), 0.0f);
    in.r[0] = 1.0f;
    const t13::Stereo out = t13::render(b.patch(), size_t(frames), t13::Options{.in = in});
    return std::vector<float>(out.l.begin() + 16, out.l.end());
  };
  auto minus3db = [&](const std::vector<float>& h) {
    double prev_f = 100.0, prev_db = to_db(dtft_mag(h, prev_f, fs));
    for (double f = 110.0; f <= 4000.0; f *= 1.0594630943592953) {
      const double db = to_db(dtft_mag(h, f, fs));
      if (prev_db > -3.010299956639812 && db <= -3.010299956639812) {
        const double t = (prev_db + 3.010299956639812) / (prev_db - db);
        return prev_f * std::pow(f / prev_f, t);
      }
      prev_f = f;
      prev_db = db;
    }
    return 0.0;
  };
  const std::vector<float> h57 = engine_impulse(57.0);
  const std::vector<float> h69 = engine_impulse(69.0);
  const std::vector<float> h81 = engine_impulse(81.0);
  const double f57 = minus3db(h57);
  const double f69 = minus3db(h69);
  const double f81 = minus3db(h81);
  CAPTURE(f57);
  CAPTURE(f69);
  CAPTURE(f81);
  CHECK(f69 > 0.0);
  CHECK(std::abs(12.0 * std::log2(f81 / f69) - 12.0) < 0.05);
  CHECK(std::abs(12.0 * std::log2(f57 / f69) + 12.0) < 0.05);
  for (double f : {110.0, 220.0, 440.0, 880.0, 1760.0, 3520.0}) {
    CAPTURE(f);
    const double ref = std::abs(analytic_response(kLP, false, fs, 440.0, 0.0, 0.0, f));
    const double meas = dtft_mag(h69, f, fs);
    CHECK(std::abs(to_db(meas) - to_db(ref)) <= 0.1);
  }
}

TEST_CASE("filter: Choices read Lane 0 correctly through the Engine with a Voice only in Lane 2") {
  constexpr int kBlock = 16;
  constexpr int kFrames = 32768;
  const double fs = 48000.0;
  const double fc = 440.0;
  t13::Build b(kBlock, false);
  b.mod(1, "audio_in")
      .mod(2, "test_lane2_source")
      .mod(3, "filter", {{"response", 1.0}, {"slope", 1.0}, {"cutoff", float(note_from_hz(fc))},
                         {"resonance", 0.0}, {"gain", 0.0}})
      .mod(4, "test_lane2_probe")
      .mod(5, "audio_out")
      .cable(1, "left", 2, "in")
      .cable(2, "out", 3, "in")
      .cable(3, "out", 4, "in")
      .cable(4, "out", 5, "left");
  t13::Stereo in;
  in.l.resize(size_t(kFrames + 64));
  in.r.assign(size_t(kFrames + 64), 0.0f);
  for (int i = 0; i < kFrames + 64; ++i)
    in.l[size_t(i)] = float(0.5 * std::sin(2.0 * kPi * 1000.0 * double(i) / fs));
  const t13::Stereo out =
      t13::render(b.patch(), size_t(kFrames + 64), t13::Options{.in = in, .sizes = t13::fixed(256)});
  const int count = 8192;
  const int start = kFrames - count;
  const double amp = sine_amplitude(out.l, start, count, 1000.0, fs);
  const double ref = std::abs(analytic_response(kHP, true, fs, fc, 0.0, 0.0, 1000.0));
  CHECK(std::abs(to_db(amp / 0.5) - to_db(ref)) <= 0.1);
}

namespace {

double worst_peak(int mode, bool slope24, float fs, const LaneSignals& cutoff, const LaneSignals& resonance,
                  const LaneSignals& gain) {
  const int frames = std::min(int(cutoff[0].size()), 5 * int(fs));
  return pmo::testing::svf_worst_peak(frames, [&](int n) {
    const StageSpec stage = stage_spec(mode, slope24, resonance[0][size_t(n)], gain[0][size_t(n)]);
    return std::vector<pmo::testing::SvfSection>(
        size_t(stage.stages), pmo::testing::SvfSection::at(pmo::filter::mode_of(mode),
                                                         cutoff[0][size_t(n)], fs, stage.q, stage.gain_db));
  });
}

void check_peaks(const RigResult& r, const std::array<double, 4>& limits) {
  for (size_t outlet = 0; outlet < 4; ++outlet) {
    CAPTURE(outlet);
    require_clean(r.outlets[outlet][0]);
    CHECK(peak_abs(r.outlets[outlet]) <= limits[outlet]);
  }
}

}

TEST_CASE("filter: audio-rate Cutoff sweep at maximum Resonance stays below the worst peak of the ideal section for 60 s") {
  const float fs = 48000.0f;
  constexpr int kFrames = 60 * 48000;
  const pmo::ParamInfo& range = Filter::info.params[size_t(Filter::kCutoff)];
  const LaneSignals cutoff = cutoff_sweep(1, kFrames, fs, range.min, range.max, 1000.0);
  const LaneSignals noise = noise_lanes(1, kFrames, 424242);
  const LaneSignals sine = sine_at_cutoff(1, kFrames, fs, cutoff);
  const LaneSignals resonance = const_lanes(1, kFrames, 1.0f), gain = const_lanes(1, kFrames, 12.0f);
  for (int mode = 0; mode < 9; ++mode)
    for (const bool slope24 : {false, true}) {
      CAPTURE(mode);
      CAPTURE(slope24);
      const std::array<double, 4> limits = {worst_peak(mode, slope24, fs, cutoff, resonance, gain),
                                            worst_peak(kLP, slope24, fs, cutoff, resonance, gain),
                                            worst_peak(kBP, slope24, fs, cutoff, resonance, gain),
                                            worst_peak(kHP, slope24, fs, cutoff, resonance, gain)};
      check_peaks(run_filter(1, kFrames, fs, 16, mode, slope24, cutoff, 1.0f, 12.0f, noise), limits);
      check_peaks(run_filter(1, kFrames, fs, 16, mode, slope24, cutoff, 1.0f, 12.0f, sine), limits);
    }
}

TEST_CASE("filter: 60 s stability with every Parameter moving at audio rate for both slopes and every Response") {
  const float fs = 48000.0f;
  constexpr int kFrames = 60 * 48000;
  const LaneSignals noise = noise_lanes(1, kFrames, 141414);
  const LaneSignals cutoff = cutoff_sweep(1, kFrames, fs, 0.0, 135.0, 1000.0);
  LaneSignals resonance(1, std::vector<float>(size_t(kFrames)));
  LaneSignals gain(1, std::vector<float>(size_t(kFrames)));
  for (int i = 0; i < kFrames; ++i) {
    resonance[0][size_t(i)] =
        float(0.5 + 0.5 * std::sin(2.0 * kPi * 131.0 * double(i) / double(fs)));
    gain[0][size_t(i)] =
        float(12.0 * std::sin(2.0 * kPi * 197.0 * double(i) / double(fs)));
  }
  for (int mode = 0; mode < 9; ++mode) {
    for (bool slope24 : {false, true}) {
      CAPTURE(mode);
      CAPTURE(slope24);
      ModuleRig rig = ModuleRig::of<Filter>(
          RigConfig{.lanes = 1, .block = 16, .sample_rate = fs, .seed = 71});
      rig.set_inlet(Filter::kIn, noise);
      rig.set_param(Filter::kResponse, const_lanes(1, kFrames, float(mode)));
      rig.set_param(Filter::kSlope, const_lanes(1, kFrames, slope24 ? 1.0f : 0.0f));
      rig.set_param(Filter::kCutoff, cutoff);
      rig.set_param(Filter::kResonance, resonance);
      rig.set_param(Filter::kGain, gain);
      check_peaks(rig.run(kFrames), {worst_peak(mode, slope24, fs, cutoff, resonance, gain),
                                     worst_peak(kLP, slope24, fs, cutoff, resonance, gain),
                                     worst_peak(kBP, slope24, fs, cutoff, resonance, gain),
                                     worst_peak(kHP, slope24, fs, cutoff, resonance, gain)});
    }
  }
}

TEST_CASE("filter: Cutoff up to its top is at most 3.5 dB louder than up to 127 when slow and 6 dB when fast") {
  for (const float fs : {44100.0f, 48000.0f, 96000.0f}) {
    const int frames = int(5.0f * fs) / 16 * 16;
    const LaneSignals noise = noise_lanes(1, frames, 515151);
    for (int mode = 0; mode < 9; ++mode)
      for (const bool slope24 : {false, true})
        for (const double rate : {5.0, 2903.0}) {
          CAPTURE(fs);
          CAPTURE(mode);
          CAPTURE(slope24);
          CAPTURE(rate);
          const auto peak_up_to = [&](double top) {
            const LaneSignals cutoff = cutoff_sweep(1, frames, fs, 0.0, top, rate);
            return require_stable(run_filter(1, frames, fs, 16, mode, slope24, cutoff, 1.0f, 12.0f, noise), 1e3);
          };
          CHECK(peak_up_to(135.0) <= (rate < 10.0 ? 1.5 : 2.0) * peak_up_to(127.0));
        }
  }
}

TEST_CASE("filter: ringing dies when the input stops while Cutoff keeps moving fast up to its top") {
  for (const float fs : {44100.0f, 48000.0f, 96000.0f}) {
    const int second = int(fs) / 16 * 16;
    LaneSignals burst = noise_lanes(1, 2 * second, 616161);
    std::fill(burst[0].begin() + second, burst[0].end(), 0.0f);
    for (int mode = 0; mode < 9; ++mode)
      for (const bool slope24 : {false, true})
        for (const double rate : {300.0, 2903.0, 7919.0}) {
          CAPTURE(fs);
          CAPTURE(mode);
          CAPTURE(slope24);
          CAPTURE(rate);
          const LaneSignals cutoff = cutoff_sweep(1, 2 * second, fs, 60.0, 135.0, rate);
          const RigResult r = run_filter(1, 2 * second, fs, 16, mode, slope24, cutoff, 1.0f, 12.0f, burst);
          const std::vector<float>& out = r.outlets[0][0];
          double late = 0.0;
          for (int i = second + second / 2; i < 2 * second; ++i) late = std::max(late, std::abs(double(out[size_t(i)])));
          CHECK(late < 1e-4);
        }
  }
}

TEST_CASE("filter: fast Cutoff sweep has no click-like sample steps and is bit-identical at block 1 and 16") {
  constexpr int kFrames = 48000;
  const float fs = 48000.0f;
  const LaneSignals cutoff = cutoff_sweep(1, kFrames, fs, 0.0, 60.0, 200.0);
  LaneSignals input(1, std::vector<float>(size_t(kFrames)));
  for (int i = 0; i < kFrames; ++i)
    input[0][size_t(i)] = float(0.5 * std::sin(2.0 * kPi * 110.0 * double(i) / double(fs)));
  auto run_at = [&](int block) {
    ModuleRig rig = ModuleRig::of<Filter>(
        RigConfig{.lanes = 1, .block = block, .sample_rate = fs, .seed = 73});
    rig.set_inlet(Filter::kIn, input);
    rig.set_param(Filter::kResponse, const_lanes(1, kFrames, float(kLP)));
    rig.set_param(Filter::kSlope, const_lanes(1, kFrames, 0.0f));
    rig.set_param(Filter::kCutoff, cutoff);
    rig.set_param(Filter::kResonance, const_lanes(1, kFrames, 0.0f));
    rig.set_param(Filter::kGain, const_lanes(1, kFrames, 0.0f));
    return rig.run(kFrames);
  };
  const RigResult ref = run_at(16);
  require_bit_exact(ref.outlets[size_t(Filter::kOut)], run_at(1).outlets[size_t(Filter::kOut)]);
  const std::vector<float>& y = ref.outlets[size_t(Filter::kOut)][0];
  double max_step = 0.0;
  for (int i = 1024; i < kFrames; ++i)
    max_step = std::max(max_step, std::fabs(double(y[size_t(i)]) - double(y[size_t(i - 1)])));
  MESSAGE("fast sweep max sample step " << max_step);
  CHECK(max_step <= 0.05);
}

TEST_CASE("filter: block sizes 1, 4, 16 and 64 are bit-identical with modulated Cutoff, Resonance and Gain") {
  constexpr int kFrames = 16384;
  const float fs = 48000.0f;
  const LaneSignals in = noise_lanes(2, kFrames, 777);
  const LaneSignals cutoff = cutoff_sweep(2, kFrames, fs, 40.0, 110.0, 17.0);
  LaneSignals res(2, std::vector<float>(size_t(kFrames)));
  LaneSignals gain(2, std::vector<float>(size_t(kFrames)));
  for (int l = 0; l < 2; ++l)
    for (int i = 0; i < kFrames; ++i) {
      const double t = double(i) / fs;
      res[size_t(l)][size_t(i)] = float(0.5 + 0.5 * std::sin(2.0 * kPi * 3.0 * t + l));
      gain[size_t(l)][size_t(i)] = float(9.0 * std::sin(2.0 * kPi * 5.0 * t + 0.7 * l));
    }
  auto run_at = [&](int block) {
    ModuleRig rig = ModuleRig::of<Filter>(
        RigConfig{.lanes = 2, .block = block, .sample_rate = fs, .seed = 31});
    rig.set_inlet(Filter::kIn, in);
    rig.set_param(Filter::kResponse, const_lanes(2, kFrames, float(kPeak)));
    rig.set_param(Filter::kSlope, const_lanes(2, kFrames, 1.0f));
    rig.set_param(Filter::kCutoff, cutoff);
    rig.set_param(Filter::kResonance, res);
    rig.set_param(Filter::kGain, gain);
    return rig.run(kFrames);
  };
  const RigResult ref = run_at(16);
  for (int block : {1, 4, 64}) {
    CAPTURE(block);
    const RigResult r = run_at(block);
    for (size_t o = 0; o < ref.outlets.size(); ++o) {
      CAPTURE(o);
      require_bit_exact(ref.outlets[o], r.outlets[o]);
    }
  }
  auto run_const_at = [&](int block) {
    ModuleRig rig = ModuleRig::of<Filter>(
        RigConfig{.lanes = 2, .block = block, .sample_rate = fs, .seed = 31});
    rig.set_inlet(Filter::kIn, in);
    rig.set_param(Filter::kResponse, const_lanes(2, kFrames, float(kBell)));
    rig.set_param(Filter::kSlope, const_lanes(2, kFrames, 1.0f));
    rig.set_param(Filter::kCutoff, const_per_lane({69.0f, 88.0f}, kFrames));
    rig.set_param(Filter::kResonance, const_per_lane({0.2f, 0.9f}, kFrames));
    rig.set_param(Filter::kGain, const_lanes(2, kFrames, 9.0f));
    return rig.run(kFrames);
  };
  const RigResult cref = run_const_at(16);
  for (int block : {1, 4, 64}) {
    CAPTURE(block);
    const RigResult r = run_const_at(block);
    for (size_t o = 0; o < cref.outlets.size(); ++o) {
      CAPTURE(o);
      require_bit_exact(cref.outlets[o], r.outlets[o]);
    }
  }
}

TEST_CASE("filter: scalar reset clears all sounding state for every Response and Slope") {
  constexpr int kFrames = 512;
  constexpr int kBlock = 16;
  constexpr int kResetFrame = 256;
  const LaneSignals in = noise_lanes(4, kFrames, 1717);
  std::vector<bool> connected(Filter::info.inlets.size(), true);
  for (int response = 0; response < 9; ++response) {
    for (bool slope24 : {false, true}) {
      CAPTURE(response);
      CAPTURE(slope24);
      std::vector<LaneSignals> params(Filter::info.params.size());
      params[size_t(Filter::kResponse)] = const_lanes(4, kFrames, float(response));
      params[size_t(Filter::kSlope)] = const_lanes(4, kFrames, slope24 ? 1.0f : 0.0f);
      params[size_t(Filter::kCutoff)] = const_per_lane({45.0f, 57.0f, 69.0f, 81.0f}, kFrames);
      params[size_t(Filter::kResonance)] = const_per_lane({0.1f, 0.35f, 0.6f, 0.85f}, kFrames);
      params[size_t(Filter::kGain)] = const_per_lane({-9.0f, -3.0f, 3.0f, 9.0f}, kFrames);
      check_group_reset_all_masks<FilterScalar>({in}, params, connected, kFrames, kBlock,
                                                kResetFrame, 48000.0f);
    }
  }
}

TEST_CASE("filter: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes with different Cutoffs per Lane") {
  constexpr int kFrames = 8192;
  const float fs = 48000.0f;
  const float notes[6] = {33.0f, 57.0f, 69.0f, 88.0f, 103.0f, 120.0f};
  const float ress[6] = {0.0f, 0.25f, 0.5f, 0.75f, 1.0f, 0.1f};
  const float gains[6] = {-12.0f, -6.0f, 0.0f, 6.0f, 12.0f, 3.0f};
  const struct {
    int response;
    bool slope24;
  } configs[3] = {{kLP, true}, {kBell, false}, {kPeak, true}};
  for (const auto& cfg : configs) {
    for (int lanes : {1, 4, 5, 16}) {
      CAPTURE(cfg.response);
      CAPTURE(cfg.slope24);
      CAPTURE(lanes);
      std::vector<float> cutoffs(static_cast<size_t>(lanes));
      std::vector<float> ress_l(static_cast<size_t>(lanes));
      std::vector<float> gains_l(static_cast<size_t>(lanes));
      for (int l = 0; l < lanes; ++l) {
        cutoffs[size_t(l)] = notes[size_t(l % 6)];
        ress_l[size_t(l)] = ress[size_t(l % 6)];
        gains_l[size_t(l)] = gains[size_t(l % 6)];
      }
      const LaneSignals in = sine_lanes(lanes, kFrames, 1000.0, fs);
      auto rig_of = [&](auto tag) {
        using M = decltype(tag);
        ModuleRig rig = ModuleRig::of<M>(
            RigConfig{.lanes = lanes, .block = 16, .sample_rate = fs, .seed = 41});
        rig.set_inlet(Filter::kIn, in);
        rig.set_param(Filter::kResponse, const_lanes(lanes, kFrames, float(cfg.response)));
        rig.set_param(Filter::kSlope, const_lanes(lanes, kFrames, float(cfg.slope24 ? 1 : 0)));
        rig.set_param(Filter::kCutoff, const_per_lane(cutoffs, kFrames));
        rig.set_param(Filter::kResonance, const_per_lane(ress_l, kFrames));
        rig.set_param(Filter::kGain, const_per_lane(gains_l, kFrames));
        return rig;
      };
      ModuleRig rs = rig_of(FilterScalar{});
      ModuleRig rv = rig_of(Filter{});
      const RigResult a = rs.run(kFrames);
      const RigResult b = rv.run(kFrames);
      for (size_t o = 0; o < a.outlets.size(); ++o) {
        CAPTURE(o);
        require_bit_exact(a.outlets[o], b.outlets[o]);
      }
    }
  }
}

TEST_CASE("filter: CPU bench at 48 kHz, block 16, 16 Lanes, 24 dB is within 0.5 percent of one core per Voice") {
  constexpr int kFrames = 48000;
  ModuleRig rig = ModuleRig::of<Filter>(
      RigConfig{.lanes = 16, .block = 16, .sample_rate = 48000.0f, .seed = 53});
  rig.set_inlet(Filter::kIn, sine_lanes(16, kFrames, 1000.0, 48000.0));
  rig.set_param(Filter::kResponse, const_lanes(16, kFrames, float(kLP)));
  rig.set_param(Filter::kSlope, const_lanes(16, kFrames, 1.0f));
  rig.set_param(Filter::kCutoff, const_lanes(16, kFrames, 83.0f));
  rig.set_param(Filter::kResonance, const_lanes(16, kFrames, 0.7f));
  rig.set_param(Filter::kGain, const_lanes(16, kFrames, 0.0f));
  const double ns = rig.bench(1.0);
  std::printf("BENCH filter ns_per_lane_second=%.1f percent_one_core_per_voice=%.5f\n", ns,
              percent_of_one_core(ns));
  CHECK(std::isfinite(ns));
  CHECK(ns > 0.0);
#ifndef PMO_MODULE_CHECKS_SANITIZED
  CHECK(ns <= 5.0e6);
#endif
}

TEST_CASE("filter: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical (shared)") {
  check_reset_one_lane_leaves_others_bit_identical<Filter>();
}

TEST_CASE("filter: resetting any Lane or pair leaves other Lanes and a fresh Module bit-identical") {
  constexpr int kFrames = 512;
  constexpr int kBlock = 16;
  constexpr int kResetFrame = 256;
  const LaneSignals in = noise_lanes(4, kFrames, 4242);
  std::vector<bool> connected(Filter::info.inlets.size(), true);
  for (int response = 0; response < 9; ++response) {
    for (bool slope24 : {false, true}) {
      for (bool moving : {false, true}) {
        CAPTURE(response);
        CAPTURE(slope24);
        CAPTURE(moving);
        std::vector<LaneSignals> params(Filter::info.params.size());
        params[size_t(Filter::kResponse)] = const_lanes(4, kFrames, float(response));
        params[size_t(Filter::kSlope)] = const_lanes(4, kFrames, slope24 ? 1.0f : 0.0f);
        if (moving) {
          params[size_t(Filter::kCutoff)] = moving_lanes(4, kFrames, 30.0f, 110.0f, 3.0, 0.0);
          params[size_t(Filter::kResonance)] = moving_lanes(4, kFrames, 0.0f, 1.0f, 5.0, 0.7);
          params[size_t(Filter::kGain)] = moving_lanes(4, kFrames, -12.0f, 12.0f, 7.0, 1.3);
        } else {
          params[size_t(Filter::kCutoff)] = const_per_lane({45.0f, 57.0f, 69.0f, 81.0f}, kFrames);
          params[size_t(Filter::kResonance)] = const_per_lane({0.1f, 0.35f, 0.6f, 0.85f}, kFrames);
          params[size_t(Filter::kGain)] = const_per_lane({-9.0f, -3.0f, 3.0f, 9.0f}, kFrames);
        }
        check_group_reset_all_masks<Filter>({in}, params, connected, kFrames, kBlock, kResetFrame,
                                            48000.0f);
      }
    }
  }
}
