// SPDX-License-Identifier: GPL-3.0-or-later
#include "schedule_lanes.h"

#include <pmo/dsp/finite.h>
#include <pmo/math.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace pmo {

namespace {

using detail::active_bits_of;
using detail::extra_index;
using detail::extra_used;

int scrub_feedback(const Op& op) {
  const f4 largest(std::numeric_limits<float>::max());
  int replaced = 0;
  for (int i = 0; i < op.feedback_frames; ++i) {
    const m4 finite = abs(op.from[i]) <= largest;
    op.to[i] = select(finite, op.from[i], f4(0.0f));
    if (simde_mm_movemask_ps(finite.v) != 0xF) ++replaced;
  }
  return replaced;
}

bool finish_params(const Op& op) {
  Node& node = *op.node;
  const int nparams = int(node.params.size());
  NodeIo& io = *op.io;
  bool changed_choice = false;
  for (int p = 0; p < nparams; ++p)
    for (int g = 0; g < node.groups; ++g) {
      const LaneBits steady = node.params[size_t(p)].finish_block(g);
      io.steady[size_t(g) * size_t(nparams) + size_t(p)] = steady;
      if (node.is_note_in && steady != kAllLanes) changed_choice = true;
    }
  return changed_choice;
}

void sum_cables(const Op& op, const CompiledSchedule::Impl& impl) {
  const int frames = impl.block;
  const int groups = op.per_voice ? impl.groups : 1;
  for (int g = 0; g < groups; ++g) {
    if (op.per_voice && active_bits_of(impl, g) == 0) continue;
    f4* dst = op.to + size_t(g) * size_t(frames);
    for (size_t c = 0; c < op.cables.size(); ++c) {
      const f4* src = op.cables[c].per_voice ? op.cables[c].from + size_t(g) * size_t(frames)
                                             : op.cables[c].from;
      const float amount = op.cables[c].amount;
      if (c == 0) {
        if (amount == 1.0f)
          for (int i = 0; i < frames; ++i) dst[i] = src[i];
        else {
          const f4 gain(amount);
          for (int i = 0; i < frames; ++i) dst[i] = gain * src[i];
        }
      } else if (amount == 1.0f) {
        for (int i = 0; i < frames; ++i) dst[i] += src[i];
      } else {
        const f4 gain(amount);
        for (int i = 0; i < frames; ++i) dst[i] += gain * src[i];
      }
    }
  }
}

void modulate(const Op& op, const CompiledSchedule::Impl& impl) {
  const Node& node = *op.node;
  const int frames = impl.block;
  const int nparams = int(node.params.size());
  const ParamInfo& info = node.params[size_t(op.param)].info();
  const f4 lowest(info.min), highest(info.max);
  NodeIo& io = *op.io;
  const int groups = op.per_voice ? node.groups : 1;
  for (int g = 0; g < groups; ++g) {
    if (op.per_voice && active_bits_of(impl, g) == 0) continue;
    f4* dst = op.to + size_t(g) * size_t(frames);
    const f4 last = dst[frames - 1];
    m4 same = m4::all();
    const f4* const base = node.params[size_t(op.param)].frames(g);
    for (int i = 0; i < frames; ++i) {
      f4 value = base[i];
      for (const CableSignal& cable : op.cables) {
        const f4* src = (cable.per_voice && op.per_voice) ? cable.from + size_t(g) * size_t(frames)
                                                          : cable.from;
        value += f4(cable.amount) * src[i];
      }
      value = max(min(value, highest), lowest);
      same = m4(simde_mm_and_ps(same.v, (value == last).v));
      dst[i] = value;
    }
    io.steady[size_t(g) * size_t(nparams) + size_t(op.param)] =
        LaneBits(simde_mm_movemask_ps(same.v));
  }
}

void compare_with_values_before_swap(NodeIo& io, int frames) {
  for (size_t i = 0; i < io.before_swap.size(); ++i) {
    m4 same = m4::all();
    for (int f = 0; f < frames; ++f)
      same = m4(simde_mm_and_ps(same.v, (io.param_ptrs[i][f] == io.before_swap[i]).v));
    io.steady[i] = LaneBits(simde_mm_movemask_ps(same.v));
  }
  io.swapped = false;
}

void add_audio_out(const Op& op, std::array<Signal, 2>& mix, bool first, int frames) {
  const f4* master = op.io->param_ptrs[0];
  const f4* left = op.io->inlet_ptrs[0];
  const f4* right = op.io->inlet_ptrs[1];
  f4* out_left = mix[0].data();
  f4* out_right = mix[1].data();
  for (int i = 0; i < frames; ++i) {
    const f4 db = master[i];
    const f4 gain = math::select(db <= f4(-60.0f), f4(0.0f), math::db_to_gain(db));
    if (first) {
      out_left[i] = left[i] * gain;
      out_right[i] = right[i] * gain;
    } else {
      out_left[i] += left[i] * gain;
      out_right[i] += right[i] * gain;
    }
  }
}

void render_note_in(CompiledSchedule::Impl& impl, int node_index, bool dirty) {
  if (!dirty) return;
  Node& node = *impl.nodes[size_t(node_index)];
  const int block = impl.block;
  bool bend_on = node.note_bend_choice >= 0.5f;
  const bool add_bend = impl.note_out_has_bend && bend_on;
  for (size_t o = 0; o < node.outlets.size() && o < 9; ++o) {
    const bool extra = o >= 6;
    if (extra && !extra_used(impl, int(o - 6))) continue;
    if (o == 0 && add_bend) {
      for (int g = 0; g < node.groups; ++g) {
        f4* dst = node.outlets[o].data() + size_t(g) * size_t(block);
        for (int i = 0; i < block; ++i) {
          float v[kLanes] = {0.0f, 0.0f, 0.0f, 0.0f};
          for (int l = 0; l < kLanes; ++l) {
            const int lane = g * kLanes + l;
            if (lane < impl.polyphony && impl.lane_owner[size_t(lane)] >= 0)
              v[l] = impl.note_out[(size_t(lane) * 6) * size_t(block) + size_t(i)] +
                     impl.note_out_bend[size_t(lane) * size_t(block) + size_t(i)];
          }
          dst[i] = f4(v[0], v[1], v[2], v[3]);
        }
      }
      continue;
    }
    if (extra) {
      const int slot = int(o - 6);
      for (int g = 0; g < node.groups; ++g) {
        f4* dst = node.outlets[o].data() + size_t(g) * size_t(block);
        for (int i = 0; i < block; ++i) {
          float v[kLanes] = {0.0f, 0.0f, 0.0f, 0.0f};
          for (int l = 0; l < kLanes; ++l) {
            const int lane = g * kLanes + l;
            if (lane < impl.polyphony && impl.lane_owner[size_t(lane)] >= 0)
              v[l] = impl.note_out_extra[extra_index(lane, slot, block) + size_t(i)];
          }
          dst[i] = f4(v[0], v[1], v[2], v[3]);
        }
      }
      continue;
    }
    for (int g = 0; g < node.groups; ++g) {
      f4* dst = node.outlets[o].data() + size_t(g) * size_t(block);
      for (int i = 0; i < block; ++i) {
        float v[kLanes] = {0.0f, 0.0f, 0.0f, 0.0f};
        for (int l = 0; l < kLanes; ++l) {
          const int lane = g * kLanes + l;
          if (lane < impl.polyphony && impl.lane_owner[size_t(lane)] >= 0)
            v[l] = impl.note_out[(size_t(lane) * 6 + o) * size_t(block) + size_t(i)];
        }
        dst[i] = f4(v[0], v[1], v[2], v[3]);
      }
    }
  }
}

void write_bypass_group(const Node& source, const f4* const* inlets, int group, LaneBits bits,
                        int block, std::vector<Signal>& outlets) {
  if (source.signal_per_voice && bits == 0) return;
  const m4 keep((bits & 1) != 0, (bits & 2) != 0, (bits & 4) != 0, (bits & 8) != 0);
  const int nout = int(source.bypass_src.size());
  for (int o = 0; o < nout; ++o) {
    f4* dst = outlets[size_t(o)].data() + size_t(group) * size_t(block);
    const int src = source.bypass_src[size_t(o)];
    if (src < 0) {
      for (int i = 0; i < block; ++i) dst[i] = f4(0.0f);
      continue;
    }
    const f4* in = inlets[src];
    if (source.signal_per_voice) {
      for (int i = 0; i < block; ++i) dst[i] = select(keep, in[i], f4(0.0f));
    } else {
      for (int i = 0; i < block; ++i) dst[i] = in[i];
    }
  }
}

void scale_inputs(Node& scratch, const f4* const* inlets, int group, int progress, int total,
                  int block) {
  const int nin = int(scratch.info->inlets.size());
  if (nin <= 0 || scratch.fade_in.size() < size_t(nin) || scratch.fade_in_ptrs.empty()) return;
  float gain[kMaxFrames] = {};
  for (int i = 0; i < block; ++i) {
    const int k = std::min(progress + i, total - 1);
    const float t = total > 1 ? float(k) / float(total - 1) : 1.0f;
    gain[i] = math::sin(t * 1.5707963267948966f);
  }
  for (int j = 0; j < nin; ++j) {
    const f4* src = inlets[j];
    f4* dst = scratch.fade_in[size_t(j)].data() + size_t(group) * size_t(block);
    for (int i = 0; i < block; ++i) dst[i] = src[i] * f4(gain[i]);
  }
}

bool has_shadow(const Node& node) {
  return node.shadow != nullptr && !node.shadow_out.empty() && !node.shadow_ptrs.empty();
}

void run_shadow(Node& target, const GroupSignals& base, int group, bool per_voice, LaneBits bits,
                int block) {
  if (!has_shadow(target)) return;
  const size_t nin = target.info->inlets.size();
  const size_t nout = target.info->outlets.size();
  GroupSignals signals = base;
  signals.frames = block;
  signals.inlets = nin ? target.shadow_in_ptrs.data() + size_t(group) * nin : target.shadow_in_ptrs.data();
  signals.outlets = nout ? target.shadow_ptrs.data() + size_t(group) * nout : target.shadow_ptrs.data();
  if (target.shadow_rngs.size() > size_t(group))
    signals.rngs = target.shadow_rngs[size_t(group)].data();
  if (per_voice)
    target.shadow->process(group, bits, signals);
  else
    target.shadow->process(0, kOneLane, signals);
}

void render_cc_in_group(const CompiledSchedule::Impl& impl, Node& node, const f4* const* params,
                        int group, LaneBits bits, f4* dst);

void render_fading_chain(const CompiledSchedule::Impl& impl, Node& old, Node& active,
                         Node& destination, int group, LaneBits bits, int block) {
  const int nout = int(old.outlets.size());
  GroupSignals signals = active.fade_signals[size_t(group)];
  signals.frames = block;
  signals.outlets =
      nout ? destination.fade_ptrs.data() + size_t(group) * size_t(nout) : destination.fade_ptrs.data();
  signals.rngs = old.rngs[size_t(group)].data();
  const bool old_input_fade_active =
      old.input_fade && old.fade_old != nullptr && old.fade_pos < old.fade_frames;
  if (old_input_fade_active) {
    scale_inputs(active, signals.inlets, group, old.fade_pos, old.fade_frames, block);
    const size_t nin = active.info->inlets.size();
    signals.inlets = active.fade_in_ptrs.data() + size_t(group) * nin;
  }
  if (old.bypass) {
    write_bypass_group(old, signals.inlets, group, bits, block, destination.fade_out);
  } else if (old.is_cc_in) {
    render_cc_in_group(impl, old, signals.params, group, bits, signals.outlets[0]);
  } else if (active.signal_per_voice) {
    old.instance->process(group, bits, signals);
  } else {
    old.instance->process(0, kOneLane, signals);
  }
  if (old_input_fade_active && old.fade_pass && has_shadow(old)) {
    run_shadow(old, active.fade_signals[size_t(group)], group, active.signal_per_voice, bits, block);
    const int total = old.fade_frames;
    for (int i = 0; i < block; ++i) {
      const int k = std::min(old.fade_pos + i, total - 1);
      const float t = total > 1 ? float(k) / float(total - 1) : 1.0f;
      const f4 sin_gain(math::sin(t * 1.5707963267948966f));
      const f4 correction = f4(1.0f) - sin_gain;
      for (int o = 0; o < nout; ++o) {
        f4* dst = destination.fade_out[size_t(o)].data() + size_t(group) * size_t(block);
        const f4* zero =
            old.shadow_out[size_t(o)].data() + size_t(group) * size_t(block);
        dst[i] -= zero[i] * correction;
      }
    }
  }
  if (old.fade_old == nullptr || old.fade_pos >= old.fade_frames) return;
  render_fading_chain(impl, *old.fade_old, active, old, group, bits, block);
  const int total = old.fade_frames;
  const int frames = std::min(block, total - old.fade_pos);
  for (int i = 0; i < frames; ++i) {
    const int k = old.fade_pos + i;
    const float t = total > 1 ? float(k) / float(total - 1) : 1.0f;
    const float angle = t * 1.5707963267948966f;
    const f4 new_gain = (old.input_fade && old.fade_pass) ? f4(1.0f) : f4(math::sin(angle));
    const f4 old_gain(math::cos(angle));
    for (int o = 0; o < nout; ++o) {
      f4* dst = destination.fade_out[size_t(o)].data() + size_t(group) * size_t(block);
      const f4* prev = old.fade_out[size_t(o)].data() + size_t(group) * size_t(block);
      dst[i] = dst[i] * new_gain + prev[i] * old_gain;
    }
  }
}

void advance_fading_chain(Node& old, int block) {
  if (old.fade_old == nullptr || old.fade_pos >= old.fade_frames) return;
  advance_fading_chain(*old.fade_old, block);
  old.fade_pos += block;
  if (old.fade_pos >= old.fade_frames) old.fade_old = nullptr;
}

bool crossfade_active(const Node& node) {
  return node.fade_old != nullptr && node.fade_pos < node.fade_frames;
}

void finish_crossfade(CompiledSchedule::Impl& impl, Node& node) {
  if (node.fade_old == nullptr || node.fade_pos >= node.fade_frames) return;
  Node& old = *node.fade_old;
  if (node.signal_per_voice) {
    for (int g = 0; g < node.groups; ++g) {
      const LaneBits bits = active_bits_of(impl, g);
      if (bits == 0) continue;
      render_fading_chain(impl, old, node, node, g, bits, impl.block);
    }
  } else {
    render_fading_chain(impl, old, node, node, 0, kOneLane, impl.block);
  }
  advance_fading_chain(old, impl.block);
  const int total = node.fade_frames;
  const int frames = std::min(impl.block, total - node.fade_pos);
  const bool pass_fade = node.input_fade && node.fade_pass;
  const bool use_shadow = pass_fade && has_shadow(node);
  for (int i = 0; i < frames; ++i) {
    const int k = node.fade_pos + i;
    const float t = total > 1 ? float(k) / float(total - 1) : 1.0f;
    const float angle = t * 1.5707963267948966f;
    const f4 sin_gain(math::sin(angle));
    const f4 new_gain = pass_fade ? f4(1.0f) : sin_gain;
    const f4 old_gain(math::cos(angle));
    const f4 correction = f4(1.0f) - sin_gain;
    for (size_t o = 0; o < node.outlets.size(); ++o)
      for (int g = 0; g < node.groups; ++g) {
        f4* dst = node.outlets[o].data() + size_t(g) * size_t(impl.block);
        const f4* old_out = node.fade_out[o].data() + size_t(g) * size_t(impl.block);
        f4 value = dst[i];
        if (use_shadow) {
          const f4* zero = node.shadow_out[o].data() + size_t(g) * size_t(impl.block);
          value -= zero[i] * correction;
        }
        dst[i] = value * new_gain + old_out[i] * old_gain;
      }
  }
  node.fade_pos += impl.block;
  if (node.fade_pos >= total) node.fade_old = nullptr;
}

int round_half_up_clamp(float x, int lo, int hi) {
  if (!tap_detail::is_finite_float(x)) return lo;
  const float clamped = x < float(lo) ? float(lo) : x > float(hi) ? float(hi) : x;
  const float fl = math::floor(clamped);
  const int rounded = int((clamped - fl) >= 0.5f ? fl + 1.0f : fl);
  return std::clamp(rounded, lo, hi);
}

int cc_ramp_frames(float smooth_seconds, double internal_rate) {
  if (!std::isfinite(smooth_seconds) || !(smooth_seconds > 0.0f)) return 0;
  const double scaled = double(smooth_seconds) * internal_rate;
  if (!(scaled >= 1.0)) return 0;
  const double fl = std::floor(scaled);
  const int rounded = int((scaled - fl) >= 0.5 ? fl + 1.0 : fl);
  return rounded < 1 ? 1 : rounded;
}

void step_cc_lane(CcInLane& lane, const Notes::CcState& state, int cc, int channel, int res,
                  float smooth, uint64_t sample, double internal_rate, float& out_sample) {
  const bool fourteen_bit = res == 1;
  const float target = state.value(channel, cc, fourteen_bit);
  if (!lane.initialized) {
    lane.ramp.jump(target);
    lane.last_cc = cc;
    lane.last_channel = channel;
    lane.last_res = res;
    lane.initialized = true;
  } else if (target != lane.ramp.target || cc != lane.last_cc || channel != lane.last_channel ||
             res != lane.last_res) {
    lane.last_cc = cc;
    lane.last_channel = channel;
    lane.last_res = res;
    if (target != lane.ramp.target) {
      const int frames = cc_ramp_frames(smooth, internal_rate);
      if (frames <= 0)
        lane.ramp.jump(target);
      else
        lane.ramp.set(target, sample, frames);
    }
  }
  float out = dsp::finite(lane.ramp.at(sample));
  if (out < 0.0f) out = 0.0f;
  else if (out > 1.0f) out = 1.0f;
  out_sample = out;
}

void render_cc_in_group(const CompiledSchedule::Impl& impl, Node& node, const f4* const* params,
                        int group, LaneBits bits, f4* dst) {
  const int block = impl.block;
  const bool per_voice = node.signal_per_voice;
  if (per_voice && bits == 0) return;
  const f4* cc_p = params[0];
  const f4* ch_p = params[1];
  const f4* res_p = params[2];
  const f4* smooth_p = params[3];
  alignas(16) float cc_v[4], ch_v[4], res_v[4], sm_v[4];
  simde_mm_store_ps(ch_v, ch_p[block - 1].v);
  simde_mm_store_ps(res_v, res_p[block - 1].v);
  const bool has_events = impl.pending_cc_count > 0 && impl.cc_snapshot_valid;
  if (!has_events) {
    const Notes::CcState& state = impl.notes.cc_state();
    for (int i = 0; i < block; ++i) {
      simde_mm_store_ps(cc_v, cc_p[i].v);
      simde_mm_store_ps(sm_v, smooth_p[i].v);
      float out_v[4] = {0.0f, 0.0f, 0.0f, 0.0f};
      const uint64_t sample = impl.sample_time + uint64_t(i);
      for (int l = 0; l < kLanes; ++l) {
        if (((bits >> l) & 1) == 0) continue;
        const int lane_index = per_voice ? group * kLanes + l : 0;
        if (size_t(lane_index) >= node.cc_lanes.size()) continue;
        const int cc = round_half_up_clamp(dsp::finite(cc_v[l]), 0, 127);
        const int ch = round_half_up_clamp(ch_v[l], 0, 16);
        const int res = round_half_up_clamp(res_v[l], 0, 1);
        step_cc_lane(node.cc_lanes[size_t(lane_index)], state, cc, ch, res, sm_v[l], sample,
                     impl.internal_rate, out_v[l]);
      }
      dst[i] = f4(out_v[0], out_v[1], out_v[2], out_v[3]);
    }
    return;
  }
  Notes::CcState state = impl.cc_playback_state;
  size_t ev_idx = 0;
  for (int i = 0; i < block; ++i) {
    const uint64_t sample = impl.sample_time + uint64_t(i);
    simde_mm_store_ps(cc_v, cc_p[i].v);
    simde_mm_store_ps(sm_v, smooth_p[i].v);
    for (int l = 0; l < kLanes; ++l) {
      if (((bits >> l) & 1) == 0) continue;
      const int lane_index = per_voice ? group * kLanes + l : 0;
      if (size_t(lane_index) >= node.cc_lanes.size()) continue;
      CcInLane& lane = node.cc_lanes[size_t(lane_index)];
      if (!lane.initialized) {
        const int cc = round_half_up_clamp(dsp::finite(cc_v[l]), 0, 127);
        const int ch = round_half_up_clamp(ch_v[l], 0, 16);
        const int res = round_half_up_clamp(res_v[l], 0, 1);
        lane.ramp.jump(state.value(ch, cc, res == 1));
        lane.last_cc = cc;
        lane.last_channel = ch;
        lane.last_res = res;
        lane.initialized = true;
      }
    }
    while (ev_idx < impl.pending_cc_count && impl.pending_cc[ev_idx].frame <= i) {
      const PendingCc& ev = impl.pending_cc[ev_idx++];
      state.apply(int(ev.channel), int(ev.cc), int(ev.raw));
    }
    if (impl.pending_cc_overflow && i == block - 1) state = impl.notes.cc_state();
    float out_v[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    for (int l = 0; l < kLanes; ++l) {
      if (((bits >> l) & 1) == 0) continue;
      const int lane_index = per_voice ? group * kLanes + l : 0;
      if (size_t(lane_index) >= node.cc_lanes.size()) continue;
      const int cc = round_half_up_clamp(dsp::finite(cc_v[l]), 0, 127);
      const int ch = round_half_up_clamp(ch_v[l], 0, 16);
      const int res = round_half_up_clamp(res_v[l], 0, 1);
      step_cc_lane(node.cc_lanes[size_t(lane_index)], state, cc, ch, res, sm_v[l], sample,
                   impl.internal_rate, out_v[l]);
    }
    dst[i] = f4(out_v[0], out_v[1], out_v[2], out_v[3]);
  }
}

void render_cc_in(const CompiledSchedule::Impl& impl, Node& node, NodeIo& io) {
  const int block = impl.block;
  const int nparams = int(node.params.size());
  const bool per_voice = node.signal_per_voice;
  const int groups = per_voice ? node.groups : 1;
  for (int g = 0; g < groups; ++g) {
    const LaneBits bits = per_voice ? active_bits_of(impl, g) : kOneLane;
    if (per_voice && bits == 0) continue;
    const f4* const* params = io.param_ptrs.data() + size_t(g) * size_t(nparams);
    f4* dst = node.outlets[0].data() + size_t(g) * size_t(block);
    render_cc_in_group(impl, node, params, g, bits, dst);
  }
}

void render_tap(CompiledSchedule::Impl& impl, Node& node, NodeIo& io) {
  TapSlot* tap = node.tap.get();
  if (tap == nullptr || !tap->watched()) return;
  const int block = impl.block;
  float buf[kMaxFrames];
  const f4* out = node.outlets[0].data();
  if (!node.signal_per_voice) {
    for (int i = 0; i < block; ++i) buf[i] = simde_mm_cvtss_f32(out[i].v);
  } else {
    const f4* voice_p = io.param_ptrs[0];
    const float raw_voice = voice_p ? simde_mm_cvtss_f32(voice_p[block - 1].v) : 0.0f;
    const int voice_choice = round_half_up_clamp(raw_voice, 0, 5);
    if (voice_choice == 0) {
      int best_lane = -1;
      uint64_t best_serial = 0;
      for (int lane = 0; lane < impl.polyphony; ++lane) {
        const int owner = impl.lane_owner[size_t(lane)];
        if (owner < 0) continue;
        const uint64_t serial = impl.voices[size_t(owner)].serial;
        if (serial > best_serial) {
          best_serial = serial;
          best_lane = lane;
        }
      }
      if (best_lane < 0) {
        std::fill_n(buf, block, 0.0f);
      } else {
        const int group = best_lane / kLanes;
        const int local = best_lane % kLanes;
        const f4* gbase = out + size_t(group) * size_t(block);
        alignas(16) float lanes[4];
        for (int i = 0; i < block; ++i) {
          simde_mm_store_ps(lanes, gbase[i].v);
          buf[i] = lanes[local];
        }
      }
    } else if (voice_choice == 1) {
      std::fill_n(buf, block, 0.0f);
      alignas(16) float lanes[4];
      for (int g = 0; g < node.groups; ++g) {
        const f4* gbase = out + size_t(g) * size_t(block);
        for (int l = 0; l < kLanes; ++l) {
          const int lane = g * kLanes + l;
          if (lane >= impl.polyphony || impl.lane_owner[size_t(lane)] < 0) continue;
          for (int i = 0; i < block; ++i) {
            simde_mm_store_ps(lanes, gbase[i].v);
            buf[i] += lanes[l];
          }
        }
      }
    } else {
      const int lane = voice_choice - 2;
      if (lane < 0 || lane >= impl.polyphony || impl.lane_owner[size_t(lane)] < 0) {
        std::fill_n(buf, block, 0.0f);
      } else {
        const int group = lane / kLanes;
        const int local = lane % kLanes;
        const f4* gbase = out + size_t(group) * size_t(block);
        alignas(16) float lanes[4];
        for (int i = 0; i < block; ++i) {
          simde_mm_store_ps(lanes, gbase[i].v);
          buf[i] = lanes[local];
        }
      }
    }
  }
  if (tap->kind() == TapKind::Scope)
    tap->write_scope(buf, block);
  else
    tap->write_meter(buf, block);
}

}

bool CompiledSchedule::Impl::has_active_fades() const {
  for (const auto& node : nodes)
    if (node->fade_old != nullptr && node->fade_pos < node->fade_frames) return true;
  return false;
}

void CompiledSchedule::Impl::render_block() {
  bool render_notes = note_out_dirty;
  note_out_dirty = false;
  bool first_out = true;
  for (const Op& op : ops) {
    switch (op.kind) {
      case Op::Kind::Feedback:
        scrub_events += uint64_t(scrub_feedback(op));
        break;
      case Op::Kind::Broadcast:
        for (int g = 0; g < groups; ++g) {
          if (active_bits_of(*this, g) == 0) continue;
          f4* dst = op.to + size_t(g) * size_t(block);
          for (int i = 0; i < block; ++i) dst[i] = f4(op.from[i][0]);
        }
        break;
      case Op::Kind::Params:
        if (op.node->bypass && !crossfade_active(*op.node)) break;
        if (finish_params(op)) render_notes = true;
        break;
      case Op::Kind::Sum:
        sum_cables(op, *this);
        break;
      case Op::Kind::Modulate:
        if (op.node->bypass && !crossfade_active(*op.node)) break;
        modulate(op, *this);
        break;
      case Op::Kind::Boundary:
        render_boundary(op.boundary);
        break;
      case Op::Kind::NoteIn: {
        Node& node = *op.node;
        bool changed = false;
        if (node.note_bend_to_pitch >= 0 &&
            size_t(node.note_bend_to_pitch) < node.params.size()) {
          ParamSource& param = node.params[size_t(node.note_bend_to_pitch)];
          const float choice =
              param.has_pending_choice() ? param.finish_choice() : param.current_choice();
          if (choice != node.note_bend_choice) {
            node.note_bend_choice = choice;
            changed = true;
          }
        }
        render_note_in(*this, op.node_index, render_notes || changed);
        break;
      }
      case Op::Kind::CcIn: {
        Node& node = *op.node;
        NodeIo& io = *op.io;
        if (io.swapped) compare_with_values_before_swap(io, block);
        render_cc_in(*this, node, io);
        finish_crossfade(*this, node);
        break;
      }
      case Op::Kind::Bypass: {
        Node& node = *op.node;
        NodeIo& io = *op.io;
        const bool params_live = node.crossfade && crossfade_active(node);
        for (int g = 0; g < node.groups; ++g) {
          if (!params_live)
            for (ParamSource& param : node.params) param.finish_block_hidden(g);
          const LaneBits bits = node.signal_per_voice ? active_bits_of(*this, g) : kOneLane;
          if (node.signal_per_voice && bits == 0) continue;
          write_bypass_group(node, io.signals[size_t(g)].inlets, g, bits, block, node.outlets);
        }
        finish_crossfade(*this, node);
        break;
      }
      case Op::Kind::Run: {
        Node& node = *op.node;
        NodeIo& io = *op.io;
        if (io.swapped) compare_with_values_before_swap(io, block);
        if (!node.input_fade) {
          if (node.signal_per_voice) {
            for (int g = 0; g < node.groups; ++g) {
              const LaneBits bits = active_bits_of(*this, g);
              if (bits == 0) continue;
              node.instance->process(g, bits, io.signals[size_t(g)]);
            }
          } else {
            node.instance->process(0, kOneLane, io.signals[0]);
          }
        } else {
          const bool input_fade_active = crossfade_active(node);
          const size_t nin = node.info->inlets.size();
          if (node.signal_per_voice) {
            for (int g = 0; g < node.groups; ++g) {
              const LaneBits bits = active_bits_of(*this, g);
              if (bits == 0) continue;
              if (input_fade_active) {
                GroupSignals signals = io.signals[size_t(g)];
                scale_inputs(node, signals.inlets, g, node.fade_pos, node.fade_frames, block);
                signals.inlets = node.fade_in_ptrs.data() + size_t(g) * nin;
                node.instance->process(g, bits, signals);
                if (node.fade_pass) run_shadow(node, io.signals[size_t(g)], g, true, bits, block);
              } else {
                node.instance->process(g, bits, io.signals[size_t(g)]);
              }
            }
          } else if (input_fade_active) {
            GroupSignals signals = io.signals[0];
            scale_inputs(node, signals.inlets, 0, node.fade_pos, node.fade_frames, block);
            signals.inlets = node.fade_in_ptrs.data();
            node.instance->process(0, kOneLane, signals);
            if (node.fade_pass) run_shadow(node, io.signals[0], 0, false, kOneLane, block);
          } else {
            node.instance->process(0, kOneLane, io.signals[0]);
          }
        }
        finish_crossfade(*this, node);
        break;
      }
      case Op::Kind::Tap:
        render_tap(*this, *op.node, *op.io);
        break;
      case Op::Kind::Out:
        add_audio_out(op, audio_out, first_out, block);
        first_out = false;
        break;
    }
  }
  end_of_block();
  sample_time += uint64_t(block);
  ++block_index;
  if (note_block_dirty) prepare_next_note_block();
  pending_expression_count = 0;
  pending_cc_count = 0;
  pending_cc_overflow = false;
  cc_snapshot_valid = false;
}

}
