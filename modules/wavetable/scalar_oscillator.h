// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "mip_tables.h"
#include "phase_warp.h"
#include "table_read.h"
#include "unison.h"

namespace pmo::wavetable {

struct WavetableInfo {
  enum In { kPitch, kFm, kPm, kPhaseIn, kReset };
  enum Param {
    kFrame,
    kWarpModel,
    kWarpAmount,
    kQuality,
    kCoarse,
    kFine,
    kUnison,
    kDetune
  };
  enum Out { kOut, kPhase };
  static constexpr PortInfo inlets[] = {{"pitch", "Pitch"},
                                        {"fm", "FM"},
                                        {"pm", "PM"},
                                        {"phase", "Phase"},
                                        {"reset", "Reset"}};
  static constexpr PortInfo outlets[] = {{"out", "Out"}, {"phase", "Phase"}};
  static constexpr const char* warp_options[] = {"None", "Bend",      "Squeeze",
                                                 "Quantize", "Sync", "Pulse Width"};
  static constexpr const char* quality_options[] = {"Clean", "Raw"};
  static constexpr ParamInfo params[] = {
      {"frame", "Frame", 0.0f, 511.0f, 0.0f, Unit::Plain, {}, Curve::middle(16.0f)},
      {"warp_model", "Warp Model", 0.0f, 5.0f, 0.0f, Unit::Choice, warp_options},
      {"warp_amount", "Warp Amount", 0.0f, 1.0f, 0.0f, Unit::Plain},
      {"quality", "Quality", 0.0f, 1.0f, 0.0f, Unit::Choice, quality_options},
      {"coarse", "Coarse", -48.0f, 127.0f, 0.0f, Unit::Semitones, {}, Curve::core(-48.0f, 43.2f)},
      {"fine", "Fine", -1.0f, 1.0f, 0.0f, Unit::Semitones, {}, Curve::two_sided(0.2f)},
      {"unison", "Unison", 1.0f, 7.0f, 1.0f, Unit::Plain},
      {"detune", "Detune", 0.0f, 100.0f, 0.0f, Unit::Plain, {}, Curve::middle(15.0f)}};
};

struct WavetableScalar : WavetableInfo {
  static constexpr ModuleInfo info = {"wavetable", "Wavetable", inlets, outlets, params, "Oscillators", "Wavetables with Warp; factory tables and user .wav / .wt import.", true};

  static std::shared_ptr<const WavetableData> load(const pmo::Json& data, const pmo::Setup& setup);

  void prepare(const pmo::Setup& setup) { state_.prepare_state(setup.sample_rate); }
  void reset() { state_.reset_all(); }
  WavetableState& state() { return state_; }
  const WavetableState& state() const { return state_; }

  void process(const pmo::LaneIo& io) {
    const WavetableData* data = io.data<WavetableData>();
    const int n_frames = data ? data->frames : 0;
    const int model = int(io.value(kWarpModel) + 0.5f);
    const bool raw = io.value(kQuality) > 0.5f;
    const bool pitch_connected = io.connected(kPitch);
    const bool fm_connected = io.connected(kFm);
    const bool pm_connected = io.connected(kPm);
    const bool phase_connected = io.connected(kPhaseIn);
    const bool coarse_steady = io.frames > 0 && io.steady(kCoarse);
    const bool fine_steady = io.frames > 0 && io.steady(kFine);
    const bool detune_steady = io.frames > 0 && io.steady(kDetune);
    const float sr = state_.sample_rate;
    float block_inc = 0.0f;
    if (!pitch_connected && coarse_steady && fine_steady) {
      const float note = io.value(kCoarse) + io.value(kFine);
      block_inc = math::note_to_freq(note) / sr;
    }
    const bool block_pitch = !pitch_connected && coarse_steady && fine_steady;
    const float* pitch_in = io.in(kPitch);
    const float* fm_in = io.in(kFm);
    const float* pm_in = io.in(kPm);
    const float* phase_in = io.in(kPhaseIn);
    const float* reset_in = io.in(kReset);
    const float* frame_p = io.param(kFrame);
    const float* warp_p = io.param(kWarpAmount);
    const float* coarse_p = io.param(kCoarse);
    const float* fine_p = io.param(kFine);
    const float* unison_p = io.param(kUnison);
    const float* detune_p = io.param(kDetune);
    float* out = io.out(kOut);
    float* phase_out = io.out(kPhase);

    const bool pre_detune = io.frames > 0 && io.steady(kDetune) && io.steady(kUnison);
    int n_uni_block = 0;
    float det_cache[8] = {};
    f4 det_f4[2] = {f4(1.0f), f4(1.0f)};
    if (pre_detune) {
      float uni_f = floor_f(unison_p[0] + 0.5f);
      if (uni_f > 7.0f) uni_f = 7.0f;
      n_uni_block = int(uni_f);
      if (n_uni_block > 1) {
        const float scale = io.value(kDetune) / float(n_uni_block - 1);
        for (int g = 0; g * 4 < n_uni_block; ++g) {
          const int base = g * 4;
          const int ng = n_uni_block - base < 4 ? n_uni_block - base : 4;
          alignas(16) float cents_l[4];
          for (int l = 0; l < 4; ++l) {
            const int v = base + (l < ng ? l : 0);
            cents_l[l] = (float(v) - float(n_uni_block - 1) * 0.5f) * scale;
          }
          const f4 det_f = math::exp2(f4::load(cents_l) * f4(1.0f / 1200.0f));
          alignas(16) float det_l[4];
          det_f.store(det_l);
          for (int l = 0; l < 4; ++l) det_cache[base + l] = det_l[l];
          det_f4[g] = det_f;
        }
      }
    }

    const bool cache_inc =
        pre_detune && block_pitch && !fm_connected && n_uni_block >= 1 && n_uni_block <= 7;
    alignas(16) float inc_vs[12] = {};
    if (cache_inc) {
      if (n_uni_block <= 1) {
        inc_vs[0] = block_inc;
      } else {
        for (int g = 0; g * 4 < n_uni_block; ++g) {
          const int base = g * 4;
          const int ng = n_uni_block - base < 4 ? n_uni_block - base : 4;
          alignas(16) float det_l[4];
          for (int l = 0; l < 4; ++l) det_l[l] = det_cache[base + (l < ng ? l : 0)];
          const f4 inc_f = f4(block_inc) * f4::load(det_l);
          alignas(16) float inc_l[4];
          inc_f.store(inc_l);
          for (int l = 0; l < 4; ++l) inc_vs[base + l] = inc_l[l];
        }
      }
    }
    const float release_factor = 1.0f - state_.release;
    const f4 hold_frames_f(float(state_.hold_frames));
    const float frame_max = n_frames > 0 ? float(n_frames - 1) : 0.0f;
    const bool frame_steady = io.frames > 0 && io.steady(kFrame);
    int block_frame_lo = 0;
    float block_frame_frac = 0.0f;
    int block_frame_hi = 0;
    if (frame_steady) {
      float frame_now = frame_p[0];
      if (!(frame_now > 0.0f)) frame_now = 0.0f;
      if (frame_now > frame_max) frame_now = frame_max;
      block_frame_lo = int(floor_f(frame_now));
      block_frame_frac = frame_now - float(block_frame_lo);
      block_frame_hi = block_frame_lo + 1 < n_frames ? block_frame_lo + 1 : block_frame_lo;
    }
#if defined(PMO_WT_HAS_AVX2)
    const bool warp_steady = io.frames > 0 && io.steady(kWarpAmount);
    const float fast_warp_amount = warp_steady ? warp_p[0] : 0.0f;
    const bool fast_warp_now = block_inc < 0.06f;
    const bool fast_path =
        data != nullptr && n_frames > 0 && cache_inc && pre_detune && n_uni_block == 7 &&
        unison_p[0] == 7.0f && !state_.per_copy_filters &&
        (state_.fresh || state_.prev_unison == 7) &&
        frame_steady && block_frame_frac == 0.0f && block_frame_hi == block_frame_lo && !raw &&
        !fast_warp_now && model == 2 && warp_steady && fast_warp_amount > 0.0f && std::isfinite(block_inc) &&
        block_inc > 0.0f && std::isfinite(fast_warp_amount) && !pitch_connected && !fm_connected &&
        !pm_connected && !phase_connected && !io.connected(kReset) && state_.fade_left == 0 &&
        (!state_.have_out || !state_.path_warp);
    if (fast_path && __builtin_cpu_supports("avx2")) {
      if (!state_.avx_active) {
        state_.sync_f4_to_avx();
        state_.avx_active = true;
      }
      process_squeeze7(io, *data, block_frame_lo, fast_warp_amount, inc_vs);
      return;
    }
    if (state_.avx_active) {
      state_.sync_avx_to_f4();
      state_.avx_active = false;
    }
#endif

    for (int i = 0; i < io.frames; ++i) {
      const bool rise = state_.gate.step(reset_in[i]) == Edge::Rise;
      const float raw_uni = unison_p[i];
      float uni_f = pre_detune && n_uni_block > 0 ? float(n_uni_block)
                                                   : floor_f(raw_uni + 0.5f);
      if (uni_f < 1.0f) uni_f = 1.0f;
      if (uni_f > 7.0f) uni_f = 7.0f;
      const int n_uni = int(uni_f);
      if (i == 0 && state_.fresh) {
        for (int v = 1; v < WavetableState::kVoices; ++v)
          state_.phase[v] = double(io.rng().uniform());
        state_.fresh = false;
        state_.prev_unison = n_uni;
      }
      if (rise) {
        for (int v = 0; v < WavetableState::kVoices; ++v) state_.phase[v] = 0.0;
        for (int g = 0; g < 2; ++g) {
          state_.prev_read[g] = f4(0.0f);
          state_.peak_slope[g] = f4(0.0f);
          state_.have_prev[g] = f4(0.0f);
          state_.hold_left[g] = f4(0.0f);
        }
        state_.prev_unison = n_uni;
        state_.path_warp = false;
        state_.have_out = false;
        state_.fade_old_warp = false;
        state_.fade_left = 0;
        state_.fade_old_amount = 0.0f;
        state_.last_warp_amount = 0.0f;
        state_.clear_filters = true;
        state_.per_copy_filters = false;
      }
      if (!state_.per_copy_filters && (n_uni != state_.prev_unison || raw_uni != float(n_uni))) {
        state_.enter_per_copy_filters(state_.prev_unison);
      }
      if (n_uni > state_.prev_unison) {
        for (int v = state_.prev_unison; v != n_uni; ++v) state_.copy_voice(0, v);
      }
      state_.prev_unison = n_uni;
      const float inc_base = block_pitch ? block_inc
                                         : math::note_to_freq(coarse_p[i] + fine_p[i] + pitch_in[i]) / sr;
      const float fm_factor = fm_connected ? (1.0f + fm_in[i]) : 1.0f;
      const float inc_signed = inc_base * fm_factor;
      const float detune_now = detune_p[i];
      const float warp_amount = warp_p[i];
      const bool warp_now = !raw && model > 0 && warp_amount > 0.0f && inc_base < 0.06f;
      if (!state_.have_out) {
        state_.path_warp = warp_now;
        state_.have_out = true;
      } else if (warp_now != state_.path_warp) {
        state_.fade_old_warp = state_.path_warp;
        state_.fade_old_amount = state_.last_warp_amount;
        state_.path_warp = warp_now;
        state_.fade_left = kPathFadeFrames;
      }
      state_.last_warp_amount = warp_amount;
      const bool fade_active = state_.fade_left > 0;
      const bool need_warp = !raw && (warp_now || (fade_active && state_.fade_old_warp));
      const bool need_mip = !raw && (!warp_now || (fade_active && !state_.fade_old_warp));
      int frame_lo;
      float frame_frac;
      int frame_hi;
      if (frame_steady) {
        frame_lo = block_frame_lo;
        frame_frac = block_frame_frac;
        frame_hi = block_frame_hi;
      } else {
        float frame_now = frame_p[i];
        if (!(frame_now > 0.0f)) frame_now = 0.0f;
        if (frame_now > frame_max) frame_now = frame_max;
        frame_lo = int(floor_f(frame_now));
        frame_frac = frame_now - float(frame_lo);
        frame_hi = frame_lo + 1 < n_frames ? frame_lo + 1 : frame_lo;
      }
      phase_out[i] = phase_to_out(state_.phase[0]);
      const int padded_uni = (n_uni + 3) & ~3;
      double read_ds[8] = {};
      float rfs[8];
      float warped_hards[8];
      float slopes[8];
      if (!cache_inc) {
        if (n_uni <= 1) {
          inc_vs[0] = inc_signed * 1.0f;
        } else {
          const bool cached = pre_detune && n_uni == n_uni_block;
          if (cached) {
            for (int g = 0; g * 4 < n_uni; ++g) {
              const f4 inc_f = f4(inc_signed) * det_f4[g];
              inc_f.store(&inc_vs[g * 4]);
            }
          } else {
            const float detune_val = detune_steady ? io.value(kDetune) : detune_now;
            const float scale = detune_val / float(n_uni - 1);
            for (int g = 0; g * 4 < n_uni; ++g) {
              const int base = g * 4;
              const int ng = n_uni - base < 4 ? n_uni - base : 4;
              alignas(16) float cents_l[4];
              for (int l = 0; l < 4; ++l) {
                const int v = base + (l < ng ? l : 0);
                cents_l[l] = (float(v) - float(n_uni - 1) * 0.5f) * scale;
              }
              const f4 det_f = math::exp2(f4::load(cents_l) * f4(1.0f / 1200.0f));
              const f4 inc_f = f4(inc_signed) * det_f;
              inc_f.store(&inc_vs[base]);
            }
          }
        }
      }
      const double pm_d = double(pm_in[i]);
      if (!phase_connected) {
        const simde__m128d pmv = simde_mm_set1_pd(pm_d);
        int v = 0;
        for (; v + 1 < n_uni; v += 2) {
          const simde__m128d p = simde_mm_loadu_pd(&state_.phase[v]);
          const simde__m128d incv = simde_mm_cvtps_pd(simde_mm_loadu_ps(&inc_vs[v]));
          update_phase_pair(read_ds, rfs, state_.phase, v, p, simde_mm_add_pd(p, pmv), incv);
        }
        if (v < n_uni) {
          const double p0 = state_.phase[v];
          const double read0 = p0 + pm_d;
          const double rd0 = read0 - floor_d(read0);
          read_ds[v] = read0;
          rfs[v] = float(rd0 >= 0.0 && rd0 < 1.0 ? rd0 : 0.0);
          double np0 = p0 + double(inc_vs[v]);
          np0 -= floor_d(np0);
          state_.phase[v] = np0 >= 0.0 && np0 < 1.0 ? np0 : 0.0;
        }
      } else {
        const double phase_d = double(phase_in[i]);
        {
          const double p0 = state_.phase[0];
          const double read0 = (phase_d + (p0 - p0)) + pm_d;
          const double rd0 = read0 - floor_d(read0);
          read_ds[0] = read0;
          rfs[0] = float(rd0 >= 0.0 && rd0 < 1.0 ? rd0 : 0.0);
          double np0 = p0 + double(inc_vs[0]);
          np0 -= floor_d(np0);
          state_.phase[0] = np0 >= 0.0 && np0 < 1.0 ? np0 : 0.0;
        }
        const simde__m128d phasev = simde_mm_set1_pd(phase_d);
        const simde__m128d phase0v = simde_mm_set1_pd(state_.phase[0]);
        const simde__m128d pmv = simde_mm_set1_pd(pm_d);
        int v = 1;
        for (; v + 1 < n_uni; v += 2) {
          const simde__m128d p = simde_mm_loadu_pd(&state_.phase[v]);
          const simde__m128d incv = simde_mm_cvtps_pd(simde_mm_loadu_ps(&inc_vs[v]));
          const simde__m128d diff = simde_mm_sub_pd(p, phase0v);
          const simde__m128d read = simde_mm_add_pd(simde_mm_add_pd(phasev, diff), pmv);
          update_phase_pair(read_ds, rfs, state_.phase, v, p, read, incv);
        }
        if (v < n_uni) {
          const double p0 = state_.phase[v];
          const double read0 = (phase_d + (p0 - state_.phase[0])) + pm_d;
          const double rd0 = read0 - floor_d(read0);
          read_ds[v] = read0;
          rfs[v] = float(rd0 >= 0.0 && rd0 < 1.0 ? rd0 : 0.0);
          double np0 = p0 + double(inc_vs[v]);
          np0 -= floor_d(np0);
          state_.phase[v] = np0 >= 0.0 && np0 < 1.0 ? np0 : 0.0;
        }
      }
      for (int v = n_uni; v < padded_uni; ++v) {
        const int src = v & ~3;
        read_ds[v] = read_ds[src];
        rfs[v] = rfs[src];
      }
      if (need_mip || raw) {
        const bool fast_squeeze_pre = model == 2 && warp_amount > 0.0f;
        const float warp_a_pre = warp_amount < 1.0f ? warp_amount : 1.0f;
        const f4 squeeze_coef_pre = f4(warp_a_pre) * f4(0.07957747155f);
        const f4 amount_f_pre(warp_amount);
        for (int g = 0; g * 4 < n_uni; ++g) {
          const int base = g * 4;
          alignas(16) float rfl[4];
          alignas(16) float inc_l[4];
          for (int l = 0; l < 4; ++l) {
            rfl[l] = rfs[base + l];
            inc_l[l] = inc_vs[base + l];
          }
          const f4 rf_f = f4::load(rfl);
          const f4 inc_f = f4::load(inc_l);
          const f4 warped_hard_f =
              fast_squeeze_pre
                  ? rf_f - squeeze_coef_pre * sin_two_pi_unit(rf_f)
                  : warp_phase4(model, amount_f_pre, rf_f);
          alignas(16) float wh_l[4];
          warped_hard_f.store(wh_l);
          f4 slope = select(inc_f < f4(0.0f), -inc_f, inc_f);
          f4 d = warped_hard_f - state_.prev_read[g];
          d = select(d > f4(0.5f), d - f4(1.0f), d);
          d = select(d < f4(-0.5f), d + f4(1.0f), d);
          const f4 dabs = select(d < f4(0.0f), -d, d);
          slope = select(state_.have_prev[g] > f4(0.5f), dabs, slope);
          state_.prev_read[g] = warped_hard_f;
          state_.have_prev[g] = f4(1.0f);
          const f4 peak = state_.peak_slope[g];
          const f4 holdl = state_.hold_left[g];
          const m4 cond = slope >= peak * f4(0.95f);
          const f4 peak_max = select(slope > peak, slope, peak);
          const f4 held = peak * f4(release_factor);
          const f4 fallback = select(slope > held, slope, held);
          const m4 hold_pos = holdl > f4(0.0f);
          const f4 new_peak = select(cond, peak_max, select(hold_pos, peak, fallback));
          const f4 new_hold = select(cond, hold_frames_f,
                                     select(hold_pos, holdl - f4(1.0f), holdl));
          state_.peak_slope[g] = new_peak;
          state_.hold_left[g] = new_hold;
          alignas(16) float peak_l[4];
          new_peak.store(peak_l);
          for (int l = 0; l < 4; ++l) {
            warped_hards[base + l] = wh_l[l];
            slopes[base + l] = peak_l[l];
          }
        }
      }
      float warp_vals[8] = {};
      float mip_vals[8] = {};
      float raw_vals[8] = {};
      float warp_sum = 0.0f;
      bool have_warp_sum = false;
      if (data != nullptr && n_frames > 0) {
        if (raw) {
          for (int v = 0; v < n_uni; ++v) {
            const float warped_hard = warped_hards[v];
            const float a_ = read_frame_raw(*data, frame_lo, warped_hard);
            raw_vals[v] = (frame_frac > 0.0f && frame_hi != frame_lo)
                              ? a_ + (read_frame_raw(*data, frame_hi, warped_hard) - a_) * frame_frac
                              : a_;
          }
        }
        if (need_warp) {
          if (state_.clear_filters) {
            for (int g = 0; g < 2; ++g) {
              for (int s = 0; s < 4; ++s) state_.down[s][g].reset();
              for (int s = 0; s < 6; ++s) {
                state_.lp_s1[g][s] = f4(0.0f);
                state_.lp_s2[g][s] = f4(0.0f);
              }
            }
            state_.clear_filters = false;
          }
          const float warp_render_amount = warp_now ? warp_amount : state_.fade_old_amount;
          const f4 amount_f(warp_render_amount);
          const f4* lo_table = data->level0_cubic(frame_lo);
          const bool frame_blend = frame_frac > 0.0f && frame_hi != frame_lo;
          const f4* hi_table = frame_blend ? data->level0_cubic(frame_hi) : lo_table;
          const f4 frame_frac_f(frame_frac);
          const bool shared_filter = !state_.per_copy_filters;
          float sum_subs[16] = {};
          for (int g = 0; g * 4 < n_uni; ++g) {
            const int base = g * 4;
            double rd_l[4];
            double steps_l[4];
            alignas(16) float inc_l[4];
            for (int l = 0; l < 4; ++l) {
              const int v = base + l;
              const float inc_here = inc_vs[v];
              const double step = double(inc_here) * 0.0625;
              inc_l[l] = inc_here;
              rd_l[l] = read_ds[v];
              steps_l[l] = step;
            }
            const f4 inc_f = f4::load(inc_l);
            f4 xs[16];
            warp_positions(model, amount_f, rd_l, steps_l, inc_f, xs);
            f4 subs[16];
            cubic_read_frames16(&lo_table, true, &hi_table, true, frame_blend, frame_frac_f, xs,
                                subs);
            if (shared_filter) {
              const int ng = n_uni - base < 4 ? n_uni - base : 4;
              for (int j = 0; j < 16; ++j) {
                alignas(16) float sl[4];
                subs[j].store(sl);
                float acc = sum_subs[j];
                for (int l = 0; l < ng; ++l) acc += sl[l];
                sum_subs[j] = acc;
              }
            } else {
              f4 stage[8];
              for (int j = 0; j < 8; ++j)
                stage[j] = state_.down[0][g].process(subs[2 * j], subs[2 * j + 1]);
              f4 st4[4];
              for (int j = 0; j < 4; ++j)
                st4[j] = state_.down[1][g].process(stage[2 * j], stage[2 * j + 1]);
              const f4 s0 = state_.down[2][g].process(st4[0], st4[1]);
              const f4 s1 = state_.down[2][g].process(st4[2], st4[3]);
              f4 value = state_.lowpass_vec(g, state_.down[3][g].process(s0, s1));
              value = min(f4(1.5f), max(f4(-1.5f), value));
              alignas(16) float vf[4];
              value.store(vf);
              for (int l = 0; l < 4; ++l) warp_vals[base + l] = vf[l];
            }
          }
          if (shared_filter) {
            f4 stage[8];
            for (int j = 0; j < 8; ++j)
              stage[j] = state_.down[0][0].process(f4(sum_subs[2 * j]), f4(sum_subs[2 * j + 1]));
            f4 st4[4];
            for (int j = 0; j < 4; ++j)
              st4[j] = state_.down[1][0].process(stage[2 * j], stage[2 * j + 1]);
            const f4 s0 = state_.down[2][0].process(st4[0], st4[1]);
            const f4 s1 = state_.down[2][0].process(st4[2], st4[3]);
            const f4 value = state_.lowpass_vec(0, state_.down[3][0].process(s0, s1));
            const float lim = 1.5f * float(n_uni);
            alignas(16) float vf[4];
            value.store(vf);
            float v0 = vf[0];
            if (v0 > lim) v0 = lim;
            if (v0 < -lim) v0 = -lim;
            warp_sum = v0;
            have_warp_sum = true;
          }
        }
        if (need_mip) {
          const float mip_render_amount = warp_now ? state_.fade_old_amount : warp_amount;
          const bool mip_amount_differs = mip_render_amount != warp_amount;
          const bool mip_fast_squeeze = model == 2 && mip_render_amount > 0.0f;
          const float mip_warp_a = mip_render_amount < 1.0f ? mip_render_amount : 1.0f;
          const f4 mip_squeeze_coef = f4(mip_warp_a) * f4(0.07957747155f);
          const f4 mip_amount_f(mip_render_amount);
          for (int g = 0; g * 4 < n_uni; ++g) {
            const int base = g * 4;
            int lvl_lo[4];
            int lvl_hi[4];
            float mix_l[4];
            float rf_l[4];
            float inc_l[4];
            float slope_l[4];
            for (int l = 0; l < 4; ++l) {
              slope_l[l] = slopes[base + l];
              rf_l[l] = rfs[base + l];
              inc_l[l] = inc_vs[base + l];
            }
            mip_selection4(f4::load(slope_l), lvl_lo, lvl_hi, mix_l);
            f4 warped_f;
            const f4 rf_f = f4::load(rf_l);
            const f4 inc_f = f4::load(inc_l);
            if (mip_amount_differs) {
              warped_f = mip_fast_squeeze
                             ? rf_f - mip_squeeze_coef * sin_two_pi_unit(rf_f)
                             : warp_phase_clean4(model, mip_amount_f, rf_f, inc_f);
            } else if (model == 1 || model == 3 || model == 4) {
              warped_f = warp_phase_clean4(model, f4(warp_amount), rf_f, inc_f);
            } else {
              alignas(16) float wl[4];
              for (int l = 0; l < 4; ++l) wl[l] = warped_hards[base + l];
              warped_f = f4::load(wl);
            }
            f4 a_ = read_frame_clean_lanes4(*data, frame_lo, lvl_lo, lvl_hi, mix_l, warped_f);
            if (frame_frac > 0.0f && frame_hi != frame_lo) {
              const f4 b_ =
                  read_frame_clean_lanes4(*data, frame_hi, lvl_lo, lvl_hi, mix_l, warped_f);
              a_ = a_ + (b_ - a_) * f4(frame_frac);
            }
            alignas(16) float vf[4];
            a_.store(vf);
            for (int l = 0; l < 4; ++l) mip_vals[base + l] = vf[l];
          }
        }
      }
      float outv = 0.0f;
      if (raw) {
        float sum = 0.0f;
        for (int v = 0; v < n_uni; ++v) sum += raw_vals[v];
        outv = sum * kInvSqrtUnison[n_uni - 1];
      } else if (fade_active) {
        float mip_sum = 0.0f;
        if (need_mip) {
          for (int v = 0; v < n_uni; ++v) mip_sum += mip_vals[v];
        }
        float w_sum = warp_sum;
        if (need_warp && !have_warp_sum) {
          w_sum = 0.0f;
          for (int v = 0; v < n_uni; ++v) w_sum += warp_vals[v];
        }
        const float new_out = (warp_now ? w_sum : mip_sum) * kInvSqrtUnison[n_uni - 1];
        const float old_out = (state_.fade_old_warp ? w_sum : mip_sum) * kInvSqrtUnison[n_uni - 1];
        const float w = float(state_.fade_left) * (1.0f / float(kPathFadeFrames));
        outv = state_.fade_left >= kPathFadeFrames
                   ? old_out
                   : new_out + (old_out - new_out) * w;
        --state_.fade_left;
      } else {
        float sum = 0.0f;
        if (warp_now) {
          if (have_warp_sum) {
            sum = warp_sum;
          } else {
            for (int v = 0; v < n_uni; ++v) sum += warp_vals[v];
          }
        } else {
          for (int v = 0; v < n_uni; ++v) sum += mip_vals[v];
        }
        outv = sum * kInvSqrtUnison[n_uni - 1];
      }
      out[i] = outv;
    }
  }

 private:
#if defined(PMO_WT_HAS_AVX2)
  PMO_WT_AVX2_FN void process_squeeze7(const pmo::LaneIo& io, const WavetableData& data,
                                       int frame_lo, float warp_amount,
                                       const float* inc_vs) {
    if (state_.fresh) {
      for (int v = 1; v < WavetableState::kVoices; ++v)
        state_.phase[v] = double(io.rng().uniform());
      state_.fresh = false;
    }
    state_.gate.reset();
    state_.prev_unison = 7;
    if (!state_.have_out) {
      state_.path_warp = false;
      state_.have_out = true;
    }
    state_.last_warp_amount = warp_amount;
    const float warp_a = warp_amount < 1.0f ? warp_amount : 1.0f;
    const __m256 coef =
        _mm256_mul_ps(_mm256_set1_ps(warp_a), _mm256_set1_ps(0.07957747155f));
    const __m256d inc0 = _mm256_cvtps_pd(_mm_loadu_ps(inc_vs));
    const __m256d inc1 = _mm256_cvtps_pd(_mm_loadu_ps(inc_vs + 4));
    const __m256 inc_f = _mm256_loadu_ps(inc_vs);
    const __m256 zero = _mm256_setzero_ps();
    const __m256 one = _mm256_set1_ps(1.0f);
    const __m256 half = _mm256_set1_ps(0.5f);
    const __m256 nhalf = _mm256_set1_ps(-0.5f);
    const __m256 sign = _mm256_set1_ps(-0.0f);
    const __m256 release_factor = _mm256_set1_ps(1.0f - state_.release);
    const __m256 hold_frames_f = _mm256_set1_ps(float(state_.hold_frames));
    __m256 prev_read = _mm256_load_ps(state_.avx.prev_read);
    __m256 peak_slope = _mm256_load_ps(state_.avx.peak_slope);
    __m256 have_prev = _mm256_load_ps(state_.avx.have_prev);
    __m256 hold_left = _mm256_load_ps(state_.avx.hold_left);
    float* out = io.out(WavetableScalar::kOut);
    float* phase_out = io.out(WavetableScalar::kPhase);
    for (int i = 0; i < io.frames; ++i) {
      phase_out[i] = phase_to_out(state_.phase[0]);
      const __m256d p0 = _mm256_loadu_pd(&state_.phase[0]);
      const __m256d p1 = _mm256_loadu_pd(&state_.phase[4]);
      const __m256 rfs = _mm256_insertf128_ps(
          _mm256_castps128_ps256(_mm256_cvtpd_ps(p0)), _mm256_cvtpd_ps(p1), 1);
      const __m256 warped_hard = _mm256_sub_ps(rfs, _mm256_mul_ps(coef, f8_sin_unit(rfs)));
      __m256 d = _mm256_sub_ps(warped_hard, prev_read);
      d = f8_select(f8_gt(d, half), _mm256_sub_ps(d, one), d);
      d = f8_select(f8_lt(d, nhalf), _mm256_add_ps(d, one), d);
      const __m256 dabs = f8_select(f8_lt(d, zero), _mm256_xor_ps(d, sign), d);
      __m256 slope = f8_select(f8_lt(inc_f, zero), _mm256_xor_ps(inc_f, sign), inc_f);
      slope = f8_select(f8_gt(have_prev, half), dabs, slope);
      prev_read = warped_hard;
      have_prev = one;
      const __m256 cond = f8_ge(slope, _mm256_mul_ps(peak_slope, _mm256_set1_ps(0.95f)));
      const __m256 peak_max = f8_select(f8_gt(slope, peak_slope), slope, peak_slope);
      const __m256 held = _mm256_mul_ps(peak_slope, release_factor);
      const __m256 fallback = f8_select(f8_gt(slope, held), slope, held);
      const __m256 hold_pos = f8_gt(hold_left, zero);
      const __m256 new_peak =
          f8_select(cond, peak_max, f8_select(hold_pos, peak_slope, fallback));
      const __m256 new_hold = f8_select(
          cond, hold_frames_f,
          f8_select(hold_pos, _mm256_sub_ps(hold_left, one), hold_left));
      peak_slope = new_peak;
      hold_left = new_hold;
      int lvl_lo[8];
      int lvl_hi[8];
      float mix_l[8];
      const bool capped = f8_mip_selection(new_peak, lvl_lo, lvl_hi, mix_l);
      const __m256 value =
          capped ? f8_hermite_padded(data.level(frame_lo, 10), kLevelSizes[10], warped_hard)
                 : f8_read_frame_clean(data, frame_lo, lvl_lo, lvl_hi, mix_l, warped_hard);
      alignas(32) float vals[8];
      _mm256_store_ps(vals, value);
      float sum = 0.0f;
      for (int v = 0; v < 7; ++v) sum += vals[v];
      out[i] = sum * kInvSqrtUnison[6];
      const __m256d zero_d = _mm256_setzero_pd();
      const __m256d one_d = _mm256_set1_pd(1.0);
      const __m256d raw0 = _mm256_add_pd(p0, inc0);
      const __m256d np0 = _mm256_sub_pd(raw0, _mm256_floor_pd(raw0));
      const __m256d valid0 = _mm256_and_pd(
          _mm256_cmp_pd(np0, zero_d, _CMP_GE_OQ), _mm256_cmp_pd(np0, one_d, _CMP_LT_OQ));
      _mm256_storeu_pd(&state_.phase[0], _mm256_and_pd(np0, valid0));
      const __m256d raw1 = _mm256_add_pd(p1, inc1);
      const __m256d np1 = _mm256_sub_pd(raw1, _mm256_floor_pd(raw1));
      const __m256d valid1 = _mm256_and_pd(
          _mm256_cmp_pd(np1, zero_d, _CMP_GE_OQ), _mm256_cmp_pd(np1, one_d, _CMP_LT_OQ));
      _mm256_storeu_pd(&state_.phase[4], _mm256_and_pd(np1, valid1));
    }
    _mm256_store_ps(state_.avx.prev_read, prev_read);
    _mm256_store_ps(state_.avx.peak_slope, peak_slope);
    _mm256_store_ps(state_.avx.have_prev, have_prev);
    _mm256_store_ps(state_.avx.hold_left, hold_left);
  }
#endif

  WavetableState state_;
};

}
