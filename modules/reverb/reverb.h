// SPDX-License-Identifier: GPL-3.0-or-later
// Ported from sst-effects include/sst/effects/Reverb2.h at 00ac1da5b18238f51a86dbbf4fe4a633510de0af (GPL-3.0-or-later) and airwindows plugins/LinuxVST/src/Galactic3/Galactic3.h and Galactic3Proc.cpp at 6d87013e5091dbc907af7d62ab9451c0afb44b6e (MIT; the Airwindows licence is in AIRWINDOWS_LICENSE beside this file); the original headers follow.
/*
 * sst-effects - an open source library of audio effects
 * built by Surge Synth Team.
 *
 * Copyright 2018-2023, various authors, as described in the GitHub
 * transaction log.
 *
 * sst-effects is released under the GNU General Public Licence v3
 * or later (GPL-3.0-or-later). The license is found in the "LICENSE"
 * file in the root of this repository, or at
 * https://www.gnu.org/licenses/gpl-3.0.en.html
 *
 * The majority of these effects at initiation were factored from
 * Surge XT, and so git history prior to April 2023 is found in the
 * surge repo, https://github.com/surge-synthesizer/surge
 *
 * All source in sst-effects available at
 * https://github.com/surge-synthesizer/sst-effects
 */
/* ========================================
 *  Galactic3 - Galactic3.h
 *  Created 8/12/11 by SPIAdmin
 *  Copyright (c) Airwindows, Airwindows uses the MIT license
 * ======================================== */
#pragma once
#include <pmo/dsp/lane_mask.h>
#include <pmo/math.h>
#include <pmo/module.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numeric>
#include <type_traits>
#include <utility>
#include <vector>

namespace pmo::reverb {

inline constexpr float kDb60 = 0.001f;
inline constexpr float kSparsestOctaves = 4.321928094887362f;
inline constexpr float kVastFeedbackCal = 0.125f;
inline constexpr float kVastWetGain = 0.65f;
inline constexpr float kSpaceWetGain = 0.65f;
inline constexpr float kTwoPi = 6.283185307179586f;
inline constexpr float kRefRate = 48000.0f;
inline constexpr float kSourceRate = 44100.0f;

inline float flush_denormal(float x) { return math::abs(x) < 1e-30f ? 0.0f : x; }
inline float pole_at_rate(float pole, float sr) {
  const float ratio = kRefRate / sr;
  const float c = 1.0f + 0.15f * (1.0f - pole) * (1.0f - ratio);
  return ratio == 1.0f ? pole : math::exp2(math::log2(pole) * ratio * c);
}
inline float interp5_at(float ym2, float ym1, float y0, float y1, float y2, float t) {
  const float tp1 = t + 1.0f;
  const float tm1 = t - 1.0f;
  const float tm2 = t - 2.0f;
  const float tp2 = t + 2.0f;
  const float wm2 = tp1 * t * tm1 * tm2 / 24.0f;
  const float wm1 = -tp2 * t * tm1 * tm2 / 6.0f;
  const float w0 = tp2 * tp1 * tm1 * tm2 / 4.0f;
  const float w1 = -tp2 * tp1 * t * tm2 / 6.0f;
  const float w2 = tp2 * tp1 * t * tm1 / 24.0f;
  return wm2 * ym2 + wm1 * ym1 + w0 * y0 + w1 * y1 + w2 * y2;
}
inline int pow2_ceil_at_least(int n) {
  int c = 1;
  while (c < n) c <<= 1;
  return c;
}
inline int clamp_int(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline float clamp_float(float v, float lo, float hi) { return math::min(math::max(v, lo), hi); }
inline float smoothstep01(float a) {
  a = clamp_float(a, 0.0f, 1.0f);
  return a * a * (3.0f - 2.0f * a);
}

struct FrameParams {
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
  bool operator==(const FrameParams&) const = default;
};

struct SpaceCoeffs {
  float decay = 1.0f;
  float diffusion = 0.0f;
  float buildup = 0.0f;
  float hf = 0.01f;
  float lf = 0.99f;
  float modulation = 0.0f;
  double lfo_inc = 0.0;
  int tap_l[4] = {1, 1, 1, 1};
  int tap_r[4] = {1, 1, 1, 1};
  int in_ap_len[4] = {1, 1, 1, 1};
  int ap_len[4][2] = {{1, 1}, {1, 1}, {1, 1}, {1, 1}};
  int delay_len[4] = {1, 1, 1, 1};
  int predelay_tap = 1;
};

inline SpaceCoeffs make_space_coeffs(const FrameParams& fp, float sr, int predelay_cap) {
  SpaceCoeffs c;
  const float scale = math::exp2((fp.size * 2.0f - 2.3f));
  const float loop_time = 1.07f * scale;
  const float decay_time = math::max(fp.decay, 0.05f);
  const float exponent = loop_time / (4.0f * decay_time);
  c.decay = math::exp2(exponent * math::log2(kDb60));
  c.diffusion = 0.7f * fp.diffusion;
  c.buildup = 0.7f * fp.buildup;
  const float hf_ref = math::max(0.8f * fp.damping, 0.001f);
  const float lf_ref = math::max(0.05f * fp.damping, 0.001f);
  c.hf = pole_at_rate(hf_ref, sr);
  c.lf = 1.0f - pole_at_rate(1.0f - lf_ref, sr);
  c.modulation = fp.modulation * sr * 0.001f * 5.0f;
  c.lfo_inc = 0.25 / double(sr);
  auto ms = [&](float v) { return math::max(int(sr * v * 0.001f * scale), 1); };
  c.tap_l[0] = ms(80.3f);
  c.tap_l[1] = ms(59.3f);
  c.tap_l[2] = ms(97.7f);
  c.tap_l[3] = ms(122.6f);
  c.tap_r[0] = ms(35.5f);
  c.tap_r[1] = ms(101.6f);
  c.tap_r[2] = ms(73.9f);
  c.tap_r[3] = ms(80.3f);
  c.in_ap_len[0] = ms(4.76f);
  c.in_ap_len[1] = ms(6.81f);
  c.in_ap_len[2] = ms(10.13f);
  c.in_ap_len[3] = ms(16.72f);
  c.ap_len[0][0] = ms(38.2f);
  c.ap_len[0][1] = ms(53.4f);
  c.delay_len[0] = ms(178.8f);
  c.ap_len[1][0] = ms(44.0f);
  c.ap_len[1][1] = ms(41.0f);
  c.delay_len[1] = ms(126.5f);
  c.ap_len[2][0] = ms(48.3f);
  c.ap_len[2][1] = ms(60.5f);
  c.delay_len[2] = ms(106.1f);
  c.ap_len[3][0] = ms(38.9f);
  c.ap_len[3][1] = ms(42.2f);
  c.delay_len[3] = ms(139.4f);
  c.predelay_tap = clamp_int(int(sr * fp.predelay), 1, predelay_cap - 1);
  return c;
}

struct SpaceLane {
  std::vector<float> predelay;
  int predelay_mask = 0;
  int predelay_k = 0;
  std::vector<float> in_ap[4];
  int in_ap_k[4] = {0, 0, 0, 0};
  std::vector<float> ap[4][2];
  int ap_k[4][2] = {};
  std::vector<float> delay[4];
  int delay_k[4] = {0, 0, 0, 0};
  int delay_mask[4] = {0, 0, 0, 0};
  float hf_state[4] = {0.0f, 0.0f, 0.0f, 0.0f};
  float lf_state[4] = {0.0f, 0.0f, 0.0f, 0.0f};
  float state = 0.0f;
  float lfo_r = 1.0f;
  float lfo_i = 0.0f;
  double lfo_phase = 0.0;

  void set_elapsed_for_test(long long frames, float sr) {
    lfo_phase = std::fmod(double(frames) * 0.25 / double(sr), 1.0);
    const float angle = float(kTwoPi) * float(lfo_phase);
    lfo_r = math::cos(angle);
    lfo_i = math::sin(angle);
  }

  void prepare(float sr) {
    const int pred_cap = pow2_ceil_at_least(int(sr * 2.0f) + 4);
    predelay.assign(size_t(pred_cap), 0.0f);
    predelay_mask = pred_cap - 1;
    auto cap_ms = [&](float v) { return int(sr * v * 0.001f * 2.0f) + 4; };
    const float in_ms[4] = {4.76f, 6.81f, 10.13f, 16.72f};
    for (int i = 0; i < 4; ++i) in_ap[i].assign(size_t(cap_ms(in_ms[i])), 0.0f);
    const float ap_ms[4][2] = {{38.2f, 53.4f}, {44.0f, 41.0f}, {48.3f, 60.5f}, {38.9f, 42.2f}};
    for (int b = 0; b < 4; ++b)
      for (int j = 0; j < 2; ++j) ap[b][j].assign(size_t(cap_ms(ap_ms[b][j])), 0.0f);
    const float d_ms[4] = {178.8f, 126.5f, 106.1f, 139.4f};
    for (int b = 0; b < 4; ++b) {
      const int cap = pow2_ceil_at_least(cap_ms(d_ms[b]));
      delay[b].assign(size_t(cap), 0.0f);
      delay_mask[b] = cap - 1;
    }
    reset_lane();
  }

  void reset_lane() {
    std::fill(predelay.begin(), predelay.end(), 0.0f);
    for (auto& v : in_ap) std::fill(v.begin(), v.end(), 0.0f);
    for (auto& row : ap)
      for (auto& v : row) std::fill(v.begin(), v.end(), 0.0f);
    for (auto& v : delay) std::fill(v.begin(), v.end(), 0.0f);
    predelay_k = 0;
    for (int& k : in_ap_k) k = 0;
    for (auto& row : ap_k)
      for (int& k : row) k = 0;
    for (int& k : delay_k) k = 0;
    for (float& s : hf_state) s = 0.0f;
    for (float& s : lf_state) s = 0.0f;
    state = 0.0f;
    lfo_r = 1.0f;
    lfo_i = 0.0f;
    lfo_phase = 0.0;
  }

  size_t memory_bytes() const {
    size_t bytes = predelay.size() * sizeof(float);
    for (const auto& v : in_ap) bytes += v.size() * sizeof(float);
    for (const auto& row : ap)
      for (const auto& v : row) bytes += v.size() * sizeof(float);
    for (const auto& v : delay) bytes += v.size() * sizeof(float);
    return bytes;
  }

  static float allpass_process(std::vector<float>& data, int& k, int len, float in, float coeff) {
    ++k;
    if (k >= len) k = 0;
    const float delayed = data[size_t(k)];
    const float delay_in = in - coeff * delayed;
    const float result = delayed + coeff * delay_in;
    data[size_t(k)] = delay_in;
    return result;
  }

  void process_sample(float in_mono, const SpaceCoeffs& c, float& out_l, float& out_r) {
    predelay_k = (predelay_k + 1) & predelay_mask;
    float in = predelay[size_t((predelay_k - c.predelay_tap) & predelay_mask)];
    predelay[size_t(predelay_k)] = in_mono;
    for (int i = 0; i < 4; ++i) in = allpass_process(in_ap[i], in_ap_k[i], c.in_ap_len[i], in, c.diffusion);
    const float angle = float(kTwoPi) * float(lfo_phase);
    lfo_r = math::cos(angle);
    lfo_i = math::sin(angle);
    float x = state;
    const float lfos[4] = {lfo_r, lfo_i, -lfo_r, -lfo_i};
    const float tap_gain[4] = {1.5f / 4.0f, 1.2f / 4.0f, 1.0f / 4.0f, 0.8f / 4.0f};
    for (int b = 0; b < 4; ++b) {
      x = x + in;
      x = allpass_process(ap[b][0], ap_k[b][0], c.ap_len[b][0], x, c.buildup);
      x = allpass_process(ap[b][1], ap_k[b][1], c.ap_len[b][1], x, c.buildup);
      hf_state[b] = hf_state[b] * c.hf + x * (1.0f - c.hf);
      x = hf_state[b];
      lf_state[b] = lf_state[b] * (1.0f - c.lf) + x * c.lf;
      x = x - lf_state[b];
      const int mask = delay_mask[b];
      delay_k[b] = (delay_k[b] + 1) & mask;
      const int k = delay_k[b];
      const float tap_l = delay[b][size_t((k - c.tap_l[b]) & mask)];
      const float tap_r = delay[b][size_t((k - c.tap_r[b]) & mask)];
      const int modulation = int(c.modulation * lfos[b] * 256.0f);
      const int mod_int = modulation >> 8;
      const int mod_frac = modulation & 255;
      const float d1 = delay[b][size_t((k - c.delay_len[b] + mod_int + 1) & mask)];
      const float d2 = delay[b][size_t((k - c.delay_len[b] + mod_int) & mask)];
      const float delay_in = x;
      x = (d1 * float(mod_frac) + d2 * float(256 - mod_frac)) * (1.0f / 256.0f);
      delay[b][size_t(k)] = delay_in;
      out_l += tap_l * tap_gain[b];
      out_r += tap_r * tap_gain[b];
      x = flush_denormal(x * c.decay);
    }
    out_l = flush_denormal(out_l);
    out_r = flush_denormal(out_r);
    state = x;
    lfo_phase += c.lfo_inc;
    if (lfo_phase >= 1.0) lfo_phase -= 1.0;
  }

};

struct VastCoeffs {
  float attenuate = 0.0f;
  float lowpass = 1.0f;
  float drift = 0.0f;
  float period = 2.0f;
  float cycle_scale = 1.0f;
  float acc_coeff = 1.0f;
  float feedback_gain = 0.0f;
  float m_offset_scale = 127.0f;
  int delay_len[12] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1};
  float m_len_scale = 256.0f;
  int predelay_tap = 1;
};

inline VastCoeffs make_vast_coeffs(const FrameParams& fp, float sr, int predelay_cap) {
  VastCoeffs c;
  const float size_factor = fp.size * 1.77f + 0.1f;
  const float bases[12] = {3407.0f, 1823.0f, 859.0f, 331.0f, 4801.0f, 2909.0f, 1153.0f, 461.0f,
                           7607.0f, 4217.0f, 2269.0f, 1597.0f};
  float avg_steps = 0.0f;
  for (int g = 0; g < 3; ++g) {
    float s = 0.0f;
    for (int i = 0; i < 4; ++i) s += bases[g * 4 + i];
    avg_steps += (s / 4.0f) * size_factor;
  }
  for (int i = 0; i < 12; ++i) c.delay_len[i] = math::max(int(bases[i] * size_factor), 1);
  const float steps_ref = math::exp2((1.0f - fp.diffusion) * kSparsestOctaves);
  const float period_ref = steps_ref + 1.0f;
  c.period = period_ref;
  c.cycle_scale = 1.0f / (steps_ref + math::min(steps_ref - 1.0f, 1.0f));
  c.acc_coeff = 2.0f / period_ref;
  const float loop_seconds = avg_steps * period_ref / kSourceRate * 1.11f;
  const float decay_time = math::max(fp.decay, 0.05f);
  const float desired_db = -60.0f * loop_seconds / decay_time;
  const float desired_gain = math::exp2(desired_db * float(3.321928094887362f / 20.0f));
  c.feedback_gain = kVastFeedbackCal * desired_gain;
  c.attenuate = (0.5f + 0.5f * fp.buildup) * 0.6666667f;
  const float b_gal = 1.0f - 0.85f * fp.damping;
  c.lowpass = clamp_float((b_gal + 0.00001f) * (b_gal + 0.00001f), 0.0f, 1.0f);
  const float mod = fp.modulation;
  c.drift = (mod < 0.5f ? 0.25f * mod : mod * mod * mod) * 0.001f;
  c.m_len_scale = 256.0f;
  c.m_offset_scale = 127.0f;
  c.predelay_tap = clamp_int(int(kSourceRate * fp.predelay), 1, predelay_cap - 1);
  (void)sr;
  return c;
}

struct VastLane {
  static constexpr int kHalfIn = 16;
  static constexpr int kTapsIn = kHalfIn * 2 + 1;
  static constexpr int kHalfOut = 8;
  static constexpr int kTapsOut = kHalfOut * 2 + 1;
  static constexpr int kPhases = 512;
  static constexpr int kRing = 64;
  std::vector<float> line[12][2];
  std::vector<uint64_t> line_owned[12];
  int line_valid[12] = {};
  int count[12] = {};
  float feedback[4][2] = {};
  float iir_a[2] = {0.0f, 0.0f};
  float iir_b[2] = {0.0f, 0.0f};
  std::vector<float> m_line[2];
  int m_count = 0;
  float vib = 0.0f;
  float oldfpd = 0.4294967295f;
  float bez_cycle = 0.0f;
  float bez_samp[2] = {0.0f, 0.0f};
  float bez_unin[2] = {0.0f, 0.0f};
  float bez_in[2] = {0.0f, 0.0f};
  float bez_hist[3][2] = {};
  std::vector<float> predelay[2];
  std::vector<uint64_t> predelay_owned;
  int predelay_mask = 0;
  long long predelay_total = 0;
  long long predelay_start = 0;
  VastLane* copy_src = nullptr;
  VastLane* copy_dst = nullptr;
  bool owned_dirty = false;
  long long copied_or_cleared_for_test = 0;
  std::vector<float> in_weights;
  std::vector<float> out_weights;
  float host_hist[2][kRing] = {};
  float virt_hist[2][kRing] = {};
  long long host_n = 0;
  long long virt_n = 0;
  long long virt_base = 0;
  int virt_phase = 0;
  long long out_base = 0;
  int out_phase = 0;
  int ratio_num = 1;
  int ratio_den = 1;
  int latency = 0;
  float ratio = 1.0f;
  bool identity = true;

  void set_elapsed_for_test(long long host_frames, float sr) {
    const int host_rate = std::max(int(double(sr) + 0.5), 1);
    const int g = std::gcd(host_rate, int(kSourceRate));
    ratio_num = host_rate / g;
    ratio_den = int(kSourceRate) / g;
    host_n = host_frames;
    const long long count = static_cast<long long>(static_cast<__int128>(host_frames) * ratio_den / ratio_num);
    virt_n = count;
    const __int128 prod = static_cast<__int128>(count) * ratio_num;
    virt_base = static_cast<long long>(prod / ratio_den);
    virt_phase = int(prod % ratio_den);
    const long long target = host_frames - latency;
    if (target >= 0) {
      const __int128 out_prod = static_cast<__int128>(target) * ratio_den;
      out_base = static_cast<long long>(out_prod / ratio_num);
      out_phase = int(out_prod % ratio_num);
    } else {
      out_base = 0;
      out_phase = 0;
    }
  }

  void prepare(float sr) {
    const float bases[12] = {3407.0f, 1823.0f, 859.0f, 331.0f, 4801.0f, 2909.0f, 1153.0f, 461.0f,
                             7607.0f, 4217.0f, 2269.0f, 1597.0f};
    for (int i = 0; i < 12; ++i) {
      const int cap = int(bases[i] * 1.87f) + 8;
      line[i][0].assign(size_t(cap), 0.0f);
      line[i][1].assign(size_t(cap), 0.0f);
      line_owned[i].assign(size_t((cap + 63) / 64), 0ULL);
    }
    m_line[0].assign(size_t(520), 0.0f);
    m_line[1].assign(size_t(520), 0.0f);
    const int pred_cap = pow2_ceil_at_least(int(kSourceRate * 2.0f) + 4);
    predelay[0].assign(size_t(pred_cap), 0.0f);
    predelay[1].assign(size_t(pred_cap), 0.0f);
    predelay_owned.assign(size_t((pred_cap + 63) / 64), 0ULL);
    predelay_mask = pred_cap - 1;
    ratio = sr / kSourceRate;
    identity = ratio == 1.0f;
    const int host_rate = std::max(int(double(sr) + 0.5), 1);
    const int g = std::gcd(host_rate, int(kSourceRate));
    ratio_num = host_rate / g;
    ratio_den = int(kSourceRate) / g;
    latency = int(kHalfIn + kHalfOut * ratio) + 3;
    in_weights.assign(size_t(kPhases + 1) * kTapsIn, 0.0f);
    out_weights.assign(size_t(kPhases + 1) * kTapsOut, 0.0f);
    const float pi = 3.14159265358979323846f;
    auto sinc = [&](float x) {
      const float ax = math::abs(x);
      if (ax < 1e-6f) return 1.0f;
      return math::sin(pi * x) / (pi * x);
    };
    auto window = [&](float x, float half) {
      const float ax = math::abs(x);
      if (ax >= half) return 0.0f;
      return 0.42f + 0.5f * math::cos(pi * x / half) + 0.08f * math::cos(2.0f * pi * x / half);
    };
    for (int q = 0; q <= kPhases; ++q) {
      const float f = float(q) / float(kPhases);
      double sum_in = 0.0, sum_out = 0.0;
      for (int j = -kHalfIn; j <= kHalfIn; ++j) {
        const float d = f - float(j);
        const float w = (ratio > 1.0f ? sinc(d / ratio) / ratio : sinc(d)) * window(d, float(kHalfIn) + 0.5f);
        in_weights[size_t(q * kTapsIn + j + kHalfIn)] = w;
        sum_in += w;
      }
      for (int j = -kHalfOut; j <= kHalfOut; ++j) {
        const float d = f - float(j);
        const float w = sinc(d) * window(d, float(kHalfOut) + 0.5f);
        out_weights[size_t(q * kTapsOut + j + kHalfOut)] = w;
        sum_out += w;
      }
      if (sum_in != 0.0)
        for (int j = 0; j < kTapsIn; ++j) in_weights[size_t(q * kTapsIn + j)] /= float(sum_in);
      if (sum_out != 0.0)
        for (int j = 0; j < kTapsOut; ++j) out_weights[size_t(q * kTapsOut + j)] /= float(sum_out);
    }
    reset_lane();
  }

  void reset_lane() {
    copy_src = nullptr;
    copy_dst = nullptr;
    for (int& v : line_valid) v = 0;
    for (auto& v : m_line) std::fill(v.begin(), v.end(), 0.0f);
    predelay_start = predelay_total;
    for (int& c : count) c = 0;
    for (auto& row : feedback)
      for (float& v : row) v = 0.0f;
    iir_a[0] = iir_a[1] = 0.0f;
    iir_b[0] = iir_b[1] = 0.0f;
    m_count = 0;
    vib = 0.0f;
    oldfpd = 0.4294967295f;
    bez_cycle = 0.0f;
    for (int i = 0; i < 2; ++i) {
      bez_samp[i] = 0.0f;
      bez_unin[i] = 0.0f;
      bez_in[i] = 0.0f;
      for (int r = 0; r < kRing; ++r) {
        host_hist[i][r] = 0.0f;
        virt_hist[i][r] = 0.0f;
      }
    }
    host_n = 0;
    virt_n = 0;
    virt_base = 0;
    virt_phase = 0;
    out_base = 0;
    out_phase = 0;
    for (auto& row : bez_hist)
      for (float& v : row) v = 0.0f;
    copied_or_cleared_for_test += static_cast<long long>(m_line[0].size()) +
                                   static_cast<long long>(m_line[1].size()) + 2LL * 2LL * kRing + 24LL;
  }

  static bool bit_test(const std::vector<uint64_t>& bits, int pos) {
    return (bits[size_t(pos >> 6)] >> (pos & 63)) & 1ULL;
  }
  static void bit_set(std::vector<uint64_t>& bits, int pos) {
    bits[size_t(pos >> 6)] |= 1ULL << (pos & 63);
  }

  void copy_small_from(const VastLane& o) {
    for (int i = 0; i < 12; ++i) {
      line_valid[i] = o.line_valid[i];
      count[i] = o.count[i];
    }
    for (int i = 0; i < 4; ++i)
      for (int ch = 0; ch < 2; ++ch) feedback[i][ch] = o.feedback[i][ch];
    for (int ch = 0; ch < 2; ++ch) {
      iir_a[ch] = o.iir_a[ch];
      iir_b[ch] = o.iir_b[ch];
      std::copy(o.m_line[ch].begin(), o.m_line[ch].end(), m_line[ch].begin());
      bez_samp[ch] = o.bez_samp[ch];
      bez_unin[ch] = o.bez_unin[ch];
      bez_in[ch] = o.bez_in[ch];
    }
    std::copy_n(&o.host_hist[0][0], 2 * kRing, &host_hist[0][0]);
    std::copy_n(&o.virt_hist[0][0], 2 * kRing, &virt_hist[0][0]);
    std::copy_n(&o.bez_hist[0][0], 6, &bez_hist[0][0]);
    host_n = o.host_n;
    virt_n = o.virt_n;
    virt_base = o.virt_base;
    virt_phase = o.virt_phase;
    out_base = o.out_base;
    out_phase = o.out_phase;
    ratio_num = o.ratio_num;
    ratio_den = o.ratio_den;
    m_count = o.m_count;
    predelay_total = o.predelay_total;
    predelay_start = o.predelay_start;
    vib = o.vib;
    oldfpd = o.oldfpd;
    bez_cycle = o.bez_cycle;
  }

  void clear_owned() {
    for (auto& bits : line_owned) {
      std::fill(bits.begin(), bits.end(), 0ULL);
      copied_or_cleared_for_test += static_cast<long long>(bits.size());
    }
    std::fill(predelay_owned.begin(), predelay_owned.end(), 0ULL);
    copied_or_cleared_for_test += static_cast<long long>(predelay_owned.size());
  }

  size_t memory_bytes() const {
    size_t bytes = 0;
    for (int i = 0; i < 12; ++i) {
      for (int ch = 0; ch < 2; ++ch) bytes += line[i][ch].size() * sizeof(float);
      bytes += line_owned[i].size() * sizeof(uint64_t);
    }
    for (const auto& v : m_line) bytes += v.size() * sizeof(float);
    for (const auto& v : predelay) bytes += v.size() * sizeof(float);
    bytes += predelay_owned.size() * sizeof(uint64_t);
    bytes += (in_weights.size() + out_weights.size()) * sizeof(float);
    return bytes;
  }

  static int phase_q(int phase, int den) {
    const int q = int((static_cast<long long>(phase) * kPhases * 2 + den) / (2 * den));
    return q > kPhases ? kPhases : q;
  }

  void process_sample(float in_l0, float in_r0, const VastCoeffs& c, float& out_l, float& out_r) {
    if (identity) {
      process_internal(in_l0, in_r0, c, out_l, out_r);
      return;
    }
    const int hp = int(host_n & (kRing - 1));
    host_hist[0][hp] = in_l0;
    host_hist[1][hp] = in_r0;
    while (true) {
      const long long base = virt_base;
      if (base + kHalfIn > host_n) break;
      const int q = phase_q(virt_phase, ratio_den);
      const float* w = &in_weights[size_t(q * kTapsIn)];
      float vl = 0.0f, vr = 0.0f;
      for (int j = -kHalfIn; j <= kHalfIn; ++j) {
        const long long idx = base + j;
        if (idx < 0) continue;
        const float ww = w[j + kHalfIn];
        const int rp = int(idx & (kRing - 1));
        vl += host_hist[0][rp] * ww;
        vr += host_hist[1][rp] * ww;
      }
      float ol = 0.0f, orr = 0.0f;
      process_internal(vl, vr, c, ol, orr);
      const int vp = int(virt_n & (kRing - 1));
      virt_hist[0][vp] = ol;
      virt_hist[1][vp] = orr;
      ++virt_n;
      virt_phase += ratio_num;
      if (virt_phase >= ratio_den) {
        virt_base += virt_phase / ratio_den;
        virt_phase %= ratio_den;
      }
    }
    const long long target = host_n - latency;
    if (target < 0) {
      out_l = 0.0f;
      out_r = 0.0f;
      ++host_n;
      return;
    }
    if (target == 0) {
      out_base = 0;
      out_phase = 0;
    }
    const int vq = phase_q(out_phase, ratio_num);
    const float* wo = &out_weights[size_t(vq * kTapsOut)];
    float ol = 0.0f, orr = 0.0f;
    for (int j = -kHalfOut; j <= kHalfOut; ++j) {
      const long long idx = out_base + j;
      if (idx < 0 || idx >= virt_n) continue;
      const float ww = wo[j + kHalfOut];
      const int rp = int(idx & (kRing - 1));
      ol += virt_hist[0][rp] * ww;
      orr += virt_hist[1][rp] * ww;
    }
    out_l = ol;
    out_r = orr;
    out_phase += ratio_den;
    if (out_phase >= ratio_num) {
      out_base += out_phase / ratio_num;
      out_phase %= ratio_num;
    }
    ++host_n;
  }

  void process_internal(float in_l0, float in_r0, const VastCoeffs& c, float& out_l, float& out_r) {
    float input[2] = {in_l0, in_r0};
    ++predelay_total;
    const int pred_write = int(predelay_total & predelay_mask);
    const long long read_pos = predelay_total - c.predelay_tap;
    const int pred_read = int(read_pos & predelay_mask);
    const bool is_dest = copy_src != nullptr;
    const bool is_source = copy_dst != nullptr;
    for (int ch = 0; ch < 2; ++ch) {
      if (read_pos > predelay_start) {
        if (is_dest && !bit_test(predelay_owned, pred_read))
          input[ch] = copy_src->predelay[ch][size_t(pred_read)];
        else
          input[ch] = predelay[ch][size_t(pred_read)];
      } else {
        input[ch] = 0.0f;
      }
    }
    if (is_source && predelay_mask + 1 - c.predelay_tap <= 16 &&
        !bit_test(copy_dst->predelay_owned, pred_write)) {
      copy_dst->predelay[0][size_t(pred_write)] = predelay[0][size_t(pred_write)];
      copy_dst->predelay[1][size_t(pred_write)] = predelay[1][size_t(pred_write)];
      bit_set(copy_dst->predelay_owned, pred_write);
    }
    for (int ch = 0; ch < 2; ++ch) {
      const float arrived = ch == 0 ? in_l0 : in_r0;
      const float value = arrived == arrived ? arrived : 0.0f;
      predelay[ch][size_t(pred_write)] = value;
    }
    if (is_dest) bit_set(predelay_owned, pred_write);
    vib += oldfpd * c.drift;
    if (vib > kTwoPi) {
      vib = 0.0f;
      oldfpd = 0.4294967295f;
    }
    for (int ch = 0; ch < 2; ++ch) {
      m_line[ch][size_t(m_count)] = input[ch] * c.attenuate;
    }
    const int ring = int(m_line[0].size());
    ++m_count;
    if (m_count >= ring) m_count = 0;
    const float offsets[2] = {(math::sin(vib) + 1.0f) * c.m_offset_scale,
                              (math::sin(vib + 1.57079632679f) + 1.0f) * c.m_offset_scale};
    for (int ch = 0; ch < 2; ++ch) {
      const float delay_f = c.m_len_scale - offsets[ch];
      const int written = m_count == 0 ? ring - 1 : m_count - 1;
      const float posf = float(written) - delay_f;
      const float floorp = math::floor(posf);
      const int ib = int(floorp);
      const float frac = posf - floorp;
      auto wrap = [&](int x) {
        x %= ring;
        if (x < 0) x += ring;
        return x;
      };
      input[ch] = m_line[ch][size_t(wrap(ib))] * (1.0f - frac) + m_line[ch][size_t(wrap(ib + 1))] * frac;
      iir_a[ch] = iir_a[ch] * (1.0f - c.lowpass) + input[ch] * c.lowpass;
      input[ch] = flush_denormal(iir_a[ch]);
    }
    bez_cycle += 1.0f;
    const bool tick = bez_cycle >= c.period;
    const float past = tick ? math::min(bez_cycle - c.period, 1.0f) : 0.0f;
    float carried[2] = {};
    for (int ch = 0; ch < 2; ++ch) {
      const float part = (input[ch] + bez_in[ch]) * c.acc_coeff;
      carried[ch] = part * past;
      bez_samp[ch] += part * (1.0f - past);
      bez_in[ch] = input[ch];
    }
    if (tick) {
      bez_cycle = past;
      float stage_out[3][4][2] = {};
      for (int gi = 0; gi < 3; ++gi) {
        for (int i = 0; i < 4; ++i) {
          const int idx = gi * 4 + i;
          const int lsize = int(line[idx][0].size());
          const int wpos = count[idx] % lsize;
          if (is_source && !bit_test(copy_dst->line_owned[idx], wpos)) {
            copy_dst->line[idx][0][size_t(wpos)] = line[idx][0][size_t(wpos)];
            copy_dst->line[idx][1][size_t(wpos)] = line[idx][1][size_t(wpos)];
            bit_set(copy_dst->line_owned[idx], wpos);
          }
          if (wpos >= line_valid[idx]) {
            for (int p = line_valid[idx]; p < wpos; ++p) {
              line[idx][0][size_t(p)] = 0.0f;
              line[idx][1][size_t(p)] = 0.0f;
              if (is_dest) bit_set(line_owned[idx], p);
            }
            line_valid[idx] = wpos + 1;
          }
          for (int ch = 0; ch < 2; ++ch) {
            float value = 0.0f;
            if (gi == 0) {
              value = (bez_samp[ch] + bez_unin[ch]) + feedback[i][1 - ch] * c.feedback_gain;
            } else {
              const float v0 = stage_out[gi - 1][0][ch];
              const float v1 = stage_out[gi - 1][1][ch];
              const float v2 = stage_out[gi - 1][2][ch];
              const float v3 = stage_out[gi - 1][3][ch];
              const float self = stage_out[gi - 1][i][ch];
              value = self - ((v0 + v1 + v2 + v3) - self);
            }
            line[idx][ch][size_t(wpos)] = flush_denormal(value);
            stage_out[gi][i][ch] = value;
          }
          if (is_dest) bit_set(line_owned[idx], wpos);
        }
        for (int ch = 0; ch < 2; ++ch) bez_unin[ch] = bez_samp[ch];
        for (int i = 0; i < 4; ++i) {
          const int idx = gi * 4 + i;
          ++count[idx];
          if (count[idx] > c.delay_len[idx]) count[idx] = 0;
        }
        for (int i = 0; i < 4; ++i) {
          const int idx = gi * 4 + i;
          const int len = c.delay_len[idx];
          int pos = count[idx] > len ? count[idx] - (len + 1) : count[idx];
          for (int ch = 0; ch < 2; ++ch) {
            float value = 0.0f;
            if (pos < line_valid[idx]) {
              if (is_dest && !bit_test(line_owned[idx], pos))
                value = copy_src->line[idx][ch][size_t(pos)];
              else
                value = line[idx][ch][size_t(pos)];
            }
            stage_out[gi][i][ch] = value;
          }
        }
        if (gi == 2) {
          for (int ch = 0; ch < 2; ++ch) {
            float sum = 0.0f;
            for (int i = 0; i < 4; ++i) sum += stage_out[2][i][ch];
            for (int i = 0; i < 4; ++i) feedback[i][ch] = flush_denormal(stage_out[2][i][ch] - (sum - stage_out[2][i][ch]));
            const float out_sample = sum * 0.125f;
            bez_hist[2][ch] = bez_hist[1][ch];
            bez_hist[1][ch] = bez_hist[0][ch];
            bez_hist[0][ch] = out_sample;
            bez_samp[ch] = carried[ch];
          }
        }
      }
    }
    float wet[2] = {0.0f, 0.0f};
    const float cyc = math::min(bez_cycle * c.cycle_scale, 1.0f);
    for (int ch = 0; ch < 2; ++ch) {
      const float cl = bez_hist[2][ch];
      const float bl = bez_hist[1][ch];
      const float al = bez_hist[0][ch];
      const float cb = cl * (1.0f - cyc) + bl * cyc;
      const float ba = bl * (1.0f - cyc) + al * cyc;
      wet[ch] = (bl + cb * (1.0f - cyc) + ba * cyc) * 0.125f;
      iir_b[ch] = iir_b[ch] * (1.0f - c.lowpass) + wet[ch] * c.lowpass;
      wet[ch] = flush_denormal(iir_b[ch] * kVastWetGain);
    }
    out_l = wet[0];
    out_r = wet[1];
  }
};

struct VastPair {
  static constexpr int kCopySpanSamples = 2048;
  static constexpr int kClearSpanSamples = 96;
  VastLane active;
  VastLane fading;
  float active_size = 0.5f;
  float fading_size = 0.5f;
  bool fading_active = false;
  int fade_pos = 0;
  int fade_len = 2400;
  bool copy_pending = false;
  int copy_line = 0;
  int copy_pos = 0;
  int copy_line_limit[12] = {};
  int copy_pred_offset = 0;
  int copy_pred_count = 0;
  int copy_total_positions = 1;
  int copy_per_frame = 1;
  bool clear_pending = false;
  int clear_line = 0;
  int clear_pos = 0;
  int clear_total_words = 1;
  int clear_per_frame = 1;

  void prepare(float sr) {
    active.prepare(sr);
    fading.prepare(sr);
    int total = 0;
    for (int i = 0; i < 12; ++i) total += int(active.line[i][0].size());
    total += int(active.predelay[0].size());
    copy_total_positions = std::max(total, 1);
    copy_per_frame = 1;
    int words = int(active.predelay_owned.size());
    for (int i = 0; i < 12; ++i) words += int(active.line_owned[i].size());
    clear_total_words = std::max(words, 1);
    clear_per_frame = std::max((clear_total_words + kClearSpanSamples - 1) / kClearSpanSamples, 1);
    fade_len = math::max(int(sr * 0.05f + 0.5f), 1);
    reset_pair();
  }
  void reset_pair() {
    active.reset_lane();
    fading.reset_lane();
    copy_pending = false;
    copy_line = 0;
    copy_pos = 0;
    clear_pending = false;
    clear_line = 0;
    clear_pos = 0;
    active_size = 0.5f;
    fading_size = 0.5f;
    fading_active = false;
    fade_pos = 0;
  }
  void start_size_copy() {
    if (fading.owned_dirty) {
      fading.clear_owned();
      fading.owned_dirty = false;
    }
    fading.copy_small_from(active);
    fading.copy_src = &active;
    active.copy_dst = &fading;
    fading.owned_dirty = true;
    for (int i = 0; i < 12; ++i)
      copy_line_limit[i] = std::min(active.line_valid[i], int(active.line[i][0].size()));
    const long long max_tap = static_cast<long long>(kSourceRate * 2.0f);
    const long long latest = active.predelay_total;
    long long earliest = latest + 1 - max_tap;
    if (earliest < active.predelay_start + 1) earliest = active.predelay_start + 1;
    if (earliest <= latest) {
      copy_pred_offset = int(earliest & active.predelay_mask);
      copy_pred_count = int(latest - earliest + 1);
    } else {
      copy_pred_offset = 0;
      copy_pred_count = 0;
    }
    int total = copy_pred_count;
    for (int i = 0; i < 12; ++i) total += copy_line_limit[i];
    copy_per_frame = std::max((total + kCopySpanSamples - 1) / kCopySpanSamples, 1);
    copy_pending = true;
    copy_line = 0;
    copy_pos = 0;
  }
  void finish_copy() {
    if (!copy_pending) return;
    copy_pending = false;
    fading.copy_src = nullptr;
    active.copy_dst = nullptr;
    clear_pending = true;
    clear_line = 0;
    clear_pos = 0;
  }
  void progress_clear(int frames) {
    if (!clear_pending) return;
    const long long wanted = static_cast<long long>(clear_per_frame) * static_cast<long long>(frames);
    int budget = int(std::min<long long>(wanted, clear_total_words));
    while (budget > 0 && clear_pending) {
      if (clear_line < 12) {
        auto& bits = fading.line_owned[clear_line];
        const int n = std::min(budget, int(bits.size()) - clear_pos);
        if (n <= 0) {
          clear_pos = 0;
          ++clear_line;
          continue;
        }
        for (int k = 0; k < n; ++k) bits[size_t(clear_pos + k)] = 0ULL;
        fading.copied_or_cleared_for_test += n;
        budget -= n;
        clear_pos += n;
        if (clear_pos >= int(bits.size())) {
          clear_pos = 0;
          ++clear_line;
        }
      } else if (clear_line == 12) {
        auto& bits = fading.predelay_owned;
        const int n = std::min(budget, int(bits.size()) - clear_pos);
        if (n <= 0) {
          clear_pending = false;
          fading.owned_dirty = false;
          break;
        }
        for (int k = 0; k < n; ++k) bits[size_t(clear_pos + k)] = 0ULL;
        fading.copied_or_cleared_for_test += n;
        budget -= n;
        clear_pos += n;
        if (clear_pos >= int(bits.size())) {
          clear_pending = false;
          fading.owned_dirty = false;
        }
      } else {
        clear_pending = false;
        fading.owned_dirty = false;
      }
    }
  }
  void progress_copy(int frames) {
    if (!copy_pending) {
      if (clear_pending) progress_clear(frames);
      return;
    }
    const long long wanted = static_cast<long long>(copy_per_frame) * static_cast<long long>(frames);
    int budget = int(std::min<long long>(wanted, copy_total_positions));
    auto copy_range = [&](float* dst0, const float* src0, float* dst1, const float* src1,
                          std::vector<uint64_t>& bits, int pos, int count) {
      int done = 0;
      while (done < count) {
        const int p = pos + done;
        const int off = p & 63;
        const int seg = std::min(count - done, 64 - off);
        const int w = p >> 6;
        const uint64_t mask = (seg == 64 ? ~0ULL : ((1ULL << seg) - 1ULL) << off);
        if ((bits[size_t(w)] & mask) == 0ULL) {
          std::copy_n(src0 + p, seg, dst0 + p);
          std::copy_n(src1 + p, seg, dst1 + p);
          bits[size_t(w)] |= mask;
          fading.copied_or_cleared_for_test += 2LL * seg;
        } else {
          for (int k = 0; k < seg; ++k) {
            const int q = p + k;
            if (!VastLane::bit_test(bits, q)) {
              dst0[q] = src0[q];
              dst1[q] = src1[q];
              VastLane::bit_set(bits, q);
              fading.copied_or_cleared_for_test += 2;
            }
          }
        }
        done += seg;
      }
    };
    while (budget > 0 && copy_pending) {
      if (copy_line < 12) {
        const int cap = copy_line_limit[copy_line];
        if (copy_pos >= cap) {
          copy_pos = 0;
          ++copy_line;
          continue;
        }
        const int n = std::min(budget, cap - copy_pos);
        auto& bits = fading.line_owned[copy_line];
        copy_range(fading.line[copy_line][0].data(), active.line[copy_line][0].data(),
                   fading.line[copy_line][1].data(), active.line[copy_line][1].data(), bits, copy_pos, n);
        budget -= n;
        copy_pos += n;
        if (copy_pos >= cap) {
          copy_pos = 0;
          ++copy_line;
        }
      } else if (copy_line == 12) {
        const int cap = copy_pred_count;
        if (copy_pos >= cap) {
          finish_copy();
          break;
        }
        const int n = std::min(budget, cap - copy_pos);
        const int ring_cap = int(fading.predelay[0].size());
        const int first_pos = (copy_pred_offset + copy_pos) & (ring_cap - 1);
        const int first_n = std::min(n, ring_cap - first_pos);
        auto& bits = fading.predelay_owned;
        copy_range(fading.predelay[0].data(), active.predelay[0].data(),
                   fading.predelay[1].data(), active.predelay[1].data(), bits, first_pos, first_n);
        if (n > first_n)
          copy_range(fading.predelay[0].data(), active.predelay[0].data(),
                     fading.predelay[1].data(), active.predelay[1].data(), bits, 0, n - first_n);
        budget -= n;
        copy_pos += n;
        if (copy_pos >= cap) finish_copy();
      } else {
        finish_copy();
      }
    }
  }
  void complete_copy() {
    while (copy_pending) progress_copy(kCopySpanSamples * 2);
    while (clear_pending) progress_clear(kClearSpanSamples * 2);
  }
  float predelay_sample_for_test(int which, int ch, int pos) const {
    const VastLane& lane = which == 0 ? active : fading;
    return lane.predelay[ch][size_t(pos)];
  }
  void set_predelay_sample_for_test(int which, int ch, int pos, float value) {
    VastLane& lane = which == 0 ? active : fading;
    lane.predelay[ch][size_t(pos)] = value;
  }
  size_t memory_bytes() const { return active.memory_bytes() + fading.memory_bytes(); }
};

struct LaneCaches {
  SpaceCoeffs space;
  VastCoeffs vast_active;
  VastCoeffs vast_fading;
  FrameParams fp;
  float active_size = 0.5f;
  float fading_size = 0.5f;
  bool valid = false;
};

struct ReverbLaneState {
  SpaceLane space;
  VastPair vast;
  LaneCaches cache;
  int model_cur = 0;
  int model_from = -1;
  int model_to = -1;
  int model_fade_pos = 0;
  int model_fade_len = 2400;
  float sample_rate = 48000.0f;

  void prepare(float sr) {
    sample_rate = sr;
    space.prepare(sr);
    vast.prepare(sr);
    model_fade_len = math::max(int(sr * 0.05f + 0.5f), 1);
    reset_lane();
  }
  void reset_lane() {
    space.reset_lane();
    vast.reset_pair();
    cache.valid = false;
    model_cur = -1;
    model_from = -1;
    model_to = -1;
    model_fade_pos = 0;
  }
  void set_elapsed_for_test(long long host_frames) {
    space.set_elapsed_for_test(host_frames, sample_rate);
    vast.active.set_elapsed_for_test(host_frames, sample_rate);
    vast.fading.set_elapsed_for_test(host_frames, sample_rate);
  }
  size_t memory_bytes() const { return space.memory_bytes() + vast.memory_bytes(); }
};

template <class T>
inline constexpr int kUsedLanes = std::is_same_v<T, f4> ? 4 : 1;

template <class T>
struct ReverbState {
  ReverbLaneState lanes[4];
  float sample_rate = 48000.0f;
  int max_silent = 0;

  void prepare_state(float sr) {
    sample_rate = sr;
    for (int l = 0; l < kUsedLanes<T>; ++l) lanes[l].prepare(sr);
    const float pred = sr * 2.0f;
    const float ratio = sr / kRefRate;
    const float overall_ref = kRefRate / kSourceRate;
    const float steps_ref = math::floor(overall_ref / 0.05f);
    const float period_max = (steps_ref + 1.0f) * ratio;
    const float vast_total = pred + 31434.0f * 1.87f * overall_ref * period_max;
    max_silent = int(vast_total + sr * 0.05f) + 8192;
  }
  void reset_lanes(pmo::dsp::LaneMask<T> mask) {
    if constexpr (std::is_same_v<T, f4>) {
      for (int l = 0; l < 4; ++l)
        if (mask[l]) lanes[l].reset_lane();
    } else if (mask) {
      lanes[0].reset_lane();
    }
  }
  void set_elapsed_for_test(long long host_frames) {
    for (int l = 0; l < kUsedLanes<T>; ++l) lanes[l].set_elapsed_for_test(host_frames);
  }
  size_t memory_bytes() const {
    size_t bytes = 0;
    for (const auto& lane : lanes) bytes += lane.memory_bytes();
    return bytes;
  }
};

using pmo::dsp::LaneMask;
inline float lane_of(float v, int) { return v; }
inline float lane_of(f4 v, int lane) { return v[lane]; }

struct ReverbInfo {
  enum In { kInL, kInR };
  enum Param { kModel, kSize, kDecay, kDiffusion, kBuildup, kDamping, kModulation, kPredelay, kWidth, kMix };
  enum Out { kOutL, kOutR };
  static constexpr PortInfo inlets[] = {{"left", "Left"}, {"right", "Right", kInL}};
  static constexpr PortInfo outlets[] = {{"left", "Left"}, {"right", "Right"}};
  static constexpr const char* model_options[] = {"Space", "Vast"};
  static constexpr ParamInfo params[] = {
      {"model", "Model", 0.0f, 1.0f, 0.0f, Unit::Choice, model_options},
      {"size", "Size", 0.0f, 1.0f, 0.5f, Unit::Plain},
      {"decay", "Decay", 0.1f, 60.0f, 2.0f, Unit::Seconds, {}, Curve::logarithmic()},
      {"diffusion", "Diffusion", 0.0f, 1.0f, 1.0f, Unit::Plain},
      {"buildup", "Buildup", 0.0f, 1.0f, 1.0f, Unit::Plain},
      {"damping", "Damping", 0.0f, 1.0f, 0.2f, Unit::Plain},
      {"modulation", "Modulation", 0.0f, 1.0f, 0.5f, Unit::Plain},
      {"predelay", "Pre-delay", 0.0f, 2.0f, 0.0f, Unit::Seconds, {}, Curve::middle(0.05f)},
      {"width", "Width", 0.0f, 1.0f, 1.0f, Unit::Plain},
      {"mix", "Mix", 0.0f, 1.0f, 0.5f, Unit::Plain}};
};

template <bool kCrossfade = true, class Io>
inline void process_reverb(const Io& io, ReverbState<std::remove_pointer_t<decltype(io.out(0))>>& state) {
  using T = std::remove_pointer_t<decltype(io.out(0))>;
  const T* in_l_arr = io.in(ReverbInfo::kInL);
  const T* in_r_arr = io.in(ReverbInfo::kInR);
  const T* model_arr = io.param(ReverbInfo::kModel);
  const T* size_arr = io.param(ReverbInfo::kSize);
  const T* decay_arr = io.param(ReverbInfo::kDecay);
  const T* diffusion_arr = io.param(ReverbInfo::kDiffusion);
  const T* buildup_arr = io.param(ReverbInfo::kBuildup);
  const T* damping_arr = io.param(ReverbInfo::kDamping);
  const T* modulation_arr = io.param(ReverbInfo::kModulation);
  const T* predelay_arr = io.param(ReverbInfo::kPredelay);
  const T* width_arr = io.param(ReverbInfo::kWidth);
  const T* mix_arr = io.param(ReverbInfo::kMix);
  T* out_l_arr = io.out(ReverbInfo::kOutL);
  T* out_r_arr = io.out(ReverbInfo::kOutR);
  const float sr = state.sample_rate;
  const int pred_cap_space = state.lanes[0].space.predelay.empty() ? 2 : int(state.lanes[0].space.predelay.size());
  (void)pred_cap_space;
  for (int i = 0; i < io.frames; ++i) {
    float out_lv[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    float out_rv[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    for (int l = 0; l < kUsedLanes<T>; ++l) {
      ReverbLaneState& lane = state.lanes[l];
      FrameParams fp;
      fp.model = lane_of(model_arr[i], l);
      fp.size = lane_of(size_arr[i], l);
      fp.decay = lane_of(decay_arr[i], l);
      fp.diffusion = lane_of(diffusion_arr[i], l);
      fp.buildup = lane_of(buildup_arr[i], l);
      fp.damping = lane_of(damping_arr[i], l);
      fp.modulation = lane_of(modulation_arr[i], l);
      fp.predelay = lane_of(predelay_arr[i], l);
      fp.width = lane_of(width_arr[i], l);
      fp.mix = lane_of(mix_arr[i], l);
      const float in_l = lane_of(in_l_arr[i], l);
      const float in_r = lane_of(in_r_arr[i], l);
      const int model_now = clamp_int(int(fp.model + 0.5f), 0, 1);
      if (lane.model_from < 0) {
        if (lane.model_cur < 0) {
          lane.model_cur = model_now;
          if (model_now == 1) {
            lane.vast.active_size = fp.size;
            lane.vast.fading_size = fp.size;
            lane.vast.fading_active = false;
            lane.vast.fade_pos = 0;
          }
        } else if (model_now != lane.model_cur) {
          lane.model_from = lane.model_cur;
          lane.model_to = model_now;
          lane.model_fade_pos = 0;
          if (model_now == 0) {
            lane.space.reset_lane();
          } else {
            lane.vast.reset_pair();
            lane.vast.active_size = fp.size;
            lane.vast.fading_size = fp.size;
          }
        }
      } else if (model_now == lane.model_from) {
        std::swap(lane.model_from, lane.model_to);
        lane.model_fade_pos = lane.model_fade_len - lane.model_fade_pos;
      }
      const bool vast_involved = lane.model_from < 0 ? (lane.model_cur == 1)
                                                     : (lane.model_from == 1 || lane.model_to == 1);
      if (vast_involved) {
        if constexpr (!kCrossfade) {
          lane.vast.active_size = fp.size;
          lane.vast.fading_size = fp.size;
          lane.vast.fading_active = false;
          lane.vast.fade_pos = 0;
        } else if (lane.vast.fading_active) {
          lane.vast.fading_size = fp.size;
        } else if (math::abs(fp.size - lane.vast.active_size) > 0.002f) {
          lane.vast.start_size_copy();
          lane.vast.fading_active = true;
          lane.vast.fade_pos = 0;
          lane.vast.fading_size = fp.size;
        }
      }
      const float fading_size_eff = lane.vast.fading_active ? lane.vast.fading_size : lane.vast.active_size;
      SpaceCoeffs sc;
      VastCoeffs vc_active;
      VastCoeffs vc_fading;
      if (lane.cache.valid && fp == lane.cache.fp && lane.vast.active_size == lane.cache.active_size &&
          fading_size_eff == lane.cache.fading_size) {
        sc = lane.cache.space;
        vc_active = lane.cache.vast_active;
        vc_fading = lane.cache.vast_fading;
      } else {
        const int pred_cap = lane.space.predelay.empty() ? 2 : int(lane.space.predelay.size());
        sc = make_space_coeffs(fp, sr, pred_cap);
        FrameParams fp_active = fp;
        fp_active.size = lane.vast.active_size;
        vc_active = make_vast_coeffs(fp_active, sr, pred_cap);
        FrameParams fp_fading = fp;
        fp_fading.size = fading_size_eff;
        vc_fading = make_vast_coeffs(fp_fading, sr, pred_cap);
        lane.cache.space = sc;
        lane.cache.vast_active = vc_active;
        lane.cache.vast_fading = vc_fading;
        lane.cache.fp = fp;
        lane.cache.active_size = lane.vast.active_size;
        lane.cache.fading_size = fading_size_eff;
        lane.cache.valid = true;
      }
      float wet_space_l = 0.0f, wet_space_r = 0.0f;
      float wet_vast_l = 0.0f, wet_vast_r = 0.0f;
      const bool need_space = lane.model_from < 0 ? (lane.model_cur == 0) : (lane.model_from == 0 || lane.model_to == 0);
      if (need_space) {
        lane.space.process_sample((in_l + in_r) * 0.5f, sc, wet_space_l, wet_space_r);
        wet_space_l *= kSpaceWetGain;
        wet_space_r *= kSpaceWetGain;
      }
      if (vast_involved) {
        float va_l = 0.0f, va_r = 0.0f;
        lane.vast.active.process_sample(in_l, in_r, vc_active, va_l, va_r);
        wet_vast_l = va_l;
        wet_vast_r = va_r;
        if (lane.vast.fading_active) {
          float vf_l = 0.0f, vf_r = 0.0f;
          lane.vast.fading.process_sample(in_l, in_r, vc_fading, vf_l, vf_r);
          const float alpha = smoothstep01(float(lane.vast.fade_pos) / float(lane.vast.fade_len));
          wet_vast_l = va_l * (1.0f - alpha) + vf_l * alpha;
          wet_vast_r = va_r * (1.0f - alpha) + vf_r * alpha;
          ++lane.vast.fade_pos;
          if (lane.vast.fade_pos >= lane.vast.fade_len) {
            if (lane.vast.copy_pending || lane.vast.clear_pending) lane.vast.complete_copy();
            std::swap(lane.vast.active, lane.vast.fading);
            lane.vast.active_size = lane.vast.fading_size;
            lane.vast.fading_active = false;
          }
        }
      }
      float wet_l = 0.0f, wet_r = 0.0f;
      if (lane.model_from < 0) {
        if (lane.model_cur == 0) {
          wet_l = wet_space_l;
          wet_r = wet_space_r;
        } else {
          wet_l = wet_vast_l;
          wet_r = wet_vast_r;
        }
      } else {
        const float alpha = smoothstep01(float(lane.model_fade_pos) / float(lane.model_fade_len));
        const float from_l = lane.model_from == 0 ? wet_space_l : wet_vast_l;
        const float from_r = lane.model_from == 0 ? wet_space_r : wet_vast_r;
        const float to_l = lane.model_to == 0 ? wet_space_l : wet_vast_l;
        const float to_r = lane.model_to == 0 ? wet_space_r : wet_vast_r;
        wet_l = from_l * (1.0f - alpha) + to_l * alpha;
        wet_r = from_r * (1.0f - alpha) + to_r * alpha;
        ++lane.model_fade_pos;
        if (lane.model_fade_pos >= lane.model_fade_len) {
          lane.model_cur = lane.model_to;
          lane.model_from = -1;
          lane.model_to = -1;
          lane.model_fade_pos = 0;
        }
      }
      const float mid = (wet_l + wet_r) * 0.5f;
      const float side = (wet_l - wet_r) * 0.5f;
      const float wet_l2 = mid + side * fp.width;
      const float wet_r2 = mid - side * fp.width;
      out_lv[l] = flush_denormal(in_l * (1.0f - fp.mix) + wet_l2 * fp.mix);
      out_rv[l] = flush_denormal(in_r * (1.0f - fp.mix) + wet_r2 * fp.mix);
    }
    if constexpr (std::is_same_v<T, f4>) {
      out_l_arr[i] = f4(out_lv[0], out_lv[1], out_lv[2], out_lv[3]);
      out_r_arr[i] = f4(out_rv[0], out_rv[1], out_rv[2], out_rv[3]);
    } else {
      out_l_arr[i] = out_lv[0];
      out_r_arr[i] = out_rv[0];
    }
  }
  for (int l = 0; l < kUsedLanes<T>; ++l) state.lanes[l].vast.progress_copy(io.frames);
}

struct ReverbScalar : ReverbInfo {
  static constexpr ModuleInfo info = {"reverb", "Reverb", inlets, outlets, params, "Effects", "Space or Vast."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset() { state_.reset_lanes(true); }
  void process(const pmo::LaneIo& io) { process_reverb(io, state_); }
  int max_silent_frames() const { return state_.max_silent; }
  size_t memory_bytes() const { return state_.memory_bytes(); }

 private:
  ReverbState<float> state_;
};

struct Reverb : ReverbInfo {
  static constexpr ModuleInfo info = {"reverb", "Reverb", inlets, outlets, params, "Effects", "Space or Vast."};
  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset(m4 lanes) { state_.reset_lanes(lanes); }
  void process(const pmo::GroupIo& io) { process_reverb(io, state_); }
  int max_silent_frames() const { return state_.max_silent; }
  size_t memory_bytes() const { return state_.memory_bytes(); }

 private:
  ReverbState<f4> state_;
};

}
