// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "mip_tables.h"
#include "phase_warp.h"
#include "scalar_oscillator.h"
#include "table_read.h"
#include "unison.h"

#include <array>

namespace pmo::wavetable {

struct Wavetable : WavetableInfo {
  static constexpr ModuleInfo info = {"wavetable", "Wavetable", inlets, outlets, params, "Oscillators", "Wavetables with Warp; factory tables and user .wav / .wt import.", true};

  static std::shared_ptr<const WavetableData> load(const pmo::Json& data, const pmo::Setup& setup) {
    return WavetableScalar::load(data, setup);
  }

  void prepare(const pmo::Setup& setup) {
    for (WavetableScalar& lane : lanes_) lane.prepare(setup);
  }

  void reset(m4 lanes) {
    for (int l = 0; l < 4; ++l)
      if (lanes[l]) lanes_[size_t(l)].reset();
  }

  void process(const GroupIo& io) {
    if (try_unison1_warp(io)) return;
    if (try_group_warp(io)) return;
    fallback(io);
  }

 private:
  static float lane0_of(const f4& v) {
    alignas(16) float t[4];
    v.store(t);
    return t[0];
  }

  static f4 set_lane0(f4 v, float x) {
    alignas(16) float t[4];
    v.store(t);
    t[0] = x;
    return f4::load(t);
  }

  bool try_unison1_warp(const GroupIo& io) {
    const WavetableData* data = io.data<WavetableData>();
    const int frames = io.frames;
    if (!data || data->frames < 1 || frames < 1 || frames > kMaxFrames) return false;
    const int model = int(io.value(kWarpModel)[0] + 0.5f);
    if (model < 1 || model > 5) return false;
    const f4 model_f = io.value(kWarpModel);
    alignas(16) float model_l[4];
    model_f.store(model_l);
    for (int l = 0; l < 4; ++l)
      if (int(model_l[l] + 0.5f) != model) return false;
    const f4 quality_f = io.value(kQuality);
    alignas(16) float quality_l[4];
    quality_f.store(quality_l);
    for (int l = 0; l < 4; ++l)
      if (quality_l[l] > 0.5f) return false;
    const f4* unison_p = io.param(kUnison);
    for (int i = 0; i < frames; ++i) {
      alignas(16) float unison_l[4];
      unison_p[i].store(unison_l);
      for (int l = 0; l < 4; ++l) {
        if (unison_l[l] != 1.0f) return false;
      }
    }
    const LaneBits fresh = io.fresh();
    for (int l = 0; l < 4; ++l) {
      WavetableState& st = lanes_[size_t(l)].state();
      if (st.fresh || !st.have_out || !st.path_warp || st.fade_left != 0 || st.clear_filters ||
          st.per_copy_filters)
        return false;
#if defined(PMO_WT_HAS_AVX2)
      if (st.avx_active) return false;
#endif
      if (st.prev_unison != 1) return false;
    }
    const bool pitch_connected = io.connected(kPitch);
    const bool fm_connected = io.connected(kFm);
    const LaneBits coarse_steady = io.steady_lanes(kCoarse);
    const LaneBits fine_steady = io.steady_lanes(kFine);
    const f4* coarse_p = io.param(kCoarse);
    const f4* fine_p = io.param(kFine);
    const f4* pitch_p = io.in(kPitch);
    const f4* fm_p = io.in(kFm);
    const f4* frame_p = io.param(kFrame);
    const f4* warp_p = io.param(kWarpAmount);
    const float sr = lanes_[0].state().sample_rate;
    f4 block_inc(0.0f);
    m4 block_pitch_mask(false, false, false, false);
    {
      const f4 note = io.value(kCoarse) + io.value(kFine);
      block_inc = math::note_to_freq(note) / f4(sr);
      alignas(16) bool bp[4];
      for (int l = 0; l < 4; ++l) {
        const bool lane_fresh = ((fresh >> l) & 1u) != 0;
        const bool cs = !lane_fresh && ((coarse_steady >> l) & 1u) != 0;
        const bool fs = !lane_fresh && ((fine_steady >> l) & 1u) != 0;
        bp[l] = !pitch_connected && cs && fs;
      }
      block_pitch_mask = m4(bp[0], bp[1], bp[2], bp[3]);
    }
    for (int i = 0; i < frames; ++i) {
      f4 inc_base = math::note_to_freq(coarse_p[i] + fine_p[i] + pitch_p[i]) / f4(sr);
      inc_base = select(block_pitch_mask, block_inc, inc_base);
      const f4 warp = warp_p[i];
      alignas(16) float base_l[4], warp_l[4];
      inc_base.store(base_l);
      warp.store(warp_l);
      for (int l = 0; l < 4; ++l)
        if (!(warp_l[l] > 0.0f) || !(base_l[l] < 0.06f)) return false;
      f4 inc = inc_base;
      if (fm_connected) inc = inc * (f4(1.0f) + fm_p[i]);
      inc_buf_[i] = inc;
    }
    process_unison1_warp(io, *data, model, frame_p, warp_p, fm_connected);
    return true;
  }

  void process_unison1_warp(const GroupIo& io, const WavetableData& data, int model,
                            const f4* frame_p, const f4* warp_p, bool fm_connected) {
    (void)fm_connected;
    const int frames = io.frames;
    const float frame_max = float(data.frames - 1);
    WavetableState gs;
    for (int s = 0; s < 6; ++s) {
      gs.lp_b0[s] = lanes_[0].state().lp_b0[s];
      gs.lp_b1[s] = lanes_[0].state().lp_b1[s];
      gs.lp_b2[s] = lanes_[0].state().lp_b2[s];
      gs.lp_a1[s] = lanes_[0].state().lp_a1[s];
      gs.lp_a2[s] = lanes_[0].state().lp_a2[s];
    }
    {
      auto pack_down = [&](auto get) {
        alignas(16) float t[4];
        for (int l = 0; l < 4; ++l) t[l] = get(lanes_[size_t(l)].state());
        return f4::load(t);
      };
      for (int s = 0; s < 4; ++s) {
        for (int i = 0; i < 6; ++i) {
          gs.down[s][0].ax1[i] = pack_down([&](const WavetableState& st) { return lane0_of(st.down[s][0].ax1[i]); });
          gs.down[s][0].ay1[i] = pack_down([&](const WavetableState& st) { return lane0_of(st.down[s][0].ay1[i]); });
          gs.down[s][0].bx1[i] = pack_down([&](const WavetableState& st) { return lane0_of(st.down[s][0].bx1[i]); });
          gs.down[s][0].by1[i] = pack_down([&](const WavetableState& st) { return lane0_of(st.down[s][0].by1[i]); });
        }
        gs.down[s][0].prev_b = pack_down([&](const WavetableState& st) { return lane0_of(st.down[s][0].prev_b); });
      }
      for (int i = 0; i < 6; ++i) {
        gs.lp_s1[0][i] = pack_down([&](const WavetableState& st) { return lane0_of(st.lp_s1[0][i]); });
        gs.lp_s2[0][i] = pack_down([&](const WavetableState& st) { return lane0_of(st.lp_s2[0][i]); });
      }
    }
    double phase[4] = {lanes_[0].state().phase[0], lanes_[1].state().phase[0],
                       lanes_[2].state().phase[0], lanes_[3].state().phase[0]};
    alignas(16) float gate_l[4];
    for (int l = 0; l < 4; ++l) gate_l[l] = lanes_[size_t(l)].state().gate.high() ? 1.0f : 0.0f;
    m4 gate_high(gate_l[0] > 0.5f, gate_l[1] > 0.5f, gate_l[2] > 0.5f, gate_l[3] > 0.5f);
    const f4* reset_p = io.in(kReset);
    const f4* phase_p = io.in(kPhaseIn);
    const f4* pm_p = io.in(kPm);
    const bool phase_connected = io.connected(kPhaseIn);
    m4 any_rise(false, false, false, false);
    f4* out = io.out(kOut);
    f4* phase_out = io.out(kPhase);
    for (int i = 0; i < frames; ++i) {
      alignas(16) float reset_l[4];
      reset_p[i].store(reset_l);
      m4 gate_now(reset_l[0] > 0.5f, reset_l[1] > 0.5f, reset_l[2] > 0.5f, reset_l[3] > 0.5f);
      const m4 rise = (~gate_high) & gate_now;
      gate_high = gate_now;
      if (any(rise)) {
        for (int l = 0; l < 4; ++l)
          if (rise[l]) phase[l] = 0.0;
        any_rise = any_rise | rise;
        const f4 zero(0.0f);
        for (int s = 0; s < 4; ++s) {
          for (int t = 0; t < 6; ++t) {
            gs.down[s][0].ax1[t] = select(rise, zero, gs.down[s][0].ax1[t]);
            gs.down[s][0].ay1[t] = select(rise, zero, gs.down[s][0].ay1[t]);
            gs.down[s][0].bx1[t] = select(rise, zero, gs.down[s][0].bx1[t]);
            gs.down[s][0].by1[t] = select(rise, zero, gs.down[s][0].by1[t]);
          }
          gs.down[s][0].prev_b = select(rise, zero, gs.down[s][0].prev_b);
        }
        for (int s = 0; s < 6; ++s) {
          gs.lp_s1[0][s] = select(rise, zero, gs.lp_s1[0][s]);
          gs.lp_s2[0][s] = select(rise, zero, gs.lp_s2[0][s]);
        }
      }
      alignas(16) float pho[4];
      for (int l = 0; l < 4; ++l) pho[l] = phase_to_out(phase[l]);
      phase_out[i] = f4::load(pho);
      alignas(16) float inc_l[4], phase_in_l[4], pm_in_l[4];
      inc_buf_[i].store(inc_l);
      phase_p[i].store(phase_in_l);
      pm_p[i].store(pm_in_l);
      double rd_l[4];
      double steps_l[4];
      for (int l = 0; l < 4; ++l) {
        const double p0 = phase[l];
        const double read0 = (phase_connected ? double(phase_in_l[l]) + (p0 - p0) : p0) +
                             double(pm_in_l[l]);
        rd_l[l] = read0;
        steps_l[l] = double(inc_l[l]) * 0.0625;
        double np0 = p0 + double(inc_l[l]);
        np0 -= floor_d(np0);
        phase[l] = np0 >= 0.0 && np0 < 1.0 ? np0 : 0.0;
      }
      const f4 warp_render_amount = warp_p[i];
      const f4 inc_f = f4::load(inc_l);
      f4 xs[16];
      warp_positions(model, warp_render_amount, rd_l, steps_l, inc_f, xs);
      alignas(16) float frame_l[4];
      frame_p[i].store(frame_l);
      int frame_lo[4];
      int frame_hi[4];
      float frame_frac_l[4];
      const f4* lo_tables[4];
      const f4* hi_tables[4];
      bool any_blend = false;
      bool same_lo = true;
      bool same_hi = true;
      for (int l = 0; l < 4; ++l) {
        float now = frame_l[l];
        if (!(now > 0.0f)) now = 0.0f;
        if (now > frame_max) now = frame_max;
        const int lo = int(floor_f(now));
        const float frac = now - float(lo);
        const int hi = lo + 1 < data.frames ? lo + 1 : lo;
        frame_lo[l] = lo;
        frame_hi[l] = hi;
        frame_frac_l[l] = frac;
        lo_tables[l] = data.level0_cubic(lo);
        const bool blend = frac > 0.0f && hi != lo;
        hi_tables[l] = blend ? data.level0_cubic(hi) : lo_tables[l];
        any_blend = any_blend || blend;
        if (lo_tables[l] != lo_tables[0]) same_lo = false;
        if (hi_tables[l] != hi_tables[0]) same_hi = false;
      }
      const f4 ff = f4::load(frame_frac_l);
      f4 subs[16];
      cubic_read_frames16(lo_tables, same_lo, hi_tables, same_hi, any_blend, ff, xs, subs);
      f4 stage[8];
      for (int j = 0; j < 8; ++j) stage[j] = gs.down[0][0].process(subs[2 * j], subs[2 * j + 1]);
      f4 st4[4];
      for (int j = 0; j < 4; ++j) st4[j] = gs.down[1][0].process(stage[2 * j], stage[2 * j + 1]);
      const f4 s0 = gs.down[2][0].process(st4[0], st4[1]);
      const f4 s1 = gs.down[2][0].process(st4[2], st4[3]);
      f4 value = gs.lowpass_vec(0, gs.down[3][0].process(s0, s1));
      value = min(f4(1.5f), max(f4(-1.5f), value));
      out[i] = value;
    }
    alignas(16) float gate_out[4];
    for (int l = 0; l < 4; ++l) gate_out[l] = gate_high[l] ? 1.0f : 0.0f;
    alignas(16) float rise_l[4];
    for (int l = 0; l < 4; ++l) rise_l[l] = any_rise[l] ? 1.0f : 0.0f;
    alignas(16) float warp_last[4];
    warp_p[frames - 1].store(warp_last);
    for (int l = 0; l < 4; ++l) {
      WavetableState& st = lanes_[size_t(l)].state();
      st.phase[0] = phase[l];
      st.prev_unison = 1;
      st.last_warp_amount = warp_last[l];
      st.gate.set_high(gate_out[l] > 0.5f);
      if (rise_l[l] != 0.0f) {
        for (int v = 1; v < WavetableState::kVoices; ++v) st.phase[v] = 0.0;
        for (int g = 0; g < 2; ++g) {
          st.prev_read[g] = f4(0.0f);
          st.peak_slope[g] = f4(0.0f);
          st.have_prev[g] = f4(0.0f);
          st.hold_left[g] = f4(0.0f);
        }
        st.fade_old_warp = false;
        st.fade_left = 0;
        st.fade_old_amount = 0.0f;
        st.clear_filters = false;
        st.have_out = true;
        st.path_warp = true;
      }
    }
    for (int s = 0; s < 4; ++s) {
      for (int i = 0; i < 6; ++i) {
        alignas(16) float t[4];
        gs.down[s][0].ax1[i].store(t);
        for (int l = 0; l < 4; ++l)
          lanes_[size_t(l)].state().down[s][0].ax1[i] =
              set_lane0(lanes_[size_t(l)].state().down[s][0].ax1[i], t[l]);
        gs.down[s][0].ay1[i].store(t);
        for (int l = 0; l < 4; ++l)
          lanes_[size_t(l)].state().down[s][0].ay1[i] =
              set_lane0(lanes_[size_t(l)].state().down[s][0].ay1[i], t[l]);
        gs.down[s][0].bx1[i].store(t);
        for (int l = 0; l < 4; ++l)
          lanes_[size_t(l)].state().down[s][0].bx1[i] =
              set_lane0(lanes_[size_t(l)].state().down[s][0].bx1[i], t[l]);
        gs.down[s][0].by1[i].store(t);
        for (int l = 0; l < 4; ++l)
          lanes_[size_t(l)].state().down[s][0].by1[i] =
              set_lane0(lanes_[size_t(l)].state().down[s][0].by1[i], t[l]);
      }
      alignas(16) float t[4];
      gs.down[s][0].prev_b.store(t);
      for (int l = 0; l < 4; ++l)
        lanes_[size_t(l)].state().down[s][0].prev_b =
            set_lane0(lanes_[size_t(l)].state().down[s][0].prev_b, t[l]);
    }
    for (int i = 0; i < 6; ++i) {
      alignas(16) float t1[4], t2[4];
      gs.lp_s1[0][i].store(t1);
      gs.lp_s2[0][i].store(t2);
      for (int l = 0; l < 4; ++l) {
        auto& st = lanes_[size_t(l)].state();
        st.lp_s1[0][i] = set_lane0(st.lp_s1[0][i], t1[l]);
        st.lp_s2[0][i] = set_lane0(st.lp_s2[0][i], t2[l]);
      }
    }
  }

  void pack_group_filters(HalfbandVec* down, f4* lp_s1, f4* lp_s2) const {
    auto pack_down = [&](auto get) {
      alignas(16) float t[4];
      for (int l = 0; l < 4; ++l) t[l] = get(lanes_[size_t(l)].state());
      return f4::load(t);
    };
    for (int s = 0; s < 4; ++s) {
      for (int i = 0; i < 6; ++i) {
        down[s].ax1[i] = pack_down([&](const WavetableState& st) { return lane0_of(st.down[s][0].ax1[i]); });
        down[s].ay1[i] = pack_down([&](const WavetableState& st) { return lane0_of(st.down[s][0].ay1[i]); });
        down[s].bx1[i] = pack_down([&](const WavetableState& st) { return lane0_of(st.down[s][0].bx1[i]); });
        down[s].by1[i] = pack_down([&](const WavetableState& st) { return lane0_of(st.down[s][0].by1[i]); });
      }
      down[s].prev_b = pack_down([&](const WavetableState& st) { return lane0_of(st.down[s][0].prev_b); });
    }
    for (int i = 0; i < 4; ++i) {
      lp_s1[i] = pack_down([&](const WavetableState& st) { return lane0_of(st.lp_s1[0][i]); });
      lp_s2[i] = pack_down([&](const WavetableState& st) { return lane0_of(st.lp_s2[0][i]); });
    }
  }

  void unpack_group_filters(const HalfbandVec* down, const f4* lp_s1, const f4* lp_s2) {
    for (int s = 0; s < 4; ++s) {
      for (int i = 0; i < 6; ++i) {
        alignas(16) float t[4];
        down[s].ax1[i].store(t);
        for (int l = 0; l < 4; ++l)
          lanes_[size_t(l)].state().down[s][0].ax1[i] =
              set_lane0(lanes_[size_t(l)].state().down[s][0].ax1[i], t[l]);
        down[s].ay1[i].store(t);
        for (int l = 0; l < 4; ++l)
          lanes_[size_t(l)].state().down[s][0].ay1[i] =
              set_lane0(lanes_[size_t(l)].state().down[s][0].ay1[i], t[l]);
        down[s].bx1[i].store(t);
        for (int l = 0; l < 4; ++l)
          lanes_[size_t(l)].state().down[s][0].bx1[i] =
              set_lane0(lanes_[size_t(l)].state().down[s][0].bx1[i], t[l]);
        down[s].by1[i].store(t);
        for (int l = 0; l < 4; ++l)
          lanes_[size_t(l)].state().down[s][0].by1[i] =
              set_lane0(lanes_[size_t(l)].state().down[s][0].by1[i], t[l]);
      }
      alignas(16) float t[4];
      down[s].prev_b.store(t);
      for (int l = 0; l < 4; ++l)
        lanes_[size_t(l)].state().down[s][0].prev_b =
            set_lane0(lanes_[size_t(l)].state().down[s][0].prev_b, t[l]);
    }
    for (int i = 0; i < 4; ++i) {
      alignas(16) float t1[4], t2[4];
      lp_s1[i].store(t1);
      lp_s2[i].store(t2);
      for (int l = 0; l < 4; ++l) {
        auto& st = lanes_[size_t(l)].state();
        st.lp_s1[0][i] = set_lane0(st.lp_s1[0][i], t1[l]);
        st.lp_s2[0][i] = set_lane0(st.lp_s2[0][i], t2[l]);
      }
    }
  }

  static void compute_detune_group(f4 detune_v, const int* n_uni, int max_uni, f4* det_out) {
    alignas(16) float det_l[4];
    detune_v.store(det_l);
    for (int v = 0; v < max_uni; ++v) {
      alignas(16) float cents_l[4];
      for (int l = 0; l < 4; ++l) {
        if (n_uni[l] <= 1 || v >= n_uni[l]) {
          cents_l[l] = 0.0f;
        } else {
          const float scale = det_l[l] / float(n_uni[l] - 1);
          cents_l[l] = (float(v) - float(n_uni[l] - 1) * 0.5f) * scale;
        }
      }
      f4 d = math::exp2(f4::load(cents_l) * f4(1.0f / 1200.0f));
      if (v == 0) {
        const m4 uni1(n_uni[0] <= 1, n_uni[1] <= 1, n_uni[2] <= 1, n_uni[3] <= 1);
        d = select(uni1, f4(1.0f), d);
      }
      det_out[v] = d;
    }
  }

  struct SqueezeGroup {
    const f4* const* tables;
    int n_uni;
    const f4* detune;
    HalfbandVec* down;
    f4* lp_s1;
    f4* lp_s2;
    const f4* lp_b0;
    const f4* lp_b1;
    const f4* lp_b2;
    const f4* lp_a1;
    const f4* lp_a2;
  };

  struct SqueezeFilters {
    HalfbandVec d0, d1, d2, d3;
    f4 ls1[4];
    f4 ls2[4];
    f4 limit;
    f4 gain;

    explicit SqueezeFilters(const SqueezeGroup& g)
        : d0(g.down[0]),
          d1(g.down[1]),
          d2(g.down[2]),
          d3(g.down[3]),
          limit(1.5f * float(g.n_uni)),
          gain(kInvSqrtUnison[g.n_uni - 1]) {
      for (int s = 0; s < 4; ++s) {
        ls1[s] = g.lp_s1[s];
        ls2[s] = g.lp_s2[s];
      }
    }

    void store(const SqueezeGroup& g) const {
      g.down[0] = d0;
      g.down[1] = d1;
      g.down[2] = d2;
      g.down[3] = d3;
      for (int s = 0; s < 4; ++s) {
        g.lp_s1[s] = ls1[s];
        g.lp_s2[s] = ls2[s];
      }
    }

    PMO_WT_FORCE f4 process(const SqueezeGroup& g, const f4* stage) {
      f4 st4[4];
      for (int p = 0; p < 4; ++p) st4[p] = d1.process(stage[2 * p], stage[2 * p + 1]);
      const f4 s0 = d2.process(st4[0], st4[1]);
      const f4 s1 = d2.process(st4[2], st4[3]);
      f4 value = d3.process(s0, s1);
      for (int s = 0; s < 4; ++s) {
        const f4 y = g.lp_b0[s] * value + ls1[s];
        ls1[s] = g.lp_b1[s] * value - g.lp_a1[s] * y + ls2[s];
        ls2[s] = g.lp_b2[s] * value - g.lp_a2[s] * y;
        value = y;
      }
      return min(limit, max(-limit, value)) * gain;
    }
  };

  void load_group_phases(double (*phase)[4], int n_uni) const {
    for (int v = 0; v < n_uni; ++v)
      for (int l = 0; l < 4; ++l) phase[v][l] = lanes_[size_t(l)].state().phase[v];
  }

  void store_group_phases(const double (*phase)[4], int n_uni) {
    for (int l = 0; l < 4; ++l)
      for (int v = 0; v < n_uni; ++v) lanes_[size_t(l)].state().phase[v] = phase[v][l];
  }

  template <bool SameTable>
  void process_group_squeeze(const GroupIo& io, const SqueezeGroup& g) {
#if defined(PMO_WT_HAS_AVX2)
    if (__builtin_cpu_supports("avx2")) {
      process_group_squeeze_avx2<SameTable>(io, g);
      return;
    }
#endif
    process_group_squeeze_f4<SameTable>(io, g);
  }

#if defined(PMO_WT_HAS_AVX2)
  struct HalfbandAvx {
    __m256 x1[6];
    __m256 y1[6];
    __m128 prev_b;

    PMO_WT_AVX2 void load(const HalfbandVec& src) {
      for (int k = 0; k < 6; ++k) {
        x1[k] = f8_pair(src.ax1[k], src.bx1[k]);
        y1[k] = f8_pair(src.ay1[k], src.by1[k]);
      }
      prev_b = src.prev_b.v;
    }

    PMO_WT_AVX2 void store(HalfbandVec& dst) const {
      for (int k = 0; k < 6; ++k) {
        dst.ax1[k] = f4(_mm256_castps256_ps128(x1[k]));
        dst.bx1[k] = f4(_mm256_extractf128_ps(x1[k], 1));
        dst.ay1[k] = f4(_mm256_castps256_ps128(y1[k]));
        dst.by1[k] = f4(_mm256_extractf128_ps(y1[k], 1));
      }
      dst.prev_b = f4(prev_b);
    }

    PMO_WT_AVX2_STREAM void process_stream(const float* in, __m128* out, int count,
                                           const __m256* coef) {
      __m256 x1_0 = x1[0], x1_1 = x1[1], x1_2 = x1[2], x1_3 = x1[3], x1_4 = x1[4], x1_5 = x1[5];
      __m256 y1_0 = y1[0], y1_1 = y1[1], y1_2 = y1[2], y1_3 = y1[3], y1_4 = y1[4], y1_5 = y1[5];
      __m128 pb = prev_b;
      const __m128 half = _mm_set1_ps(0.5f);
      for (int j = 0; j < count; ++j) {
        __m256 x = _mm256_load_ps(in + j * 8);
        __m256 y = _mm256_add_ps(x1_0, _mm256_mul_ps(_mm256_sub_ps(x, y1_0), coef[0]));
        x1_0 = x;
        y1_0 = y;
        x = y;
        y = _mm256_add_ps(x1_1, _mm256_mul_ps(_mm256_sub_ps(x, y1_1), coef[1]));
        x1_1 = x;
        y1_1 = y;
        x = y;
        y = _mm256_add_ps(x1_2, _mm256_mul_ps(_mm256_sub_ps(x, y1_2), coef[2]));
        x1_2 = x;
        y1_2 = y;
        x = y;
        y = _mm256_add_ps(x1_3, _mm256_mul_ps(_mm256_sub_ps(x, y1_3), coef[3]));
        x1_3 = x;
        y1_3 = y;
        x = y;
        y = _mm256_add_ps(x1_4, _mm256_mul_ps(_mm256_sub_ps(x, y1_4), coef[4]));
        x1_4 = x;
        y1_4 = y;
        x = y;
        y = _mm256_add_ps(x1_5, _mm256_mul_ps(_mm256_sub_ps(x, y1_5), coef[5]));
        x1_5 = x;
        y1_5 = y;
        x = y;
        out[j] = _mm_mul_ps(_mm_add_ps(_mm256_castps256_ps128(x), pb), half);
        pb = _mm256_extractf128_ps(x, 1);
      }
      x1[0] = x1_0;
      x1[1] = x1_1;
      x1[2] = x1_2;
      x1[3] = x1_3;
      x1[4] = x1_4;
      x1[5] = x1_5;
      y1[0] = y1_0;
      y1[1] = y1_1;
      y1[2] = y1_2;
      y1[3] = y1_3;
      y1[4] = y1_4;
      y1[5] = y1_5;
      prev_b = pb;
    }
  };

  template <bool SameTable>
  PMO_WT_AVX2_STREAM static void f8_squeeze_sum(const f4* const* tables, int n_uni,
                                                const __m128* cx, const __m128* cs,
                                                const __m128* cc, const __m256 (*cosine)[7],
                                                const __m256 (*sine)[7], const __m256 (*offset)[7],
                                                __m256* d0_in) {
    static_assert(sizeof(f4) == 16);
    const __m256 round_c = _mm256_set1_ps(kRoundToIndex);
    const __m256i mask_c = _mm256_set1_epi32((kFrameSize - 1) << 4);
    const char* b0 = reinterpret_cast<const char*>(tables[0]);
    const char* b1 = SameTable ? b0 : reinterpret_cast<const char*>(tables[1]);
    const char* b2 = SameTable ? b0 : reinterpret_cast<const char*>(tables[2]);
    const char* b3 = SameTable ? b0 : reinterpret_cast<const char*>(tables[3]);
    for (int q = 0; q < 4; ++q) {
      const __m256* cos_q = cosine[q];
      const __m256* sin_q = sine[q];
      const __m256* off_q = offset[q];
      alignas(32) uint32_t off_u[7][8];
      alignas(32) uint32_t off_d[7][8];
      alignas(32) __m256 fu[7];
      alignas(32) __m256 fd[7];
      for (int v = 0; v < n_uni; ++v) {
        const __m256 a = _mm256_sub_ps(_mm256_broadcast_ps(&cx[v]),
                                       _mm256_mul_ps(_mm256_broadcast_ps(&cs[v]), cos_q[v]));
        const __m256 b = _mm256_sub_ps(off_q[v],
                                       _mm256_mul_ps(_mm256_broadcast_ps(&cc[v]), sin_q[v]));
        const __m256 xu = _mm256_add_ps(a, b);
        const __m256 xd = _mm256_sub_ps(a, b);
        const __m256 ru = _mm256_add_ps(xu, round_c);
        const __m256 rd = _mm256_add_ps(xd, round_c);
        _mm256_store_si256(reinterpret_cast<__m256i*>(off_u[v]),
                           _mm256_and_si256(_mm256_slli_epi32(_mm256_castps_si256(ru), 4), mask_c));
        _mm256_store_si256(reinterpret_cast<__m256i*>(off_d[v]),
                           _mm256_and_si256(_mm256_slli_epi32(_mm256_castps_si256(rd), 4), mask_c));
        fu[v] = _mm256_sub_ps(xu, _mm256_sub_ps(ru, round_c));
        fd[v] = _mm256_sub_ps(xd, _mm256_sub_ps(rd, round_c));
      }
      __m256 sum_u = f8_cubic_eval_offsets<SameTable>(b0, b1, b2, b3, off_u[0], fu[0]);
      for (int v = 1; v < n_uni; ++v) {
        sum_u = _mm256_add_ps(sum_u,
                              f8_cubic_eval_offsets<SameTable>(b0, b1, b2, b3, off_u[v], fu[v]));
      }
      __m256 sum_d = f8_cubic_eval_offsets<SameTable>(b0, b1, b2, b3, off_d[0], fd[0]);
      for (int v = 1; v < n_uni; ++v) {
        sum_d = _mm256_add_ps(sum_d,
                              f8_cubic_eval_offsets<SameTable>(b0, b1, b2, b3, off_d[v], fd[v]));
      }
      d0_in[3 - q] = _mm256_permute2f128_ps(sum_d, sum_d, 0x01);
      d0_in[4 + q] = sum_u;
    }
  }

  template <bool SameTable>
  PMO_WT_AVX2_FN void process_group_squeeze_avx2(const GroupIo& io, const SqueezeGroup& g) {
    const int n_uni = g.n_uni;
    const f4* warp_p = io.param(kWarpAmount);
    f4* out = io.out(kOut);
    f4* phase_out = io.out(kPhase);
    alignas(32) double phase[7][4];
    load_group_phases(phase, n_uni);
    __m256d inc_d[7], mid_offset[7];
    alignas(32) __m256 sine[4][7], cosine[4][7], offset[4][7];
    for (int v = 0; v < n_uni; ++v) {
      const f4 inc = inc_buf_[0] * g.detune[v];
      const f4 step_f = inc * f4(0.0625f);
      inc_d[v] = _mm256_cvtps_pd(inc.v);
      mid_offset[v] = _mm256_mul_pd(_mm256_set1_pd(7.5), _mm256_cvtps_pd(step_f.v));
      SqueezeSteps steps;
      squeeze_steps(step_f, steps);
      for (int q = 0; q < 4; ++q) {
        sine[q][v] = f8_pair(steps.sine[2 * q], steps.sine[2 * q + 1]);
        cosine[q][v] = f8_pair(steps.cosine[2 * q], steps.cosine[2 * q + 1]);
        offset[q][v] = f8_pair(steps.offset[2 * q], steps.offset[2 * q + 1]);
      }
    }
    HalfbandAvx d0, d1, d2, d3;
    d0.load(g.down[0]);
    d1.load(g.down[1]);
    d2.load(g.down[2]);
    d3.load(g.down[3]);
    f4 ls1[4], ls2[4];
    for (int s = 0; s < 4; ++s) {
      ls1[s] = g.lp_s1[s];
      ls2[s] = g.lp_s2[s];
    }
    const f4 limit(1.5f * float(n_uni));
    const f4 gain(kInvSqrtUnison[n_uni - 1]);
    alignas(32) __m256 hb_coef[6];
    for (int k = 0; k < 6; ++k) {
      hb_coef[k] = _mm256_insertf128_ps(
          _mm256_castps128_ps256(_mm_set1_ps(pmo::dsp::halfband_detail::kA[k])),
          _mm_set1_ps(pmo::dsp::halfband_detail::kB[k]), 1);
    }
    const __m256d one_d = _mm256_set1_pd(1.0);
    const __m256 frame_size8 = _mm256_set1_ps(float(kFrameSize));
    const __m256 half8 = _mm256_set1_ps(0.5f);
    constexpr int kChunk = 8;
    alignas(32) __m256 d0_in[kChunk * 8];
    alignas(32) __m128 st8[kChunk * 8];
    alignas(32) __m128 st4[kChunk * 4];
    alignas(32) __m128 st2[kChunk * 2];
    alignas(16) __m128 st1[kChunk];
    for (int base = 0; base < io.frames; base += kChunk) {
      const int chunk = io.frames - base < kChunk ? io.frames - base : kChunk;
      for (int ci = 0; ci < chunk; ++ci) {
        const int i = base + ci;
        const f4 coef_x = min(warp_p[i], f4(1.0f)) * f4(kSqueezeSamples);
        const __m128 p0_f = _mm256_cvtpd_ps(_mm256_load_pd(phase[0]));
        phase_out[i] = f4(_mm_andnot_ps(_mm_cmpge_ps(p0_f, _mm_set1_ps(1.0f)), p0_f));
        alignas(16) __m128 mid[8];
        for (int v = 0; v < n_uni; ++v) {
          const __m256d p = _mm256_load_pd(phase[v]);
          mid[v] = f8_mid_signed(_mm256_add_pd(p, mid_offset[v]));
          const __m256d raw = _mm256_add_pd(p, inc_d[v]);
          _mm256_store_pd(
              phase[v],
              _mm256_sub_pd(raw, _mm256_and_pd(_mm256_cmp_pd(raw, one_d, _CMP_GE_OQ), one_d)));
        }
        if (n_uni & 1) mid[n_uni] = mid[n_uni - 1];
        const __m256 coef_x8 = _mm256_broadcast_ps(&coef_x.v);
        alignas(16) __m128 cx[8];
        alignas(16) __m128 cs[8];
        alignas(16) __m128 cc[8];
        for (int v = 0; v < n_uni; v += 2) {
          const __m256 m = _mm256_insertf128_ps(_mm256_castps128_ps256(mid[v]), mid[v + 1], 1);
          __m256 s8;
          __m256 c8;
          f8_sincos_two_pi_signed(m, s8, c8);
          const __m256 x8 = _mm256_sub_ps(_mm256_mul_ps(m, frame_size8), half8);
          const __m256 cs8 = _mm256_mul_ps(coef_x8, s8);
          const __m256 cc8 = _mm256_mul_ps(coef_x8, c8);
          cx[v] = _mm256_castps256_ps128(x8);
          cx[v + 1] = _mm256_extractf128_ps(x8, 1);
          cs[v] = _mm256_castps256_ps128(cs8);
          cs[v + 1] = _mm256_extractf128_ps(cs8, 1);
          cc[v] = _mm256_castps256_ps128(cc8);
          cc[v + 1] = _mm256_extractf128_ps(cc8, 1);
        }
        f8_squeeze_sum<SameTable>(g.tables, n_uni, cx, cs, cc, cosine, sine, offset,
                                  d0_in + ci * 8);
      }
      d0.process_stream(reinterpret_cast<const float*>(d0_in), st8, chunk * 8, hb_coef);
      d1.process_stream(reinterpret_cast<const float*>(st8), st4, chunk * 4, hb_coef);
      d2.process_stream(reinterpret_cast<const float*>(st4), st2, chunk * 2, hb_coef);
      d3.process_stream(reinterpret_cast<const float*>(st2), st1, chunk, hb_coef);
      for (int ci = 0; ci < chunk; ++ci) {
        f4 value(st1[ci]);
        for (int s = 0; s < 4; ++s) {
          const f4 y = g.lp_b0[s] * value + ls1[s];
          ls1[s] = g.lp_b1[s] * value - g.lp_a1[s] * y + ls2[s];
          ls2[s] = g.lp_b2[s] * value - g.lp_a2[s] * y;
          value = y;
        }
        out[base + ci] = min(limit, max(-limit, value)) * gain;
      }
    }
    store_group_phases(phase, n_uni);
    d0.store(g.down[0]);
    d1.store(g.down[1]);
    d2.store(g.down[2]);
    d3.store(g.down[3]);
    for (int s = 0; s < 4; ++s) {
      g.lp_s1[s] = ls1[s];
      g.lp_s2[s] = ls2[s];
    }
  }
#endif

  template <bool SameTable>
  void process_group_squeeze_f4(const GroupIo& io, const SqueezeGroup& g) {
    const int n_uni = g.n_uni;
    const f4* warp_p = io.param(kWarpAmount);
    f4* out = io.out(kOut);
    f4* phase_out = io.out(kPhase);
    alignas(16) double phase[7][4];
    load_group_phases(phase, n_uni);
    alignas(16) double inc_d[7][4];
    alignas(16) double mid_offset[7][4];
    SqueezeSteps steps[7];
    for (int v = 0; v < n_uni; ++v) {
      const f4 inc = inc_buf_[0] * g.detune[v];
      const f4 step_f = inc * f4(0.0625f);
      alignas(16) float inc_l[4], step_l[4];
      inc.store(inc_l);
      step_f.store(step_l);
      for (int l = 0; l < 4; ++l) {
        inc_d[v][l] = double(inc_l[l]);
        mid_offset[v][l] = 7.5 * double(step_l[l]);
      }
      squeeze_steps(step_f, steps[v]);
    }
    SqueezeFilters filters(g);
    const simde__m128d one_d = simde_mm_set1_pd(1.0);
    const simde__m128d half_d = simde_mm_set1_pd(0.5);
    auto wrap_from = [&](simde__m128d value, simde__m128d edge) {
      return simde_mm_sub_pd(value, simde_mm_and_pd(simde_mm_cmpge_pd(value, edge), one_d));
    };
    for (int i = 0; i < io.frames; ++i) {
      const f4 coef_x = min(warp_p[i], f4(1.0f)) * f4(kSqueezeSamples);
      alignas(16) float pho[4];
      for (int l = 0; l < 4; ++l) pho[l] = phase_to_out(phase[0][l]);
      phase_out[i] = f4::load(pho);
      SqueezeCentre centre[7];
      for (int v = 0; v < n_uni; ++v) {
        const simde__m128d p0 = simde_mm_load_pd(&phase[v][0]);
        const simde__m128d p1 = simde_mm_load_pd(&phase[v][2]);
        const simde__m128d m0 =
            wrap_from(simde_mm_add_pd(p0, simde_mm_load_pd(&mid_offset[v][0])), half_d);
        const simde__m128d m1 =
            wrap_from(simde_mm_add_pd(p1, simde_mm_load_pd(&mid_offset[v][2])), half_d);
        centre[v] = squeeze_centre(
            f4(simde_mm_movelh_ps(simde_mm_cvtpd_ps(m0), simde_mm_cvtpd_ps(m1))), coef_x);
        simde_mm_store_pd(&phase[v][0],
                          wrap_from(simde_mm_add_pd(p0, simde_mm_load_pd(&inc_d[v][0])), one_d));
        simde_mm_store_pd(&phase[v][2],
                          wrap_from(simde_mm_add_pd(p1, simde_mm_load_pd(&inc_d[v][2])), one_d));
      }
      f4 sum[16];
      for (int v = 0; v < n_uni; ++v) {
        f4 xs[16];
        squeeze_spread(centre[v], steps[v], xs);
        if (v == 0)
          cubic_read16<SameTable>(g.tables, xs, [&](int j, f4 y) { sum[j] = y; });
        else
          cubic_read16<SameTable>(g.tables, xs, [&](int j, f4 y) { sum[j] = sum[j] + y; });
      }
      f4 stage[8];
      for (int p = 0; p < 8; ++p) stage[p] = filters.d0.process(sum[2 * p], sum[2 * p + 1]);
      out[i] = filters.process(g, stage);
    }
    store_group_phases(phase, n_uni);
    filters.store(g);
  }

  bool try_group_warp(const GroupIo& io) {
    const WavetableData* data = io.data<WavetableData>();
    const int frames = io.frames;
    if (!data || data->frames < 1 || frames < 1 || frames > kMaxFrames) return false;
    const int model = int(io.value(kWarpModel)[0] + 0.5f);
    if (model < 1 || model > 5) return false;
    const f4 model_f = io.value(kWarpModel);
    alignas(16) float model_l[4];
    model_f.store(model_l);
    for (int l = 0; l < 4; ++l)
      if (int(model_l[l] + 0.5f) != model) return false;
    const f4 quality_f = io.value(kQuality);
    alignas(16) float quality_l[4];
    quality_f.store(quality_l);
    for (int l = 0; l < 4; ++l)
      if (quality_l[l] > 0.5f) return false;
    const f4* unison_p = io.param(kUnison);
    alignas(16) float uni0_l[4];
    unison_p[0].store(uni0_l);
    int n_uni[4];
    for (int l = 0; l < 4; ++l) {
      float uni_f = floor_f(uni0_l[l] + 0.5f);
      if (uni_f < 1.0f || uni_f > 7.0f || uni0_l[l] != uni_f) return false;
      n_uni[l] = int(uni_f);
    }
    if (!io.steady(kUnison)) {
      for (int i = 1; i < frames; ++i) {
        alignas(16) float u_l[4];
        unison_p[i].store(u_l);
        for (int l = 0; l < 4; ++l)
          if (u_l[l] != uni0_l[l]) return false;
      }
    }
    for (int l = 0; l < 4; ++l) {
      WavetableState& st = lanes_[size_t(l)].state();
      if (st.per_copy_filters || st.clear_filters || st.fade_left != 0) return false;
      if (st.have_out && !st.path_warp) return false;
      if (!st.fresh && st.prev_unison != n_uni[l]) return false;
#if defined(PMO_WT_HAS_AVX2)
      if (st.avx_active) return false;
#endif
    }
    const LaneBits fresh = io.fresh();
    const bool pitch_connected = io.connected(kPitch);
    const bool fm_connected = io.connected(kFm);
    const LaneBits coarse_steady = io.steady_lanes(kCoarse);
    const LaneBits fine_steady = io.steady_lanes(kFine);
    const f4* coarse_p = io.param(kCoarse);
    const f4* fine_p = io.param(kFine);
    const f4* pitch_p = io.in(kPitch);
    const f4* fm_p = io.in(kFm);
    const f4* warp_p = io.param(kWarpAmount);
    const float sr = lanes_[0].state().sample_rate;
    f4 block_inc(0.0f);
    m4 block_pitch_mask(false, false, false, false);
    bool all_block_pitch = true;
    {
      const f4 note = io.value(kCoarse) + io.value(kFine);
      block_inc = math::note_to_freq(note) / f4(sr);
      alignas(16) bool bp[4];
      for (int l = 0; l < 4; ++l) {
        const bool lane_fresh = ((fresh >> l) & 1u) != 0;
        const bool cs = !lane_fresh && ((coarse_steady >> l) & 1u) != 0;
        const bool fs = !lane_fresh && ((fine_steady >> l) & 1u) != 0;
        bp[l] = !pitch_connected && cs && fs;
        if (!bp[l]) all_block_pitch = false;
      }
      block_pitch_mask = m4(bp[0], bp[1], bp[2], bp[3]);
    }
    if (all_block_pitch && !fm_connected && io.steady(kWarpAmount)) {
      alignas(16) float base_l[4], warp_l[4];
      block_inc.store(base_l);
      warp_p[0].store(warp_l);
      for (int l = 0; l < 4; ++l)
        if (!(warp_l[l] > 0.0f) || !(base_l[l] < 0.06f)) return false;
      for (int i = 0; i < frames; ++i) inc_buf_[i] = block_inc;
    } else {
      for (int i = 0; i < frames; ++i) {
        f4 inc_base = math::note_to_freq(coarse_p[i] + fine_p[i] + pitch_p[i]) / f4(sr);
        inc_base = select(block_pitch_mask, block_inc, inc_base);
        alignas(16) float base_l[4], warp_l[4];
        inc_base.store(base_l);
        warp_p[i].store(warp_l);
        for (int l = 0; l < 4; ++l)
          if (!(warp_l[l] > 0.0f) || !(base_l[l] < 0.06f)) return false;
        f4 inc = inc_base;
        if (fm_connected) inc = inc * (f4(1.0f) + fm_p[i]);
        inc_buf_[i] = inc;
      }
    }
    for (int l = 0; l < 4; ++l) {
      WavetableState& st = lanes_[size_t(l)].state();
      if (st.fresh) {
        for (int v = 1; v < WavetableState::kVoices; ++v)
          st.phase[v] = double(io.signals().rngs[l].uniform());
        st.fresh = false;
        st.prev_unison = n_uni[l];
      }
      if (!st.have_out) {
        st.path_warp = true;
        st.have_out = true;
      }
    }
    bool inc_steady = all_block_pitch && !fm_connected;
    if (!inc_steady && !fm_connected) {
      inc_steady = true;
      for (int i = 1; i < frames; ++i) {
        if (any(inc_buf_[i] != inc_buf_[0])) {
          inc_steady = false;
          break;
        }
      }
    }
    process_group_warp(io, *data, model, n_uni, inc_steady);
    return true;
  }

  void process_group_warp(const GroupIo& io, const WavetableData& data, int model,
                          const int* n_uni, bool inc_steady) {
    const int frames = io.frames;
    const float frame_max = float(data.frames - 1);
    int max_uni = n_uni[0];
    bool same_uni = true;
    for (int l = 1; l < 4; ++l) {
      if (n_uni[l] > max_uni) max_uni = n_uni[l];
      if (n_uni[l] != n_uni[0]) same_uni = false;
    }
    HalfbandVec down[4];
    f4 lp_s1[4];
    f4 lp_s2[4];
    pack_group_filters(down, lp_s1, lp_s2);
    f4 lp_b0[4], lp_b1[4], lp_b2[4], lp_a1[4], lp_a2[4];
    for (int s = 0; s < 4; ++s) {
      lp_b0[s] = f4(lanes_[0].state().lp_b0[s]);
      lp_b1[s] = f4(lanes_[0].state().lp_b1[s]);
      lp_b2[s] = f4(lanes_[0].state().lp_b2[s]);
      lp_a1[s] = f4(lanes_[0].state().lp_a1[s]);
      lp_a2[s] = f4(lanes_[0].state().lp_a2[s]);
    }
    const f4* frame_p = io.param(kFrame);
    const f4* warp_p = io.param(kWarpAmount);
    const f4* detune_p = io.param(kDetune);
    const f4* reset_p = io.in(kReset);
    const f4* phase_p = io.in(kPhaseIn);
    const f4* pm_p = io.in(kPm);
    const bool phase_connected = io.connected(kPhaseIn);
    const bool pm_connected = io.connected(kPm);
    const bool reset_connected = io.connected(kReset);
    const bool detune_steady = io.steady(kDetune);
    const bool frame_steady = io.steady(kFrame);
    f4 det_f4[7];
    if (detune_steady) compute_detune_group(detune_p[0], n_uni, max_uni, det_f4);
    const f4* lo_tables[4] = {};
    const f4* hi_tables[4] = {};
    float frame_frac_l[4] = {};
    bool any_blend = false;
    bool same_lo = true;
    bool same_hi = true;
    auto update_frames = [&](f4 fv) {
      alignas(16) float frame_l[4];
      fv.store(frame_l);
      any_blend = false;
      same_lo = true;
      same_hi = true;
      for (int l = 0; l < 4; ++l) {
        float now = frame_l[l];
        if (!(now > 0.0f)) now = 0.0f;
        if (now > frame_max) now = frame_max;
        const int lo = int(floor_f(now));
        const float frac = now - float(lo);
        const int hi = lo + 1 < data.frames ? lo + 1 : lo;
        frame_frac_l[l] = frac;
        lo_tables[l] = data.level0_cubic(lo);
        const bool blend = frac > 0.0f && hi != lo;
        hi_tables[l] = blend ? data.level0_cubic(hi) : lo_tables[l];
        any_blend = any_blend || blend;
        if (lo_tables[l] != lo_tables[0]) same_lo = false;
        if (hi_tables[l] != hi_tables[0]) same_hi = false;
      }
    };
    if (frame_steady) update_frames(frame_p[0]);
    if (model == 2 && same_uni && frame_steady && !any_blend && detune_steady && inc_steady &&
        !io.connected(kFm) && !phase_connected && !pm_connected && !reset_connected) {
      const SqueezeGroup group{lo_tables, max_uni, det_f4, down, lp_s1, lp_s2,
                               lp_b0,     lp_b1,   lp_b2,  lp_a1, lp_a2};
      if (same_lo) process_group_squeeze<true>(io, group);
      else process_group_squeeze<false>(io, group);
      unpack_group_filters(down, lp_s1, lp_s2);
      alignas(16) float warp_last[4];
      warp_p[frames - 1].store(warp_last);
      for (int l = 0; l < 4; ++l) {
        auto& st = lanes_[size_t(l)].state();
        st.prev_unison = max_uni;
        st.last_warp_amount = warp_last[l];
      }
      return;
    }
    double phase_v[7][4];
    for (int v = 0; v < max_uni; ++v)
      for (int l = 0; l < 4; ++l) phase_v[v][l] = lanes_[size_t(l)].state().phase[v];
    alignas(16) float inv_sqrt_l[4];
    alignas(16) float clamp_l[4];
    for (int l = 0; l < 4; ++l) {
      inv_sqrt_l[l] = kInvSqrtUnison[n_uni[l] - 1];
      clamp_l[l] = 1.5f * float(n_uni[l]);
    }
    const f4 inv_sqrt_uni = f4::load(inv_sqrt_l);
    const f4 clamp_lim = f4::load(clamp_l);
    const f4 nclamp_lim = -clamp_lim;
    m4 active_mask[7];
    for (int v = 0; v < max_uni; ++v)
      active_mask[v] = m4(v < n_uni[0], v < n_uni[1], v < n_uni[2], v < n_uni[3]);
    alignas(16) float gate_l[4];
    for (int l = 0; l < 4; ++l) gate_l[l] = lanes_[size_t(l)].state().gate.high() ? 1.0f : 0.0f;
    m4 gate_high(gate_l[0] > 0.5f, gate_l[1] > 0.5f, gate_l[2] > 0.5f, gate_l[3] > 0.5f);
    m4 any_rise(false, false, false, false);
    f4* out = io.out(kOut);
    f4* phase_out = io.out(kPhase);
    const f4 zero(0.0f);
    for (int i = 0; i < frames; ++i) {
      if (reset_connected) {
        alignas(16) float reset_l[4];
        reset_p[i].store(reset_l);
        const m4 gate_now(reset_l[0] > 0.5f, reset_l[1] > 0.5f, reset_l[2] > 0.5f,
                          reset_l[3] > 0.5f);
        const m4 rise = (~gate_high) & gate_now;
        gate_high = gate_now;
        if (any(rise)) {
          for (int l = 0; l < 4; ++l)
            if (rise[l])
              for (int v = 0; v < max_uni; ++v) phase_v[v][l] = 0.0;
          any_rise = any_rise | rise;
          for (int s = 0; s < 4; ++s) {
            for (int t = 0; t < 6; ++t) {
              down[s].ax1[t] = select(rise, zero, down[s].ax1[t]);
              down[s].ay1[t] = select(rise, zero, down[s].ay1[t]);
              down[s].bx1[t] = select(rise, zero, down[s].bx1[t]);
              down[s].by1[t] = select(rise, zero, down[s].by1[t]);
            }
            down[s].prev_b = select(rise, zero, down[s].prev_b);
          }
          for (int s = 0; s < 4; ++s) {
            lp_s1[s] = select(rise, zero, lp_s1[s]);
            lp_s2[s] = select(rise, zero, lp_s2[s]);
          }
        }
      }
      alignas(16) float pho[4];
      for (int l = 0; l < 4; ++l) pho[l] = phase_to_out(phase_v[0][l]);
      phase_out[i] = f4::load(pho);
      if (!detune_steady) compute_detune_group(detune_p[i], n_uni, max_uni, det_f4);
      if (!frame_steady) update_frames(frame_p[i]);
      const f4 ff = f4::load(frame_frac_l);
      const f4 warp_render_amount = warp_p[i];
      alignas(16) float pm_in_l[4] = {};
      alignas(16) float phase_in_l[4] = {};
      if (pm_connected) pm_p[i].store(pm_in_l);
      if (phase_connected) phase_p[i].store(phase_in_l);
      f4 subs_sum[16];
      for (int v = 0; v < max_uni; ++v) {
        const f4 inc_v = inc_buf_[i] * det_f4[v];
        alignas(16) float inc_l[4];
        inc_v.store(inc_l);
        double rd_l[4];
        double steps_l[4];
        for (int l = 0; l < 4; ++l) {
          const double p0 = phase_v[v][l];
          const double base_rd =
              phase_connected ? (double(phase_in_l[l]) + (v == 0 ? 0.0 : (p0 - phase_v[0][l])))
                              : p0;
          rd_l[l] = pm_connected ? (base_rd + double(pm_in_l[l])) : base_rd;
          steps_l[l] = double(inc_l[l]) * 0.0625;
          double np0 = p0 + double(inc_l[l]);
          np0 -= floor_d(np0);
          phase_v[v][l] = np0 >= 0.0 && np0 < 1.0 ? np0 : 0.0;
        }
        f4 xs[16];
        warp_positions(model, warp_render_amount, rd_l, steps_l, inc_v, xs);
        const m4 mask = active_mask[v];
        f4 subs[16];
        cubic_read_frames16(lo_tables, same_lo, hi_tables, same_hi, any_blend, ff, xs, subs);
        for (int j = 0; j < 16; ++j) {
          if (v == 0) subs_sum[j] = subs[j];
          else if (same_uni) subs_sum[j] = subs_sum[j] + subs[j];
          else subs_sum[j] = subs_sum[j] + select(mask, subs[j], zero);
        }
      }
      f4 stage[8];
      for (int j = 0; j < 8; ++j)
        stage[j] = down[0].process(subs_sum[2 * j], subs_sum[2 * j + 1]);
      f4 st4[4];
      for (int j = 0; j < 4; ++j)
        st4[j] = down[1].process(stage[2 * j], stage[2 * j + 1]);
      const f4 s0 = down[2].process(st4[0], st4[1]);
      const f4 s1 = down[2].process(st4[2], st4[3]);
      f4 value = down[3].process(s0, s1);
      for (int s = 0; s < 4; ++s) {
        const f4 y = lp_b0[s] * value + lp_s1[s];
        lp_s1[s] = lp_b1[s] * value - lp_a1[s] * y + lp_s2[s];
        lp_s2[s] = lp_b2[s] * value - lp_a2[s] * y;
        value = y;
      }
      out[i] = min(clamp_lim, max(nclamp_lim, value)) * inv_sqrt_uni;
    }
    alignas(16) float warp_last[4];
    warp_p[frames - 1].store(warp_last);
    for (int l = 0; l < 4; ++l) {
      WavetableState& st = lanes_[size_t(l)].state();
      for (int v = 0; v < n_uni[l]; ++v) st.phase[v] = phase_v[v][l];
      st.prev_unison = n_uni[l];
      st.last_warp_amount = warp_last[l];
      if (reset_connected) st.gate.set_high(gate_high[l]);
      if (any_rise[l]) {
        for (int v = n_uni[l]; v < WavetableState::kVoices; ++v) st.phase[v] = 0.0;
        for (int g = 0; g < 2; ++g) {
          st.prev_read[g] = f4(0.0f);
          st.peak_slope[g] = f4(0.0f);
          st.have_prev[g] = f4(0.0f);
          st.hold_left[g] = f4(0.0f);
        }
        st.fade_old_warp = false;
        st.fade_left = 0;
        st.fade_old_amount = 0.0f;
        st.clear_filters = false;
        st.per_copy_filters = false;
        st.have_out = true;
        st.path_warp = true;
      }
    }
    unpack_group_filters(down, lp_s1, lp_s2);
  }

  void fallback(const GroupIo& io) {
    const int frames = io.frames;
    for (int k = 0; k < int(info.inlets.size()); ++k) {
      const f4* src = io.in(k);
      for (int i = 0; i < frames; ++i) {
        alignas(16) float v[4];
        src[i].store(v);
        for (int l = 0; l < 4; ++l) in_buf_[size_t(k)][size_t(l)][size_t(i)] = v[l];
      }
    }
    for (int p = 0; p < int(info.params.size()); ++p) {
      const f4* src = io.param(p);
      for (int i = 0; i < frames; ++i) {
        alignas(16) float v[4];
        src[i].store(v);
        for (int l = 0; l < 4; ++l) param_buf_[size_t(p)][size_t(l)][size_t(i)] = v[l];
      }
    }
    const GroupSignals& src = io.signals();
    const LaneBits fresh = io.fresh();
    GroupSignals lane_signals = src;
    lane_signals.frames = frames;
    for (int l = 0; l < 4; ++l) {
      LaneIo lane_io(lane_signals, l, ((fresh >> l) & 1u) != 0,
                     &in_buf_[0][size_t(l)][0], &param_buf_[0][size_t(l)][0],
                     &out_buf_[0][size_t(l)][0], ptrdiff_t(4 * kMaxFrames));
      lanes_[size_t(l)].process(lane_io);
    }
    for (int o = 0; o < int(info.outlets.size()); ++o) {
      f4* dst = io.out(o);
      for (int i = 0; i < frames; ++i) {
        alignas(16) float v[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        for (int l = 0; l < 4; ++l) v[l] = out_buf_[size_t(o)][size_t(l)][size_t(i)];
        dst[i] = f4::load(v);
      }
    }
  }

  std::array<WavetableScalar, 4> lanes_;
  f4 inc_buf_[kMaxFrames];
  alignas(16) float in_buf_[5][4][kMaxFrames] = {};
  alignas(16) float param_buf_[9][4][kMaxFrames] = {};
  alignas(16) float out_buf_[2][4][kMaxFrames] = {};
};

}
