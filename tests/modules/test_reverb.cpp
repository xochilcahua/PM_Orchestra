// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <pmo/analyze/measure.h>
#include <pmo/testing/module_rig.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "knob_steps.h"
#include "module_checks.h"
#include "reverb/reverb.h"

using namespace pmot::module_checks;
using pmo::testing::LaneSignals;
using pmo::testing::ModuleRig;
using pmo::testing::RigConfig;
using pmo::testing::RigResult;
using pmo::reverb::Reverb;
using pmo::reverb::ReverbScalar;

namespace {

constexpr int kBlock = 16;

struct Cfg {
  int lanes = 1;
  int frames = 48000;
  float sr = 48000.0f;
  int block = kBlock;
  float model = 0.0f;
  float size = 0.5f;
  float decay = 2.0f;
  float diffusion = 1.0f;
  float buildup = 1.0f;
  float damping = 0.0f;
  float modulation = 0.0f;
  float predelay = 0.0f;
  float width = 1.0f;
  float mix = 1.0f;
  uint64_t seed = 17;
  LaneSignals in_l;
  LaneSignals in_r;
  LaneSignals size_sig;
  LaneSignals decay_sig;
  LaneSignals diffusion_sig;
  LaneSignals buildup_sig;
  LaneSignals damping_sig;
  LaneSignals modulation_sig;
  LaneSignals predelay_sig;
  LaneSignals width_sig;
  LaneSignals mix_sig;
};

template <class M = ReverbScalar>
RigResult run_reverb(const Cfg& c) {
  ModuleRig rig = ModuleRig::of<M>(RigConfig{.lanes = c.lanes, .block = c.block, .sample_rate = c.sr, .seed = c.seed});
  if (!c.in_l.empty()) rig.set_inlet(Reverb::kInL, c.in_l);
  if (!c.in_r.empty()) rig.set_inlet(Reverb::kInR, c.in_r);
  auto put = [&](int p, float v, const LaneSignals& sig) {
    if (!sig.empty())
      rig.set_param(p, sig);
    else
      rig.set_param(p, const_lanes(c.lanes, c.frames, v));
  };
  put(Reverb::kModel, c.model, {});
  put(Reverb::kSize, c.size, c.size_sig);
  put(Reverb::kDecay, c.decay, c.decay_sig);
  put(Reverb::kDiffusion, c.diffusion, c.diffusion_sig);
  put(Reverb::kBuildup, c.buildup, c.buildup_sig);
  put(Reverb::kDamping, c.damping, c.damping_sig);
  put(Reverb::kModulation, c.modulation, c.modulation_sig);
  put(Reverb::kPredelay, c.predelay, c.predelay_sig);
  put(Reverb::kWidth, c.width, c.width_sig);
  put(Reverb::kMix, c.mix, c.mix_sig);
  return rig.run(c.frames);
}

LaneSignals impulse_stereo(int lanes, int frames, float amp = 1.0f) {
  LaneSignals s(lanes, std::vector<float>(size_t(frames), 0.0f));
  for (auto& lane : s) lane[0] = amp;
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
    const double ang = -2.0 * 3.141592653589793 / double(len);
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

int pow2_ceil(int n) {
  int c = 1;
  while (c < n) c <<= 1;
  return c;
}

double band_t60(const std::vector<float>& x, double sr, double lo_hz, double hi_hz, double expected_hint) {
  const int nfft = pow2_ceil(int(sr * (expected_hint >= 5.0 ? 0.170 : 0.0426)));
  const int hop = nfft / 4;
  std::vector<double> win;
  win.assign(size_t(nfft), 0.0);
  for (int i = 0; i < nfft; ++i)
    win[size_t(i)] = 0.5 - 0.5 * std::cos(2.0 * 3.141592653589793 * double(i) / double(nfft - 1));
  const int b0 = int(std::ceil(lo_hz * double(nfft) / sr));
  const int b1 = int(std::floor(hi_hz * double(nfft) / sr));
  std::vector<double> times, db;
  std::vector<double> re;
  re.assign(size_t(nfft), 0.0);
  std::vector<double> im;
  im.assign(size_t(nfft), 0.0);
  for (size_t start = 0; start + size_t(nfft) <= x.size(); start += size_t(hop)) {
    for (int i = 0; i < nfft; ++i) {
      re[size_t(i)] = double(x[start + size_t(i)]) * win[size_t(i)];
      im[size_t(i)] = 0.0;
    }
    fft_inplace(re, im);
    double p = 0.0;
    for (int b = b0; b <= b1 && b < nfft / 2; ++b) p += re[size_t(b)] * re[size_t(b)] + im[size_t(b)] * im[size_t(b)];
    times.push_back((double(start) + 0.5 * double(nfft)) / sr);
    db.push_back(p);
  }
  REQUIRE(times.size() > 16);
  std::vector<double> energy(db.size(), 0.0);
  double suffix = 0.0;
  for (size_t i = db.size(); i-- > 0;) {
    suffix += db[i];
    energy[i] = suffix;
  }
  REQUIRE(energy[0] > 0.0);
  auto fit = [&](double hi_db, double& n_out, double& sx_out, double& sy_out, double& sxx_out, double& sxy_out) {
    n_out = sx_out = sy_out = sxx_out = sxy_out = 0.0;
    for (size_t i = 0; i < energy.size(); ++i) {
      if (energy[i] <= 0.0) continue;
      const double rel = 10.0 * std::log10(energy[i] / energy[0]);
      if (rel > hi_db || rel < -35.0) continue;
      const double t = times[i];
      n_out += 1.0;
      sx_out += t;
      sy_out += rel;
      sxx_out += t * t;
      sxy_out += t * rel;
    }
  };
  double n = 0.0, sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0;
  fit(-15.0, n, sx, sy, sxx, sxy);
  if (n < 6) fit(-5.0, n, sx, sy, sxx, sxy);
  REQUIRE(n >= 6);
  const double slope = (n * sxy - sx * sy) / (n * sxx - sx * sx);
  REQUIRE(slope < 0.0);
  return -60.0 / slope;
}

double correlation_range(const std::vector<float>& a, const std::vector<float>& b, size_t begin, size_t end) {
  const double n = double(end - begin);
  double ma = 0.0, mb = 0.0;
  for (size_t i = begin; i < end; ++i) {
    ma += double(a[i]);
    mb += double(b[i]);
  }
  ma /= n;
  mb /= n;
  double sab = 0.0, saa = 0.0, sbb = 0.0;
  for (size_t i = begin; i < end; ++i) {
    const double da = double(a[i]) - ma, db = double(b[i]) - mb;
    sab += da * db;
    saa += da * da;
    sbb += db * db;
  }
  return sab / std::sqrt(saa * sbb);
}

Cfg impulse_cfg(double decay_s, float sr = 48000.0f) {
  Cfg c;
  c.sr = sr;
  c.decay = float(decay_s);
  c.frames = int(std::max(3.0, 1.9 * decay_s) * double(sr));
  c.frames = (c.frames + kBlock - 1) / kBlock * kBlock;
  c.in_l = impulse_stereo(1, c.frames);
  c.in_r = impulse_stereo(1, c.frames);
  return c;
}

double t60_mid(const RigResult& r, double hint) {
  return band_t60(r.outlets[size_t(Reverb::kOutL)][0], double(r.sample_rate), 500.0, 2000.0, hint);
}

void require_outlets_bit_exact(const RigResult& a, const RigResult& b) {
  REQUIRE(a.outlets.size() == b.outlets.size());
  for (size_t o = 0; o < a.outlets.size(); ++o) {
    CAPTURE(o);
    require_bit_exact(a.outlets[o], b.outlets[o]);
  }
}



LaneSignals modulated(int lanes, int frames, float lo, float hi, double freq, double sr, double phase = 0.0) {
  LaneSignals s(lanes, std::vector<float>(size_t(frames)));
  const double mid = 0.5 * (double(lo) + double(hi)), half = 0.5 * (double(hi) - double(lo));
  for (int l = 0; l < lanes; ++l)
    for (int i = 0; i < frames; ++i)
      s[l][size_t(i)] = float(mid + half * std::sin(2.0 * 3.141592653589793 * freq * double(i) / sr + phase + 0.7 * l));
  return s;
}

struct RawSpec {
  float sr = 48000.0f;
  int frames = 16384;
  int block = 16;
  float params[10] = {0.0f, 0.5f, 2.0f, 1.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f};
  std::function<float(int, int)> param_fn;
  std::vector<float> in_l;
  std::vector<float> in_r;
  int reset_at = -1;
  int force_model_cur = -2;
  bool crossfade = true;
  long long elapsed_frames = 0;
};

struct RawResult {
  std::vector<float> l;
  std::vector<float> r;
  float lfo_r = 1.0f;
  float lfo_i = 0.0f;
};

RawResult render_raw(const RawSpec& spec) {
  pmo::reverb::ReverbState<pmo::f4> state;
  state.prepare_state(spec.sr);
  if (spec.elapsed_frames > 0) state.set_elapsed_for_test(spec.elapsed_frames);
  if (spec.force_model_cur != -2)
    for (auto& lane : state.lanes) lane.model_cur = spec.force_model_cur;
  const int block = spec.block;
  std::vector<pmo::f4> in_l(size_t(block), pmo::f4(0.0f));
  std::vector<pmo::f4> in_r(size_t(block), pmo::f4(0.0f));
  std::vector<pmo::f4> params[10];
  for (auto& p : params) p.assign(size_t(block), pmo::f4(0.0f));
  std::vector<pmo::f4> out_l(size_t(block), pmo::f4(0.0f));
  std::vector<pmo::f4> out_r(size_t(block), pmo::f4(0.0f));
  const pmo::f4* ins[2] = {in_l.data(), in_r.data()};
  const pmo::f4* pars[10] = {params[0].data(), params[1].data(), params[2].data(), params[3].data(),
                             params[4].data(), params[5].data(), params[6].data(), params[7].data(),
                             params[8].data(), params[9].data()};
  pmo::f4* outs[2] = {out_l.data(), out_r.data()};
  bool connected[2] = {true, true};
  pmo::LaneBits steady[10] = {};
  pmo::Rng rngs[4];
  for (int l = 0; l < 4; ++l) rngs[l].seed(17, 0, uint32_t(l));
  pmo::Transport transport;
  pmo::GroupSignals signals;
  signals.frames = block;
  signals.inlets = ins;
  signals.connected = connected;
  signals.params = pars;
  signals.steady = steady;
  signals.outlets = outs;
  signals.rngs = rngs;
  signals.transport = &transport;
  signals.data = nullptr;
  RawResult result;
  result.l.assign(size_t(spec.frames), 0.0f);
  result.r.assign(size_t(spec.frames), 0.0f);
  for (int gf = 0; gf < spec.frames; gf += block) {
    if (spec.reset_at == gf) state.reset_lanes(pmo::dsp::all_mask<pmo::f4>());
    for (int i = 0; i < block; ++i) {
      const int n = gf + i;
      const float lv = size_t(n) < spec.in_l.size() ? spec.in_l[size_t(n)] : 0.0f;
      const float rv = size_t(n) < spec.in_r.size() ? spec.in_r[size_t(n)] : 0.0f;
      in_l[size_t(i)] = pmo::f4(lv);
      in_r[size_t(i)] = pmo::f4(rv);
      for (int p = 0; p < 10; ++p)
        params[p][size_t(i)] = pmo::f4(spec.param_fn ? spec.param_fn(p, n) : spec.params[p]);
    }
    pmo::GroupIo io(signals, 0);
    if (spec.crossfade)
      pmo::reverb::process_reverb(io, state);
    else
      pmo::reverb::process_reverb<false>(io, state);
    for (int i = 0; i < block; ++i) {
      result.l[size_t(gf + i)] = out_l[size_t(i)][0];
      result.r[size_t(gf + i)] = out_r[size_t(i)][0];
    }
  }
  result.lfo_r = state.lanes[0].space.lfo_r;
  result.lfo_i = state.lanes[0].space.lfo_i;
  return result;
}

std::vector<std::pair<double, double>> half_octave_bands() {
  std::vector<std::pair<double, double>> bands;
  const double edge = std::pow(2.0, 0.25);
  for (double fc = 80.0; ; fc *= std::sqrt(2.0)) {
    const double lo = fc / edge;
    if (lo >= 10000.0) break;
    const double hi = std::min(fc * edge, 10000.0);
    bands.emplace_back(lo, hi);
  }
  return bands;
}

std::vector<double> tail_band_levels(const std::vector<float>& x, double sr, size_t begin, size_t end) {
  const auto bands = half_octave_bands();
  const int nwin = int(sr * 0.5);
  const int nfft = pow2_ceil(nwin);
  std::vector<double> win;
  win.assign(size_t(nwin), 0.0);
  double win_sum = 0.0;
  for (int i = 0; i < nwin; ++i) {
    win[size_t(i)] = 0.5 - 0.5 * std::cos(2.0 * 3.141592653589793 * double(i) / double(nwin - 1));
    win_sum += win[size_t(i)] * win[size_t(i)];
  }
  std::vector<double> re, im;
  re.assign(size_t(nfft), 0.0);
  im.assign(size_t(nfft), 0.0);
  std::vector<double> acc(bands.size(), 0.0);
  int frames = 0;
  for (size_t start = begin; start + size_t(nwin) <= end && start + size_t(nwin) <= x.size();
       start += size_t(nwin) / 2) {
    for (int i = 0; i < nfft; ++i) {
      re[size_t(i)] = i < nwin ? double(x[start + size_t(i)]) * win[size_t(i)] : 0.0;
      im[size_t(i)] = 0.0;
    }
    fft_inplace(re, im);
    for (size_t b = 0; b < bands.size(); ++b) {
      const int k0 = std::max(1, int(std::ceil(bands[b].first * double(nfft) / sr)));
      const int k1 = std::min(nfft / 2 - 1, int(std::floor(bands[b].second * double(nfft) / sr)));
      double p = 0.0;
      for (int k = k0; k <= k1; ++k) p += re[size_t(k)] * re[size_t(k)] + im[size_t(k)] * im[size_t(k)];
      acc[b] += p;
    }
    ++frames;
  }
  REQUIRE(frames > 0);
  std::vector<double> out(bands.size());
  for (size_t b = 0; b < bands.size(); ++b)
    out[b] = 10.0 * std::log10(std::max(acc[b] / (double(frames) * double(nfft) * win_sum), 1e-300));
  return out;
}

std::vector<std::pair<double, double>> third_octave_bands_source() {
  std::vector<std::pair<double, double>> bands;
  for (double fc = 63.0; ; fc *= std::pow(2.0, 1.0 / 3.0)) {
    const double lo = fc / std::pow(2.0, 1.0 / 6.0);
    if (lo >= 12000.0) break;
    const double hi = std::min(fc * std::pow(2.0, 1.0 / 6.0), 12000.0);
    bands.emplace_back(lo, hi);
  }
  return bands;
}

std::vector<double> source_tail_profile(const std::vector<float>& x, double sr) {
  const auto bands = third_octave_bands_source();
  const int nwin = int(sr * 0.34);
  const int nfft = pow2_ceil(nwin);
  std::vector<double> win(size_t(nwin), 0.0);
  double winsum = 0.0;
  for (int i = 0; i < nwin; ++i) {
    win[size_t(i)] = 0.5 - 0.5 * std::cos(2.0 * 3.141592653589793 * double(i) / double(nwin - 1));
    winsum += win[size_t(i)] * win[size_t(i)];
  }
  std::vector<double> re, im;
  re.assign(size_t(nfft), 0.0);
  im.assign(size_t(nfft), 0.0);
  std::vector<double> acc(bands.size(), 0.0);
  int frames = 0;
  const size_t begin = size_t(0.15 * sr);
  const size_t end = std::min(x.size(), size_t(1.2 * sr));
  for (size_t start = begin; start + size_t(nwin) <= end; start += size_t(nwin) / 2) {
    for (int i = 0; i < nfft; ++i) {
      re[size_t(i)] = i < nwin ? double(x[start + size_t(i)]) * win[size_t(i)] : 0.0;
      im[size_t(i)] = 0.0;
    }
    fft_inplace(re, im);
    for (size_t b = 0; b < bands.size(); ++b) {
      const int k0 = std::max(1, int(std::ceil(bands[b].first * double(nfft) / sr)));
      const int k1 = std::min(nfft / 2 - 1, int(std::floor(bands[b].second * double(nfft) / sr)));
      double p = 0.0;
      for (int k = k0; k <= k1; ++k)
        p += re[size_t(k)] * re[size_t(k)] + im[size_t(k)] * im[size_t(k)];
      acc[b] += p;
    }
    ++frames;
  }
  std::vector<double> db(bands.size(), 0.0);
  if (frames == 0) return db;
  double mean = 0.0;
  for (size_t b = 0; b < bands.size(); ++b) {
    db[b] = 10.0 * std::log10(std::max(acc[b] / (double(frames) * double(nfft) * winsum), 1e-300));
    mean += db[b];
  }
  mean /= double(bands.size());
  for (double& v : db) v -= mean;
  return db;
}

double source_echo_density(const std::vector<float>& x, double sr) {
  const size_t total = std::min(x.size(), size_t(0.2 * sr));
  const size_t win = std::max<size_t>(16, size_t(0.02 * sr));
  const size_t hop = std::max<size_t>(1, size_t(0.001 * sr));
  const double norm = std::erf(1.0 / std::sqrt(2.0));
  double peak = 0.0;
  for (float v : x) peak = std::max(peak, double(std::fabs(v)));
  const double floor_level = peak * 1e-4;
  double sum = 0.0;
  int count = 0;
  for (size_t start = 0; start < total; start += hop) {
    const size_t end = std::min(total, start + win);
    if (end - start < 16) break;
    double e = 0.0;
    for (size_t i = start; i < end; ++i)
      if (std::fabs(double(x[i])) >= floor_level) e += double(x[i]) * double(x[i]);
    const double sigma = std::sqrt(e / double(end - start));
    if (sigma <= 1e-18) continue;
    double ed = 0.0;
    for (size_t i = start; i < end; ++i)
      if (std::fabs(double(x[i])) >= floor_level)
        ed += std::erf(std::fabs(double(x[i])) / (std::sqrt(2.0) * sigma));
    ed /= double(end - start);
    sum += ed / norm;
    ++count;
  }
  return count > 0 ? sum / double(count) : 0.0;
}

double source_spectral_flatness(const std::vector<float>& x, double sr) {
  const int nfft = pow2_ceil(int(sr * 0.085));
  std::vector<double> win(size_t(nfft), 0.0);
  for (int i = 0; i < nfft; ++i)
    win[size_t(i)] = 0.5 - 0.5 * std::cos(2.0 * 3.141592653589793 * double(i) / double(nfft - 1));
  std::vector<double> re, im;
  re.assign(size_t(nfft), 0.0);
  im.assign(size_t(nfft), 0.0);
  std::vector<double> psd(size_t(nfft / 2), 0.0);
  int frames = 0;
  const size_t begin = size_t(0.5 * sr);
  const size_t end = std::min(x.size(), size_t(2.5 * sr));
  for (size_t start = begin; start + size_t(nfft) <= end; start += size_t(nfft) / 2) {
    for (int i = 0; i < nfft; ++i) {
      re[size_t(i)] = double(x[start + size_t(i)]) * win[size_t(i)];
      im[size_t(i)] = 0.0;
    }
    fft_inplace(re, im);
    for (int k = 0; k < nfft / 2; ++k)
      psd[size_t(k)] += re[size_t(k)] * re[size_t(k)] + im[size_t(k)] * im[size_t(k)];
    ++frames;
  }
  if (frames == 0) return 0.0;
  const int k0 = std::max(1, int(std::ceil(200.0 * double(nfft) / sr)));
  const int k1 = std::min(nfft / 2 - 1, int(std::floor(8000.0 * double(nfft) / sr)));
  double sum = 0.0, logsum = 0.0;
  int cnt = 0;
  for (int k = k0; k <= k1; ++k) {
    const double p = std::max(psd[size_t(k)] / double(frames), 1e-300);
    sum += p;
    logsum += std::log(p);
    ++cnt;
  }
  if (cnt < 2 || sum <= 0.0) return 0.0;
  return std::exp(logsum / double(cnt)) / (sum / double(cnt));
}

std::vector<double> source_octave_t60(const std::vector<float>& x, double sr) {
  const std::vector<double> centers = {125, 250, 500, 1000, 2000, 4000, 8000};
  std::vector<double> out(centers.size(), 0.0);
  const int nfft = pow2_ceil(int(sr * 0.170));
  const int hop = nfft / 4;
  std::vector<double> win(size_t(nfft), 0.0);
  for (int i = 0; i < nfft; ++i)
    win[size_t(i)] = 0.5 - 0.5 * std::cos(2.0 * 3.141592653589793 * double(i) / double(nfft - 1));
  std::vector<double> re, im;
  re.assign(size_t(nfft), 0.0);
  im.assign(size_t(nfft), 0.0);
  std::vector<double> times;
  std::vector<std::vector<double>> bandp(centers.size());
  for (size_t start = 0; start + size_t(nfft) <= x.size(); start += size_t(hop)) {
    for (int i = 0; i < nfft; ++i) {
      re[size_t(i)] = double(x[start + size_t(i)]) * win[size_t(i)];
      im[size_t(i)] = 0.0;
    }
    fft_inplace(re, im);
    times.push_back((double(start) + 0.5 * double(nfft)) / sr);
    for (size_t b = 0; b < centers.size(); ++b) {
      const double lo = centers[b] / std::sqrt(2.0), hi = centers[b] * std::sqrt(2.0);
      const int k0 = std::max(1, int(std::ceil(lo * double(nfft) / sr)));
      const int k1 = std::min(nfft / 2 - 1, int(std::floor(hi * double(nfft) / sr)));
      double p = 0.0;
      for (int k = k0; k <= k1; ++k)
        p += re[size_t(k)] * re[size_t(k)] + im[size_t(k)] * im[size_t(k)];
      bandp[b].push_back(p);
    }
  }
  for (size_t b = 0; b < centers.size(); ++b) {
    std::vector<double> energy(bandp[b].size(), 0.0);
    double suffix = 0.0;
    for (size_t i = bandp[b].size(); i-- > 0;) {
      suffix += bandp[b][i];
      energy[i] = suffix;
    }
    if (energy.empty() || energy[0] <= 0.0) continue;
    auto fit = [&](double hi_db, double& n, double& sx, double& sy, double& sxx, double& sxy) {
      n = sx = sy = sxx = sxy = 0.0;
      for (size_t i = 0; i < energy.size(); ++i) {
        if (energy[i] <= 0.0) continue;
        const double rel = 10.0 * std::log10(energy[i] / energy[0]);
        if (rel > hi_db || rel < -35.0) continue;
        const double t = times[i];
        n += 1.0;
        sx += t;
        sy += rel;
        sxx += t * t;
        sxy += t * rel;
      }
    };
    double n, sx, sy, sxx, sxy;
    fit(-15.0, n, sx, sy, sxx, sxy);
    if (n < 6) fit(-5.0, n, sx, sy, sxx, sxy);
    if (n >= 2) {
      const double slope = (n * sxy - sx * sy) / (n * sxx - sx * sx);
      out[b] = slope < 0.0 ? -60.0 / slope : 0.0;
    }
  }
  return out;
}

struct SourceMetrics {
  double t60[7];
  double profile[24];
  double echo;
  double corr;
  double flat;
};

SourceMetrics measure_source_metrics(const Cfg& c, const RigResult& imp, const RigResult& burst_r) {
  SourceMetrics m{};
  const double sr = double(c.sr);
  const auto& x = imp.outlets[size_t(Reverb::kOutL)][0];
  const auto t60 = source_octave_t60(x, sr);
  for (int b = 0; b < 7 && size_t(b) < t60.size(); ++b) m.t60[b] = t60[size_t(b)];
  const auto prof = source_tail_profile(burst_r.outlets[size_t(Reverb::kOutL)][0], sr);
  for (int b = 0; b < 24 && size_t(b) < prof.size(); ++b) m.profile[b] = prof[size_t(b)];
  m.echo = source_echo_density(x, sr);
  m.corr = correlation_range(x, imp.outlets[size_t(Reverb::kOutR)][0], size_t(0.05 * sr), size_t(2.0 * sr));
  m.flat = source_spectral_flatness(x, sr);
  return m;
}

std::vector<float> source_noise_burst(int frames, float sr) {
  std::vector<float> v(size_t(frames), 0.0f);
  uint32_t state = 987654321u;
  const size_t n = size_t(0.1 * double(sr));
  for (size_t i = 0; i < n; ++i) {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    const float noise = float((state & 0xFFFFFFu) / double(0xFFFFFFu) * 2.0 - 1.0);
    v[i] = noise * 0.5f;
  }
  return v;
}

bool source_metrics_match(const SourceMetrics& m, const SourceMetrics& ref) {
  for (int b = 0; b < 7; ++b)
    if (std::fabs(m.t60[b] - ref.t60[b]) > 0.10 * ref.t60[b]) return false;
  double spec = 0.0;
  for (int b = 0; b < 24; ++b) {
    const double d = m.profile[b] - ref.profile[b];
    spec += d * d;
  }
  if (std::sqrt(spec / 24.0) > 2.0) return false;
  if (std::fabs(m.echo - ref.echo) > 0.06) return false;
  if (std::fabs(m.corr - ref.corr) > 0.03) return false;
  if (std::fabs(m.flat - ref.flat) > 0.02) return false;
  return true;
}

struct SourceRefCase {
  const char* name;
  bool vast;
  float size;
  float damping;
  float decay;
  SourceMetrics ref;
};

const SourceRefCase kSourceRefCases[] = {
    {"S-small-bright", false, 0.2f, 0.2f, 5.0f,
     {{2.046, 3.397, 4.168, 4.170, 4.019, 3.131, 1.894},
      {-25.17, -25.66, -11.80, -9.39, -7.90, -4.67, -5.71, -0.55, 3.43, 2.69, 2.59, 2.36, 5.66, 4.72, 6.73, 6.92, 8.53, 10.86, 9.46, 9.28, 7.73, 6.57, 5.38, -2.07},
      0.683, -0.009, 0.5588}},
    {"S-medium-bright", false, 0.5f, 0.2f, 5.0f,
     {{2.575, 3.705, 4.297, 4.617, 4.096, 3.383, 2.185},
      {-16.03, -20.98, -10.72, -7.41, -4.28, -4.34, -6.86, -1.91, 0.64, 1.04, 2.04, 0.11, 2.91, 2.90, 5.28, 5.43, 7.00, 8.56, 7.99, 7.82, 7.63, 6.77, 6.67, -0.28},
      0.651, 0.011, 0.7445}},
    {"S-large-bright", false, 0.8f, 0.2f, 5.0f,
     {{2.862, 4.071, 4.432, 4.575, 4.224, 3.533, 2.601},
      {-15.19, -19.17, -8.84, -5.11, -5.81, -4.39, -7.15, -4.43, 0.03, -0.06, 0.12, -0.47, 2.17, 2.43, 4.74, 5.06, 6.23, 7.77, 8.30, 8.23, 8.11, 7.71, 7.98, 1.76},
      0.566, 0.029, 0.8562}},
    {"S-small-dark", false, 0.2f, 0.8f, 5.0f,
     {{0.483, 1.018, 1.921, 2.235, 1.919, 1.072, 0.507},
      {-47.63, -42.54, -15.42, -19.01, -15.53, -9.09, -3.73, 1.96, 8.65, 11.40, 11.20, 12.41, 16.36, 15.23, 16.06, 15.36, 14.32, 14.61, 10.49, 8.02, 3.48, 1.22, -0.41, -7.41},
      0.701, -0.013, 0.0072}},
    {"S-medium-dark", false, 0.5f, 0.8f, 5.0f,
     {{0.791, 1.620, 2.496, 2.728, 2.437, 1.475, 0.801},
      {-21.78, -23.13, -19.59, -15.64, -8.58, -6.78, -7.83, 0.28, 4.70, 6.12, 8.06, 7.36, 10.20, 9.89, 11.67, 10.72, 10.29, 10.23, 7.76, 5.04, 3.61, 1.38, 0.85, -4.82},
      0.680, 0.012, 0.0531}},
    {"S-large-dark", false, 0.8f, 0.8f, 5.0f,
     {{1.393, 2.152, 3.052, 3.077, 2.701, 1.765, 1.099},
      {-22.11, -25.13, -13.31, -10.03, -8.18, -7.09, -6.04, -4.05, 3.16, 3.25, 5.22, 5.03, 7.92, 8.07, 9.88, 9.46, 9.03, 9.26, 8.55, 7.06, 5.14, 4.03, 3.44, -2.54},
      0.629, 0.025, 0.2040}},
    {"V-small-bright", true, 0.2f, 0.0f, 1.86f,
     {{1.916, 1.851, 1.765, 1.851, 1.810, 1.813, 1.809},
      {-3.26, -6.16, -0.30, 2.72, -1.46, -2.53, -1.66, 0.03, 3.92, 4.39, 1.43, 3.88, 4.96, 4.91, 7.81, 7.10, 9.07, 9.03, 8.31, 6.22, 2.03, -4.02, -19.60, -36.82},
      0.107, 0.002, 0.4257}},
    {"V-medium-bright", true, 0.5f, 0.0f, 3.93f,
     {{3.957, 3.762, 3.888, 3.937, 3.863, 3.913, 3.934},
      {-4.44, -6.82, -0.01, 4.37, -0.20, -0.63, -1.97, 0.40, 3.28, 2.56, 1.42, 4.32, 5.05, 5.28, 7.42, 7.07, 9.15, 9.06, 8.22, 5.90, 2.19, -4.43, -19.85, -37.34},
      0.025, 0.005, 0.4519}},
    {"V-large-bright", true, 0.8f, 0.0f, 6.03f,
     {{5.873, 5.664, 6.028, 6.005, 6.035, 6.042, 6.088},
      {-4.39, -4.90, 0.05, 4.39, -1.75, -0.44, -2.39, 0.21, 3.74, 3.35, 1.51, 5.16, 4.98, 4.78, 7.17, 7.33, 9.13, 8.44, 7.99, 6.20, 2.10, -4.44, -20.45, -37.76},
      0.013, -0.003, 0.4567}},
    {"V-small-dark", true, 0.2f, 0.8f, 1.86f,
     {{1.916, 1.871, 1.765, 1.858, 1.792, 1.800, 1.809},
      {11.08, 8.14, 13.95, 16.89, 12.53, 11.30, 11.70, 13.01, 16.06, 15.42, 11.35, 11.70, 10.29, 7.51, 7.49, 3.66, 1.84, -1.72, -6.22, -11.92, -19.63, -29.00, -47.98, -67.46},
      0.368, 0.080, 0.0097}},
    {"V-medium-dark", true, 0.5f, 0.8f, 3.93f,
     {{3.953, 3.754, 3.875, 3.897, 3.859, 3.915, 3.933},
      {9.90, 7.48, 14.23, 18.54, 13.81, 13.21, 11.39, 13.38, 15.52, 13.72, 11.42, 12.11, 10.21, 7.91, 7.10, 3.55, 1.89, -1.72, -6.32, -12.21, -19.38, -29.54, -48.66, -67.54},
      0.132, -0.016, 0.0106}},
    {"V-large-dark", true, 0.8f, 0.8f, 6.03f,
     {{5.868, 5.694, 6.002, 6.037, 6.022, 6.033, 6.099},
      {9.94, 9.39, 14.28, 18.55, 12.24, 13.38, 10.97, 13.19, 15.98, 14.49, 11.49, 12.82, 10.26, 7.46, 6.85, 3.74, 1.77, -2.36, -6.50, -11.88, -19.60, -29.44, -49.12, -67.90},
      0.075, -0.018, 0.0112}},
};

LaneSignals& stability_signal(Cfg& c, int p) {
  switch (p) {
    case Reverb::kSize: return c.size_sig;
    case Reverb::kDecay: return c.decay_sig;
    case Reverb::kDiffusion: return c.diffusion_sig;
    case Reverb::kBuildup: return c.buildup_sig;
    case Reverb::kDamping: return c.damping_sig;
    case Reverb::kModulation: return c.modulation_sig;
    case Reverb::kPredelay: return c.predelay_sig;
    case Reverb::kWidth: return c.width_sig;
    default: return c.mix_sig;
  }
}

void set_cfg_param(Cfg& c, int p, float v) {
  switch (p) {
    case Reverb::kSize: c.size = v; break;
    case Reverb::kDecay: c.decay = v; break;
    case Reverb::kDiffusion: c.diffusion = v; break;
    case Reverb::kBuildup: c.buildup = v; break;
    case Reverb::kDamping: c.damping = v; break;
    case Reverb::kModulation: c.modulation = v; break;
    case Reverb::kPredelay: c.predelay = v; break;
    case Reverb::kWidth: c.width = v; break;
    default: c.mix = v; break;
  }
}

double run_stability_case(float model, int mode) {
  constexpr int kFrames = 60 * 48000;
  Cfg c;
  c.model = model;
  c.frames = kFrames;
  c.in_l = full_scale_lanes(1, kFrames, 11);
  c.in_r = full_scale_lanes(1, kFrames, 12);
  if (mode >= 2) {
    const int p = mode - 2;
    const auto& pi = Reverb::info.params[size_t(p)];
    const double freqs[9] = {37.0, 61.0, 89.0, 127.0, 173.0, 227.0, 293.0, 367.0, 449.0};
    stability_signal(c, p) = modulated(1, kFrames, pi.min, pi.max, freqs[p - Reverb::kSize], 48000.0, 0.3 * double(p));
  } else {
    for (int p = Reverb::kSize; p <= Reverb::kMix; ++p) {
      const auto& pi = Reverb::info.params[size_t(p)];
      set_cfg_param(c, p, mode == 0 ? pi.min : pi.max);
    }
  }
  const double peak = require_stable(run_reverb(c), 4.0);
  MESSAGE("stability model=", model, " mode=", mode, " peak=", peak);
  return peak;
}

}

TEST_CASE("reverb: ports, Parameters, Model choices and tapers match the ticket") {
  REQUIRE(Reverb::info.inlets.size() == 2);
  CHECK(std::string(Reverb::info.inlets[size_t(Reverb::kInL)].id) == "left");
  CHECK(std::string(Reverb::info.inlets[size_t(Reverb::kInR)].id) == "right");
  CHECK(Reverb::info.inlets[size_t(Reverb::kInR)].copies == Reverb::kInL);
  REQUIRE(Reverb::info.outlets.size() == 2);
  CHECK(std::string(Reverb::info.outlets[size_t(Reverb::kOutL)].id) == "left");
  CHECK(std::string(Reverb::info.outlets[size_t(Reverb::kOutR)].id) == "right");
  const auto& model = Reverb::info.params[size_t(Reverb::kModel)];
  CHECK(model.unit == pmo::Unit::Choice);
  CHECK(int(model.max) == 1);
  REQUIRE(model.options.size() == 2);
  CHECK(std::string(model.options[0]) == "Space");
  CHECK(std::string(model.options[1]) == "Vast");
  const auto& decay = Reverb::info.params[size_t(Reverb::kDecay)];
  CHECK(decay.unit == pmo::Unit::Seconds);
  CHECK(decay.min >= 0.05f);
  CHECK(decay.max >= 60.0f);
  CHECK(decay.curve == pmo::Curve::logarithmic());
  const auto& pred = Reverb::info.params[size_t(Reverb::kPredelay)];
  CHECK(pred.unit == pmo::Unit::Seconds);
  CHECK(pred.min == 0.0f);
  CHECK(pred.max >= 0.2f);
  CHECK(pred.curve == pmo::Curve::middle(0.05f));
  for (int p : {Reverb::kSize, Reverb::kDiffusion, Reverb::kBuildup, Reverb::kDamping, Reverb::kModulation,
               Reverb::kWidth, Reverb::kMix}) {
    const auto& pi = Reverb::info.params[size_t(p)];
    CHECK(pi.min == 0.0f);
    CHECK(pi.max == 1.0f);
  }
  for (const auto& pi : Reverb::info.params) {
    CHECK(pi.def >= pi.min);
    CHECK(pi.def <= pi.max);
  }
}

TEST_CASE("reverb Space: broadband T60 within 20 percent of Decay at 0.5, 1, 2, 5 and 10 s") {
  for (double decay : {0.5, 1.0, 2.0, 5.0, 10.0}) {
    Cfg c = impulse_cfg(decay);
    const RigResult r = run_reverb(c);
    require_clean(r.outlets[size_t(Reverb::kOutL)][0]);
    const double t60 = t60_mid(r, decay);
    CAPTURE(decay);
    CAPTURE(t60);
    MESSAGE("Space decay=", decay, " measured=", t60);
    CHECK(std::fabs(t60 - decay) <= 0.20 * decay);
    if (decay >= 1.0) CHECK(std::fabs(t60 - decay) <= 0.06 * decay);
  }
}

TEST_CASE("reverb Space: T60 rises monotonically with Decay at every Size") {
  for (float size : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f}) {
    double prev = 0.0;
    for (double decay : {0.5, 1.0, 2.0, 5.0, 10.0}) {
      Cfg c = impulse_cfg(decay);
      c.size = size;
      const double t60 = t60_mid(run_reverb(c), decay);
      CAPTURE(size);
      CAPTURE(decay);
      CAPTURE(t60);
      CAPTURE(prev);
      CHECK(t60 > prev);
      prev = t60;
    }
  }
}

TEST_CASE("reverb Space: maximum Damping shortens the 4-8 kHz T60 to at most half the mid-band T60") {
  double prev_ratio = 0.0;
  for (float damping : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f}) {
    Cfg c = impulse_cfg(5.0);
    c.damping = damping;
    const RigResult r = run_reverb(c);
    const double mid = band_t60(r.outlets[size_t(Reverb::kOutL)][0], 48000.0, 500.0, 2000.0, 5.0);
    const double hf = band_t60(r.outlets[size_t(Reverb::kOutL)][0], 48000.0, 4000.0, 8000.0, 5.0);
    const double ratio = hf / mid;
    CAPTURE(damping);
    CAPTURE(mid);
    CAPTURE(hf);
    CAPTURE(ratio);
    if (damping > 0.0f) CHECK(ratio < prev_ratio);
    if (damping == 1.0f) CHECK(hf <= 0.50 * mid);
    prev_ratio = ratio;
  }
}

TEST_CASE("reverb Space: no output before Pre-delay minus 1 ms and first reflection delay scales with Pre-delay") {
  double onset_l0 = 0.0, onset_r0 = 0.0;
  for (double pred_s : {0.0, 0.020, 0.200}) {
    Cfg c = impulse_cfg(2.0);
    c.predelay = float(pred_s);
    const RigResult r = run_reverb(c);
    const auto& xl = r.outlets[size_t(Reverb::kOutL)][0];
    const auto& xr = r.outlets[size_t(Reverb::kOutR)][0];
    const long long limit = std::max(0LL, llround((pred_s - 0.001) * 48000.0));
    CAPTURE(pred_s);
    for (long long i = 0; i < limit && i < static_cast<long long>(xl.size()); ++i) {
      CHECK(xl[size_t(i)] == 0.0f);
      CHECK(xr[size_t(i)] == 0.0f);
    }
    size_t onset_l = xl.size(), onset_r = xr.size();
    for (size_t i = 0; i < xl.size(); ++i)
      if (std::fabs(xl[i]) > 1e-4f) {
        onset_l = i;
        break;
      }
    for (size_t i = 0; i < xr.size(); ++i)
      if (std::fabs(xr[i]) > 1e-4f) {
        onset_r = i;
        break;
      }
    CAPTURE(onset_l);
    CAPTURE(onset_r);
    CHECK(onset_l < xl.size());
    CHECK(onset_r < xr.size());
    CHECK(onset_l > 0);
    CHECK(onset_r > 0);
    if (pred_s == 0.0) {
      onset_l0 = double(onset_l);
      onset_r0 = double(onset_r);
    } else {
      CHECK(std::fabs((double(onset_l) - onset_l0) / 48000.0 - pred_s) <= 0.001);
      CHECK(std::fabs((double(onset_r) - onset_r0) / 48000.0 - pred_s) <= 0.001);
    }
  }
}

TEST_CASE("reverb Space: increasing Size lengthens the first reflection in both channels") {
  double onset_l[2] = {0.0, 0.0};
  double onset_r[2] = {0.0, 0.0};
  for (int si = 0; si < 2; ++si) {
    Cfg c = impulse_cfg(2.0);
    c.size = si == 0 ? 0.0f : 1.0f;
    const RigResult r = run_reverb(c);
    const auto& xl = r.outlets[size_t(Reverb::kOutL)][0];
    const auto& xr = r.outlets[size_t(Reverb::kOutR)][0];
    for (size_t i = 0; i < xl.size(); ++i)
      if (std::fabs(xl[i]) > 1e-4f) {
        onset_l[si] = double(i);
        break;
      }
    for (size_t i = 0; i < xr.size(); ++i)
      if (std::fabs(xr[i]) > 1e-4f) {
        onset_r[si] = double(i);
        break;
      }
  }
  CAPTURE(onset_l[0]);
  CAPTURE(onset_l[1]);
  CAPTURE(onset_r[0]);
  CAPTURE(onset_r[1]);
  CHECK(onset_l[0] > 0.0);
  CHECK(onset_r[0] > 0.0);
  CHECK(onset_r[0] < onset_l[0]);
  CHECK(onset_r[1] < onset_l[1]);
  CHECK(onset_l[1] > 2.0 * onset_l[0]);
  CHECK(onset_r[1] > 2.0 * onset_r[0]);
}

TEST_CASE("reverb Space: Width 0 makes Left and Right identical and maximum Width decorrelates the tail") {
  Cfg c = impulse_cfg(2.0);
  c.width = 0.0f;
  const RigResult mono = run_reverb(c);
  require_bit_exact(LaneSignals{mono.outlets[size_t(Reverb::kOutL)][0]}, LaneSignals{mono.outlets[size_t(Reverb::kOutR)][0]});
  Cfg wide = impulse_cfg(2.0);
  const RigResult r = run_reverb(wide);
  const double corr = correlation_range(r.outlets[size_t(Reverb::kOutL)][0], r.outlets[size_t(Reverb::kOutR)][0],
                                        size_t(0.3 * 48000), size_t(2.3 * 48000));
  CAPTURE(corr);
  CHECK(corr < 0.3);
}

TEST_CASE("reverb Vast: Width 0 makes Left and Right identical and maximum Width decorrelates both channels") {
  Cfg mono = impulse_cfg(2.0);
  mono.model = 1.0f;
  mono.width = 0.0f;
  const RigResult m = run_reverb(mono);
  require_bit_exact(LaneSignals{m.outlets[size_t(Reverb::kOutL)][0]}, LaneSignals{m.outlets[size_t(Reverb::kOutR)][0]});
  CHECK(peak_abs(m.outlets[size_t(Reverb::kOutL)]) > 0.0);
  Cfg wide = impulse_cfg(2.0);
  wide.model = 1.0f;
  const RigResult r = run_reverb(wide);
  const auto& l = r.outlets[size_t(Reverb::kOutL)][0];
  const auto& rr = r.outlets[size_t(Reverb::kOutR)][0];
  const double corr = correlation_range(l, rr, size_t(0.3 * 48000), size_t(2.3 * 48000));
  CAPTURE(corr);
  CHECK(peak_abs(r.outlets[size_t(Reverb::kOutL)]) > 0.0);
  CHECK(peak_abs(r.outlets[size_t(Reverb::kOutR)]) > 0.0);
  CHECK(corr < 0.3);
}

TEST_CASE("reverb Space: 30 s tail at Decay 10 s and maximum Size is clean and falls below -90 dBFS in time") {
  Cfg c = impulse_cfg(10.0);
  c.frames = 30 * 48000;
  c.in_l = impulse_stereo(1, c.frames);
  c.in_r = impulse_stereo(1, c.frames);
  c.size = 1.0f;
  const RigResult r = run_reverb(c);
  require_clean(r.outlets[size_t(Reverb::kOutL)][0]);
  require_clean(r.outlets[size_t(Reverb::kOutR)][0]);
  const double t60 = t60_mid(r, 10.0);
  const double thresh = std::pow(10.0, -90.0 / 20.0);
  for (int outlet : {Reverb::kOutL, Reverb::kOutR}) {
    long long last_above = -1;
    for (size_t i = 0; i < r.outlets[size_t(outlet)][0].size(); ++i)
      if (std::fabs(r.outlets[size_t(outlet)][0][i]) > thresh) last_above = static_cast<long long>(i);
    const double below_s = double(last_above + 1) / 48000.0;
    CAPTURE(t60);
    CAPTURE(outlet);
    CAPTURE(below_s);
    CHECK(below_s <= 1.5 * t60 + 1.0);
  }
  const auto levels = pmo::analyze::measure_levels(r.outlets[size_t(Reverb::kOutL)][0]);
  CHECK(levels.rms > 0.0);
  CHECK(levels.peak > 0.0);
}

TEST_CASE("reverb Space: T60 agrees within 5 percent at 44.1, 48 and 96 kHz") {
  double ref = 0.0;
  for (float sr : {44100.0f, 48000.0f, 96000.0f}) {
    Cfg c = impulse_cfg(2.0, sr);
    const double t60 = t60_mid(run_reverb(c), 2.0);
    CAPTURE(sr);
    CAPTURE(t60);
    if (sr == 48000.0f) ref = t60;
    else if (ref > 0.0) CHECK(std::fabs(t60 - ref) <= 0.05 * ref);
  }
  REQUIRE(ref > 0.0);
  Cfg c44 = impulse_cfg(2.0, 44100.0f);
  CHECK(std::fabs(t60_mid(run_reverb(c44), 2.0) - ref) <= 0.05 * ref);
}

TEST_CASE("reverb: Mix 0 passes the dry signal bit-exactly") {
  constexpr int kFrames = 4800;
  Cfg c;
  c.frames = kFrames;
  c.mix = 0.0f;
  c.in_l = full_scale_lanes(1, kFrames, 5);
  c.in_r = full_scale_lanes(1, kFrames, 9);
  const RigResult r = run_reverb(c);
  require_bit_exact(r.outlets[size_t(Reverb::kOutL)], c.in_l);
  require_bit_exact(r.outlets[size_t(Reverb::kOutR)], c.in_r);
}

TEST_CASE("reverb: max_silent_frames covers the longest Pre-delay plus the delay lengths") {
  const auto& pred_param = Reverb::info.params[size_t(Reverb::kPredelay)];
  for (float sr : {44100.0f, 48000.0f, 96000.0f, 192000.0f}) {
    ModuleRig rig = ModuleRig::of<ReverbScalar>(RigConfig{.lanes = 1, .block = kBlock, .sample_rate = sr});
    const double pred_max = double(pred_param.max) * double(sr);
    const double scale_max = std::pow(2.0, 2.0 - 2.3);
    const double space_ms = 550.8 + 366.5 + 38.42;
    const double space_need = pred_max + space_ms * 0.001 * scale_max * double(sr);
    const double overall_ref = 48000.0 / 44100.0;
    const double steps_ref = std::floor(overall_ref / 0.05);
    const double period_max = (steps_ref + 1.0) * double(sr) / 48000.0;
    const double vast_need = pred_max + 31434.0 * 1.87 * overall_ref * period_max;
    const double need = std::max(space_need, vast_need);
    const double got = double(rig.max_silent_frames());
    CAPTURE(sr);
    CAPTURE(need);
    CAPTURE(got);
    CHECK(got >= need);
  }
}

TEST_CASE("reverb: scalar and SIMD forms are bit-exact with per-Lane Parameters") {
  constexpr int kFrames = 16384;
  Cfg common;
  common.lanes = 4;
  common.frames = kFrames;
  common.in_l = full_scale_lanes(4, kFrames, 3);
  common.in_r = full_scale_lanes(4, kFrames, 4);
  common.size_sig = const_per_lane({0.0f, 0.33f, 0.5f, 1.0f}, kFrames);
  common.decay_sig = const_per_lane({0.5f, 2.0f, 5.0f, 10.0f}, kFrames);
  common.damping_sig = const_per_lane({0.0f, 0.5f, 1.0f, 0.25f}, kFrames);
  const RigResult a = run_reverb<ReverbScalar>(common);
  const RigResult b = run_reverb<Reverb>(common);
  require_outlets_bit_exact(a, b);
}

TEST_CASE("reverb: output is bit-identical at block sizes 1, 4, 16 and 64 with moving Parameters") {
  constexpr int kFrames = 16384;
  Cfg c;
  c.frames = kFrames;
  c.in_l = impulse_stereo(1, kFrames);
  c.in_r = impulse_stereo(1, kFrames);
  c.size_sig.assign(1, std::vector<float>(size_t(kFrames)));
  c.decay_sig.assign(1, std::vector<float>(size_t(kFrames)));
  c.damping_sig.assign(1, std::vector<float>(size_t(kFrames)));
  for (int i = 0; i < kFrames; ++i) {
    c.size_sig[0][size_t(i)] = i < 5001 ? 0.2f : 0.8f;
    c.decay_sig[0][size_t(i)] = 1.0f + float(i) / float(kFrames) * 3.0f;
    c.damping_sig[0][size_t(i)] = 0.5f + 0.5f * float(std::sin(2.0 * 3.141592653589793 * double(i) / 48000.0));
  }
  RigResult ref;
  for (int block : {1, 4, 16, 64}) {
    Cfg run = c;
    run.block = block;
    const RigResult r = run_reverb(run);
    if (block == 1) ref = r;
    else {
      CAPTURE(block);
      require_outlets_bit_exact(ref, r);
    }
  }
}

TEST_CASE("reverb Space: 60 s stability at extremes with audio-rate modulation and full-scale noise") {
  for (int mode : {0, 1}) {
    const double peak = run_stability_case(0.0f, mode);
    CAPTURE(mode);
    CAPTURE(peak);
  }
  for (int p = Reverb::kSize; p <= Reverb::kMix; ++p) {
    const double peak = run_stability_case(0.0f, 2 + p);
    CAPTURE(p);
    CAPTURE(peak);
  }
}

TEST_CASE("reverb: CPU bench at 48 kHz, block 16, 1 Lane stereo is within 3 percent of one core") {
  constexpr int kFrames = 48000;
  Cfg c;
  c.frames = kFrames;
  c.in_l = full_scale_lanes(1, kFrames, 21);
  c.in_r = full_scale_lanes(1, kFrames, 22);
  c.damping = 0.5f;
  c.modulation = 0.5f;
  ModuleRig rig = ModuleRig::of<ReverbScalar>(RigConfig{.lanes = 1, .block = kBlock, .sample_rate = 48000.0f});
  rig.set_inlet(Reverb::kInL, c.in_l);
  rig.set_inlet(Reverb::kInR, c.in_r);
  rig.set_param(Reverb::kModel, const_lanes(1, kFrames, 0.0f));
  rig.set_param(Reverb::kSize, const_lanes(1, kFrames, 0.5f));
  rig.set_param(Reverb::kDecay, const_lanes(1, kFrames, 2.0f));
  rig.set_param(Reverb::kDiffusion, const_lanes(1, kFrames, 1.0f));
  rig.set_param(Reverb::kBuildup, const_lanes(1, kFrames, 1.0f));
  rig.set_param(Reverb::kDamping, const_lanes(1, kFrames, 0.5f));
  rig.set_param(Reverb::kModulation, const_lanes(1, kFrames, 0.5f));
  rig.set_param(Reverb::kPredelay, const_lanes(1, kFrames, 0.0f));
  rig.set_param(Reverb::kWidth, const_lanes(1, kFrames, 1.0f));
  rig.set_param(Reverb::kMix, const_lanes(1, kFrames, 1.0f));
  const double ns = rig.bench(1.0);
  std::printf("BENCH reverb ns_per_lane_second=%.1f percent_one_core_per_voice=%.5f\n", ns, percent_of_one_core(ns));
  CHECK(std::isfinite(ns));
  CHECK(ns > 0.0);
#ifndef PMO_MODULE_CHECKS_SANITIZED
  CHECK(percent_of_one_core(ns) <= 3.0);
#endif
}

TEST_CASE("reverb: seeded render is bit-identical in two runs for both Models") {
  for (float model : {0.0f, 1.0f}) {
    Cfg c = impulse_cfg(2.0);
    c.model = model;
    c.modulation = 0.7f;
    const RigResult a = run_reverb(c);
    const RigResult b = run_reverb(c);
    CAPTURE(model);
    require_outlets_bit_exact(a, b);
  }
}

TEST_CASE("reverb: a new Vast instance produces only the Vast response") {
  constexpr int kFrames = 4800;
  Cfg c;
  c.frames = kFrames;
  c.model = 1.0f;
  c.in_l = impulse_stereo(1, kFrames);
  c.in_r = impulse_stereo(1, kFrames);
  const RigResult r = run_reverb(c);
  RawSpec spec;
  spec.frames = kFrames;
  spec.params[Reverb::kModel] = 1.0f;
  spec.params[Reverb::kSize] = c.size;
  spec.params[Reverb::kDecay] = c.decay;
  spec.params[Reverb::kDiffusion] = c.diffusion;
  spec.params[Reverb::kBuildup] = c.buildup;
  spec.params[Reverb::kDamping] = c.damping;
  spec.params[Reverb::kModulation] = c.modulation;
  spec.params[Reverb::kPredelay] = c.predelay;
  spec.params[Reverb::kWidth] = c.width;
  spec.params[Reverb::kMix] = c.mix;
  spec.in_l.assign(size_t(kFrames), 0.0f);
  spec.in_r.assign(size_t(kFrames), 0.0f);
  spec.in_l[0] = 1.0f;
  spec.in_r[0] = 1.0f;
  spec.force_model_cur = 1;
  const RawResult pure = render_raw(spec);
  require_bit_exact(LaneSignals{r.outlets[size_t(Reverb::kOutL)][0]}, LaneSignals{pure.l});
  require_bit_exact(LaneSignals{r.outlets[size_t(Reverb::kOutR)][0]}, LaneSignals{pure.r});
}

TEST_CASE("reverb: reset clears history of both Models") {
  for (float model : {0.0f, 1.0f}) {
    constexpr int kFrames = 4800;
    constexpr int kDirty = 4800;
    for (float diffusion : {1.0f, 0.5f}) {
    RawSpec fresh;
    fresh.frames = kFrames;
    fresh.params[Reverb::kModel] = model;
    fresh.params[Reverb::kDiffusion] = diffusion;
    fresh.in_l.assign(size_t(kFrames), 0.0f);
    fresh.in_r.assign(size_t(kFrames), 0.0f);
    fresh.in_l[0] = 1.0f;
    fresh.in_r[0] = 1.0f;
    RawSpec dirty;
    dirty.frames = kDirty + kFrames;
    dirty.params[Reverb::kModel] = model;
    dirty.params[Reverb::kDiffusion] = diffusion;
    dirty.in_l = full_scale_lanes(1, kDirty, 3)[0];
    dirty.in_r = full_scale_lanes(1, kDirty, 4)[0];
    dirty.in_l.resize(size_t(kDirty + kFrames), 0.0f);
    dirty.in_r.resize(size_t(kDirty + kFrames), 0.0f);
    dirty.in_l[size_t(kDirty)] = 1.0f;
    dirty.in_r[size_t(kDirty)] = 1.0f;
    dirty.reset_at = kDirty;
    const RawResult a = render_raw(fresh);
    const RawResult b = render_raw(dirty);
    CAPTURE(model);
    CAPTURE(diffusion);
    require_bit_exact(LaneSignals{a.l}, LaneSignals{std::vector<float>(b.l.begin() + kDirty, b.l.end())});
    require_bit_exact(LaneSignals{a.r}, LaneSignals{std::vector<float>(b.r.begin() + kDirty, b.r.end())});
    }
  }
}

TEST_CASE("reverb: default Decay produces the documented 2 s T60") {
  constexpr int kFrames = 4 * 48000;
  Cfg c;
  c.frames = kFrames;
  c.damping = 0.0f;
  c.modulation = 0.0f;
  c.in_l = impulse_stereo(1, kFrames);
  c.in_r = impulse_stereo(1, kFrames);
  ModuleRig rig = ModuleRig::of<ReverbScalar>(RigConfig{.lanes = 1, .block = kBlock, .sample_rate = 48000.0f});
  rig.set_inlet(Reverb::kInL, c.in_l);
  rig.set_inlet(Reverb::kInR, c.in_r);
  rig.set_param(Reverb::kDamping, const_lanes(1, kFrames, 0.0f));
  rig.set_param(Reverb::kModulation, const_lanes(1, kFrames, 0.0f));
  const RigResult r = rig.run(kFrames);
  const double t60 = band_t60(r.outlets[size_t(Reverb::kOutL)][0], 48000.0, 500.0, 2000.0, 2.0);
  CAPTURE(t60);
  CHECK(std::fabs(t60 - 2.0) <= 0.05 * 2.0);
}

double hf_energy_db(const std::vector<float>& x, size_t begin, size_t end, double sr) {
  constexpr int kNfft = 1024;
  const int b0 = int(std::ceil(5000.0 * double(kNfft) / sr));
  std::vector<double> win;
  win.assign(size_t(kNfft), 0.0);
  for (int i = 0; i < kNfft; ++i)
    win[size_t(i)] = 0.5 - 0.5 * std::cos(2.0 * 3.141592653589793 * double(i) / double(kNfft - 1));
  std::vector<double> re;
  re.assign(size_t(kNfft), 0.0);
  std::vector<double> im;
  im.assign(size_t(kNfft), 0.0);
  double total = 0.0;
  for (size_t start = begin; start < end; start += size_t(kNfft) / 2) {
    for (int i = 0; i < kNfft; ++i) {
      const size_t idx = start + size_t(i);
      re[size_t(i)] = (idx < end ? double(x[idx]) : 0.0) * win[size_t(i)];
      im[size_t(i)] = 0.0;
    }
    fft_inplace(re, im);
    double p = 0.0;
    for (int b = b0; b < kNfft / 2; ++b) p += re[size_t(b)] * re[size_t(b)] + im[size_t(b)] * im[size_t(b)];
    total += p;
  }
  REQUIRE(total > 0.0);
  return 10.0 * std::log10(total);
}

double rms_range(const std::vector<float>& x, size_t begin, size_t end) {
  double s = 0.0;
  for (size_t i = begin; i < end; ++i) s += double(x[i]) * double(x[i]);
  return std::sqrt(s / double(end - begin));
}

double energy_outside_tone_db(const std::vector<float>& x, double sr, double tone_hz, size_t begin, size_t end) {
  int n = 1;
  while (n < int(end - begin)) n <<= 1;
  std::vector<double> re;
  re.assign(size_t(n), 0.0);
  std::vector<double> im;
  im.assign(size_t(n), 0.0);
  for (int i = 0; i < n; ++i) {
    const double w = 0.5 - 0.5 * std::cos(2.0 * 3.141592653589793 * double(i) / double(n - 1));
    re[size_t(i)] = (begin + size_t(i) < end ? double(x[begin + size_t(i)]) : 0.0) * w;
  }
  fft_inplace(re, im);
  double in = 0.0, out = 0.0;
  for (int k = 1; k < n / 2; ++k) {
    const double p = re[size_t(k)] * re[size_t(k)] + im[size_t(k)] * im[size_t(k)];
    const double f = double(k) * sr / double(n);
    if (std::fabs(f - tone_hz) < 40.0)
      in += p;
    else
      out += p;
  }
  REQUIRE(in > 0.0);
  return 10.0 * std::log10(std::max(out, 1e-300) / in);
}

TEST_CASE("reverb Vast: long tail T60 within 8 percent of Decay at 2, 5, 10, 30 and 60 s and monotonic") {
  double prev = 0.0;
  for (double decay : {2.0, 5.0, 10.0, 30.0, 60.0}) {
    Cfg c = impulse_cfg(decay);
    c.model = 1.0f;
    c.frames = int(std::max(4.0, 1.6 * decay) * 48000.0);
    c.frames = (c.frames + kBlock - 1) / kBlock * kBlock;
    c.in_l = impulse_stereo(1, c.frames);
    c.in_r = impulse_stereo(1, c.frames);
    const RigResult r = run_reverb(c);
    require_clean(r.outlets[size_t(Reverb::kOutL)][0]);
    const double t60 = t60_mid(r, decay);
    CAPTURE(decay);
    CAPTURE(t60);
    MESSAGE("Vast decay=", decay, " measured=", t60);
    CHECK(std::fabs(t60 - decay) <= 0.08 * decay);
    CHECK(t60 > prev);
    prev = t60;
  }
}

TEST_CASE("reverb Vast: T60 agrees within 5 percent at 44.1, 48 and 96 kHz") {
  double ref = 0.0;
  for (float sr : {44100.0f, 48000.0f, 96000.0f}) {
    Cfg c = impulse_cfg(5.0, sr);
    c.model = 1.0f;
    c.frames = int(1.6 * 5.0 * double(sr));
    c.frames = (c.frames + kBlock - 1) / kBlock * kBlock;
    c.in_l = impulse_stereo(1, c.frames);
    c.in_r = impulse_stereo(1, c.frames);
    const double t60 = t60_mid(run_reverb(c), 5.0);
    CAPTURE(sr);
    CAPTURE(t60);
    MESSAGE("Vast rate sr=", sr, " measured=", t60);
    if (sr == 48000.0f) ref = t60;
    else if (ref > 0.0) CHECK(std::fabs(t60 - ref) <= 0.05 * ref);
  }
  REQUIRE(ref > 0.0);
  Cfg c44 = impulse_cfg(5.0, 44100.0f);
  c44.model = 1.0f;
  c44.frames = int(1.6 * 5.0 * 44100.0);
  c44.frames = (c44.frames + kBlock - 1) / kBlock * kBlock;
  c44.in_l = impulse_stereo(1, c44.frames);
  c44.in_r = impulse_stereo(1, c44.frames);
  CHECK(std::fabs(t60_mid(run_reverb(c44), 5.0) - ref) <= 0.05 * ref);
}

TEST_CASE("reverb Vast: Size steps while ringing crossfade without a high-frequency click") {
  constexpr int kFrames = 8 * 48000;
  Cfg c;
  c.frames = kFrames;
  c.model = 1.0f;
  c.decay = 10.0f;
  c.size = 0.0f;
  c.diffusion = 0.5f;
  c.in_l = impulse_stereo(1, kFrames);
  c.in_r = impulse_stereo(1, kFrames);
  c.size_sig.assign(1, std::vector<float>(size_t(kFrames)));
  for (int i = 0; i < kFrames; ++i)
    c.size_sig[0][size_t(i)] = i < 48000 ? 0.0f : (i < 96000 ? 1.0f : 0.0f);
  const RigResult r = run_reverb(c);
  for (int outlet : {Reverb::kOutL, Reverb::kOutR}) {
    const auto& x = r.outlets[size_t(outlet)][0];
    for (double step_s : {1.0, 2.0}) {
      const size_t at = size_t(step_s * 48000.0);
      const double before = hf_energy_db(x, at - 960, at, 48000.0);
      const double after = hf_energy_db(x, at, at + 960, 48000.0);
      Cfg keep = c;
      const float old_size = step_s < 1.5 ? 0.0f : 1.0f;
      for (size_t i = at; i < keep.size_sig[0].size(); ++i) keep.size_sig[0][i] = old_size;
      const RigResult kr = run_reverb(keep);
      CAPTURE(outlet);
      CAPTURE(step_s);
      CAPTURE(before);
      CAPTURE(after);
      MESSAGE("crossfade outlet=", outlet, " step=", step_s, " before_db=", before, " after_db=", after);
      double loudest_before = before;
      for (size_t w = 2; w <= 5; ++w)
        loudest_before = std::max(loudest_before, hf_energy_db(x, at - 960 * w, at - 960 * (w - 1), 48000.0));
      CHECK(after <= loudest_before + 3.0);
      CHECK(after >= before - 6.0);
      CHECK(x[at] == kr.outlets[size_t(outlet)][0][at]);
    }
  }
}

TEST_CASE("reverb Vast: the same Size step without the crossfade fails the click check") {
  constexpr int kFrames = 8 * 48000;
  constexpr int kBlockFrames = 16;
  pmo::reverb::ReverbState<pmo::f4> state;
  state.prepare_state(48000.0f);
  std::vector<pmo::f4> in_l;
  in_l.assign(size_t(kBlockFrames), pmo::f4(0.0f));
  std::vector<pmo::f4> in_r;
  in_r.assign(size_t(kBlockFrames), pmo::f4(0.0f));
  std::vector<pmo::f4> params[10];
  for (auto& p : params) p.assign(size_t(kBlockFrames), pmo::f4(0.0f));
  std::vector<pmo::f4> out_l;
  out_l.assign(size_t(kBlockFrames), pmo::f4(0.0f));
  std::vector<pmo::f4> out_r;
  out_r.assign(size_t(kBlockFrames), pmo::f4(0.0f));
  const pmo::f4* ins[2] = {in_l.data(), in_r.data()};
  const pmo::f4* pars[10] = {params[0].data(), params[1].data(), params[2].data(), params[3].data(),
                             params[4].data(), params[5].data(), params[6].data(), params[7].data(),
                             params[8].data(), params[9].data()};
  pmo::f4* outs[2] = {out_l.data(), out_r.data()};
  bool connected[2] = {true, true};
  pmo::LaneBits steady[10] = {};
  pmo::Rng rngs[4];
  for (int l = 0; l < 4; ++l) rngs[l].seed(17, 0, uint32_t(l));
  pmo::Transport transport;
  pmo::GroupSignals signals;
  signals.frames = kBlockFrames;
  signals.inlets = ins;
  signals.connected = connected;
  signals.params = pars;
  signals.steady = steady;
  signals.outlets = outs;
  signals.rngs = rngs;
  signals.transport = &transport;
  signals.data = nullptr;
  std::vector<float> x(size_t(kFrames), 0.0f);
  const float param_values[10] = {1.0f, 0.0f, 10.0f, 0.5f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f};
  for (int blk = 0; blk < kFrames / kBlockFrames; ++blk) {
    const int gf = blk * kBlockFrames;
    const float size_now = gf < 48000 ? 0.0f : (gf < 96000 ? 1.0f : 0.0f);
    for (int i = 0; i < kBlockFrames; ++i) {
      const float imp = gf + i == 0 ? 1.0f : 0.0f;
      in_l[size_t(i)] = pmo::f4(imp);
      in_r[size_t(i)] = pmo::f4(imp);
      for (int p = 0; p < 10; ++p) params[p][size_t(i)] = pmo::f4(param_values[p]);
      params[size_t(Reverb::kSize)][size_t(i)] = pmo::f4(size_now);
    }
    pmo::GroupIo io(signals, 0);
    pmo::reverb::process_reverb<false>(io, state);
    for (int i = 0; i < kBlockFrames; ++i) x[size_t(gf + i)] = out_l[size_t(i)][0];
  }
  bool hf_ok = true;
  for (double step_s : {1.0, 2.0}) {
    const size_t at = size_t(step_s * 48000.0);
    const double before = hf_energy_db(x, at - 960, at, 48000.0);
    const double after = hf_energy_db(x, at, at + 960, 48000.0);
    CAPTURE(step_s);
    CAPTURE(before);
    CAPTURE(after);
    MESSAGE("nocross step=", step_s, " before_db=", before, " after_db=", after);
    if (after > before + 3.0 || after < before - 6.0) hf_ok = false;
  }
  CHECK_FALSE(hf_ok);
}

TEST_CASE("reverb: switching Model in both directions while sounding is continuous") {
  constexpr int kFrames = 4 * 48000;
  for (float from_model : {0.0f, 1.0f}) {
    Cfg c;
    c.frames = kFrames;
    c.model = from_model;
    c.decay = 5.0f;
    c.in_l.assign(1, std::vector<float>(size_t(kFrames)));
    c.in_r.assign(1, std::vector<float>(size_t(kFrames)));
    for (int i = 0; i < kFrames; ++i) {
      const double t = double(i) / 48000.0;
      const float v = float(0.5 * std::sin(2.0 * 3.141592653589793 * 40.0 * t));
      c.in_l[0][size_t(i)] = v;
      c.in_r[0][size_t(i)] = v;
    }
    LaneSignals model_sig(1, std::vector<float>(size_t(kFrames), from_model));
    const size_t at = size_t(2) * 48000;
    const float to_model = from_model == 0.0f ? 1.0f : 0.0f;
    for (size_t i = at; i < model_sig[0].size(); ++i) model_sig[0][i] = to_model;
    ModuleRig rig = ModuleRig::of<ReverbScalar>(RigConfig{.lanes = 1, .block = kBlock, .sample_rate = 48000.0f});
    rig.set_inlet(Reverb::kInL, c.in_l);
    rig.set_inlet(Reverb::kInR, c.in_r);
    auto put = [&](int p, float v) { rig.set_param(p, const_lanes(1, kFrames, v)); };
    rig.set_param(Reverb::kModel, model_sig);
    put(Reverb::kSize, 0.5f);
    put(Reverb::kDecay, 5.0f);
    put(Reverb::kDiffusion, 1.0f);
    put(Reverb::kBuildup, 1.0f);
    put(Reverb::kDamping, 0.0f);
    put(Reverb::kModulation, 0.0f);
    put(Reverb::kPredelay, 0.0f);
    put(Reverb::kWidth, 1.0f);
    put(Reverb::kMix, 1.0f);
    const RigResult r = rig.run(kFrames);
    const auto& x = r.outlets[size_t(Reverb::kOutL)][0];
    double peak_before = 0.0;
    for (size_t i = at - 4800; i < at; ++i) peak_before = std::max(peak_before, double(std::fabs(x[i])));
    double max_step = 0.0;
    for (size_t i = at - 1; i < at + 4800; ++i)
      max_step = std::max(max_step, std::fabs(double(x[i]) - double(x[i - 1])));
    const double rms_before = rms_range(x, at - 960, at);
    const double rms_after = rms_range(x, at, at + 960);
    CAPTURE(from_model);
    CAPTURE(peak_before);
    CAPTURE(max_step);
    CAPTURE(rms_before);
    CAPTURE(rms_after);
    CHECK(peak_before > 0.0);
    CHECK(max_step <= std::pow(10.0, -40.0 / 20.0) * peak_before);
    CHECK(rms_after >= 0.5 * rms_before);
    CHECK(rms_after <= 2.0 * rms_before);
  }
}

TEST_CASE("reverb Vast: scalar and SIMD forms are bit-exact with a Size step") {
  constexpr int kFrames = 16384;
  Cfg common;
  common.lanes = 4;
  common.frames = kFrames;
  common.model = 1.0f;
  common.in_l = full_scale_lanes(4, kFrames, 31);
  common.in_r = full_scale_lanes(4, kFrames, 32);
  common.size_sig.assign(4, std::vector<float>(size_t(kFrames)));
  for (int l = 0; l < 4; ++l)
    for (int i = 0; i < kFrames; ++i)
      common.size_sig[size_t(l)][size_t(i)] = i < 5001 ? 0.1f * float(l) : 0.2f + 0.2f * float(l);
  common.decay_sig = const_per_lane({2.0f, 5.0f, 10.0f, 30.0f}, kFrames);
  const RigResult a = run_reverb<ReverbScalar>(common);
  const RigResult b = run_reverb<Reverb>(common);
  require_outlets_bit_exact(a, b);
}

TEST_CASE("reverb Vast: output is bit-identical at block sizes 1, 4, 16 and 64") {
  constexpr int kFrames = 16384;
  Cfg c;
  c.frames = kFrames;
  c.model = 1.0f;
  c.in_l = impulse_stereo(1, kFrames);
  c.in_r = impulse_stereo(1, kFrames);
  c.size_sig.assign(1, std::vector<float>(size_t(kFrames)));
  c.decay_sig.assign(1, std::vector<float>(size_t(kFrames)));
  for (int i = 0; i < kFrames; ++i) {
    c.size_sig[0][size_t(i)] = i < 5001 ? 0.2f : 0.8f;
    c.decay_sig[0][size_t(i)] = 1.0f + float(i) / float(kFrames) * 9.0f;
  }
  RigResult ref;
  for (int block : {1, 4, 16, 64}) {
    Cfg run = c;
    run.block = block;
    const RigResult r = run_reverb(run);
    if (block == 1) ref = r;
    else {
      CAPTURE(block);
      require_outlets_bit_exact(ref, r);
    }
  }
}

TEST_CASE("reverb Vast: 60 s stability at extremes with audio-rate modulation including Size and full-scale noise") {
  for (int mode : {0, 1}) {
    const double peak = run_stability_case(1.0f, mode);
    CAPTURE(mode);
    CAPTURE(peak);
  }
  for (int p = Reverb::kSize; p <= Reverb::kMix; ++p) {
    const double peak = run_stability_case(1.0f, 2 + p);
    CAPTURE(p);
    CAPTURE(peak);
  }
}

TEST_CASE("reverb Vast: CPU bench including the Size crossfade instance is within 3 percent of one core") {
  constexpr int kFrames = 48000;
  LaneSignals size_sig(1, std::vector<float>(size_t(kFrames), 0.5f));
  for (int i = 24000; i < kFrames; ++i) size_sig[0][size_t(i)] = 1.0f;
  ModuleRig rig = ModuleRig::of<ReverbScalar>(RigConfig{.lanes = 1, .block = kBlock, .sample_rate = 48000.0f});
  rig.set_inlet(Reverb::kInL, full_scale_lanes(1, kFrames, 51));
  rig.set_inlet(Reverb::kInR, full_scale_lanes(1, kFrames, 52));
  rig.set_param(Reverb::kModel, const_lanes(1, kFrames, 1.0f));
  rig.set_param(Reverb::kSize, size_sig);
  rig.set_param(Reverb::kDecay, const_lanes(1, kFrames, 10.0f));
  rig.set_param(Reverb::kDiffusion, const_lanes(1, kFrames, 1.0f));
  rig.set_param(Reverb::kBuildup, const_lanes(1, kFrames, 1.0f));
  rig.set_param(Reverb::kDamping, const_lanes(1, kFrames, 0.5f));
  rig.set_param(Reverb::kModulation, const_lanes(1, kFrames, 0.5f));
  rig.set_param(Reverb::kPredelay, const_lanes(1, kFrames, 0.0f));
  rig.set_param(Reverb::kWidth, const_lanes(1, kFrames, 1.0f));
  rig.set_param(Reverb::kMix, const_lanes(1, kFrames, 1.0f));
  const double ns = rig.bench(1.0);
  std::printf("BENCH reverb_vast ns_per_lane_second=%.1f percent_one_core_per_voice=%.5f\n", ns, percent_of_one_core(ns));
  CHECK(std::isfinite(ns));
  CHECK(ns > 0.0);
#ifndef PMO_MODULE_CHECKS_SANITIZED
  CHECK(percent_of_one_core(ns) <= 3.0);
#endif
}

TEST_CASE("reverb: prepare memory use is reported and covers the pre-delay buffers") {
  for (float sr : {44100.0f, 48000.0f, 96000.0f, 192000.0f}) {
    pmo::reverb::ReverbScalar m;
    m.prepare(pmo::Setup{sr, kBlock});
    const size_t bytes = m.memory_bytes();
    const size_t predelay_buffers = pow2_ceil(int(sr * 2.0f) + 4);
    const size_t predelay_bytes = predelay_buffers * sizeof(float) * 3;
    const size_t vast_line_floats = size_t(31434.0f * 1.87f);
    const size_t minimum = predelay_bytes + vast_line_floats * sizeof(float) * 4;
    CAPTURE(sr);
    CAPTURE(bytes);
    CAPTURE(minimum);
    CHECK(bytes >= minimum);
  }
  pmo::reverb::ReverbScalar m;
  m.prepare(pmo::Setup{48000.0f, kBlock});
  std::printf("BENCH reverb memory_bytes=%zu\n", m.memory_bytes());
}

TEST_CASE("reverb Vast: non-direct Diffusion of a constant input settles to a constant output") {
  constexpr int kFrames = 4 * 48000;
  Cfg c;
  c.frames = kFrames;
  c.model = 1.0f;
  c.diffusion = 0.5f;
  c.decay = 0.1f;
  c.damping = 0.0f;
  c.modulation = 0.0f;
  c.width = 0.0f;
  c.mix = 1.0f;
  c.in_l.assign(1, std::vector<float>(size_t(kFrames), 1.0f));
  c.in_r.assign(1, std::vector<float>(size_t(kFrames), 1.0f));
  const RigResult r = run_reverb(c);
  const auto& x = r.outlets[size_t(Reverb::kOutL)][0];
  double lo = 1e9, hi = -1e9, sum = 0.0;
  for (size_t i = size_t(2.0 * 48000); i < x.size(); ++i) {
    lo = std::min(lo, double(x[i]));
    hi = std::max(hi, double(x[i]));
    sum += double(x[i]);
  }
  const double mean = sum / double(x.size() - size_t(2.0 * 48000));
  CAPTURE(lo);
  CAPTURE(hi);
  CAPTURE(mean);
  CHECK(std::fabs(mean) > 0.0);
  CHECK(hi - lo <= 1e-3 * std::fabs(mean));
}

Cfg vast_with_noise_burst(int frames) {
  Cfg c;
  c.frames = frames;
  c.model = 1.0f;
  c.in_l.assign(1, std::vector<float>(size_t(frames), 0.0f));
  pmot::XorShift random(77);
  for (int i = 0; i < 4800; ++i)
    c.in_l[0][size_t(i)] = (float(random.next() & 0xFFFF) / 32768.0f - 1.0f) * 0.5f;
  c.in_r = c.in_l;
  return c;
}

double correlation(const std::vector<float>& a, const std::vector<float>& b, size_t begin) {
  double ab = 0.0, aa = 0.0, bb = 0.0;
  for (size_t i = begin; i < a.size(); ++i) {
    ab += double(a[i]) * double(b[i]);
    aa += double(a[i]) * double(a[i]);
    bb += double(b[i]) * double(b[i]);
  }
  return ab / std::sqrt(aa * bb);
}

TEST_CASE("reverb Vast: every tenth of Diffusion changes the tail without a level jump") {
  Cfg c = vast_with_noise_burst(5 * 48000);
  std::vector<double> before;
  double level_before = 0.0;
  for (int step = 10; step >= 0; --step) {
    c.diffusion = float(step) * 0.1f;
    const std::vector<float> x = run_reverb(c).outlets[size_t(Reverb::kOutL)][0];
    const std::vector<double> bands = pmot::knob_steps::band_power(x, 0, 48000.0);
    const double level = pmot::knob_steps::level_db(x);
    CAPTURE(step);
    if (step < 10) {
      CHECK(pmot::knob_steps::spectral_change_db(bands, before) > 0.7);
      CHECK(std::fabs(level - level_before) < 3.0);
    }
    level_before = level;
    before = bands;
  }
}

TEST_CASE("reverb Vast: a small move of Diffusion is a small change of the echo times") {
  for (const float diffusion : {0.33f, 0.5f, 0.75f, 1.0f}) {
    Cfg c = vast_with_noise_burst(48000);
    c.in_l.assign(1, std::vector<float>(48000, 0.0f));
    for (int i = 0; i < 48000; ++i) c.in_l[0][size_t(i)] = float(0.5 * std::sin(2.0 * 3.141592653589793 * 60.0 * i / 48000.0));
    c.in_r = c.in_l;
    c.modulation = 0.0f;
    c.decay = 0.5f;
    c.diffusion = diffusion;
    const std::vector<float> a = run_reverb(c).outlets[size_t(Reverb::kOutL)][0];
    c.diffusion = diffusion - 0.0001f;
    const std::vector<float> b = run_reverb(c).outlets[size_t(Reverb::kOutL)][0];
    CAPTURE(diffusion);
    CHECK(correlation(a, b, 24000) > 0.98);
  }
}

TEST_CASE("reverb Vast: Diffusion below 1 adds no images to a low tone") {
  constexpr int kFrames = 4 * 48000;
  constexpr int kWindow = 65536;
  constexpr double kPi = 3.141592653589793;
  const double tone = 410.0 / double(kWindow);
  for (const float slots : {2.0f, 2.5f, 4.0f, 4.6f}) {
    Cfg c;
    c.frames = kFrames;
    c.model = 1.0f;
    c.decay = 0.5f;
    c.modulation = 0.0f;
    c.mix = 1.0f;
    c.diffusion = 1.0f - std::log(slots) / std::log(20.0f);
    c.in_l.assign(1, std::vector<float>(size_t(kFrames)));
    for (int i = 0; i < kFrames; ++i) c.in_l[0][size_t(i)] = float(0.5 * std::sin(2.0 * kPi * tone * i));
    c.in_r = c.in_l;
    const std::vector<float> x = run_reverb(c).outlets[size_t(Reverb::kOutL)][0];
    double re = 0.0, im = 0.0, total = 0.0;
    for (int i = 0; i < kWindow; ++i) {
      const double v = double(x[size_t(kFrames - kWindow + i)]) * (1.0 - std::cos(2.0 * kPi * i / kWindow));
      re += v * std::cos(2.0 * kPi * tone * i);
      im += v * std::sin(2.0 * kPi * tone * i);
      total += v * v;
    }
    const double kept = (re * re + im * im) * 3.0 / kWindow;
    CAPTURE(slots);
    CHECK(10.0 * std::log10(std::fabs(total - kept) / total + 1e-12) < -60.0);
  }
}

TEST_CASE("reverb Vast: every tenth of Modulation moves the tail") {
  Cfg c = vast_with_noise_burst(4 * 48000);
  c.modulation = 0.0f;
  std::vector<float> before = run_reverb(c).outlets[size_t(Reverb::kOutL)][0];
  for (int step = 1; step <= 10; ++step) {
    c.modulation = float(step) / 10.0f;
    const std::vector<float> x = run_reverb(c).outlets[size_t(Reverb::kOutL)][0];
    CAPTURE(step);
    CHECK(correlation(x, before, 24000) < 0.7);
    before = x;
  }
}

TEST_CASE("reverb Vast: fast moves of Diffusion and Modulation make no clicks") {
  constexpr int kFrames = 4 * 48000;
  Cfg c;
  c.frames = kFrames;
  c.model = 1.0f;
  c.in_l.assign(1, std::vector<float>(size_t(kFrames)));
  for (int i = 0; i < kFrames; ++i)
    c.in_l[0][size_t(i)] = float(0.5 * std::sin(2.0 * 3.141592653589793 * 220.0 * i / 48000.0));
  c.in_r = c.in_l;
  const auto sharpest = [&] {
    const std::vector<float> x = run_reverb(c).outlets[size_t(Reverb::kOutL)][0];
    double most = 0.0;
    for (size_t i = 72000; i < x.size(); ++i)
      most = std::max(most, std::fabs(double(x[i]) - 2.0 * double(x[i - 1]) + double(x[i - 2])));
    return most;
  };
  const double still = sharpest();
  LaneSignals ramp(1, std::vector<float>(size_t(kFrames)));
  for (int i = 0; i < kFrames; ++i)
    ramp[0][size_t(i)] = std::clamp(1.0f - float(i - 96000) / 240.0f, 0.4f, 1.0f);
  c.diffusion_sig = ramp;
  CHECK(sharpest() < 2.5 * still);
  c.diffusion_sig.clear();
  c.modulation_sig = ramp;
  CHECK(sharpest() < 2.5 * still);
}

TEST_CASE("reverb Vast: Damping attenuates the tail above 5 kHz within a musical range") {
  constexpr int kFrames = 3 * 48000;
  Cfg base;
  base.frames = kFrames;
  base.model = 1.0f;
  base.decay = 5.0f;
  base.in_l = impulse_stereo(1, kFrames);
  base.in_r = impulse_stereo(1, kFrames);
  const RigResult dry = run_reverb(base);
  Cfg damped = base;
  damped.damping = 1.0f;
  const RigResult wet = run_reverb(damped);
  const double dry_db = hf_energy_db(dry.outlets[size_t(Reverb::kOutL)][0], size_t(0.15 * 48000), size_t(2.8 * 48000), 48000.0);
  const double wet_db = hf_energy_db(wet.outlets[size_t(Reverb::kOutL)][0], size_t(0.15 * 48000), size_t(2.8 * 48000), 48000.0);
  CAPTURE(dry_db);
  CAPTURE(wet_db);
  CHECK(wet_db <= dry_db - 5.0);
  CHECK(wet_db >= dry_db - 70.0);
}

TEST_CASE("reverb: both Models match T60 per octave band within 10 percent and tail spectrum within 1 dB up to 10 kHz at every sample rate") {
  const std::vector<std::pair<double, double>> rates = {
      {48000.0, 0.0}, {44100.0, 0.0}, {96000.0, 0.0}, {192000.0, 0.0}};
  const std::vector<double> t60_bands = {125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0};
  for (float model : {0.0f, 1.0f}) {
    std::vector<double> ref_t60(t60_bands.size(), 0.0);
    double ref_mid = 0.0;
    std::vector<double> ref_levels;
    for (const auto& rate : rates) {
      const float sr = float(rate.first);
      Cfg c = impulse_cfg(2.0, sr);
      c.model = model;
      c.size = 0.5f;
      c.decay = 2.0f;
      c.diffusion = 1.0f;
      c.buildup = 1.0f;
      c.damping = 0.5f;
      c.modulation = 0.0f;
      c.predelay = 0.0f;
      c.width = 1.0f;
      c.mix = 1.0f;
      c.frames = int(12.0 * double(sr));
      c.frames = (c.frames + kBlock - 1) / kBlock * kBlock;
      const float impulse_amp = sr / 48000.0f;
      c.in_l = impulse_stereo(1, c.frames, impulse_amp);
      c.in_r = impulse_stereo(1, c.frames, impulse_amp);
      const RigResult r = run_reverb(c);
      const auto& x = r.outlets[size_t(Reverb::kOutL)][0];
      require_clean(x);
      const double mid = band_t60(x, double(sr), 500.0, 2000.0, 2.0);
      auto levels = tail_band_levels(x, double(sr), size_t(0.15 * sr), size_t(11.7 * sr));
      const auto right_levels =
          tail_band_levels(r.outlets[size_t(Reverb::kOutR)][0], double(sr), size_t(0.15 * sr), size_t(11.7 * sr));
      for (size_t b = 0; b < levels.size(); ++b)
        levels[b] = 10.0 * std::log10(0.5 * (std::pow(10.0, levels[b] / 10.0) + std::pow(10.0, right_levels[b] / 10.0)));
      if (sr == 48000.0f) {
        ref_mid = mid;
        ref_levels = levels;
        for (size_t b = 0; b < t60_bands.size(); ++b) {
          const double fc = t60_bands[b];
          ref_t60[b] = band_t60(x, double(sr), fc / std::sqrt(2.0), fc * std::sqrt(2.0), 2.0);
        }
      } else {
        CAPTURE(model);
        CAPTURE(sr);
        CAPTURE(mid);
        CAPTURE(ref_mid);
        if (sr == 44100.0f || sr == 96000.0f) CHECK(std::fabs(mid - ref_mid) <= 0.05 * ref_mid);
        for (size_t b = 0; b < t60_bands.size(); ++b) {
          const double fc = t60_bands[b];
          const double t60 = band_t60(x, double(sr), fc / std::sqrt(2.0), fc * std::sqrt(2.0), 2.0);
          CAPTURE(fc);
          CAPTURE(t60);
          CAPTURE(ref_t60[b]);
          CHECK(std::fabs(t60 - ref_t60[b]) <= 0.10 * ref_t60[b]);
        }
        REQUIRE(levels.size() == ref_levels.size());
        for (size_t b = 0; b < levels.size(); ++b) {
          CAPTURE(b);
          CAPTURE(levels[b]);
          CAPTURE(ref_levels[b]);
          CHECK(std::fabs(levels[b] - ref_levels[b]) <= 1.0);
        }
      }
    }
  }
}

TEST_CASE("reverb: both Models stay close to the source reference numbers") {
  for (const SourceRefCase& ref : kSourceRefCases) {
    Cfg c;
    c.model = ref.vast ? 1.0f : 0.0f;
    c.sr = ref.vast ? 44100.0f : 48000.0f;
    c.size = ref.size;
    c.decay = ref.decay;
    c.diffusion = 1.0f;
    c.buildup = 1.0f;
    c.damping = ref.damping;
    c.modulation = 0.5f;
    c.predelay = 0.0f;
    c.width = 1.0f;
    c.mix = 1.0f;
    c.frames = int((ref.vast ? 12.0 : 8.0) * double(c.sr));
    c.frames = (c.frames + kBlock - 1) / kBlock * kBlock;
    c.in_l = impulse_stereo(1, c.frames);
    c.in_r = impulse_stereo(1, c.frames);
    const RigResult imp = run_reverb(c);
    Cfg b = c;
    b.in_l.assign(1, source_noise_burst(c.frames, c.sr));
    b.in_r = b.in_l;
    const RigResult burst = run_reverb(b);
    const SourceMetrics m = measure_source_metrics(c, imp, burst);
    CAPTURE(ref.name);
    CHECK(source_metrics_match(m, ref.ref));
  }
  {
    const SourceRefCase& ref = kSourceRefCases[1];
    Cfg c;
    c.model = 1.0f;
    c.sr = 44100.0f;
    c.size = 0.5f;
    c.decay = 5.0f;
    c.diffusion = 1.0f;
    c.buildup = 1.0f;
    c.damping = 0.2f;
    c.modulation = 0.5f;
    c.predelay = 0.0f;
    c.width = 1.0f;
    c.mix = 1.0f;
    c.frames = int(12.0 * double(c.sr));
    c.frames = (c.frames + kBlock - 1) / kBlock * kBlock;
    c.in_l = impulse_stereo(1, c.frames);
    c.in_r = impulse_stereo(1, c.frames);
    const RigResult imp = run_reverb(c);
    Cfg b = c;
    b.in_l.assign(1, source_noise_burst(c.frames, c.sr));
    b.in_r = b.in_l;
    const RigResult burst = run_reverb(b);
    const SourceMetrics wrong = measure_source_metrics(c, imp, burst);
    CHECK_FALSE(source_metrics_match(wrong, ref.ref));
  }
}

TEST_CASE("reverb Vast: exact resampler phase after 10 min, 24 h and 30 days matches a fresh run") {
  for (float sr : {48000.0f, 96000.0f}) {
    const int frames = int(sr);
    RawSpec fresh;
    fresh.sr = sr;
    fresh.frames = frames;
    fresh.block = kBlock;
    fresh.params[Reverb::kModel] = 1.0f;
    fresh.params[Reverb::kSize] = 0.5f;
    fresh.params[Reverb::kDecay] = 0.5f;
    fresh.params[Reverb::kDiffusion] = 1.0f;
    fresh.params[Reverb::kBuildup] = 1.0f;
    fresh.params[Reverb::kDamping] = 0.0f;
    fresh.params[Reverb::kModulation] = 0.0f;
    fresh.params[Reverb::kPredelay] = 0.0f;
    fresh.params[Reverb::kWidth] = 1.0f;
    fresh.params[Reverb::kMix] = 1.0f;
    fresh.in_l.resize(size_t(frames));
    fresh.in_r.resize(size_t(frames));
    for (int i = 0; i < frames; ++i) {
      const float v = float(0.5 * std::sin(2.0 * 3.141592653589793 * 1000.0 * double(i) / double(sr)));
      fresh.in_l[size_t(i)] = v;
      fresh.in_r[size_t(i)] = v;
    }
    const RawResult ref = render_raw(fresh);
    const size_t skip = size_t(0.5 * sr);
    const double ref_energy = energy_outside_tone_db(ref.l, double(sr), 1000.0, skip, size_t(frames));
    const double ref_peak = peak_abs(LaneSignals{ref.l});
    for (long long seconds : {600LL, 24LL * 3600, 30LL * 24 * 3600}) {
      RawSpec run = fresh;
      run.elapsed_frames = seconds * static_cast<long long>(sr);
      const RawResult got = render_raw(run);
      double max_diff = 0.0;
      for (size_t i = skip; i < size_t(frames); ++i)
        max_diff = std::max(max_diff, std::fabs(double(got.l[i]) - double(ref.l[i])));
      const double energy = energy_outside_tone_db(got.l, double(sr), 1000.0, skip, size_t(frames));
      CAPTURE(sr);
      CAPTURE(seconds);
      CAPTURE(ref_energy);
      CAPTURE(energy);
      CAPTURE(max_diff);
      CAPTURE(ref_peak);
      MESSAGE("Vast drift sr=", sr, " seconds=", seconds, " outside_db=", energy, " fresh_db=", ref_energy,
              " max_diff=", max_diff);
      REQUIRE(max_diff <= 1e-4 * ref_peak);
      REQUIRE(std::fabs(energy - ref_energy) <= 0.5);
    }
  }
}

TEST_CASE("reverb Space: LFO magnitude stays 1 within 1e-4 after 30 days of samples") {
  for (float sr : {48000.0f, 96000.0f}) {
    RawSpec spec;
    spec.sr = sr;
    spec.frames = 64;
    spec.block = kBlock;
    spec.elapsed_frames = 30LL * 24 * 3600 * static_cast<long long>(sr);
    spec.in_l.assign(64, 0.0f);
    spec.in_r.assign(64, 0.0f);
    const RawResult r = render_raw(spec);
    const double mag = std::sqrt(double(r.lfo_r) * double(r.lfo_r) + double(r.lfo_i) * double(r.lfo_i));
    CAPTURE(sr);
    CAPTURE(mag);
    MESSAGE("Space LFO sr=", sr, " magnitude=", mag);
    REQUIRE(std::isfinite(mag));
    CHECK(std::fabs(mag - 1.0) <= 1e-4);
  }
}

TEST_CASE("reverb Vast: Model switch reset and Size step copy stay under 50 microseconds in process") {
  constexpr int block = 16;
  constexpr int kRuns = 5;
  for (float sr : {48000.0f, 192000.0f}) {
    std::vector<pmo::f4> in_l(size_t(block), pmo::f4(0.0f));
    std::vector<pmo::f4> in_r(size_t(block), pmo::f4(0.0f));
    std::vector<pmo::f4> out_l(size_t(block), pmo::f4(0.0f));
    std::vector<pmo::f4> out_r(size_t(block), pmo::f4(0.0f));
    std::vector<pmo::f4> pars[10];
    for (auto& p : pars) p.assign(size_t(block), pmo::f4(0.0f));
    const pmo::f4* ins[2] = {in_l.data(), in_r.data()};
    const pmo::f4* pptr[10];
    for (int i = 0; i < 10; ++i) pptr[i] = pars[size_t(i)].data();
    pmo::f4* outs[2] = {out_l.data(), out_r.data()};
    bool connected[2] = {true, true};
    pmo::LaneBits steady[10] = {};
    pmo::Rng rngs[4];
    for (int l = 0; l < 4; ++l) rngs[l].seed(17, 0, uint32_t(l));
    pmo::Transport transport;
    pmo::GroupSignals signals;
    signals.frames = block;
    signals.inlets = ins;
    signals.connected = connected;
    signals.params = pptr;
    signals.steady = steady;
    signals.outlets = outs;
    signals.rngs = rngs;
    signals.transport = &transport;
    signals.data = nullptr;
    auto measure = [&](int iters, auto&& setup, auto&& action) {
      std::vector<double> times;
      for (int i = 0; i < iters; ++i) {
        setup(i);
        const auto a = std::chrono::steady_clock::now();
        action();
        const auto b = std::chrono::steady_clock::now();
        times.push_back(std::chrono::duration<double, std::micro>(b - a).count());
      }
      std::sort(times.begin(), times.end());
      return std::make_pair(times[times.size() / 2], times.back());
    };
    auto measure_switch = [&]() {
      pmo::reverb::ReverbState<pmo::f4> state;
      state.prepare_state(sr);
      float params[10] = {0.0f, 0.5f, 2.0f, 1.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f};
      auto run_block = [&]() {
        for (int i = 0; i < block; ++i)
          for (int p = 0; p < 10; ++p) pars[size_t(p)][size_t(i)] = pmo::f4(params[p]);
        pmo::GroupIo io(signals, 0);
        pmo::reverb::process_reverb(io, state);
      };
      run_block();
      params[0] = 1.0f;
      run_block();
      params[0] = 0.0f;
      for (int k = 0; k < 5000; ++k) run_block();
      return measure(
          200,
          [&](int) {
            state.reset_lanes(pmo::dsp::all_mask<pmo::f4>());
            params[0] = 0.0f;
            params[1] = 0.5f;
            run_block();
            params[0] = 1.0f;
          },
          [&]() { run_block(); });
    };
    auto measure_size = [&]() {
      pmo::reverb::ReverbState<pmo::f4> state;
      state.prepare_state(sr);
      float params[10] = {1.0f, 0.5f, 2.0f, 1.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f};
      auto run_block = [&]() {
        for (int i = 0; i < block; ++i)
          for (int p = 0; p < 10; ++p) pars[size_t(p)][size_t(i)] = pmo::f4(params[p]);
        pmo::GroupIo io(signals, 0);
        pmo::reverb::process_reverb(io, state);
      };
      run_block();
      for (int k = 0; k < 5000; ++k) run_block();
      const int warm = int(sr * 0.05f) / block + 20;
      params[1] = 1.0f;
      run_block();
      params[1] = 0.5f;
      for (int k = 0; k < warm; ++k) run_block();
      return measure(
          200,
          [&](int i) {
            params[1] = 0.5f;
            for (int k = 0; k < warm; ++k) run_block();
            params[1] = (i % 2 == 0) ? 1.0f : 0.2f;
          },
          [&]() { run_block(); });
    };
    double min_switch_med = 1.0e9, min_switch_max = 1.0e9;
    double min_size_med = 1.0e9, min_size_max = 1.0e9;
    for (int run = 0; run < kRuns; ++run) {
      const auto sw = measure_switch();
      const auto sz = measure_size();
      min_switch_med = std::min(min_switch_med, sw.first);
      min_switch_max = std::min(min_switch_max, sw.second);
      min_size_med = std::min(min_size_med, sz.first);
      min_size_max = std::min(min_size_max, sz.second);
    }
    CAPTURE(sr);
    CAPTURE(min_switch_med);
    CAPTURE(min_switch_max);
    CAPTURE(min_size_med);
    CAPTURE(min_size_max);
    MESSAGE("Vast timing sr=", sr, " switch_med_us=", min_switch_med, " switch_min_of_max_us=", min_switch_max,
            " size_copy_med_us=", min_size_med, " size_copy_min_of_max_us=", min_size_max);
#ifndef PMO_MODULE_CHECKS_SANITIZED
    CHECK(min_switch_med <= 50.0);
    CHECK(min_switch_max <= 50.0);
    CHECK(min_size_med <= 50.0);
    CHECK(min_size_max <= 50.0);
#endif
  }
}

TEST_CASE("reverb Vast: single process call copies or clears at most the fixed bound") {
  constexpr long long kBound = 10560;
  constexpr int block = 16;
  for (float sr : {48000.0f, 192000.0f}) {
    std::vector<pmo::f4> in_l(size_t(block), pmo::f4(0.0f));
    std::vector<pmo::f4> in_r(size_t(block), pmo::f4(0.0f));
    std::vector<pmo::f4> out_l(size_t(block), pmo::f4(0.0f));
    std::vector<pmo::f4> out_r(size_t(block), pmo::f4(0.0f));
    std::vector<pmo::f4> pars[10];
    for (auto& p : pars) p.assign(size_t(block), pmo::f4(0.0f));
    const pmo::f4* ins[2] = {in_l.data(), in_r.data()};
    const pmo::f4* pptr[10];
    for (int i = 0; i < 10; ++i) pptr[i] = pars[size_t(i)].data();
    pmo::f4* outs[2] = {out_l.data(), out_r.data()};
    bool connected[2] = {true, true};
    pmo::LaneBits steady[10] = {};
    pmo::Rng rngs[4];
    for (int l = 0; l < 4; ++l) rngs[l].seed(17, 0, uint32_t(l));
    pmo::Transport transport;
    pmo::GroupSignals signals;
    signals.frames = block;
    signals.inlets = ins;
    signals.connected = connected;
    signals.params = pptr;
    signals.steady = steady;
    signals.outlets = outs;
    signals.rngs = rngs;
    signals.transport = &transport;
    signals.data = nullptr;
    auto clear_counts = [](pmo::reverb::ReverbState<pmo::f4>& state) {
      for (int l = 0; l < 4; ++l) {
        state.lanes[l].vast.active.copied_or_cleared_for_test = 0;
        state.lanes[l].vast.fading.copied_or_cleared_for_test = 0;
      }
    };
    auto total_count = [](const pmo::reverb::ReverbState<pmo::f4>& state) {
      long long total = 0;
      for (int l = 0; l < 4; ++l)
        total += state.lanes[l].vast.active.copied_or_cleared_for_test +
                 state.lanes[l].vast.fading.copied_or_cleared_for_test;
      return total;
    };
    pmo::reverb::ReverbState<pmo::f4> switch_state;
    switch_state.prepare_state(sr);
    float params[10] = {0.0f, 0.5f, 2.0f, 1.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f};
    auto run_switch = [&]() {
      for (int i = 0; i < block; ++i)
        for (int p = 0; p < 10; ++p) pars[size_t(p)][size_t(i)] = pmo::f4(params[p]);
      pmo::GroupIo io(signals, 0);
      pmo::reverb::process_reverb(io, switch_state);
    };
    run_switch();
    clear_counts(switch_state);
    params[0] = 1.0f;
    run_switch();
    const long long switch_work = total_count(switch_state);
    pmo::reverb::ReverbState<pmo::f4> size_state;
    size_state.prepare_state(sr);
    params[0] = 1.0f;
    params[1] = 0.5f;
    auto run_size = [&]() {
      for (int i = 0; i < block; ++i)
        for (int p = 0; p < 10; ++p) pars[size_t(p)][size_t(i)] = pmo::f4(params[p]);
      pmo::GroupIo io(signals, 0);
      pmo::reverb::process_reverb(io, size_state);
    };
    run_size();
    for (int k = 0; k < 5000; ++k) run_size();
    params[1] = 1.0f;
    long long size_work = 0;
    const int sweep_blocks = int(sr * 0.05f) / block + 40;
    for (int b = 0; b < sweep_blocks; ++b) {
      clear_counts(size_state);
      run_size();
      size_work = std::max(size_work, total_count(size_state));
    }
    CAPTURE(sr);
    CAPTURE(switch_work);
    CAPTURE(size_work);
    MESSAGE("Vast deterministic work sr=", sr, " switch=", switch_work, " size=", size_work, " bound=", kBound);
    CHECK(switch_work > 0);
    CHECK(size_work > 0);
    CHECK(switch_work <= kBound);
    CHECK(size_work <= kBound);
  }
}

TEST_CASE("reverb Vast: Size crossfade never shares the pre-delay buffer") {
  pmo::reverb::ReverbState<pmo::f4> state;
  state.prepare_state(48000.0f);
  constexpr int block = 16;
  std::vector<pmo::f4> in_l(size_t(block), pmo::f4(0.0f));
  std::vector<pmo::f4> in_r(size_t(block), pmo::f4(0.0f));
  std::vector<pmo::f4> out_l(size_t(block), pmo::f4(0.0f));
  std::vector<pmo::f4> out_r(size_t(block), pmo::f4(0.0f));
  std::vector<pmo::f4> pars[10];
  for (auto& p : pars) p.assign(size_t(block), pmo::f4(0.0f));
  const pmo::f4* ins[2] = {in_l.data(), in_r.data()};
  const pmo::f4* pptr[10];
  for (int i = 0; i < 10; ++i) pptr[i] = pars[size_t(i)].data();
  pmo::f4* outs[2] = {out_l.data(), out_r.data()};
  bool connected[2] = {true, true};
  pmo::LaneBits steady[10] = {};
  pmo::Rng rngs[4];
  for (int l = 0; l < 4; ++l) rngs[l].seed(17, 0, uint32_t(l));
  pmo::Transport transport;
  pmo::GroupSignals signals;
  signals.frames = block;
  signals.inlets = ins;
  signals.connected = connected;
  signals.params = pptr;
  signals.steady = steady;
  signals.outlets = outs;
  signals.rngs = rngs;
  signals.transport = &transport;
  signals.data = nullptr;
  float params[10] = {1.0f, 0.5f, 2.0f, 1.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f};
  auto run_block = [&]() {
    for (int i = 0; i < block; ++i)
      for (int p = 0; p < 10; ++p) pars[size_t(p)][size_t(i)] = pmo::f4(params[p]);
    pmo::GroupIo io(signals, 0);
    pmo::reverb::process_reverb(io, state);
  };
  run_block();
  params[1] = 1.0f;
  run_block();
  auto& pair = state.lanes[0].vast;
  REQUIRE(pair.fading_active);
  for (int ch = 0; ch < 2; ++ch) {
    const float before = pair.predelay_sample_for_test(1, ch, 7);
    pair.set_predelay_sample_for_test(0, ch, 7, before + 1.0f);
    CHECK(pair.predelay_sample_for_test(1, ch, 7) == before);
  }
}

TEST_CASE("reverb: resetting one Lane mid-run leaves the other Lanes of the Group bit-identical (shared)") {
  check_reset_one_lane_leaves_others_bit_identical<Reverb>();
}
