// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "mip_tables.h"

#include <pmo/dsp/halfband.h>

namespace pmo::wavetable {

PMO_WT_HOT void update_phase_pair(double* read_ds, float* rfs, double* phase, int v,
                                  simde__m128d p, simde__m128d read, simde__m128d incv) {
  const simde__m128d zero = simde_mm_setzero_pd();
  const simde__m128d one = simde_mm_set1_pd(1.0);
  const simde__m128d rd = simde_mm_sub_pd(read, floor_pd2(read));
  const simde__m128d rvalid =
      simde_mm_and_pd(simde_mm_cmpge_pd(rd, zero), simde_mm_cmplt_pd(rd, one));
  simde_mm_storeu_pd(&read_ds[v], read);
  alignas(16) float rf_tmp[4];
  simde_mm_store_ps(rf_tmp, simde_mm_cvtpd_ps(simde_mm_and_pd(rd, rvalid)));
  rfs[v] = rf_tmp[0];
  rfs[v + 1] = rf_tmp[1];
  const simde__m128d raw = simde_mm_add_pd(p, incv);
  const simde__m128d np = simde_mm_sub_pd(raw, floor_pd2(raw));
  const simde__m128d nvalid =
      simde_mm_and_pd(simde_mm_cmpge_pd(np, zero), simde_mm_cmplt_pd(np, one));
  simde_mm_storeu_pd(&phase[v], simde_mm_and_pd(np, nvalid));
}

PMO_WT_HOT float phase_to_out(double phase) {
  const float p = float(phase);
  return p >= 1.0f ? 0.0f : p;
}

inline constexpr float kInvSqrtUnison[7] = {1.0f,
                                            0.7071067811865476f,
                                            0.5773502691896258f,
                                            0.5f,
                                            0.4472135954999579f,
                                            0.4082482904638631f,
                                            0.3779644730092272f};

#if defined(PMO_WT_HAS_AVX2)
struct alignas(32) Squeeze7AvxState {
  alignas(32) float prev_read[8] = {};
  alignas(32) float peak_slope[8] = {};
  alignas(32) float have_prev[8] = {};
  alignas(32) float hold_left[8] = {};
};
#endif

inline f4 f4_set_lane(f4 dst, int lane, float v) {
  alignas(16) float t[4];
  dst.store(t);
  t[lane] = v;
  return f4::load(t);
}

inline f4 f4_copy_lane(f4 dst, int to, f4 src, int from) {
  alignas(16) float s[4];
  src.store(s);
  return f4_set_lane(dst, to, s[from]);
}

struct HalfbandVec {
  f4 ax1[6];
  f4 ay1[6];
  f4 bx1[6];
  f4 by1[6];
  f4 prev_b;

  void reset() {
    for (int i = 0; i < 6; ++i) {
      ax1[i] = f4(0.0f);
      ay1[i] = f4(0.0f);
      bx1[i] = f4(0.0f);
      by1[i] = f4(0.0f);
    }
    prev_b = f4(0.0f);
  }
  f4 process(f4 first, f4 second) {
    const f4 yb = prev_b;
    f4 xa = first;
    f4 xb = second;
    f4 ya;
    f4 y;
    ya = ax1[0] + (xa - ay1[0]) * f4(pmo::dsp::halfband_detail::kA[0]);
    ax1[0] = xa;
    ay1[0] = ya;
    xa = ya;
    y = bx1[0] + (xb - by1[0]) * f4(pmo::dsp::halfband_detail::kB[0]);
    bx1[0] = xb;
    by1[0] = y;
    xb = y;
    ya = ax1[1] + (xa - ay1[1]) * f4(pmo::dsp::halfband_detail::kA[1]);
    ax1[1] = xa;
    ay1[1] = ya;
    xa = ya;
    y = bx1[1] + (xb - by1[1]) * f4(pmo::dsp::halfband_detail::kB[1]);
    bx1[1] = xb;
    by1[1] = y;
    xb = y;
    ya = ax1[2] + (xa - ay1[2]) * f4(pmo::dsp::halfband_detail::kA[2]);
    ax1[2] = xa;
    ay1[2] = ya;
    xa = ya;
    y = bx1[2] + (xb - by1[2]) * f4(pmo::dsp::halfband_detail::kB[2]);
    bx1[2] = xb;
    by1[2] = y;
    xb = y;
    ya = ax1[3] + (xa - ay1[3]) * f4(pmo::dsp::halfband_detail::kA[3]);
    ax1[3] = xa;
    ay1[3] = ya;
    xa = ya;
    y = bx1[3] + (xb - by1[3]) * f4(pmo::dsp::halfband_detail::kB[3]);
    bx1[3] = xb;
    by1[3] = y;
    xb = y;
    ya = ax1[4] + (xa - ay1[4]) * f4(pmo::dsp::halfband_detail::kA[4]);
    ax1[4] = xa;
    ay1[4] = ya;
    xa = ya;
    y = bx1[4] + (xb - by1[4]) * f4(pmo::dsp::halfband_detail::kB[4]);
    bx1[4] = xb;
    by1[4] = y;
    xb = y;
    ya = ax1[5] + (xa - ay1[5]) * f4(pmo::dsp::halfband_detail::kA[5]);
    ax1[5] = xa;
    ay1[5] = ya;
    xa = ya;
    y = bx1[5] + (xb - by1[5]) * f4(pmo::dsp::halfband_detail::kB[5]);
    bx1[5] = xb;
    by1[5] = y;
    prev_b = y;
    return (xa + yb) * f4(0.5f);
  }
  void copy_lane_from(const HalfbandVec& src, int from, int to) {
    for (int i = 0; i < 6; ++i) {
      ax1[i] = f4_copy_lane(ax1[i], to, src.ax1[i], from);
      ay1[i] = f4_copy_lane(ay1[i], to, src.ay1[i], from);
      bx1[i] = f4_copy_lane(bx1[i], to, src.bx1[i], from);
      by1[i] = f4_copy_lane(by1[i], to, src.by1[i], from);
    }
    prev_b = f4_copy_lane(prev_b, to, src.prev_b, from);
  }
};

struct WavetableState {
  static constexpr int kVoices = 7;
  double phase[8] = {};
  f4 prev_read[2];
  f4 peak_slope[2];
  f4 have_prev[2];
  f4 hold_left[2];
  GateReader gate;
  HalfbandVec down[4][2];
  f4 lp_s1[2][6];
  f4 lp_s2[2][6];
  float lp_b0[6] = {};
  float lp_b1[6] = {};
  float lp_b2[6] = {};
  float lp_a1[6] = {};
  float lp_a2[6] = {};
  bool path_warp = false;
  bool have_out = false;
  bool fade_old_warp = false;
  int fade_left = 0;
  float fade_old_amount = 0.0f;
  float last_warp_amount = 0.0f;
  bool clear_filters = false;
  bool per_copy_filters = false;
  bool fresh = true;
  int prev_unison = 0;
  int hold_frames = 0;
  float sample_rate = 0.0f;
  float release = 0.0f;
#if defined(PMO_WT_HAS_AVX2)
  Squeeze7AvxState avx;
  bool avx_active = false;

  void sync_f4_to_avx() {
    for (int g = 0; g < 2; ++g) {
      alignas(16) float t[4];
      prev_read[g].store(t);
      for (int l = 0; l < 4; ++l) avx.prev_read[g * 4 + l] = t[l];
      peak_slope[g].store(t);
      for (int l = 0; l < 4; ++l) avx.peak_slope[g * 4 + l] = t[l];
      have_prev[g].store(t);
      for (int l = 0; l < 4; ++l) avx.have_prev[g * 4 + l] = t[l];
      hold_left[g].store(t);
      for (int l = 0; l < 4; ++l) avx.hold_left[g * 4 + l] = t[l];
    }
  }

  void sync_avx_to_f4() {
    for (int g = 0; g < 2; ++g) {
      alignas(16) float t[4];
      for (int l = 0; l < 4; ++l) t[l] = avx.prev_read[g * 4 + l];
      prev_read[g] = f4::load(t);
      for (int l = 0; l < 4; ++l) t[l] = avx.peak_slope[g * 4 + l];
      peak_slope[g] = f4::load(t);
      for (int l = 0; l < 4; ++l) t[l] = avx.have_prev[g * 4 + l];
      have_prev[g] = f4::load(t);
      for (int l = 0; l < 4; ++l) t[l] = avx.hold_left[g * 4 + l];
      hold_left[g] = f4::load(t);
    }
  }
#endif

  void enter_per_copy_filters(int prev_n_uni) {
    if (per_copy_filters) return;
    if (prev_n_uni > 1) {
      const float inv = 1.0f / float(prev_n_uni);
      auto scale_lane0 = [&](f4 v) {
        alignas(16) float t[4];
        v.store(t);
        t[0] *= inv;
        return f4::load(t);
      };
      for (int s = 0; s < 4; ++s) {
        for (int i = 0; i < 6; ++i) {
          down[s][0].ax1[i] = scale_lane0(down[s][0].ax1[i]);
          down[s][0].ay1[i] = scale_lane0(down[s][0].ay1[i]);
          down[s][0].bx1[i] = scale_lane0(down[s][0].bx1[i]);
          down[s][0].by1[i] = scale_lane0(down[s][0].by1[i]);
        }
        down[s][0].prev_b = scale_lane0(down[s][0].prev_b);
      }
      for (int s = 0; s < 4; ++s) {
        lp_s1[0][s] = scale_lane0(lp_s1[0][s]);
        lp_s2[0][s] = scale_lane0(lp_s2[0][s]);
      }
      for (int v = 1; v < prev_n_uni; ++v) {
        const int g1 = v / 4;
        const int l1 = v % 4;
        for (int s = 0; s < 4; ++s) down[s][g1].copy_lane_from(down[s][0], 0, l1);
        for (int s = 0; s < 4; ++s) {
          lp_s1[g1][s] = f4_copy_lane(lp_s1[g1][s], l1, lp_s1[0][s], 0);
          lp_s2[g1][s] = f4_copy_lane(lp_s2[g1][s], l1, lp_s2[0][s], 0);
        }
      }
    }
    per_copy_filters = true;
  }

  f4 lowpass_vec(int g, f4 x) {
    for (int s = 0; s < 4; ++s) {
      const f4 y = f4(lp_b0[s]) * x + lp_s1[g][s];
      lp_s1[g][s] = f4(lp_b1[s]) * x - f4(lp_a1[s]) * y + lp_s2[g][s];
      lp_s2[g][s] = f4(lp_b2[s]) * x - f4(lp_a2[s]) * y;
      x = y;
    }
    return x;
  }
  void copy_voice(int from, int to) {
    const int g0 = from / 4;
    const int l0 = from % 4;
    const int g1 = to / 4;
    const int l1 = to % 4;
    phase[to] = phase[from];
    prev_read[g1] = f4_copy_lane(prev_read[g1], l1, prev_read[g0], l0);
    peak_slope[g1] = f4_copy_lane(peak_slope[g1], l1, peak_slope[g0], l0);
    have_prev[g1] = f4_copy_lane(have_prev[g1], l1, have_prev[g0], l0);
    hold_left[g1] = f4_copy_lane(hold_left[g1], l1, hold_left[g0], l0);
    for (int s = 0; s < 4; ++s) down[s][g1].copy_lane_from(down[s][g0], l0, l1);
    for (int s = 0; s < 6; ++s) {
      lp_s1[g1][s] = f4_copy_lane(lp_s1[g1][s], l1, lp_s1[g0][s], l0);
      lp_s2[g1][s] = f4_copy_lane(lp_s2[g1][s], l1, lp_s2[g0][s], l0);
    }
  }
  void prepare_state(float sr) {
    sample_rate = sr > 0.0f ? sr : 48000.0f;
    hold_frames = int(sample_rate * 0.002f);
    if (hold_frames < 1) hold_frames = 1;
    release = 1.0f - math::exp2(-1.0f / (0.00025f * 0.6931471805599453f * sample_rate));
    const float fc = math::min(20000.0f, 0.45f * sample_rate);
    const float k = math::tan_pi(fc / sample_rate);
    const float kk = k * k;
    const float qs[4] = {2.56291545f, 0.89997622f, 0.60134489f, 0.50979558f};
    for (int s = 0; s < 4; ++s) {
      const float norm = 1.0f / (1.0f + k / qs[s] + kk);
      lp_b0[s] = kk * norm;
      lp_b1[s] = 2.0f * lp_b0[s];
      lp_b2[s] = lp_b0[s];
      lp_a1[s] = 2.0f * (kk - 1.0f) * norm;
      lp_a2[s] = (1.0f - k / qs[s] + kk) * norm;
    }
    reset_all();
  }
  void reset_all() {
    for (int v = 0; v < 8; ++v) phase[v] = 0.0;
    for (int g = 0; g < 2; ++g) {
      prev_read[g] = f4(0.0f);
      peak_slope[g] = f4(0.0f);
      have_prev[g] = f4(0.0f);
      hold_left[g] = f4(0.0f);
      for (int s = 0; s < 4; ++s) down[s][g].reset();
      for (int s = 0; s < 6; ++s) {
        lp_s1[g][s] = f4(0.0f);
        lp_s2[g][s] = f4(0.0f);
      }
    }
    gate.reset();
    path_warp = false;
    have_out = false;
    fade_old_warp = false;
    fade_left = 0;
    fade_old_amount = 0.0f;
    last_warp_amount = 0.0f;
    clear_filters = false;
    per_copy_filters = false;
    fresh = true;
#if defined(PMO_WT_HAS_AVX2)
    avx = Squeeze7AvxState{};
    avx_active = false;
#endif
  }
};

inline constexpr int kPathFadeFrames = 256;

}
