// SPDX-License-Identifier: GPL-3.0-or-later
// Ported from vital src/synthesis/effects/compressor.h and .cpp and src/synthesis/filters/linkwitz_riley_filter.h and .cpp at 636ca0ef517a4db087a6a08a6a8a5e704e21f836; the original headers follow.
/* Copyright 2013-2019 Matt Tytel
 *
 * vital is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * vital is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with vital.  If not, see <http://www.gnu.org/licenses/>.
 */
#pragma once
#include <pmo/dsp/lane_mask.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <type_traits>

namespace pmo::compressor {

inline constexpr float kMaxGain = 4.0f;
inline constexpr float kLiftedPower = 0.25f;
inline constexpr float kPeakFallSeconds = 0.05f;
inline constexpr float kPeakHoldSeconds = 0.02f;
inline constexpr float kCeiling = 4.0f;
inline constexpr float kLowCrossover = 120.0f;
inline constexpr float kHighCrossover = 2500.0f;

using pmo::dsp::all_mask;
using pmo::dsp::mask_and;
using pmo::dsp::mask_any;
using pmo::dsp::mask_not;
using pmo::dsp::mask_or;
using pmo::dsp::none_mask;

template <class T> struct Biquad {
  T x1{};
  T x2{};
  T y1{};
  T y2{};
  void reset_all() { x1 = T(); x2 = T(); y1 = T(); y2 = T(); }
  void reset_mask(pmo::dsp::LaneMask<T> m) {
    x1 = math::select(m, T(), x1);
    x2 = math::select(m, T(), x2);
    y1 = math::select(m, T(), y1);
    y2 = math::select(m, T(), y2);
  }
  T process(T x, const float* c) {
    const T y = T(c[0]) * x + T(c[1]) * x1 + T(c[2]) * x2 + T(c[3]) * y1 + T(c[4]) * y2;
    x2 = x1;
    x1 = x;
    y2 = y1;
    y1 = y;
    return y;
  }
};

struct Coeffs {
  float lp120[5];
  float hp120[5];
  float lp2500[5];
  float hp2500[5];
};

inline Coeffs make_coeffs(float sr) {
  Coeffs c{};
  auto fill = [&](float* out, float fc, bool low) {
    const float warp = 1.0f / math::tan_pi(float(fc / sr));
    const float w2 = warp * warp;
    const float mult = 1.0f / (1.0f + 1.41421356f * warp + w2);
    if (low) {
      out[0] = mult;
      out[1] = 2.0f * mult;
      out[2] = mult;
    } else {
      out[0] = w2 * mult;
      out[1] = -2.0f * w2 * mult;
      out[2] = w2 * mult;
    }
    out[3] = -2.0f * (1.0f - w2) * mult;
    out[4] = -(1.0f - 1.41421356f * warp + w2) * mult;
  };
  fill(c.lp120, kLowCrossover, true);
  fill(c.hp120, kLowCrossover, false);
  fill(c.lp2500, kHighCrossover, true);
  fill(c.hp2500, kHighCrossover, false);
  return c;
}

template <class T> struct ChannelFilters {
  Biquad<T> lp120a, lp120b, hp120a, hp120b, lp2500a, lp2500b, hp2500a, hp2500b;
  void reset_all() {
    lp120a.reset_all(); lp120b.reset_all(); hp120a.reset_all(); hp120b.reset_all();
    lp2500a.reset_all(); lp2500b.reset_all(); hp2500a.reset_all(); hp2500b.reset_all();
  }
  void reset_mask(pmo::dsp::LaneMask<T> m) {
    lp120a.reset_mask(m); lp120b.reset_mask(m); hp120a.reset_mask(m); hp120b.reset_mask(m);
    lp2500a.reset_mask(m); lp2500b.reset_mask(m); hp2500a.reset_mask(m); hp2500b.reset_mask(m);
  }
  void split(T x, const Coeffs& c, T& low, T& mid, T& high) {
    low = lp120b.process(lp120a.process(x, c.lp120), c.lp120);
    const T hi1 = hp120b.process(hp120a.process(x, c.hp120), c.hp120);
    mid = lp2500b.process(lp2500a.process(hi1, c.lp2500), c.lp2500);
    high = hp2500b.process(hp2500a.process(hi1, c.hp2500), c.hp2500);
  }
};

template <class T> struct Detector {
  T e1{};
  T e2{};
  void reset_all() { e1 = T(); e2 = T(); }
  void reset_mask(pmo::dsp::LaneMask<T> m) {
    e1 = math::select(m, T(), e1);
    e2 = math::select(m, T(), e2);
  }
  T step(T xsq, T r1, T ra, T rr) {
    e1 = xsq + (e1 - xsq) * r1;
    const T r = math::select(e1 > e2, ra, rr);
    e2 = e1 + (e2 - e1) * r;
    return e2;
  }
};

template <class T> struct PeakHold {
  T power{};
  T recent{};
  T earlier{};
  T age{};
  void reset_all() { power = T(); recent = T(); earlier = T(); age = T(); }
  void reset_mask(pmo::dsp::LaneMask<T> m) {
    power = math::select(m, T(), power);
    recent = math::select(m, T(), recent);
    earlier = math::select(m, T(), earlier);
    age = math::select(m, T(), age);
  }
  T step(T left, T right, float fall, float hold) {
    const T now = math::max(left * left, right * right);
    age += T(1.0f);
    const pmo::dsp::LaneMask<T> full = age > T(hold);
    earlier = math::select(full, recent, earlier);
    recent = math::select(full, now, math::max(recent, now));
    age = math::select(full, T(0.0f), age);
    power = math::max(math::max(recent, earlier), power * T(fall));
    return power;
  }
};

template <class T> struct CompState {
  ChannelFilters<T> ch_left, ch_right, ch_sc;
  Detector<T> det_low, det_mid, det_high, det_full;
  PeakHold<T> peak_low, peak_mid, peak_high, peak_full;
  T last_bands{};
  float peak_fall{};
  float peak_hold{};
  float sample_rate{};
  Coeffs coeffs{};
  void reset_all() {
    ch_left.reset_all(); ch_right.reset_all(); ch_sc.reset_all();
    det_low.reset_all(); det_mid.reset_all(); det_high.reset_all(); det_full.reset_all();
    peak_low.reset_all(); peak_mid.reset_all(); peak_high.reset_all(); peak_full.reset_all();
  }
  void reset_mask(pmo::dsp::LaneMask<T> m) {
    ch_left.reset_mask(m); ch_right.reset_mask(m); ch_sc.reset_mask(m);
    det_low.reset_mask(m); det_mid.reset_mask(m); det_high.reset_mask(m); det_full.reset_mask(m);
    peak_low.reset_mask(m); peak_mid.reset_mask(m); peak_high.reset_mask(m); peak_full.reset_mask(m);
  }
  void reset_bands_mask(pmo::dsp::LaneMask<T> m) {
    ch_left.reset_mask(m); ch_right.reset_mask(m); ch_sc.reset_mask(m);
    det_low.reset_mask(m); det_mid.reset_mask(m); det_high.reset_mask(m); det_full.reset_mask(m);
    peak_low.reset_mask(m); peak_mid.reset_mask(m); peak_high.reset_mask(m); peak_full.reset_mask(m);
  }
};

template <class T> inline T clamp_t(T x, T lo, T hi) { return math::min(math::max(x, lo), hi); }

template <class T> inline T sqrt_t(T x) {
  return math::exp2(math::log2(math::max(x, T(0.0f))) * T(0.5f));
}

template <class T> struct BandConsts {
  T tu2;
  T tl2;
  T eu;
  T el;
  T gain;
};

template <class T>
inline BandConsts<T> make_band_consts(T upper_threshold_db, T upper_ratio, T lower_threshold_db,
                                      T lower_ratio, T band_gain_db) {
  const T tu = math::db_to_gain(upper_threshold_db);
  const T tl = math::db_to_gain(lower_threshold_db);
  const T ru = math::max(upper_ratio, T(1.0f));
  const T rl = math::max(lower_ratio, T(1.0f));
  return {tu * tu, tl * tl, (T(1.0f) - T(1.0f) / ru) * T(0.5f), (T(1.0f) - T(1.0f) / rl) * T(0.5f),
          math::db_to_gain(band_gain_db)};
}

template <class T> struct DetConsts {
  T r1;
  T ra;
  T rr;
};

template <class T> inline DetConsts<T> make_det_consts(T attack, T release, float sr) {
  const T sr_t = T(sr);
  const T tau1 = math::min(attack, release) * T(0.1f);
  const T k = T(-1.4426950408889634f);
  const T r1 = math::exp2(k / (tau1 * sr_t));
  const T tau2a = (attack - tau1) / T(0.505f);
  const T tau2r = (release - tau1) / T(1.988f);
  const T ra = math::exp2(k / (tau2a * sr_t));
  const T rr = math::exp2(k / (tau2r * sr_t));
  return {r1, ra, rr};
}

template <class T> inline T band_gain(const BandConsts<T>& bc, T e2, T peak2 = T(0.0f)) {
  const T hi = math::max(e2, bc.tu2);
  const T lo = math::min(e2, bc.tl2);
  const T upper = math::exp2(math::log2(bc.tu2 / hi) * bc.eu);
  const T lift = math::log2(bc.tl2 / math::max(lo, T(1e-30f))) * bc.el;
  const T loudest = math::max(math::max(e2, peak2 * T(kLiftedPower)), T(1e-30f));
  const T room = math::max(math::log2(T(kLiftedPower) / loudest) * T(0.5f), T(0.0f));
  const T lower = math::exp2(math::min(lift, room));
  return clamp_t(upper * lower, T(0.0f), T(kMaxGain));
}

struct CompressorInfo {
  enum In { kLeft, kRight, kSidechain };
  enum Param {
    kBands,
    kLowUpperThreshold, kLowUpperRatio, kLowLowerThreshold, kLowLowerRatio, kLowGain,
    kMidUpperThreshold, kMidUpperRatio, kMidLowerThreshold, kMidLowerRatio, kMidGain,
    kHighUpperThreshold, kHighUpperRatio, kHighLowerThreshold, kHighLowerRatio, kHighGain,
    kAttack, kRelease, kInputGain, kOutputGain, kMix
  };
  enum Out { kLeftOut, kRightOut, kEnvelope };
  static constexpr PortInfo inlets[] = {{"left", "Left"}, {"right", "Right", 0}, {"sidechain", "Sidechain"}};
  static constexpr PortInfo outlets[] = {{"left", "Left"}, {"right", "Right"}, {"envelope", "Envelope"}};
  static constexpr const char* bands_options[] = {"1", "3"};
  static constexpr ParamInfo params[] = {
      {"bands", "Bands", 0.0f, 1.0f, 0.0f, Unit::Choice, bands_options},
      {"low_upper_threshold", "Low Upper Threshold", -60.0f, 12.0f, -20.0f, Unit::Decibels, {}, Curve::middle(-34.0f)},
      {"low_upper_ratio", "Low Upper Ratio", 1.0f, 20.0f, 4.0f, Unit::Plain, {}, Curve::middle(3.0f)},
      {"low_lower_threshold", "Low Lower Threshold", -60.0f, 12.0f, -40.0f, Unit::Decibels},
      {"low_lower_ratio", "Low Lower Ratio", 1.0f, 20.0f, 1.0f, Unit::Plain, {}, Curve::middle(3.0f)},
      {"low_gain", "Low Gain", -24.0f, 24.0f, 0.0f, Unit::Decibels},
      {"mid_upper_threshold", "Mid Upper Threshold", -60.0f, 12.0f, -20.0f, Unit::Decibels, {}, Curve::middle(-34.0f)},
      {"mid_upper_ratio", "Mid Upper Ratio", 1.0f, 20.0f, 4.0f, Unit::Plain, {}, Curve::middle(3.0f)},
      {"mid_lower_threshold", "Mid Lower Threshold", -60.0f, 12.0f, -40.0f, Unit::Decibels},
      {"mid_lower_ratio", "Mid Lower Ratio", 1.0f, 20.0f, 1.0f, Unit::Plain, {}, Curve::middle(3.0f)},
      {"mid_gain", "Mid Gain", -24.0f, 24.0f, 0.0f, Unit::Decibels},
      {"high_upper_threshold", "High Upper Threshold", -60.0f, 12.0f, -20.0f, Unit::Decibels, {}, Curve::middle(-34.0f)},
      {"high_upper_ratio", "High Upper Ratio", 1.0f, 20.0f, 4.0f, Unit::Plain, {}, Curve::middle(3.0f)},
      {"high_lower_threshold", "High Lower Threshold", -60.0f, 12.0f, -40.0f, Unit::Decibels},
      {"high_lower_ratio", "High Lower Ratio", 1.0f, 20.0f, 1.0f, Unit::Plain, {}, Curve::middle(3.0f)},
      {"high_gain", "High Gain", -24.0f, 24.0f, 0.0f, Unit::Decibels},
      {"attack", "Attack", 0.0005f, 2.0f, 0.01f, Unit::Seconds, {}, Curve::logarithmic()},
      {"release", "Release", 0.001f, 5.0f, 0.1f, Unit::Seconds, {}, Curve::logarithmic()},
      {"input_gain", "Input Gain", -24.0f, 24.0f, 0.0f, Unit::Decibels},
      {"output_gain", "Output Gain", -24.0f, 24.0f, 0.0f, Unit::Decibels},
      {"mix", "Mix", 0.0f, 1.0f, 1.0f, Unit::Plain}};
};

template <class Io>
inline void process_comp(const Io& io, CompState<std::remove_pointer_t<decltype(io.out(0))>>& st) {
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  using Cond = pmo::dsp::LaneMask<T>;
  const T* in_l = io.in(CompressorInfo::kLeft);
  const T* in_r = io.in(CompressorInfo::kRight);
  const T* in_sc = io.in(CompressorInfo::kSidechain);
  const bool sc_connected = io.connected(CompressorInfo::kSidechain);
  T* out_l = io.out(CompressorInfo::kLeftOut);
  T* out_r = io.out(CompressorInfo::kRightOut);
  T* out_env = io.out(CompressorInfo::kEnvelope);

  const T bands_now = io.value(CompressorInfo::kBands);
  const Cond bands_changed = bands_now != st.last_bands;
  if (mask_any(bands_changed)) st.reset_bands_mask(bands_changed);
  st.last_bands = bands_now;
  const Cond three_mask = bands_now == T(1.0f);

  const bool steady_all = io.steady(CompressorInfo::kAttack) && io.steady(CompressorInfo::kRelease) &&
                          io.steady(CompressorInfo::kInputGain) && io.steady(CompressorInfo::kOutputGain) &&
                          io.steady(CompressorInfo::kMix) && io.steady(CompressorInfo::kLowGain) &&
                          io.steady(CompressorInfo::kMidGain) && io.steady(CompressorInfo::kHighGain) &&
                          io.steady(CompressorInfo::kLowUpperRatio) && io.steady(CompressorInfo::kMidUpperRatio) &&
                          io.steady(CompressorInfo::kHighUpperRatio) && io.steady(CompressorInfo::kLowLowerRatio) &&
                          io.steady(CompressorInfo::kMidLowerRatio) && io.steady(CompressorInfo::kHighLowerRatio) &&
                          io.steady(CompressorInfo::kLowUpperThreshold) &&
                          io.steady(CompressorInfo::kMidUpperThreshold) &&
                          io.steady(CompressorInfo::kHighUpperThreshold) &&
                          io.steady(CompressorInfo::kLowLowerThreshold) &&
                          io.steady(CompressorInfo::kMidLowerThreshold) &&
                          io.steady(CompressorInfo::kHighLowerThreshold);

  DetConsts<T> det_block{T(0.0f), T(0.0f), T(0.0f)};
  BandConsts<T> low_block{T(), T(), T(), T(), T()};
  BandConsts<T> mid_block{T(), T(), T(), T(), T()};
  BandConsts<T> high_block{T(), T(), T(), T(), T()};
  T ig_block = T(1.0f), og_block = T(1.0f), mix_block = T(1.0f);
  if (steady_all) {
    det_block = make_det_consts(io.value(CompressorInfo::kAttack), io.value(CompressorInfo::kRelease),
                                st.sample_rate);
    low_block = make_band_consts(io.value(CompressorInfo::kLowUpperThreshold),
                                 io.value(CompressorInfo::kLowUpperRatio),
                                 io.value(CompressorInfo::kLowLowerThreshold),
                                 io.value(CompressorInfo::kLowLowerRatio), io.value(CompressorInfo::kLowGain));
    mid_block = make_band_consts(io.value(CompressorInfo::kMidUpperThreshold),
                                 io.value(CompressorInfo::kMidUpperRatio),
                                 io.value(CompressorInfo::kMidLowerThreshold),
                                 io.value(CompressorInfo::kMidLowerRatio), io.value(CompressorInfo::kMidGain));
    high_block = make_band_consts(io.value(CompressorInfo::kHighUpperThreshold),
                                  io.value(CompressorInfo::kHighUpperRatio),
                                  io.value(CompressorInfo::kHighLowerThreshold),
                                  io.value(CompressorInfo::kHighLowerRatio), io.value(CompressorInfo::kHighGain));
    ig_block = math::db_to_gain(io.value(CompressorInfo::kInputGain));
    og_block = math::db_to_gain(io.value(CompressorInfo::kOutputGain));
    mix_block = io.value(CompressorInfo::kMix);
  }

  for (int i = 0; i < io.frames; ++i) {
    DetConsts<T> det = det_block;
    BandConsts<T> bc_low = low_block, bc_mid = mid_block, bc_high = high_block;
    T ig = ig_block, og = og_block, mix = mix_block;
    if (!steady_all) {
      det = make_det_consts(io.param(CompressorInfo::kAttack)[i], io.param(CompressorInfo::kRelease)[i],
                            st.sample_rate);
      bc_low = make_band_consts(io.param(CompressorInfo::kLowUpperThreshold)[i],
                                io.param(CompressorInfo::kLowUpperRatio)[i],
                                io.param(CompressorInfo::kLowLowerThreshold)[i],
                                io.param(CompressorInfo::kLowLowerRatio)[i],
                                io.param(CompressorInfo::kLowGain)[i]);
      bc_mid = make_band_consts(io.param(CompressorInfo::kMidUpperThreshold)[i],
                                io.param(CompressorInfo::kMidUpperRatio)[i],
                                io.param(CompressorInfo::kMidLowerThreshold)[i],
                                io.param(CompressorInfo::kMidLowerRatio)[i],
                                io.param(CompressorInfo::kMidGain)[i]);
      bc_high = make_band_consts(io.param(CompressorInfo::kHighUpperThreshold)[i],
                                 io.param(CompressorInfo::kHighUpperRatio)[i],
                                 io.param(CompressorInfo::kHighLowerThreshold)[i],
                                 io.param(CompressorInfo::kHighLowerRatio)[i],
                                 io.param(CompressorInfo::kHighGain)[i]);
      ig = math::db_to_gain(io.param(CompressorInfo::kInputGain)[i]);
      og = math::db_to_gain(io.param(CompressorInfo::kOutputGain)[i]);
      mix = io.param(CompressorInfo::kMix)[i];
    }

    const T sig_l = in_l[i] * ig;
    const T sig_r = in_r[i] * ig;
    const T sc = in_sc[i] * ig;

    T low_l{}, mid_l{}, high_l{}, low_r{}, mid_r{}, high_r{};
    st.ch_left.split(sig_l, st.coeffs, low_l, mid_l, high_l);
    st.ch_right.split(sig_r, st.coeffs, low_r, mid_r, high_r);
    T det_low_src{}, det_mid_src{}, det_high_src{};
    if (sc_connected) {
      T slow{}, smid{}, shigh{};
      st.ch_sc.split(sc, st.coeffs, slow, smid, shigh);
      det_low_src = slow * slow;
      det_mid_src = smid * smid;
      det_high_src = shigh * shigh;
    } else {
      det_low_src = (low_l * low_l + low_r * low_r) * T(0.5f);
      det_mid_src = (mid_l * mid_l + mid_r * mid_r) * T(0.5f);
      det_high_src = (high_l * high_l + high_r * high_r) * T(0.5f);
    }
    const T e_low = st.det_low.step(det_low_src, det.r1, det.ra, det.rr);
    const T e_mid3 = st.det_mid.step(det_mid_src, det.r1, det.ra, det.rr);
    const T e_high = st.det_high.step(det_high_src, det.r1, det.ra, det.rr);
    const T g_low = band_gain(bc_low, e_low, st.peak_low.step(low_l, low_r, st.peak_fall, st.peak_hold)) * bc_low.gain;
    const T g_mid3 = band_gain(bc_mid, e_mid3, st.peak_mid.step(mid_l, mid_r, st.peak_fall, st.peak_hold)) * bc_mid.gain;
    const T g_high = band_gain(bc_high, e_high, st.peak_high.step(high_l, high_r, st.peak_fall, st.peak_hold)) * bc_high.gain;
    const T wet3_l = low_l * g_low + mid_l * g_mid3 + high_l * g_high;
    const T wet3_r = low_r * g_low + mid_r * g_mid3 + high_r * g_high;
    const T full_src = sc_connected ? sc * sc : (sig_l * sig_l + sig_r * sig_r) * T(0.5f);
    const T e_full = st.det_full.step(full_src, det.r1, det.ra, det.rr);
    const T env3 = sqrt_t(e_full);
    const T g_mid1 = band_gain(bc_mid, e_full, st.peak_full.step(sig_l, sig_r, st.peak_fall, st.peak_hold)) * bc_mid.gain;
    const T wet1_l = sig_l * g_mid1;
    const T wet1_r = sig_r * g_mid1;
    const T env1 = env3;
    const T wet_l = math::select(three_mask, wet3_l, wet1_l);
    const T wet_r = math::select(three_mask, wet3_r, wet1_r);
    const T env_level = math::select(three_mask, env3, env1);
    const T wet_l_og = wet_l * og;
    const T wet_r_og = wet_r * og;
    const T out_l_i = sig_l + (wet_l_og - sig_l) * mix;
    const T out_r_i = sig_r + (wet_r_og - sig_r) * mix;
    out_l[i] = clamp_t(out_l_i, T(-kCeiling), T(kCeiling));
    out_r[i] = clamp_t(out_r_i, T(-kCeiling), T(kCeiling));
    out_env[i] = clamp_t(env_level, T(0.0f), T(kCeiling));
  }
}

struct CompressorScalar : CompressorInfo {
  static constexpr ModuleInfo info = {"compressor", "Compressor", inlets, outlets, params, "Effects", "Down and up, 1 or 3 bands, sidechain."};
  void prepare(const pmo::Setup& setup) {
    st_.sample_rate = setup.sample_rate > 0.0f ? setup.sample_rate : 48000.0f;
    st_.coeffs = make_coeffs(st_.sample_rate);
    st_.peak_fall = math::exp2(-2.8853900817779268f / (kPeakFallSeconds * st_.sample_rate));
    st_.peak_hold = kPeakHoldSeconds * st_.sample_rate;
    st_.reset_all();
  }
  void reset() { st_.reset_all(); }
  void process(const pmo::LaneIo& io) { process_comp(io, st_); }

 private:
  CompState<float> st_;
};

struct Compressor : CompressorInfo {
  static constexpr ModuleInfo info = {"compressor", "Compressor", inlets, outlets, params, "Effects", "Down and up, 1 or 3 bands, sidechain."};
  void prepare(const pmo::Setup& setup) {
    st_.sample_rate = setup.sample_rate > 0.0f ? setup.sample_rate : 48000.0f;
    st_.coeffs = make_coeffs(st_.sample_rate);
    st_.peak_fall = math::exp2(-2.8853900817779268f / (kPeakFallSeconds * st_.sample_rate));
    st_.peak_hold = kPeakHoldSeconds * st_.sample_rate;
    st_.reset_all();
  }
  void reset(m4 lanes) { st_.reset_mask(lanes); }
  void process(const pmo::GroupIo& io) { process_comp(io, st_); }

 private:
  CompState<f4> st_;
};

}
