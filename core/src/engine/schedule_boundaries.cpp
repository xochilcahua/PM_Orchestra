// SPDX-License-Identifier: GPL-3.0-or-later
#include "schedule.h"

#include <pmo/dsp/pan.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace pmo {

void BoundaryState::prepare(int p, int block_frames, int blocks_in_window, float sample_rate) {
  polyphony = p;
  block = block_frames;
  window_blocks = blocks_in_window;
  window = uint32_t(blocks_in_window);
  peak_blocks = uint32_t((RecentPeak::frames_held(sample_rate) + block_frames - 1) / block_frames);
  minq.assign(size_t(p), MonoQueue{});
  maxq.assign(size_t(p), MonoQueue{});
  for (int l = 0; l < p; ++l) {
    minq[size_t(l)].init(uint32_t(blocks_in_window));
    maxq[size_t(l)].init(uint32_t(blocks_in_window));
  }
  seen.assign(size_t(p), 0);
  silence_from.assign(size_t(p), 0);
  quiet_run.assign(size_t(p), 0);
  bad.assign(size_t(p), 0);
  block_min.assign(size_t(p), 0.0f);
  block_max.assign(size_t(p), 0.0f);
  lasts.assign(size_t(p), {});
  peaks.assign(size_t(p), {});
  for (ClickFade& fade : fades) fade.prepare(sample_rate);
}

void BoundaryState::reset_lane(int lane) {
  minq[size_t(lane)].clear();
  maxq[size_t(lane)].clear();
  seen[size_t(lane)] = 0;
  silence_from[size_t(lane)] = 0;
  quiet_run[size_t(lane)] = 0;
  bad[size_t(lane)] = 0;
  block_min[size_t(lane)] = 0.0f;
  block_max[size_t(lane)] = 0.0f;
  lasts[size_t(lane)] = {};
  peaks[size_t(lane)] = {};
}

void BoundaryState::restart_silence_check(int lane) {
  silence_from[size_t(lane)] = seen[size_t(lane)];
  quiet_run[size_t(lane)] = 0;
}

void BoundaryState::fade_out_lane(int lane) {
  for (size_t side = 0; side < fades.size(); ++side) {
    const LastSamples last = lasts[size_t(lane)][side].within_range();
    const float loudest = peaks[size_t(lane)][side].value();
    fades[side].add_for_age(last.newest, last.slope(),
                            ClickFade::room_for_slope(last.newest, last.slope(), loudest),
                            last.jumped(loudest), float(seen[size_t(lane)]) * float(block));
  }
}

void CompiledSchedule::Impl::add_correction_for_lane(int lane) {
  for (BoundaryState& st : boundaries)
    if (lane < st.polyphony) st.fade_out_lane(lane);
}

void CompiledSchedule::Impl::guard_lane(int lane) {
  if (lane < 0 || lane >= polyphony) return;
  const int owner = lane_owner[size_t(lane)];
  if (owner < 0) return;
  Voice* v = &voices[size_t(owner)];
  ++guard_events;
  if (!in_poly()) guard_reconcile = true;
  end_voice_natural(v, false, false);
}

namespace {

template <bool PerVoice>
inline float boundary_read(const f4* base, int i, int lane) {
  if constexpr (PerVoice) {
    alignas(16) float lanes[4];
    simde_mm_store_ps(lanes, base[i].v);
    return lanes[lane];
  } else {
    return simde_mm_cvtss_f32(base[i].v);
  }
}

inline float lane0_of(const f4* base, int i) { return simde_mm_cvtss_f32(base[i].v); }

}

void CompiledSchedule::Impl::render_boundary(int bi) {
  BoundaryPlan& plan = boundary_plans[size_t(bi)];
  BoundaryState& st = boundaries[size_t(bi)];
  const int frames = block;
  const f4* in_from[3] = {plan.in[0].from ? plan.in[0].from : zeros.data(),
                          plan.in[1].from ? plan.in[1].from : zeros.data(),
                          plan.in[2].from ? plan.in[2].from : zeros.data()};
  const bool pv[3] = {plan.in[0].per_voice, plan.in[1].per_voice, plan.in[2].per_voice};
  const float amt[3] = {plan.in[0].amount, plan.in[1].amount, plan.in[2].amount};
  for (int lane = 0; lane < st.polyphony; ++lane) {
    st.bad[size_t(lane)] = 0;
    st.block_min[size_t(lane)] = std::numeric_limits<float>::infinity();
    st.block_max[size_t(lane)] = -std::numeric_limits<float>::infinity();
  }
  float shared_gl[kMaxFrames] = {};
  float shared_gr[kMaxFrames] = {};
  float shared_const_gl = 0.0f;
  float shared_const_gr = 0.0f;
  bool shared_pan_constant = false;
  bool shared_pan_nonfinite = false;
  if (plan.voice_mix && !pv[2]) {
    const float p0 = lane0_of(in_from[2], 0) * amt[2];
    bool constant = true;
    for (int i = 0; i < frames; ++i) {
      const float value = lane0_of(in_from[2], i) * amt[2];
      if (!std::isfinite(value)) shared_pan_nonfinite = true;
      if (value != p0) constant = false;
    }
    shared_pan_constant = constant;
    if (constant) {
      dsp::equal_power_pan(p0, shared_const_gl, shared_const_gr);
    } else {
      for (int i = 0; i < frames; ++i)
        dsp::equal_power_pan(lane0_of(in_from[2], i) * amt[2], shared_gl[i], shared_gr[i]);
    }
  }
  if (plan.voice_mix) {
    auto scan = [&]<bool LV, bool RV, bool PV>() {
      for (int g = 0; g < groups; ++g) {
        const f4* lvbase = LV ? in_from[0] + size_t(g) * size_t(frames) : in_from[0];
        const f4* rvbase = RV ? in_from[1] + size_t(g) * size_t(frames) : in_from[1];
        const f4* pvbase = PV ? in_from[2] + size_t(g) * size_t(frames) : in_from[2];
        for (int l = 0; l < kLanes; ++l) {
          const int lane = g * kLanes + l;
          if (lane >= polyphony || lane_owner[size_t(lane)] < 0) continue;
          float mn = std::numeric_limits<float>::infinity();
          float mx = -std::numeric_limits<float>::infinity();
          bool bad = false;
          for (int i = 0; i < frames; ++i) {
            const float lv = boundary_read<LV>(lvbase, i, l);
            const float rv = boundary_read<RV>(rvbase, i, l);
            if constexpr (PV) {
              if (!std::isfinite(boundary_read<true>(pvbase, i, l))) bad = true;
            } else {
              if (shared_pan_nonfinite) bad = true;
            }
            if (!std::isfinite(lv)) {
              bad = true;
            } else {
              mn = std::min(mn, lv);
              mx = std::max(mx, lv);
            }
            if (!std::isfinite(rv)) {
              bad = true;
            } else {
              mn = std::min(mn, rv);
              mx = std::max(mx, rv);
            }
          }
          if (bad) {
            st.bad[size_t(lane)] = 1;
          } else if (std::isfinite(mn) && std::isfinite(mx)) {
            st.block_min[size_t(lane)] = mn;
            st.block_max[size_t(lane)] = mx;
          }
        }
      }
    };
    const int mask = (pv[0] ? 4 : 0) | (pv[1] ? 2 : 0) | (pv[2] ? 1 : 0);
    if (mask == 0) scan.template operator()<false, false, false>();
    else if (mask == 1) scan.template operator()<false, false, true>();
    else if (mask == 2) scan.template operator()<false, true, false>();
    else if (mask == 3) scan.template operator()<false, true, true>();
    else if (mask == 4) scan.template operator()<true, false, false>();
    else if (mask == 5) scan.template operator()<true, false, true>();
    else if (mask == 6) scan.template operator()<true, true, false>();
    else scan.template operator()<true, true, true>();
  } else {
    for (int g = 0; g < groups; ++g) {
      for (int l = 0; l < kLanes; ++l) {
        const int lane = g * kLanes + l;
        if (lane >= polyphony || lane_owner[size_t(lane)] < 0) continue;
        float mn = std::numeric_limits<float>::infinity();
        float mx = -std::numeric_limits<float>::infinity();
        bool bad = false;
        for (int i = 0; i < frames; ++i) {
          for (int k = 0; k < plan.n_in; ++k) {
            const f4* base = pv[k] ? in_from[k] + size_t(g) * size_t(frames) : in_from[k];
            const float v = pv[k] ? boundary_read<true>(base, i, l) : boundary_read<false>(base, i, 0);
            if (!std::isfinite(v)) {
              bad = true;
            } else {
              mn = std::min(mn, v);
              mx = std::max(mx, v);
            }
          }
        }
        if (bad) {
          st.bad[size_t(lane)] = 1;
        } else if (std::isfinite(mn) && std::isfinite(mx)) {
          st.block_min[size_t(lane)] = mn;
          st.block_max[size_t(lane)] = mx;
        }
      }
    }
  }
  for (int lane = 0; lane < st.polyphony; ++lane)
    if (st.bad[size_t(lane)] && lane_owner[size_t(lane)] >= 0) guard_lane(lane);
  for (int g = 0; g < groups; ++g) {
    for (int l = 0; l < kLanes; ++l) {
      const int lane = g * kLanes + l;
      if (lane >= polyphony || lane_owner[size_t(lane)] < 0) continue;
      if (st.bad[size_t(lane)]) continue;
      const float mn = st.block_min[size_t(lane)];
      const float mx = st.block_max[size_t(lane)];
      if (!std::isfinite(mn) || !std::isfinite(mx)) continue;
      st.seen[size_t(lane)] += 1;
      st.minq[size_t(lane)].push_min(mn, block_index);
      st.maxq[size_t(lane)].push_max(mx, block_index);
      st.minq[size_t(lane)].expire(block_index, st.window);
      st.maxq[size_t(lane)].expire(block_index, st.window);
      bool quiet = false;
      if (st.silence_check_full(lane) && !st.minq[size_t(lane)].empty() &&
          !st.maxq[size_t(lane)].empty())
        quiet = st.maxq[size_t(lane)].front() - st.minq[size_t(lane)].front() <= st.threshold;
      if (quiet)
        st.quiet_run[size_t(lane)] += uint64_t(frames);
      else
        st.quiet_run[size_t(lane)] = 0;
    }
  }
  if (block_index % st.peak_blocks == 0)
    for (std::array<RecentPeak, 2>& lane_peaks : st.peaks)
      for (RecentPeak& peak : lane_peaks) peak.renew();
  const int sides = plan.voice_mix ? 2 : 1;
  float sums[2][kMaxFrames];
  for (int side = 0; side < sides; ++side)
    for (int i = 0; i < frames; ++i) sums[side][i] = 0.0f;
  if (plan.voice_mix) {
    auto accumulate = [&]<bool LV, bool RV, bool PV>() {
      for (int g = 0; g < groups; ++g) {
        const f4* lvbase = LV ? in_from[0] + size_t(g) * size_t(frames) : in_from[0];
        const f4* rvbase = RV ? in_from[1] + size_t(g) * size_t(frames) : in_from[1];
        const f4* pvbase = PV ? in_from[2] + size_t(g) * size_t(frames) : in_from[2];
        for (int l = 0; l < kLanes; ++l) {
          const int lane = g * kLanes + l;
          if (lane >= polyphony || lane_owner[size_t(lane)] < 0 || st.bad[size_t(lane)]) continue;
          float gl = shared_const_gl;
          float gr = shared_const_gr;
          bool pan_constant = false;
          if constexpr (PV) {
            const float p0 = boundary_read<true>(pvbase, 0, l) * amt[2];
            pan_constant = true;
            for (int i = 1; i < frames; ++i)
              if (boundary_read<true>(pvbase, i, l) * amt[2] != p0) {
                pan_constant = false;
                break;
              }
            if (pan_constant) dsp::equal_power_pan(p0, gl, gr);
          } else {
            pan_constant = shared_pan_constant;
          }
          LastSamples last_0 = st.lasts[size_t(lane)][0];
          LastSamples last_1 = st.lasts[size_t(lane)][1];
          std::array<RecentPeak, 2>& peaks = st.peaks[size_t(lane)];
          float peak_0 = peaks[0].now;
          float peak_1 = peaks[1].now;
          for (int i = 0; i < frames; ++i) {
            const float lv = boundary_read<LV>(lvbase, i, l) * amt[0];
            const float rv = boundary_read<RV>(rvbase, i, l) * amt[1];
            if (!pan_constant) {
              if constexpr (PV) {
                dsp::equal_power_pan(boundary_read<true>(pvbase, i, l) * amt[2], gl, gr);
              } else {
                gl = shared_gl[i];
                gr = shared_gr[i];
              }
            }
            const float c0 = lv * gl;
            const float c1 = rv * gr;
            sums[0][i] += c0;
            sums[1][i] += c1;
            last_0.push(c0);
            last_1.push(c1);
            peak_0 = std::max(peak_0, std::fabs(c0));
            peak_1 = std::max(peak_1, std::fabs(c1));
          }
          st.lasts[size_t(lane)] = {last_0, last_1};
          peaks[0].now = peak_0;
          peaks[1].now = peak_1;
        }
      }
    };
    const int mask = (pv[0] ? 4 : 0) | (pv[1] ? 2 : 0) | (pv[2] ? 1 : 0);
    if (mask == 0) accumulate.template operator()<false, false, false>();
    else if (mask == 1) accumulate.template operator()<false, false, true>();
    else if (mask == 2) accumulate.template operator()<false, true, false>();
    else if (mask == 3) accumulate.template operator()<false, true, true>();
    else if (mask == 4) accumulate.template operator()<true, false, false>();
    else if (mask == 5) accumulate.template operator()<true, false, true>();
    else if (mask == 6) accumulate.template operator()<true, true, false>();
    else accumulate.template operator()<true, true, true>();
  } else {
    for (int g = 0; g < groups; ++g) {
      for (int l = 0; l < kLanes; ++l) {
        const int lane = g * kLanes + l;
        if (lane >= polyphony || lane_owner[size_t(lane)] < 0 || st.bad[size_t(lane)]) continue;
        const f4* bases[3] = {in_from[0], in_from[1], in_from[2]};
        for (int k = 0; k < 3; ++k)
          if (pv[k] && k < plan.n_in) bases[k] = in_from[k] + size_t(g) * size_t(frames);
        LastSamples last = st.lasts[size_t(lane)][0];
        float peak_0 = st.peaks[size_t(lane)][0].now;
        for (int i = 0; i < frames; ++i) {
          float v = 0.0f;
          for (int k = 0; k < plan.n_in; ++k)
            v += (pv[k] ? boundary_read<true>(bases[k], i, l)
                        : boundary_read<false>(bases[k], i, 0)) *
                 amt[k];
          sums[0][i] += v;
          last.push(v);
          peak_0 = std::max(peak_0, std::fabs(v));
        }
        st.lasts[size_t(lane)][0] = last;
        st.peaks[size_t(lane)][0].now = peak_0;
      }
    }
  }
  for (int side = 0; side < sides; ++side) {
    st.fades[size_t(side)].add_to(sums[side], frames);
    for (int i = 0; i < frames; ++i) plan.out[side][i] = f4(sums[side][i]);
  }
}

void CompiledSchedule::Impl::end_of_block() {
  double max_tail = -1.0;
  for (const BoundaryPlan& plan : boundary_plans) {
    if (!plan.voice_mix || plan.node_index < 0 || plan.max_tail_param < 0) continue;
    const NodeIo& io = ios[size_t(plan.node_index)];
    const f4* pframes = io.param_ptrs[size_t(plan.max_tail_param)];
    const float seconds = pframes ? pframes[block - 1][0] : 20.0f;
    if (std::isfinite(seconds)) max_tail = std::max(max_tail, double(std::max(seconds, 0.0f)));
  }
  if (max_tail < 0.0) max_tail = 20.0;
  const uint64_t tail_frames = uint64_t(std::llround(max_tail * internal_rate));
  const uint64_t block_end = sample_time + uint64_t(block);
  for (int lane = 0; lane < polyphony; ++lane) {
    const int owner = lane_owner[size_t(lane)];
    if (owner < 0) continue;
    Voice* v = &voices[size_t(owner)];
    if (!v->in_use || v->gated) continue;
    uint64_t max_silent = 0;
    bool event_waiting = false;
    for (const auto& np : nodes) {
      const Node& node = *np;
      if (node.is_note_in || node.instance == nullptr) continue;
      const int ms = node.instance->max_silent_frames(node.signal_per_voice ? lane : 0);
      if (ms == kEventWaiting)
        event_waiting = event_waiting || node.follows_notes;
      else if (ms > 0)
        max_silent = std::max(max_silent, uint64_t(ms));
    }
    if (event_waiting) {
      for (BoundaryState& st : boundaries)
        if (size_t(lane) < st.seen.size()) st.restart_silence_check(lane);
    }
    bool any_boundary = !boundaries.empty();
    bool quiet_all = any_boundary;
    for (const BoundaryState& st : boundaries) {
      if (size_t(lane) >= st.seen.size()) continue;
      if (!st.silence_check_full(lane) || st.quiet_run[size_t(lane)] <= max_silent) {
        quiet_all = false;
        break;
      }
    }
    if (any_boundary && quiet_all) {
      end_voice_natural(v, false);
      continue;
    }
    if (block_end >= v->gate_off_frame + tail_frames) end_voice_natural(v, true);
  }
  if (guard_reconcile) {
    guard_reconcile = false;
    current_event_frame = 0;
    if (!in_poly()) notes.reconcile_pending_mono();
    drain_notes();
  }
  if (notes.has_orphans()) {
    notes.flush_orphans();
    drain_notes();
  }
}

}
