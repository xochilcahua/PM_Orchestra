// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <string>
#include <vector>

#include "module_checks.h"
#include "eq/eq.h"
#include "../support/svf_worst_peak.h"

using namespace pmot::module_checks;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;
using pmo::eq::Eq;
using pmo::eq::EqScalar;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kShelfQ = 0.70710678118654752440;

double note_from_hz(double hz) { return 69.0 + 12.0 * std::log2(hz / 440.0); }

enum ModeId { kBell = 0, kLowShelf = 1, kHighShelf = 2 };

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
    case kBell: return (s * s + k * A * A * s + 1.0) / D;
    case kLowShelf: return (s * s + k * A * s + A * A) / D;
    default: return (A * A * s * s + k * A * s + 1.0) / D;
  }
}

struct EqSetting {
  double low_hz, low_gain;
  double bell1_hz, bell1_gain, bell1_q;
  double bell2_hz, bell2_gain, bell2_q;
  double high_hz, high_gain;
};

cd analytic_total(const EqSetting& st, double fs, double f) {
  cd h(1.0, 0.0);
  h *= svf_reference(kLowShelf, fs, st.low_hz, kShelfQ, st.low_gain, f);
  h *= svf_reference(kBell, fs, st.bell1_hz, st.bell1_q, st.bell1_gain, f);
  h *= svf_reference(kBell, fs, st.bell2_hz, st.bell2_q, st.bell2_gain, f);
  h *= svf_reference(kHighShelf, fs, st.high_hz, kShelfQ, st.high_gain, f);
  return h;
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

int impulse_length(const EqSetting& st, double fs) {
  const struct {
    double fc, q, gain;
    int mode;
  } secs[4] = {{st.low_hz, kShelfQ, st.low_gain, kLowShelf},
               {st.bell1_hz, st.bell1_q, st.bell1_gain, kBell},
               {st.bell2_hz, st.bell2_q, st.bell2_gain, kBell},
               {st.high_hz, kShelfQ, st.high_gain, kHighShelf}};
  double rmax = 0.0;
  double peak = 1.0;
  for (const auto& s : secs) {
    rmax = std::max(rmax, pole_radius(fs, s.fc, s.q, s.gain, s.mode));
    peak *= std::max(1.0, s.q) * std::pow(10.0, std::abs(s.gain) / 20.0);
  }
  if (!(rmax > 0.0) || rmax >= 1.0) return 8192;
  const double tol = 1.0e-5;
  const double n = std::log(tol * (1.0 - rmax) / peak) / std::log(rmax);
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

std::vector<double> eq_probes(double fs) {
  std::vector<double> probes = {20.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0,
                                4000.0, 8000.0, 12000.0, 16000.0, 0.4 * fs};
  std::sort(probes.begin(), probes.end());
  probes.erase(std::unique(probes.begin(), probes.end()), probes.end());
  probes.erase(std::remove_if(probes.begin(), probes.end(),
                              [&](double f) { return f <= 0.0 || f > 0.4 * fs + 1.0e-9; }),
               probes.end());
  return probes;
}

std::vector<double> measure_eq_gains(const EqSetting& st, float fs, const std::vector<double>& probes,
                                     bool keep_default_freq_q = false) {
  std::vector<double> gains;
  const int settle = impulse_length(st, double(fs));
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
    ModuleRig rig = ModuleRig::of<Eq>(
        RigConfig{.lanes = 4, .block = 16, .sample_rate = fs, .seed = 31});
    rig.set_inlet(Eq::kLeftIn, in);
    if (!keep_default_freq_q) {
      rig.set_param(Eq::kLowFreq, const_lanes(4, frames, float(note_from_hz(st.low_hz))));
      rig.set_param(Eq::kBell1Freq, const_lanes(4, frames, float(note_from_hz(st.bell1_hz))));
      rig.set_param(Eq::kBell1Q, const_lanes(4, frames, float(st.bell1_q)));
      rig.set_param(Eq::kBell2Freq, const_lanes(4, frames, float(note_from_hz(st.bell2_hz))));
      rig.set_param(Eq::kBell2Q, const_lanes(4, frames, float(st.bell2_q)));
      rig.set_param(Eq::kHighFreq, const_lanes(4, frames, float(note_from_hz(st.high_hz))));
    }
    rig.set_param(Eq::kLowGain, const_lanes(4, frames, float(st.low_gain)));
    rig.set_param(Eq::kBell1Gain, const_lanes(4, frames, float(st.bell1_gain)));
    rig.set_param(Eq::kBell2Gain, const_lanes(4, frames, float(st.bell2_gain)));
    rig.set_param(Eq::kHighGain, const_lanes(4, frames, float(st.high_gain)));
    const RigResult r = rig.run(frames);
    const int start = frames - window;
    for (size_t l = 0; l < count; ++l) {
      const double amp = sine_amplitude(r.outlets[size_t(Eq::kLeftOut)][l], start, window,
                                        probes[base + l], fs);
      gains.push_back(amp / 0.5);
    }
  }
  return gains;
}

template <class M>
RigResult run_setting(const EqSetting& st, float fs, int frames, const LaneSignals* left_in,
                      const LaneSignals* right_in) {
  ModuleRig rig = ModuleRig::of<M>(RigConfig{.lanes = 1, .block = 16, .sample_rate = fs, .seed = 17});
  if (left_in) rig.set_inlet(Eq::kLeftIn, *left_in);
  if (right_in) rig.set_inlet(Eq::kRightIn, *right_in);
  rig.set_param(Eq::kLowFreq, const_lanes(1, frames, float(note_from_hz(st.low_hz))));
  rig.set_param(Eq::kLowGain, const_lanes(1, frames, float(st.low_gain)));
  rig.set_param(Eq::kBell1Freq, const_lanes(1, frames, float(note_from_hz(st.bell1_hz))));
  rig.set_param(Eq::kBell1Gain, const_lanes(1, frames, float(st.bell1_gain)));
  rig.set_param(Eq::kBell1Q, const_lanes(1, frames, float(st.bell1_q)));
  rig.set_param(Eq::kBell2Freq, const_lanes(1, frames, float(note_from_hz(st.bell2_hz))));
  rig.set_param(Eq::kBell2Gain, const_lanes(1, frames, float(st.bell2_gain)));
  rig.set_param(Eq::kBell2Q, const_lanes(1, frames, float(st.bell2_q)));
  rig.set_param(Eq::kHighFreq, const_lanes(1, frames, float(note_from_hz(st.high_hz))));
  rig.set_param(Eq::kHighGain, const_lanes(1, frames, float(st.high_gain)));
  return rig.run(frames);
}

LaneSignals impulse_in(int frames) {
  LaneSignals in(1, std::vector<float>(size_t(frames), 0.0f));
  in[0][0] = 1.0f;
  return in;
}

LaneSignals noise_lanes(int lanes, int frames, uint64_t seed) {
  LaneSignals s(lanes, std::vector<float>(size_t(frames)));
  for (int l = 0; l < lanes; ++l) {
    pmot::XorShift rng(seed + 7919ull * uint64_t(l + 1));
    for (int i = 0; i < frames; ++i)
      s[l][size_t(i)] = float(int(rng.next() % 2000001u) - 1000000) * 1.0e-6f;
  }
  return s;
}

LaneSignals modulated(int lanes, int frames, double fs, double lo, double hi, double rate,
                      double phase0) {
  LaneSignals s(lanes, std::vector<float>(size_t(frames)));
  const double mid = 0.5 * (lo + hi), half = 0.5 * (hi - lo);
  for (int l = 0; l < lanes; ++l)
    for (int i = 0; i < frames; ++i)
      s[l][size_t(i)] =
          float(mid + half * std::sin(2.0 * kPi * rate * double(i) / fs + phase0 + 0.8 * l));
  return s;
}

std::vector<LaneSignals> modulated_params(int lanes, int frames, double fs, bool audio_rate) {
  std::vector<LaneSignals> p;
  const double r1 = audio_rate ? 997.0 : 3.0, r2 = audio_rate ? 613.0 : 5.0;
  const double r3 = audio_rate ? 331.0 : 7.0, r4 = audio_rate ? 199.0 : 11.0;
  p.push_back(modulated(lanes, frames, fs, 0.0, 135.0, r1, 0.0));
  p.push_back(modulated(lanes, frames, fs, -12.0, 12.0, r2, 0.7));
  p.push_back(modulated(lanes, frames, fs, 0.0, 135.0, r2, 1.3));
  p.push_back(modulated(lanes, frames, fs, -12.0, 12.0, r3, 1.9));
  p.push_back(modulated(lanes, frames, fs, 0.5, 10.0, r4, 2.5));
  p.push_back(modulated(lanes, frames, fs, 0.0, 135.0, r3, 3.1));
  p.push_back(modulated(lanes, frames, fs, -12.0, 12.0, r1, 3.7));
  p.push_back(modulated(lanes, frames, fs, 0.5, 10.0, r2, 4.3));
  p.push_back(modulated(lanes, frames, fs, 0.0, 135.0, r4, 4.9));
  p.push_back(modulated(lanes, frames, fs, -12.0, 12.0, r3, 5.5));
  return p;
}

template <class M>
RigResult run_with_params(const std::vector<LaneSignals>& p, const LaneSignals& left,
                          const LaneSignals* right, float fs, int block, int lanes, int frames) {
  ModuleRig rig = ModuleRig::of<M>(
      RigConfig{.lanes = lanes, .block = block, .sample_rate = fs, .seed = 23});
  rig.set_inlet(Eq::kLeftIn, left);
  if (right) rig.set_inlet(Eq::kRightIn, *right);
  for (int i = 0; i < Eq::info.params.size(); ++i)
    rig.set_param(i, p[size_t(i)]);
  return rig.run(frames);
}

template <class M>
std::vector<LaneSignals> run_group_frames(const std::vector<LaneSignals>& inlets,
                                          const std::vector<LaneSignals>& params,
                                          const std::vector<bool>& connected, int frames, int block,
                                          float fs, int start_frame, int reset_frame,
                                          int reset_mask, int right_disconnect_frame = -1,
                                          int right_reconnect_frame = -1) {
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
    if (right_disconnect_frame >= 0 && n_in > 1)
      conn[1] = !(frame >= right_disconnect_frame && frame < right_reconnect_frame);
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

TEST_CASE("eq: ports and Parameters match the ticket") {
  REQUIRE(Eq::info.inlets.size() == 2);
  CHECK(std::string(Eq::info.inlets[size_t(Eq::kLeftIn)].id) == "left");
  CHECK(std::string(Eq::info.inlets[size_t(Eq::kRightIn)].id) == "right");
  CHECK(Eq::info.inlets[size_t(Eq::kRightIn)].copies == Eq::kLeftIn);
  REQUIRE(Eq::info.outlets.size() == 2);
  CHECK(std::string(Eq::info.outlets[size_t(Eq::kLeftOut)].id) == "left");
  CHECK(std::string(Eq::info.outlets[size_t(Eq::kRightOut)].id) == "right");
  const auto& params = Eq::info.params;
  const char* ids[10] = {"low_freq", "low_gain", "bell1_freq", "bell1_gain", "bell1_q",
                         "bell2_freq", "bell2_gain", "bell2_q", "high_freq", "high_gain"};
  const char* labels[10] = {"Low Freq", "Low Gain", "Bell 1 Freq", "Bell 1 Gain", "Bell 1 Q",
                            "Bell 2 Freq", "Bell 2 Gain", "Bell 2 Q", "High Freq", "High Gain"};
  REQUIRE(params.size() == 10);
  for (int i = 0; i < 10; ++i) {
    CHECK(std::string(params[size_t(i)].id) == ids[i]);
    CHECK(std::string(params[size_t(i)].label) == labels[i]);
  }
  for (int i : {Eq::kLowFreq, Eq::kBell1Freq, Eq::kBell2Freq, Eq::kHighFreq}) {
    CHECK(params[size_t(i)].unit == pmo::Unit::Semitones);
    CHECK(params[size_t(i)].curve == pmo::Curve::linear());
    CHECK(params[size_t(i)].min == 0.0f);
    CHECK(params[size_t(i)].max == 135.0f);
  }
  for (int i : {Eq::kLowGain, Eq::kBell1Gain, Eq::kBell2Gain, Eq::kHighGain}) {
    CHECK(params[size_t(i)].unit == pmo::Unit::Decibels);
    CHECK(params[size_t(i)].min == -12.0f);
    CHECK(params[size_t(i)].max == 12.0f);
    CHECK(params[size_t(i)].def == 0.0f);
  }
  for (int i : {Eq::kBell1Q, Eq::kBell2Q}) {
    CHECK(params[size_t(i)].min == 0.5f);
    CHECK(params[size_t(i)].max == 10.0f);
  }
}

TEST_CASE("eq: total magnitude within 0.1 dB of the product of analytic sections for 5 settings") {
  const EqSetting settings[5] = {
      {100.0, 12.0, 300.0, -12.0, 2.0, 3000.0, 12.0, 1.0, 8000.0, -12.0},
      {50.0, -12.0, 1000.0, 12.0, 5.0, 2000.0, -12.0, 0.7, 12000.0, 12.0},
      {200.0, 6.0, 500.0, 6.0, 0.5, 1500.0, 6.0, 3.0, 6000.0, 6.0},
      {400.0, -9.0, 900.0, -9.0, 1.5, 2500.0, 9.0, 2.5, 9000.0, -9.0},
      {1000.0, 12.0, 1000.0, 12.0, 10.0, 1000.0, -12.0, 0.5, 1000.0, 12.0}};
  double worst = 0.0;
  for (int si = 0; si < 5; ++si) {
    const EqSetting& st = settings[si];
    const double fs = 48000.0;
    const int frames = impulse_length(st, fs);
    const LaneSignals in = impulse_in(frames);
    const RigResult r = run_setting<Eq>(st, float(fs), frames, &in, nullptr);
    const std::vector<float>& h = r.outlets[size_t(Eq::kLeftOut)][0];
    const double probes[] = {20.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0, 12000.0, 16000.0};
    for (double f : probes) {
      if (f > 0.48 * fs) continue;
      const double ref = std::abs(analytic_total(st, fs, f));
      if (ref < 0.005) continue;
      const double meas = dtft_mag(h, f, fs);
      const double err = std::abs(to_db(meas) - to_db(ref));
      worst = std::max(worst, err);
      CAPTURE(si);
      CAPTURE(f);
      CHECK_MESSAGE(err <= 0.1, "setting=" << si << " f=" << f << " meas_db=" << to_db(meas)
                                           << " ref_db=" << to_db(ref));
    }
    const std::vector<float>& hr = r.outlets[size_t(Eq::kRightOut)][0];
    require_bit_exact(LaneSignals{h}, LaneSignals{hr});
  }
  MESSAGE("worst EQ magnitude error " << worst << " dB");
}

TEST_CASE("eq: magnitude within 0.1 dB of analytic at 44.1 and 96 kHz") {
  const EqSetting st{120.0, -12.0, 800.0, 12.0, 4.0, 3500.0, -6.0, 1.2, 9000.0, 12.0};
  double worst = 0.0;
  for (float fsf : {44100.0f, 96000.0f}) {
    const double fs = fsf;
    const int frames = impulse_length(st, fs);
    const LaneSignals in = impulse_in(frames);
    const RigResult r = run_setting<Eq>(st, fsf, frames, &in, nullptr);
    const std::vector<float>& h = r.outlets[size_t(Eq::kLeftOut)][0];
    for (double f : {50.0, 200.0, 800.0, 3500.0, 9000.0, 15000.0}) {
      if (f > 0.48 * fs) continue;
      const double ref = std::abs(analytic_total(st, fs, f));
      if (ref < 0.005) continue;
      const double err = std::abs(to_db(dtft_mag(h, f, fs)) - to_db(ref));
      worst = std::max(worst, err);
      CAPTURE(fsf);
      CAPTURE(f);
      CHECK(err <= 0.1);
    }
  }
  MESSAGE("worst EQ magnitude error at other rates " << worst << " dB");
}

TEST_CASE("eq: measured response matches analytic within 0.1 dB at 44.1, 48 and 96 kHz up to 0.4 times the sample rate") {
  const EqSetting settings[5] = {
      {100.0, 12.0, 300.0, -12.0, 2.0, 3000.0, 12.0, 1.0, 8000.0, -12.0},
      {50.0, -12.0, 1000.0, 12.0, 5.0, 2000.0, -12.0, 0.7, 12000.0, 12.0},
      {200.0, 6.0, 500.0, 6.0, 0.5, 1500.0, 6.0, 3.0, 6000.0, 6.0},
      {400.0, -9.0, 900.0, -9.0, 1.5, 2500.0, 9.0, 2.5, 9000.0, -9.0},
      {1000.0, 12.0, 1000.0, 12.0, 10.0, 1000.0, -12.0, 0.5, 1000.0, 12.0}};
  double worst = 0.0;
  for (float fs : {44100.0f, 48000.0f, 96000.0f}) {
    const std::vector<double> probes = eq_probes(double(fs));
    for (int si = 0; si < 5; ++si) {
      CAPTURE(fs);
      CAPTURE(si);
      const EqSetting& st = settings[si];
      const std::vector<double> measured = measure_eq_gains(st, fs, probes);
      for (size_t k = 0; k < probes.size(); ++k) {
        const double f = probes[k];
        const double ref = std::abs(analytic_total(st, double(fs), f));
        CAPTURE(f);
        if (ref < 1.0e-3) {
          CHECK(measured[k] <= 2.0e-3);
        } else {
          const double err = std::abs(to_db(measured[k]) - to_db(ref));
          worst = std::max(worst, err);
          CHECK_MESSAGE(err <= 0.1, "meas_db=" << to_db(measured[k]) << " ref_db=" << to_db(ref));
        }
      }
    }
  }
  MESSAGE("worst measured EQ magnitude error " << worst << " dB");
}

TEST_CASE("eq: default Parameter values match the design and produce the expected response") {
  const auto& p = Eq::info.params;
  CHECK(p[size_t(Eq::kLowFreq)].def == 43.35f);
  CHECK(p[size_t(Eq::kLowGain)].def == 0.0f);
  CHECK(p[size_t(Eq::kBell1Freq)].def == 62.90f);
  CHECK(p[size_t(Eq::kBell1Gain)].def == 0.0f);
  CHECK(p[size_t(Eq::kBell1Q)].def == 1.0f);
  CHECK(p[size_t(Eq::kBell2Freq)].def == 102.20f);
  CHECK(p[size_t(Eq::kBell2Gain)].def == 0.0f);
  CHECK(p[size_t(Eq::kBell2Q)].def == 1.0f);
  CHECK(p[size_t(Eq::kHighFreq)].def == 119.20f);
  CHECK(p[size_t(Eq::kHighGain)].def == 0.0f);
  const EqSetting design{440.0 * std::pow(2.0, (43.35 - 69.0) / 12.0), 12.0,
                         440.0 * std::pow(2.0, (62.90 - 69.0) / 12.0), -12.0, 1.0,
                         440.0 * std::pow(2.0, (102.20 - 69.0) / 12.0), 12.0, 1.0,
                         440.0 * std::pow(2.0, (119.20 - 69.0) / 12.0), -12.0};
  constexpr float fs = 48000.0f;
  const std::vector<double> probes = {20.0, 50.0, 100.0, 300.0, 1000.0, 3000.0, 8000.0, 16000.0};
  const std::vector<double> measured = measure_eq_gains(design, fs, probes, true);
  for (size_t k = 0; k < probes.size(); ++k) {
    const double ref = std::abs(analytic_total(design, double(fs), probes[k]));
    CAPTURE(probes[k]);
    if (ref < 1.0e-3) {
      CHECK(measured[k] <= 2.0e-3);
    } else {
      CHECK(std::abs(to_db(measured[k]) - to_db(ref)) <= 0.1);
    }
  }
}

TEST_CASE("eq: shelf responses match analytic within 0.02 dB so Q 0.7071 matters") {
  const EqSetting st{100.0, 12.0, 1000.0, 0.0, 1.0, 3000.0, 0.0, 1.0, 8000.0, -12.0};
  for (float fs : {44100.0f, 48000.0f, 96000.0f}) {
    const std::vector<double> probes = {25.0, 50.0, 100.0, 200.0, 400.0, 4000.0, 8000.0, 12000.0, 16000.0};
    CAPTURE(fs);
    const std::vector<double> measured = measure_eq_gains(st, fs, probes);
    for (size_t k = 0; k < probes.size(); ++k) {
      const double ref = std::abs(analytic_total(st, double(fs), probes[k]));
      CAPTURE(probes[k]);
      CHECK(std::abs(to_db(measured[k]) - to_db(ref)) <= 0.02);
    }
  }
}

TEST_CASE("eq: moving one Parameter alone is bit-identical across block sizes 1 and 16") {
  constexpr int kFrames = 512;
  constexpr float fs = 48000.0f;
  const LaneSignals left = noise_lanes(1, kFrames, 7171);
  for (int moving = 0; moving < int(Eq::info.params.size()); ++moving) {
    CAPTURE(moving);
    std::vector<LaneSignals> params(Eq::info.params.size());
    for (int p = 0; p < int(Eq::info.params.size()); ++p) {
      const auto& pi = Eq::info.params[size_t(p)];
      params[size_t(p)] = const_lanes(1, kFrames, pi.def);
    }
    const auto& pi = Eq::info.params[size_t(moving)];
    params[size_t(moving)] = modulated(1, kFrames, fs, pi.min, pi.max, 317.0, 0.2);
    auto run_at = [&](int block) {
      ModuleRig rig = ModuleRig::of<Eq>(
          RigConfig{.lanes = 1, .block = block, .sample_rate = fs, .seed = 37});
      rig.set_inlet(Eq::kLeftIn, left);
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

TEST_CASE("eq: at all Gains 0 dB the EQ is flat within 0.01 dB and transparent") {
  const EqSetting st{100.0, 0.0, 300.0, 0.0, 2.0, 3000.0, 0.0, 1.0, 8000.0, 0.0};
  constexpr int kFrames = 48000;
  const LaneSignals in = sine_lanes(1, kFrames, 1000.0, 48000.0);
  const RigResult r = run_setting<Eq>(st, 48000.0f, kFrames, &in, nullptr);
  require_bit_exact(in, r.outlets[size_t(Eq::kLeftOut)]);
  require_bit_exact(in, r.outlets[size_t(Eq::kRightOut)]);
}

TEST_CASE("eq: Left and Right are processed identically and an uncabled Right copies Left") {
  constexpr int kFrames = 16384;
  const EqSetting st{150.0, 10.0, 700.0, -8.0, 2.2, 2800.0, 11.0, 0.9, 7500.0, -10.0};
  const LaneSignals left = noise_lanes(1, kFrames, 111);
  const LaneSignals right = noise_lanes(1, kFrames, 222);
  const RigResult a = run_setting<Eq>(st, 48000.0f, kFrames, &left, &right);
  const RigResult b = run_setting<Eq>(st, 48000.0f, kFrames, &right, &left);
  require_bit_exact(a.outlets[size_t(Eq::kLeftOut)], b.outlets[size_t(Eq::kRightOut)]);
  require_bit_exact(a.outlets[size_t(Eq::kRightOut)], b.outlets[size_t(Eq::kLeftOut)]);
  const RigResult c = run_setting<Eq>(st, 48000.0f, kFrames, &left, &left);
  require_bit_exact(c.outlets[size_t(Eq::kLeftOut)], c.outlets[size_t(Eq::kRightOut)]);
  const RigResult d = run_setting<Eq>(st, 48000.0f, kFrames, &left, nullptr);
  require_bit_exact(d.outlets[size_t(Eq::kLeftOut)], a.outlets[size_t(Eq::kLeftOut)]);
  require_bit_exact(d.outlets[size_t(Eq::kRightOut)], d.outlets[size_t(Eq::kLeftOut)]);
}

TEST_CASE("eq: 60 s stability with every Parameter modulated at audio rate") {
  constexpr int kFrames = 60 * 48000;
  const float fs = 48000.0f;
  const LaneSignals left = noise_lanes(1, kFrames, 9090);
  const LaneSignals right = noise_lanes(1, kFrames, 8080);
  const auto p = modulated_params(1, kFrames, fs, true);
  const RigResult r = run_with_params<Eq>(p, left, &right, fs, 16, 1, kFrames);
  const auto at = [&](int parameter, int n) { return double(p[size_t(parameter)][0][size_t(n)]); };
  const double limit = pmo::testing::svf_worst_peak(5 * 48000, [&](int n) {
    using pmo::dsp::SvfMode;
    using pmo::testing::SvfSection;
    return std::vector<SvfSection>{
        SvfSection::at(SvfMode::LowShelf, at(Eq::kLowFreq, n), fs, std::sqrt(0.5), at(Eq::kLowGain, n)),
        SvfSection::at(SvfMode::Bell, at(Eq::kBell1Freq, n), fs, at(Eq::kBell1Q, n), at(Eq::kBell1Gain, n)),
        SvfSection::at(SvfMode::Bell, at(Eq::kBell2Freq, n), fs, at(Eq::kBell2Q, n), at(Eq::kBell2Gain, n)),
        SvfSection::at(SvfMode::HighShelf, at(Eq::kHighFreq, n), fs, std::sqrt(0.5), at(Eq::kHighGain, n))};
  });
  CHECK(require_stable(r, limit) <= limit);
}

std::vector<LaneSignals> frequencies_up_to(double top, double rate, int frames, float fs) {
  auto p = modulated_params(1, frames, fs, true);
  for (const int frequency : {int(Eq::kLowFreq), int(Eq::kBell1Freq), int(Eq::kBell2Freq), int(Eq::kHighFreq)})
    p[size_t(frequency)] = modulated(1, frames, fs, 60.0, top, rate, double(frequency));
  for (const int gain : {int(Eq::kLowGain), int(Eq::kBell1Gain), int(Eq::kBell2Gain), int(Eq::kHighGain)})
    p[size_t(gain)] = const_lanes(1, frames, 12.0f);
  for (const int q : {int(Eq::kBell1Q), int(Eq::kBell2Q)}) p[size_t(q)] = const_lanes(1, frames, 10.0f);
  return p;
}

TEST_CASE("eq: frequencies up to their top are at most 3.5 dB louder than up to 127 when slow and 6 dB when fast") {
  for (const float fs : {44100.0f, 48000.0f, 96000.0f}) {
    const int frames = int(5.0f * fs) / 16 * 16;
    const LaneSignals left = noise_lanes(1, frames, 9191);
    for (const double rate : {5.0, 2903.0}) {
      CAPTURE(fs);
      CAPTURE(rate);
      const auto peak_up_to = [&](double top) {
        return require_stable(run_with_params<Eq>(frequencies_up_to(top, rate, frames, fs), left, nullptr, fs, 16, 1, frames), 1e3);
      };
      CHECK(peak_up_to(135.0) <= (rate < 10.0 ? 1.5 : 2.0) * peak_up_to(127.0));
    }
  }
}

TEST_CASE("eq: ringing dies when the input stops while the frequencies keep moving fast up to their top") {
  for (const float fs : {44100.0f, 48000.0f, 96000.0f}) {
    const int second = int(fs) / 16 * 16;
    LaneSignals burst = noise_lanes(1, 2 * second, 9292);
    std::fill(burst[0].begin() + second, burst[0].end(), 0.0f);
    for (const double rate : {300.0, 2903.0, 7919.0}) {
      CAPTURE(fs);
      CAPTURE(rate);
      const RigResult r =
          run_with_params<Eq>(frequencies_up_to(135.0, rate, 2 * second, fs), burst, nullptr, fs, 16, 1, 2 * second);
      const std::vector<float>& out = r.outlets[size_t(Eq::kLeftOut)][0];
      double late = 0.0;
      for (int i = second + second / 2; i < 2 * second; ++i) late = std::max(late, std::abs(double(out[size_t(i)])));
      CHECK(late < 1e-4);
    }
  }
}

TEST_CASE("eq: block sizes 1, 4, 16 and 64 are bit-identical with modulated Parameters") {
  constexpr int kFrames = 16384;
  const float fs = 48000.0f;
  const LaneSignals left = noise_lanes(2, kFrames, 3131);
  const LaneSignals right = noise_lanes(2, kFrames, 4242);
  const auto p = modulated_params(2, kFrames, fs, false);
  const RigResult ref = run_with_params<Eq>(p, left, &right, fs, 16, 2, kFrames);
  for (int block : {1, 4, 64}) {
    CAPTURE(block);
    const RigResult r = run_with_params<Eq>(p, left, &right, fs, block, 2, kFrames);
    for (size_t o = 0; o < ref.outlets.size(); ++o) {
      CAPTURE(o);
      require_bit_exact(ref.outlets[o], r.outlets[o]);
    }
  }
}

TEST_CASE("eq: scalar reset clears all sounding state with still and moving Parameters") {
  constexpr int kFrames = 512;
  constexpr int kBlock = 16;
  constexpr int kResetFrame = 256;
  const LaneSignals left = noise_lanes(4, kFrames, 1818);
  const LaneSignals right = noise_lanes(4, kFrames, 2828);
  for (bool moving : {false, true}) {
    CAPTURE(moving);
    std::vector<LaneSignals> params(Eq::info.params.size());
    if (moving) {
      params[size_t(Eq::kLowFreq)] = modulated(4, kFrames, 48000.0, 0.0, 135.0, 170.0, 0.0);
      params[size_t(Eq::kLowGain)] = modulated(4, kFrames, 48000.0, -12.0, 12.0, 230.0, 0.7);
      params[size_t(Eq::kBell1Freq)] = modulated(4, kFrames, 48000.0, 0.0, 135.0, 290.0, 1.3);
      params[size_t(Eq::kBell1Gain)] = modulated(4, kFrames, 48000.0, -12.0, 12.0, 350.0, 1.9);
      params[size_t(Eq::kBell1Q)] = modulated(4, kFrames, 48000.0, 0.5, 10.0, 410.0, 2.5);
      params[size_t(Eq::kBell2Freq)] = modulated(4, kFrames, 48000.0, 0.0, 135.0, 470.0, 3.1);
      params[size_t(Eq::kBell2Gain)] = modulated(4, kFrames, 48000.0, -12.0, 12.0, 530.0, 3.7);
      params[size_t(Eq::kBell2Q)] = modulated(4, kFrames, 48000.0, 0.5, 10.0, 590.0, 4.3);
      params[size_t(Eq::kHighFreq)] = modulated(4, kFrames, 48000.0, 0.0, 135.0, 650.0, 4.9);
      params[size_t(Eq::kHighGain)] = modulated(4, kFrames, 48000.0, -12.0, 12.0, 710.0, 5.5);
    } else {
      params[size_t(Eq::kLowFreq)] = const_per_lane({33.0f, 45.0f, 57.0f, 69.0f}, kFrames);
      params[size_t(Eq::kLowGain)] = const_per_lane({-9.0f, -3.0f, 3.0f, 9.0f}, kFrames);
      params[size_t(Eq::kBell1Freq)] = const_per_lane({45.0f, 57.0f, 69.0f, 81.0f}, kFrames);
      params[size_t(Eq::kBell1Gain)] = const_per_lane({-6.0f, 0.0f, 6.0f, -12.0f}, kFrames);
      params[size_t(Eq::kBell1Q)] = const_per_lane({0.8f, 1.5f, 3.0f, 8.0f}, kFrames);
      params[size_t(Eq::kBell2Freq)] = const_per_lane({57.0f, 69.0f, 81.0f, 93.0f}, kFrames);
      params[size_t(Eq::kBell2Gain)] = const_per_lane({6.0f, -6.0f, -12.0f, 12.0f}, kFrames);
      params[size_t(Eq::kBell2Q)] = const_per_lane({2.5f, 0.5f, 5.0f, 10.0f}, kFrames);
      params[size_t(Eq::kHighFreq)] = const_per_lane({81.0f, 93.0f, 105.0f, 117.0f}, kFrames);
      params[size_t(Eq::kHighGain)] = const_per_lane({-3.0f, 3.0f, 9.0f, -9.0f}, kFrames);
    }
    std::vector<bool> connected{Eq::info.inlets.size() > 0, true};
    check_group_reset_all_masks<EqScalar>({left, right}, params, connected, kFrames, kBlock,
                                          kResetFrame, 48000.0f);
  }
}

TEST_CASE("eq: reconnecting the Right Inlet starts a fresh right chain") {
  constexpr int kFrames = 512;
  constexpr int kBlock = 16;
  constexpr int kDisconnect = 128;
  constexpr int kReconnect = 256;
  const LaneSignals left = noise_lanes(4, kFrames, 7172);
  const LaneSignals right = noise_lanes(4, kFrames, 8282);
  std::vector<LaneSignals> params(Eq::info.params.size());
  params[size_t(Eq::kLowFreq)] = const_per_lane({33.0f, 45.0f, 57.0f, 69.0f}, kFrames);
  params[size_t(Eq::kLowGain)] = const_per_lane({-9.0f, -3.0f, 3.0f, 9.0f}, kFrames);
  params[size_t(Eq::kBell1Freq)] = const_per_lane({45.0f, 57.0f, 69.0f, 81.0f}, kFrames);
  params[size_t(Eq::kBell1Gain)] = const_per_lane({-6.0f, 0.0f, 6.0f, -12.0f}, kFrames);
  params[size_t(Eq::kBell1Q)] = const_per_lane({0.8f, 1.5f, 3.0f, 8.0f}, kFrames);
  params[size_t(Eq::kBell2Freq)] = const_per_lane({57.0f, 69.0f, 81.0f, 93.0f}, kFrames);
  params[size_t(Eq::kBell2Gain)] = const_per_lane({6.0f, -6.0f, -12.0f, 12.0f}, kFrames);
  params[size_t(Eq::kBell2Q)] = const_per_lane({2.5f, 0.5f, 5.0f, 10.0f}, kFrames);
  params[size_t(Eq::kHighFreq)] = const_per_lane({81.0f, 93.0f, 105.0f, 117.0f}, kFrames);
  params[size_t(Eq::kHighGain)] = const_per_lane({-3.0f, 3.0f, 9.0f, -9.0f}, kFrames);
  for (int p = 0; p < int(Eq::info.params.size()); ++p) {
    const auto& pi = Eq::info.params[size_t(p)];
    const bool freq = pi.unit == pmo::Unit::Semitones;
    const bool gain = pi.unit == pmo::Unit::Decibels;
    for (int l = 0; l < 4; ++l) {
      const float old = params[size_t(p)][size_t(l)][size_t(kReconnect - kBlock)];
      float next = old;
      if (freq)
        next = std::min(135.0f, old + 12.0f);
      else if (gain)
        next = old == 0.0f ? 6.0f : -old;
      else
        next = std::min(10.0f, old * 1.5f);
      for (int i = kReconnect - kBlock; i < kFrames; ++i)
        params[size_t(p)][size_t(l)][size_t(i)] = next;
    }
  }
  std::vector<bool> connected(true, true);
  const auto sequence = run_group_frames<Eq>({left, right}, params, connected, kFrames, kBlock,
                                             48000.0f, 0, -1, 0, kDisconnect, kReconnect);
  const auto fresh = run_group_frames<Eq>({left, right}, params, connected, kFrames, kBlock,
                                          48000.0f, kReconnect, -1, 0);
  const auto initially_off = run_group_frames<Eq>({left, right}, params, connected, kFrames, kBlock,
                                                  48000.0f, 0, -1, 0, 0, kReconnect);
  for (size_t l = 0; l < 4; ++l) {
    CAPTURE(l);
    require_same_range(sequence[size_t(Eq::kRightOut)][l], kDisconnect,
                       sequence[size_t(Eq::kLeftOut)][l], kDisconnect, kReconnect - kDisconnect);
    require_same_range(sequence[size_t(Eq::kRightOut)][l], kReconnect, fresh[size_t(Eq::kRightOut)][l],
                       0, kFrames - kReconnect);
    require_same_range(initially_off[size_t(Eq::kRightOut)][l], kReconnect,
                       fresh[size_t(Eq::kRightOut)][l], 0, kFrames - kReconnect);
  }
}

TEST_CASE("eq: scalar and SIMD forms are bit-exact at 1, 4, 5 and 16 Lanes with different settings per Lane") {
  constexpr int kFrames = 8192;
  const float fs = 48000.0f;
  const float notes[6] = {33.0f, 57.0f, 69.0f, 88.0f, 103.0f, 120.0f};
  const float gains[6] = {-12.0f, -6.0f, 0.0f, 6.0f, 12.0f, 3.0f};
  const float qs[6] = {0.5f, 1.0f, 2.0f, 4.0f, 10.0f, 0.8f};
  for (int lanes : {1, 4, 5, 16}) {
    CAPTURE(lanes);
    std::vector<float> lo_f(static_cast<size_t>(lanes)), lo_g(static_cast<size_t>(lanes));
    std::vector<float> b1_f(static_cast<size_t>(lanes)), b1_g(static_cast<size_t>(lanes));
    std::vector<float> b1_q(static_cast<size_t>(lanes));
    std::vector<float> b2_f(static_cast<size_t>(lanes)), b2_g(static_cast<size_t>(lanes));
    std::vector<float> b2_q(static_cast<size_t>(lanes));
    std::vector<float> hi_f(static_cast<size_t>(lanes)), hi_g(static_cast<size_t>(lanes));
    for (int l = 0; l < lanes; ++l) {
      const size_t k = size_t(l % 6);
      lo_f[size_t(l)] = notes[(k + 1) % 6];
      lo_g[size_t(l)] = gains[k];
      b1_f[size_t(l)] = notes[(k + 2) % 6];
      b1_g[size_t(l)] = gains[(k + 3) % 6];
      b1_q[size_t(l)] = qs[k];
      b2_f[size_t(l)] = notes[(k + 4) % 6];
      b2_g[size_t(l)] = gains[(k + 5) % 6];
      b2_q[size_t(l)] = qs[(k + 2) % 6];
      hi_f[size_t(l)] = notes[(k + 3) % 6];
      hi_g[size_t(l)] = gains[(k + 1) % 6];
    }
    const LaneSignals left = sine_lanes(lanes, kFrames, 1000.0, fs);
    const LaneSignals right = sine_lanes(lanes, kFrames, 2000.0, fs, 0.5);
    auto rig_of = [&](auto tag) {
      using M = decltype(tag);
      ModuleRig rig = ModuleRig::of<M>(
          RigConfig{.lanes = lanes, .block = 16, .sample_rate = fs, .seed = 67});
      rig.set_inlet(Eq::kLeftIn, left);
      rig.set_inlet(Eq::kRightIn, right);
      rig.set_param(Eq::kLowFreq, const_per_lane(lo_f, kFrames));
      rig.set_param(Eq::kLowGain, const_per_lane(lo_g, kFrames));
      rig.set_param(Eq::kBell1Freq, const_per_lane(b1_f, kFrames));
      rig.set_param(Eq::kBell1Gain, const_per_lane(b1_g, kFrames));
      rig.set_param(Eq::kBell1Q, const_per_lane(b1_q, kFrames));
      rig.set_param(Eq::kBell2Freq, const_per_lane(b2_f, kFrames));
      rig.set_param(Eq::kBell2Gain, const_per_lane(b2_g, kFrames));
      rig.set_param(Eq::kBell2Q, const_per_lane(b2_q, kFrames));
      rig.set_param(Eq::kHighFreq, const_per_lane(hi_f, kFrames));
      rig.set_param(Eq::kHighGain, const_per_lane(hi_g, kFrames));
      return rig;
    };
    ModuleRig rs = rig_of(EqScalar{});
    ModuleRig rv = rig_of(Eq{});
    const RigResult a = rs.run(kFrames);
    const RigResult b = rv.run(kFrames);
    for (size_t o = 0; o < a.outlets.size(); ++o) {
      CAPTURE(o);
      require_bit_exact(a.outlets[o], b.outlets[o]);
    }
  }
}

TEST_CASE("eq: CPU bench at 48 kHz, block 16, 16 Lanes stereo is within 0.5 percent of one core per Voice") {
  constexpr int kFrames = 48000;
  const EqSetting st{150.0, 10.0, 700.0, -8.0, 2.2, 2800.0, 11.0, 0.9, 7500.0, -10.0};
  ModuleRig rig = ModuleRig::of<Eq>(
      RigConfig{.lanes = 16, .block = 16, .sample_rate = 48000.0f, .seed = 71});
  rig.set_inlet(Eq::kLeftIn, sine_lanes(16, kFrames, 1000.0, 48000.0));
  rig.set_inlet(Eq::kRightIn, sine_lanes(16, kFrames, 2000.0, 48000.0));
  rig.set_param(Eq::kLowFreq, const_lanes(16, kFrames, float(note_from_hz(st.low_hz))));
  rig.set_param(Eq::kLowGain, const_lanes(16, kFrames, float(st.low_gain)));
  rig.set_param(Eq::kBell1Freq, const_lanes(16, kFrames, float(note_from_hz(st.bell1_hz))));
  rig.set_param(Eq::kBell1Gain, const_lanes(16, kFrames, float(st.bell1_gain)));
  rig.set_param(Eq::kBell1Q, const_lanes(16, kFrames, float(st.bell1_q)));
  rig.set_param(Eq::kBell2Freq, const_lanes(16, kFrames, float(note_from_hz(st.bell2_hz))));
  rig.set_param(Eq::kBell2Gain, const_lanes(16, kFrames, float(st.bell2_gain)));
  rig.set_param(Eq::kBell2Q, const_lanes(16, kFrames, float(st.bell2_q)));
  rig.set_param(Eq::kHighFreq, const_lanes(16, kFrames, float(note_from_hz(st.high_hz))));
  rig.set_param(Eq::kHighGain, const_lanes(16, kFrames, float(st.high_gain)));
  const double ns = rig.bench(1.0);
  std::printf("BENCH eq ns_per_lane_second=%.1f percent_one_core_per_voice=%.5f\n", ns,
              percent_of_one_core(ns));
  CHECK(std::isfinite(ns));
  CHECK(ns > 0.0);
#ifndef PMO_MODULE_CHECKS_SANITIZED
  CHECK(ns <= 5.0e6);
#endif
}

TEST_CASE("eq: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical (shared)") {
  check_reset_one_lane_leaves_others_bit_identical<Eq>();
}

TEST_CASE("eq: resetting any Lane or pair leaves other Lanes and a fresh Module bit-identical") {
  constexpr int kFrames = 512;
  constexpr int kBlock = 16;
  constexpr int kResetFrame = 256;
  const LaneSignals left = noise_lanes(4, kFrames, 7272);
  const LaneSignals right = noise_lanes(4, kFrames, 8383);
  for (bool right_connected : {false, true}) {
    for (bool moving : {false, true}) {
      CAPTURE(right_connected);
      CAPTURE(moving);
      std::vector<LaneSignals> params(Eq::info.params.size());
      if (moving) {
        params[size_t(Eq::kLowFreq)] = modulated(4, kFrames, 48000.0, 20.0, 110.0, 170.0, 0.0);
        params[size_t(Eq::kLowGain)] = modulated(4, kFrames, 48000.0, -12.0, 12.0, 230.0, 0.7);
        params[size_t(Eq::kBell1Freq)] = modulated(4, kFrames, 48000.0, 30.0, 120.0, 290.0, 1.3);
        params[size_t(Eq::kBell1Gain)] = modulated(4, kFrames, 48000.0, -12.0, 12.0, 350.0, 1.9);
        params[size_t(Eq::kBell1Q)] = modulated(4, kFrames, 48000.0, 0.5, 10.0, 410.0, 2.5);
        params[size_t(Eq::kBell2Freq)] = modulated(4, kFrames, 48000.0, 40.0, 125.0, 470.0, 3.1);
        params[size_t(Eq::kBell2Gain)] = modulated(4, kFrames, 48000.0, -12.0, 12.0, 530.0, 3.7);
        params[size_t(Eq::kBell2Q)] = modulated(4, kFrames, 48000.0, 0.5, 10.0, 590.0, 4.3);
        params[size_t(Eq::kHighFreq)] = modulated(4, kFrames, 48000.0, 60.0, 135.0, 650.0, 4.9);
        params[size_t(Eq::kHighGain)] = modulated(4, kFrames, 48000.0, -12.0, 12.0, 710.0, 5.5);
      } else {
        params[size_t(Eq::kLowFreq)] = const_per_lane({33.0f, 45.0f, 57.0f, 69.0f}, kFrames);
        params[size_t(Eq::kLowGain)] = const_per_lane({-9.0f, -3.0f, 3.0f, 9.0f}, kFrames);
        params[size_t(Eq::kBell1Freq)] = const_per_lane({45.0f, 57.0f, 69.0f, 81.0f}, kFrames);
        params[size_t(Eq::kBell1Gain)] = const_per_lane({-6.0f, 0.0f, 6.0f, -12.0f}, kFrames);
        params[size_t(Eq::kBell1Q)] = const_per_lane({0.8f, 1.5f, 3.0f, 8.0f}, kFrames);
        params[size_t(Eq::kBell2Freq)] = const_per_lane({57.0f, 69.0f, 81.0f, 93.0f}, kFrames);
        params[size_t(Eq::kBell2Gain)] = const_per_lane({6.0f, -6.0f, -12.0f, 12.0f}, kFrames);
        params[size_t(Eq::kBell2Q)] = const_per_lane({2.5f, 0.5f, 5.0f, 10.0f}, kFrames);
        params[size_t(Eq::kHighFreq)] = const_per_lane({81.0f, 93.0f, 105.0f, 117.0f}, kFrames);
        params[size_t(Eq::kHighGain)] = const_per_lane({-3.0f, 3.0f, 9.0f, -9.0f}, kFrames);
      }
      std::vector<bool> connected{Eq::info.inlets.size() > 0, right_connected};
      check_group_reset_all_masks<Eq>({left, right}, params, connected, kFrames, kBlock,
                                      kResetFrame, 48000.0f);
    }
  }
}
